// FB 출력 포화·반복 발산 재현 연구 (20261207 실기기 CSV 후속, V1).
// 단정문이 없는 연구용 프로그램이다. PC 합성 신호 결과이며 ANC 성능 근거로 쓰지 않는다.
//
// A부: 실제 anc::AncProcessor(48 kHz, 96프레임 콜백)에 가상 2차 경로를 붙여
//      S-path ID → FB 전환 → 외부 소음 +30 dB 상승 과정을 현행 코드 그대로 돌린다.
// B부: 실제 anc::FxLms·anc::ControlGuard로 AncProcessor::adaptiveDecimated(FB)를 12 kHz에서
//      따라 한 루프. 업/다운샘플 필터는 생략한다. 대안별(클립 전 y 기록 / 클립된 y 기록 /
//      클립 중 갱신 중지 / 둘 다) 차이를 본다. 대안은 앱에 반영되지 않았다.
//
// 빌드(MSVC, 저장소 루트에서): cl /nologo /EHsc /std:c++17 /utf-8 /O2 /W3 /Iapp\src\main\cpp
//   tools\fb_study\fb_clip_study.cpp app\src\main\cpp\AncProcessor.cpp app\src\main\cpp\AdaptiveFilter.cpp
// 실행 시간 약 5분. 자동 검사(run_checks.ps1)에는 넣지 않았다.
//
// 지표: FB 구간 발산 횟수(사유 2·3), 클립 비율(분모 = 제어가 동작한 프레임), 정지 여부·시각,
//      외부 상승 → 첫 클립 시간, 마지막 30 s의 e/d 전력비(참고용, 소음 감소 근거 아님).
#include "AncProcessor.h"
#include "ControlGuard.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr float kAmbientRms = 7.0e-4f;   // 약 -63 dB (CSV의 조용한 구간)
// 출력→마이크 가정 경로 크기(실기기 경로에 맞춘 값이 아니다).
// 저역(DC 근처) 이득 = 0.105×Σ kShape = 0.21(약 -13.6 dB): 12·48 kHz 같음.
// 백색 입력 광대역 RMS 이득은 샘플률마다 다르다(48 kHz는 탭을 4번씩 복제하고 1/4로 나눔).
//   12 kHz(B부): 0.105×√(Σ kShape²) ≈ 0.110(약 -19.2 dB)
//   48 kHz(A부): 0.105×√(4×Σ kShape²)/4 ≈ 0.055(약 -25.2 dB)
// 고역통과(HP600 2단)는 100 Hz에서 약 -31 dB, 160 Hz 약 -24 dB, 300 Hz 약 -14 dB를 더 줄인다.
constexpr float kPathScale = 0.105f;
const float kShape[5] = {0.2f, 0.5f, 0.8f, 0.4f, 0.1f};

struct Scenario {
    const char* name;
    float stepDb;        // 외부 상승 크기 (0 = 상승 없음)
    bool tonal;          // true: 100 Hz + 160 Hz 톤, false: 광대역
    float pathGain;      // FB 진입 시 실제 경로 이득 배율 (1 = ID와 같음)
    float extraDelayMs;  // FB 진입 시 실제 경로 추가 지연
    float highpassHz;    // 0이 아니면 경로에 1차 고역통과 2단(귀에서 뺀 이어폰처럼 저역 응답이 약한 경로)
    float singleToneHz = 0.f;  // tonal일 때 0이면 100+160 Hz 두 톤, 아니면 이 주파수 한 톤(실기기 시험 음원 300 Hz)
};

const Scenario kScenarios[] = {
    {"match, quiet",            0.f, true,  1.f,   0.f, 0.f},
    {"match, tonal +30dB",     30.f, true,  1.f,   0.f, 0.f},
    {"match, broadband +30dB", 30.f, false, 1.f,   0.f, 0.f},
    {"gain +6dB, tonal",       30.f, true,  2.f,   0.f, 0.f},
    {"gain -6dB, tonal",       30.f, true,  0.5f,  0.f, 0.f},
    {"delay +1ms, tonal",      30.f, true,  1.f,   1.f, 0.f},
    {"delay +3ms, tonal",      30.f, true,  1.f,   3.f, 0.f},
    // 저역이 약한 경로(고역통과 2단 600 Hz: 100 Hz에서 약 -31 dB, 160 Hz에서 약 -23 dB)
    {"HP600, quiet",            0.f, true,  1.f,   0.f, 600.f},
    {"HP600, tonal +30dB",     30.f, true,  1.f,   0.f, 600.f},
    {"HP600, broadband +30dB", 30.f, false, 1.f,   0.f, 600.f},
    {"HP600, delay +1ms",      30.f, true,  1.f,   1.f, 600.f},
    {"HP300, tonal +30dB",     30.f, true,  1.f,   0.f, 300.f},
    // 실기기 시험 음원(유튜브 300 Hz 톤, 이어폰 미착용·마이크 옆 배치)에 맞춘 한 톤 시나리오. 상승 시각·크기는 가정값.
    {"match, 300Hz +30dB",     30.f, true,  1.f,   0.f, 0.f,   300.f},
    {"HP600, 300Hz +30dB",     30.f, true,  1.f,   0.f, 600.f, 300.f},
    {"HP300, 300Hz +30dB",     30.f, true,  1.f,   0.f, 300.f, 300.f},
};
const float kGains[] = {0.05f, 0.10f, 0.215f, 0.30f};

constexpr float kStepAtSeconds = 11.f;   // FB 진입 후 외부 상승 시각 (CSV: 약 11~12 s)
constexpr float kFbSeconds = 90.f;       // FB 유지 시간 (CSV 마지막 구간 약 82 s)
constexpr float kLatencyMs = 10.f;       // 출력→마이크 지연

// 외부 소음 d(n): 조용한 바탕 + (상승 후) 톤 또는 광대역. rms 기준으로 stepDb 만큼 키운다.
class Disturbance {
public:
    Disturbance(float rate, unsigned seed) : rate_(rate), rng_(seed), n01_(0.f, 1.f) {}
    float next(bool raised, const Scenario& s) {
        const double t = static_cast<double>(n_++) / rate_;
        float d = kAmbientRms * n01_(rng_);
        if (raised && s.stepDb > 0.f) {
            const float target = kAmbientRms * std::pow(10.f, s.stepDb / 20.f);
            if (s.tonal && s.singleToneHz > 0.f) {  // 한 톤 rms = target → 진폭 = target·√2
                d += target * static_cast<float>(std::sqrt(2.0) * std::sin(2 * kPi * s.singleToneHz * t));
            } else if (s.tonal) {  // 두 톤 합 rms = target
                const float a = target;  // 각 톤 rms = target/√2 → 진폭 = target
                d += a * static_cast<float>(std::sin(2 * kPi * 100 * t) + std::sin(2 * kPi * 160 * t + 1));
            } else {
                d += target * n01_(rng_);
            }
        }
        return d;
    }
private:
    float rate_;
    long long n_ = 0;
    std::mt19937 rng_;
    std::normal_distribution<float> n01_;
};

// 실제 2차 경로: e(n) = d(n) + Σ h_k · o(n-1-k)
class Plant {
public:
    Plant(float rate, float latencyMs) : rate_(rate), buf_(1 << 14, 0.f) { set(latencyMs, 1.f, 0.f); }
    void set(float latencyMs, float gain, float extraDelayMs) {
        lat_ = static_cast<int>(std::lround((latencyMs + extraDelayMs) * rate_ / 1000.f));
        // 48 kHz 에서는 모양을 4배로 늘려 같은 대역을 유지한다.
        stretch_ = std::max(1, static_cast<int>(std::lround(rate_ / 12000.f)));
        g_ = gain * kPathScale / static_cast<float>(stretch_);
    }
    void setHighpass(float hz) {
        alpha_ = hz > 0.f ? 1.f / (1.f + 2.f * static_cast<float>(kPi) * hz / rate_) : -1.f;
    }
    // 샘플마다 정확히 한 번 호출한다(고역통과 상태를 갱신하므로).
    float mic(float d) {
        float acc = 0.f;
        for (int k = 0; k < 5 * stretch_; ++k) acc += kShape[k / stretch_] * past(lat_ + k);
        if (alpha_ > 0.f) {  // 1차 고역통과 2단: y = α(y' + x − x')
            hp1_ = alpha_ * (hp1_ + acc - x1_); x1_ = acc;
            hp2_ = alpha_ * (hp2_ + hp1_ - x2_); x2_ = hp1_;
            acc = hp2_;
        }
        return d + g_ * acc;
    }
    void push(float o) { pos_ = (pos_ + 1) & (static_cast<int>(buf_.size()) - 1); buf_[pos_] = o; }
private:
    float past(int k) const { return buf_[(pos_ - k + static_cast<int>(buf_.size())) & (static_cast<int>(buf_.size()) - 1)]; }
    float rate_;
    std::vector<float> buf_;
    int pos_ = 0, lat_ = 0, stretch_ = 1;
    float g_ = 0.f;
    float alpha_ = -1.f, hp1_ = 0.f, x1_ = 0.f, hp2_ = 0.f, x2_ = 0.f;
};

struct Result {
    bool ready = false;
    int failures = 0;
    bool latched = false;
    float latchAt = -1.f, firstClipAfterStep = -1.f;
    double controlFrames = 0, clipFrames = 0;
    float edDb = 0.f;
    float maxNorm = 0.f;
};

void print(const char* part, const char* variant, float gain, const Scenario& s, const Result& r) {
    if (!r.ready) {
        std::printf("%s | %-18s | gain %5.3f | %-22s | S-path not ready\n", part, variant, gain, s.name);
        return;
    }
    const double ratio = r.controlFrames > 0 ? r.clipFrames / r.controlFrames : 0.0;
    char latch[32], clip[32], ed[32];
    if (r.latched) std::snprintf(ed, sizeof ed, "n/a (stopped)"); else std::snprintf(ed, sizeof ed, "%.1f dB", r.edDb);
    if (r.latched) std::snprintf(latch, sizeof latch, "stop@%.1fs", r.latchAt); else std::snprintf(latch, sizeof latch, "running");
    if (r.firstClipAfterStep >= 0) std::snprintf(clip, sizeof clip, "%.2fs", r.firstClipAfterStep); else std::snprintf(clip, sizeof clip, "-");
    std::printf("%s | %-18s | gain %5.3f | %-22s | fail %3d | %-10s | clip %9.0f / %9.0f = %5.1f%% | step->clip %-6s | maxNorm %6.2f | e/d last30s %s\n",
                part, variant, gain, s.name, r.failures, latch, r.clipFrames, r.controlFrames, 100.0 * ratio, clip,
                r.maxNorm, ed);
}

// ---------------------------------------------------------------- A부: 실제 AncProcessor
Result runProcessor(float gain, const Scenario& s) {
    constexpr int kRate = 48000, kPoll = 96;
    anc::AncProcessor p;
    p.setParam(anc::kGain, gain);
    p.prepare(kRate, 1);
    p.setMode(static_cast<int>(anc::Mode::SecPathId));
    Plant plant(kRate, kLatencyMs);
    plant.setHighpass(s.highpassHz);
    Disturbance dist(kRate, 11);
    Result r;

    // 1프레임씩 process 한다: 출력을 바로 경로에 기록하므로 콜백 크기와 무관하게 인과적이다.
    // 측정값은 실기기 콜백 크기(96프레임)마다 읽는다.
    auto frame = [&](bool raised, double* ePow, double* dPow) {
        const float d = dist.next(raised, s);
        const float e = plant.mic(d);
        float o = 0.f;
        p.process(&e, 1, &o, 1, 1);
        plant.push(o);
        if (ePow) { *ePow += static_cast<double>(e) * e; *dPow += static_cast<double>(d) * d; }
    };

    // 1) ID: 준비됨(상태 2) 후 5 s 더, 최대 60 s
    int readyFrames = -1;
    for (int n = 0; n < 60 * kRate; ++n) {
        frame(false, nullptr, nullptr);
        if (readyFrames < 0 && (n % kPoll) == 0 && p.metrics().secondaryState == 2.f) readyFrames = n;
        if (readyFrames >= 0 && n - readyFrames >= 5 * kRate) break;
    }
    if (readyFrames < 0) return r;
    r.ready = true;

    // 2) FB 진입: 이 시점부터 실제 경로가 바뀐다(이어폰 위치·음량 변화 모사)
    plant.set(kLatencyMs, s.pathGain, s.extraDelayMs);
    p.setMode(static_cast<int>(anc::Mode::FxLmsFeedback));
    const anc::ProcessorMetrics m0 = p.metrics();
    double ePow = 0, dPow = 0;
    float prevClip = m0.clippedFrames;
    for (int n = 0; n < static_cast<int>(kFbSeconds * kRate); ++n) {
        const float t = static_cast<float>(n) / kRate;
        const bool raised = t >= kStepAtSeconds;
        const bool tail = t >= kFbSeconds - 30.f;
        frame(raised, tail ? &ePow : nullptr, &dPow);
        if (n % kPoll == 0) {
            const anc::ProcessorMetrics m = p.metrics();
            r.maxNorm = std::max(r.maxNorm, m.weightNorm);
            if (raised && r.firstClipAfterStep < 0 && m.clippedFrames > prevClip) r.firstClipAfterStep = t - kStepAtSeconds;
            prevClip = m.clippedFrames;
            if (!r.latched && m.controlState == 3.f) { r.latched = true; r.latchAt = t; }
        }
    }
    const anc::ProcessorMetrics m1 = p.metrics();
    r.failures = static_cast<int>(m1.divergences - m0.divergences);
    r.clipFrames = m1.clippedFrames - m0.clippedFrames;
    r.controlFrames = static_cast<double>(m1.controlSeconds) * kRate;  // FB 진입 때 0부터 다시 센다
    r.edDb = dPow > 0 && ePow > 0 ? static_cast<float>(10 * std::log10(ePow / dPow)) : 0.f;
    return r;
}

// ---------------------------------------------------------------- B부: 12 kHz 대안 비교
enum Variant { kCurrent = 0, kCommitClipped = 1, kFreezeOnClip = 2, kBoth = 3 };
const char* kVariantNames[] = {"current", "commit clipped y", "freeze adapt@clip", "clipped+freeze"};

Result runDecimated(Variant v, float gain, const Scenario& s) {
    constexpr float kRate = 12000.f;
    constexpr float kCeiling = anc::AncProcessor::kOutputCeiling;
    constexpr float kDivergeLimit = 8.f, kNormLimit = 50.f;
    constexpr int kHealth = 1000;
    const float mu = 0.005f, leak = 1e-5f, idMu = 0.05f;
    anc::FxLms fx;
    fx.configure(256, 1024, kRate);
    Plant plant(kRate, kLatencyMs);
    plant.setHighpass(s.highpassHz);
    Disturbance dist(kRate, 11);
    Result r;

    int readyAt = -1;
    for (int n = 0; n < static_cast<int>(60 * kRate); ++n) {
        const float e = plant.mic(dist.next(false, s));
        fx.identify(e, idMu);
        const float u = fx.nextIdNoise(1.f);
        plant.push(std::clamp(gain * u, -kCeiling, kCeiling));
        if (readyAt < 0 && fx.hasSecondaryPath()) readyAt = n;
        if (readyAt >= 0 && n - readyAt >= static_cast<int>(5 * kRate)) break;
    }
    if (readyAt < 0) return r;
    r.ready = true;

    plant.set(kLatencyMs, s.pathGain, s.extraDelayMs);
    fx.resetControl();
    fx.useVerifiedPath();
    anc::ControlGuard guard;
    int health = 0;
    double ePow = 0, dPow = 0;
    const float yLimit = kCeiling / gain;  // y 영역 클립 기준
    for (int n = 0; n < static_cast<int>(kFbSeconds * kRate); ++n) {
        const float t = static_cast<float>(n) / kRate;
        const bool raised = t >= kStepAtSeconds;
        const float d = dist.next(raised, s);
        const float e = plant.mic(d);
        if (t >= kFbSeconds - 30.f) { ePow += static_cast<double>(e) * e; dPow += static_cast<double>(d) * d; }
        if (guard.latched) { plant.push(0.f); continue; }
        ++r.controlFrames;
        const float dHat = e - fx.estimateSecondaryOutput();
        const float y = fx.control(dHat);
        const bool clipped = std::isfinite(y) && std::fabs(y) > yLimit;
        if (!((v == kFreezeOnClip || v == kBoth) && clipped)) fx.adapt(e, mu, leak);
        const bool healthCheck = ++health >= kHealth;
        const bool bad = !std::isfinite(y) || std::fabs(y) > kDivergeLimit;
        const float norm = healthCheck || bad ? fx.weightNorm() : 0.f;
        if (healthCheck) { health = 0; r.maxNorm = std::max(r.maxNorm, norm); }
        const int reason = !std::isfinite(y) || !std::isfinite(norm) ? 1 :
            std::fabs(y) > kDivergeLimit ? 2 : healthCheck && norm > kNormLimit ? 3 : 0;
        if (reason) {
            ++r.failures;
            r.maxNorm = std::max(r.maxNorm, norm);
            if (guard.failure(reason, t)) { r.latched = true; r.latchAt = t; }
            fx.resetControl();
            plant.push(0.f);
            continue;
        }
        if (clipped) {
            ++r.clipFrames;
            if (raised && r.firstClipAfterStep < 0) r.firstClipAfterStep = t - kStepAtSeconds;
        }
        fx.commitOutput((v == kCommitClipped || v == kBoth) ? std::clamp(y, -yLimit, yLimit) : y);
        plant.push(std::clamp(gain * y, -kCeiling, kCeiling));
    }
    r.edDb = dPow > 0 && ePow > 0 ? static_cast<float>(10 * std::log10(ePow / dPow)) : 0.f;
    return r;
}
}  // namespace

int main() {
    std::printf("FB clip study. synthetic signals; NOT an acoustic/ANC result.\n");
    std::printf("latency %.0f ms, path (assumed) low-freq ~-13.6 dB, white RMS ~-25.2 dB @48k (A) / ~-19.2 dB @12k (B), ambient ~-63 dB, step at FB+%.0f s, FB %.0f s, mu 0.005, leak 1e-5\n",
                kLatencyMs, kStepAtSeconds, kFbSeconds);
    std::printf("clip ratio denominator = frames with control active (A: controlSeconds*48000, B: unlatched 12 kHz samples)\n\n");
    std::printf("== A: real AncProcessor, 48 kHz (current code) ==\n");
    for (float g : kGains)
        for (const Scenario& s : kScenarios) print("A", "current(real)", g, s, runProcessor(g, s));
    std::printf("\n== B: decimated mirror with real FxLms/ControlGuard (no AA/upsampler) ==\n");
    for (int v = 0; v < 4; ++v)
        for (float g : kGains)
            for (const Scenario& s : kScenarios)
                print("B", kVariantNames[v], g, s, runDecimated(static_cast<Variant>(v), g, s));
    return 0;
}

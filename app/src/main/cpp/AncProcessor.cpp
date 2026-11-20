#include "AncProcessor.h"

#include <algorithm>
#include <cmath>

namespace anc {

namespace {
constexpr double kTwoPi = 6.283185307179586;
constexpr float kRadToDeg = 57.29577951f;
constexpr int kMaxDelaySamples = 4096;
constexpr float kTargetDecimatedRate = 12000.f;
constexpr float kAdaptiveBandHz = 2000.f;
constexpr int kControlTaps = 256;     // 12 kHz 기준 약 21 ms
constexpr int kSecondaryTaps = 1024;  // 12 kHz 기준 약 85 ms (기기 왕복 지연을 포함해야 함)
constexpr float kDivergeLimit = 8.f;
constexpr float kWeightNormLimit = 50.f;
constexpr int kHealthPeriod = 1000;

float toDb(float meanSquare) {
    return meanSquare <= 1e-12f ? -120.f : 10.f * std::log10(meanSquare);
}

float onePoleCoeff(float seconds, float sampleRate) {
    return 1.f - std::exp(-1.f / (seconds * sampleRate));
}
}  // namespace

AncProcessor::AncProcessor() {
    params_[kGain].store(0.05f);
    params_[kDelaySamples].store(0.f);
    params_[kLpfHz].store(500.f);
    params_[kToneHz].store(100.f);
    params_[kTonePhaseDeg].store(0.f);
    params_[kMu].store(0.005f);
    params_[kLeakage].store(1e-5f);
    params_[kProbeLevel].store(0.3f);
    params_[kIdMu].store(0.05f);
}

void AncProcessor::setParam(int id, float value) {
    if (id < 0 || id >= kParamCount || !std::isfinite(value)) return;
    params_[id].store(value, std::memory_order_relaxed);
}

float AncProcessor::param(int id) const {
    if (id < 0 || id >= kParamCount) return 0.f;
    return params_[id].load(std::memory_order_relaxed);
}

void AncProcessor::prepare(int sampleRate, int inputChannels) {
    sampleRate_ = static_cast<float>(sampleRate > 0 ? sampleRate : 48000);
    inputChannels_ = std::max(1, inputChannels);

    gainSmooth_ = onePoleCoeff(0.02f, sampleRate_);
    levelSmooth_ = onePoleCoeff(0.1f, sampleRate_);
    lockSmooth_ = onePoleCoeff(0.3f, sampleRate_);
    probeBurstLen_ = std::max(16, static_cast<int>(0.002f * sampleRate_));

    delay_.resize(kMaxDelaySamples);

    decim_ = std::max(1, static_cast<int>(std::lround(sampleRate_ / kTargetDecimatedRate)));
    const float decRate = sampleRate_ / static_cast<float>(decim_);
    const float band = std::min(kAdaptiveBandHz, 0.4f * decRate);
    for (Biquad* b : {&aaRef0_, &aaRef1_, &aaErr0_, &aaErr1_, &up0_, &up1_}) {
        b->setLowpass(sampleRate_, band);
        b->reset();
    }
    fx_.configure(kControlTaps, kSecondaryTaps);

    lastLpfHz_ = -1.f;
    activeMode_ = -1;
    frame_ = 0;
    gain_ = 0.f;
    inPow_ = outPow_ = errPow_ = decErrPow_ = 0.f;
    divergenceCount_ = 0;
    probeResultCount_ = 0;
    probeResultPos_ = 0;
    mProbeLast_.store(-1.f);
    mProbeMedian_.store(-1.f);
    mProbeCount_.store(0.f);
    mDivergences_.store(0.f);
}

void AncProcessor::updateFilters(float lpfHz) {
    if (lpfHz == lastLpfHz_) return;
    lastLpfHz_ = lpfHz;
    invertLpf0_.setLowpass(sampleRate_, lpfHz);
    invertLpf1_.setLowpass(sampleRate_, lpfHz);
}

void AncProcessor::enterMode(int mode) {
    delay_.clear();
    invertLpf0_.reset();
    invertLpf1_.reset();
    lockI_ = lockQ_ = 0.f;

    probeState_ = ProbeState::Baseline;
    probeCounter_ = 0;
    probeNoiseAcc_ = 0.0;
    probeArmed_ = false;

    decimCounter_ = 0;
    heldOut_ = 0.f;
    healthCounter_ = 0;
    decErrPow_ = 0.f;
    for (Biquad* b : {&aaRef0_, &aaRef1_, &aaErr0_, &aaErr1_, &up0_, &up1_}) b->reset();

    switch (static_cast<Mode>(mode)) {
        case Mode::SecPathId:
            // 진입하거나 리셋을 요청하면 처음부터 다시 식별
            fx_.resetSecondaryPath();
            fx_.resetControl();
            break;
        case Mode::FxLmsFeedforward:
        case Mode::FxLmsFeedback:
            // 식별된 2차 경로(ŝ)는 유지하고 제어 필터만 초기화
            fx_.resetControl();
            break;
        default:
            break;
    }
    mNeedsErrorMic_.store(0.f);
}

float AncProcessor::probeStep(float x, float level) {
    const float ax = std::fabs(x);
    float y = 0.f;

    switch (probeState_) {
        case ProbeState::Baseline: {
            probeNoiseAcc_ += static_cast<double>(x) * x;
            if (++probeCounter_ >= static_cast<int>(0.2f * sampleRate_)) {
                const float noiseRms =
                    static_cast<float>(std::sqrt(probeNoiseAcc_ / probeCounter_));
                probeThreshold_ = std::max(0.002f, 8.f * noiseRms);
                probeState_ = ProbeState::Emit;
                probeCounter_ = 0;
                probeEmitFrame_ = frame_;
                probeArmed_ = true;
            }
            break;
        }
        case ProbeState::Emit: {
            const float n = static_cast<float>(probeCounter_);
            const float len = static_cast<float>(probeBurstLen_);
            const float hann = 0.5f - 0.5f * std::cos(static_cast<float>(kTwoPi) * n / len);
            y = level * hann *
                std::sin(static_cast<float>(kTwoPi) * 2000.f * n / sampleRate_);
            if (++probeCounter_ >= probeBurstLen_) {
                probeState_ = ProbeState::Listen;
                probeCounter_ = 0;
            }
            break;
        }
        case ProbeState::Listen:
            if (++probeCounter_ >= static_cast<int>(1.0f * sampleRate_)) {
                probeArmed_ = false;  // 타임아웃
                probeState_ = ProbeState::Cooldown;
                probeCounter_ = 0;
            }
            break;
        case ProbeState::Cooldown:
            if (++probeCounter_ >= static_cast<int>(0.5f * sampleRate_)) {
                probeState_ = ProbeState::Baseline;
                probeCounter_ = 0;
                probeNoiseAcc_ = 0.0;
            }
            break;
    }

    if (probeArmed_ && probeState_ != ProbeState::Baseline && ax > probeThreshold_) {
        const float ms =
            static_cast<float>(frame_ - probeEmitFrame_) * 1000.f / sampleRate_;
        probeArmed_ = false;
        probeResults_[probeResultPos_] = ms;
        probeResultPos_ = (probeResultPos_ + 1) % static_cast<int>(probeResults_.size());
        probeResultCount_ = std::min(probeResultCount_ + 1, static_cast<int>(probeResults_.size()));

        std::array<float, 5> sorted = probeResults_;
        std::sort(sorted.begin(), sorted.begin() + probeResultCount_);
        mProbeLast_.store(ms);
        mProbeMedian_.store(sorted[probeResultCount_ / 2]);
        mProbeCount_.store(mProbeCount_.load() + 1.f);

        if (probeState_ == ProbeState::Listen) {
            probeState_ = ProbeState::Cooldown;
            probeCounter_ = 0;
        }
    }
    return y;
}

float AncProcessor::adaptiveDecimated(int mode, float ref, float err, bool haveSeparateErr) {
    decErrPow_ += 0.002f * (err * err - decErrPow_);
    const float mu = std::clamp(param(kMu), 0.f, 0.5f);
    const float leak = std::clamp(param(kLeakage), 0.f, 0.01f);

    float y = 0.f;
    switch (static_cast<Mode>(mode)) {
        case Mode::SecPathId: {
            fx_.identify(err, std::clamp(param(kIdMu), 0.f, 0.5f));
            const float v = fx_.nextIdNoise(1.f);
            mIdResidualDb_.store(10.f * std::log10(fx_.idResidualRatio() + 1e-12f));
            return v;
        }
        case Mode::FxLmsFeedforward:
            if (!haveSeparateErr) {
                mNeedsErrorMic_.store(1.f);
                return 0.f;
            }
            if (!fx_.hasSecondaryPath()) {
                mNeedsErrorMic_.store(2.f);
                return 0.f;
            }
            y = fx_.control(ref);
            fx_.adapt(err, mu, leak);
            break;
        case Mode::FxLmsFeedback: {
            if (!fx_.hasSecondaryPath()) {
                mNeedsErrorMic_.store(2.f);
                return 0.f;
            }
            // 내부 모델 제어: d̂(n) = e(n) − (Ŝ*y)(n)
            const float dHat = err - fx_.estimateSecondaryOutput();
            y = fx_.control(dHat);
            fx_.adapt(err, mu, leak);
            break;
        }
        default:
            return 0.f;
    }

    if (!std::isfinite(y) || std::fabs(y) > kDivergeLimit) {
        fx_.resetControl();
        ++divergenceCount_;
        mDivergences_.store(static_cast<float>(divergenceCount_));
        y = 0.f;
    }
    fx_.commitOutput(y);

    if (++healthCounter_ >= kHealthPeriod) {
        healthCounter_ = 0;
        const float norm = fx_.weightNorm();
        mWeightNorm_.store(norm);
        if (!std::isfinite(norm) || norm > kWeightNormLimit) {
            fx_.resetControl();
            ++divergenceCount_;
            mDivergences_.store(static_cast<float>(divergenceCount_));
        }
    }
    return y;
}

float AncProcessor::adaptiveStep(int mode, float ref, float err, bool haveSeparateErr) {
    const float r = aaRef1_.process(aaRef0_.process(ref));
    const float e = aaErr1_.process(aaErr0_.process(err));
    if (++decimCounter_ >= decim_) {
        decimCounter_ = 0;
        heldOut_ = adaptiveDecimated(mode, r, e, haveSeparateErr);
    }
    // 0차 홀드 후 저역통과로 보간
    return up1_.process(up0_.process(heldOut_));
}

void AncProcessor::process(const float* in, int inCh, float* out, int outCh, int frames) {
    int mode = mode_.load(std::memory_order_relaxed);
    if (mode != activeMode_ || resetRequested_.exchange(false)) {
        enterMode(mode);
        activeMode_ = mode;
    }

    const float gainTarget = std::clamp(param(kGain), 0.f, 0.5f);
    const int delay = std::clamp(static_cast<int>(param(kDelaySamples)), 0, delay_.size() - 1);
    updateFilters(std::clamp(param(kLpfHz), 20.f, 0.45f * sampleRate_));
    const float toneHz = std::clamp(param(kToneHz), 10.f, 0.45f * sampleRate_);
    const double toneInc = kTwoPi * toneHz / sampleRate_;
    const float toneOffset = param(kTonePhaseDeg) / kRadToDeg;
    const float probeLevel = std::clamp(param(kProbeLevel), 0.f, kOutputCeiling);
    const bool haveSeparateErr = inCh >= 2;

    for (int i = 0; i < frames; ++i) {
        const float x0 = in[i * inCh];
        const float x1 = haveSeparateErr ? in[i * inCh + 1] : x0;

        inPow_ += levelSmooth_ * (x0 * x0 - inPow_);
        errPow_ += levelSmooth_ * (x1 * x1 - errPow_);
        gain_ += gainSmooth_ * (gainTarget - gain_);

        // lock-in: 출력 발진기 위상 기준으로 마이크 입력의 toneHz 성분 측정
        const float tp = static_cast<float>(tonePhase_);
        const float c = std::cos(tp);
        const float s = std::sin(tp);
        lockI_ += lockSmooth_ * (x0 * c - lockI_);
        lockQ_ += lockSmooth_ * (x0 * s - lockQ_);

        float y = 0.f;
        bool applyGain = true;
        switch (static_cast<Mode>(mode)) {
            case Mode::Monitor:
                y = x0;
                break;
            case Mode::Invert:
                delay_.push(x0);
                y = -invertLpf1_.process(invertLpf0_.process(delay_.data()[delay]));
                break;
            case Mode::Tone:
                y = std::sin(tp + toneOffset);
                break;
            case Mode::LatencyProbe:
                y = probeStep(x0, probeLevel);
                applyGain = false;
                break;
            case Mode::SecPathId:
            case Mode::FxLmsFeedforward:
            case Mode::FxLmsFeedback:
                y = adaptiveStep(mode, x0, x1, haveSeparateErr);
                break;
            case Mode::Off:
            default:
                y = 0.f;
                break;
        }

        tonePhase_ += toneInc;
        if (tonePhase_ >= kTwoPi) tonePhase_ -= kTwoPi;

        float o = applyGain ? y * gain_ : y;
        if (!std::isfinite(o)) o = 0.f;
        o = std::clamp(o, -kOutputCeiling, kOutputCeiling);
        outPow_ += levelSmooth_ * (o * o - outPow_);

        float* frameOut = out + i * outCh;
        for (int ch = 0; ch < outCh; ++ch) frameOut[ch] = o;
        ++frame_;
    }

    mInRmsDb_.store(toDb(inPow_), std::memory_order_relaxed);
    mOutRmsDb_.store(toDb(outPow_), std::memory_order_relaxed);
    mErrRmsDb_.store(toDb(haveSeparateErr ? errPow_ : decErrPow_), std::memory_order_relaxed);
    // x = A·sin(tp+φ) → <x·sin> = A/2·cosφ, <x·cos> = A/2·sinφ
    const float amp = 2.f * std::sqrt(lockI_ * lockI_ + lockQ_ * lockQ_);
    mToneAmpDb_.store(amp <= 1e-6f ? -120.f : 20.f * std::log10(amp), std::memory_order_relaxed);
    mTonePhase_.store(std::atan2(lockI_, lockQ_) * kRadToDeg, std::memory_order_relaxed);
}

ProcessorMetrics AncProcessor::metrics() const {
    ProcessorMetrics m{};
    m.inRmsDb = mInRmsDb_.load();
    m.outRmsDb = mOutRmsDb_.load();
    m.probeLastMs = mProbeLast_.load();
    m.probeMedianMs = mProbeMedian_.load();
    m.probeCount = mProbeCount_.load();
    m.toneAmpDb = mToneAmpDb_.load();
    m.tonePhaseDeg = mTonePhase_.load();
    m.weightNorm = mWeightNorm_.load();
    m.idResidualDb = mIdResidualDb_.load();
    m.divergences = mDivergences_.load();
    m.needsErrorMic = mNeedsErrorMic_.load();
    m.decimatedRate = sampleRate_ / static_cast<float>(decim_);
    m.errRmsDb = mErrRmsDb_.load();
    return m;
}

}  // namespace anc

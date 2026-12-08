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
    toneMeasurement_.prepare(sampleRate_);
    measuredHz_ = measuredOffset_ = measuredGain_ = -1.f;
    measurementGap_ = false;
    mToneAmpDb_ = -120.f;
    mTonePhase_ = 0.f; mPhaseStatus_ = 0.f; mPhaseSpeed_ = 0.f; mToneFraction_ = 0.f;
    tonePhase_ = 0.0;
    probeBurstLen_ = std::max(16, static_cast<int>(0.002f * sampleRate_));

    delay_.resize(kMaxDelaySamples);

    decim_ = std::max(1, static_cast<int>(std::lround(sampleRate_ / kTargetDecimatedRate)));
    const float decRate = sampleRate_ / static_cast<float>(decim_);
    const float band = std::min(kAdaptiveBandHz, 0.4f * decRate);
    for (Biquad* b : {&aaRef0_, &aaRef1_, &aaErr0_, &aaErr1_, &up0_, &up1_}) {
        b->setLowpass(sampleRate_, band);
        b->reset();
    }
    fx_.configure(kControlTaps, kSecondaryTaps, decRate);
    adaptiveGain_ = std::clamp(param(kGain), 0.f, 0.5f);
    inputWasComplete_ = true;
    reidentificationNeeded_ = false;
    recoveryFrames_ = static_cast<int>(sampleRate_ * 0.25f);
    mSecondaryState_ = 0.f; mIdentificationSeconds_ = 0.f; mRecoveryMs_ = 250.f;
    mWeightNorm_ = 0.f; mIdResidualDb_ = 0.f;

    lastLpfHz_ = -1.f;
    activeMode_ = -1;
    frame_ = 0;
    gain_ = 0.f;
    inPow_ = outPow_ = errPow_ = decErrPow_ = 0.f;
    divergenceCount_ = 0;
    controlGuard_.reidentify(); controlFrames_ = 0;
    for (auto& value : controlMetrics_) value.store(0.f);
    probeResultCount_ = 0;
    probeResultPos_ = 0;
    mProbeLast_.store(-1.f);
    mProbeMedian_.store(-1.f);
    mProbeCount_.store(0.f);
    mDivergences_.store(0.f);
    mModeRejects_.store(0.f);
    mModeRejectReason_.store(0.f);
    // 요청 번호(requestSeq_)는 재시작해도 이어간다: UI가 가진 번호와 겹치지 않게 하기 위함.
    mModeRejectSeq_.store(0.f);
    mActiveMode_.store(-1.f);
    mModeHolding_.store(0.f);
    holdRequest_ = 0;
    holdFrames_ = 0;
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
    toneMeasurement_.reset();

    probeState_ = ProbeState::Baseline;
    probeCounter_ = 0;
    probeNoiseAcc_ = 0.0;
    probeArmed_ = false;

    decimCounter_ = 0;
    heldOut_ = 0.f;
    healthCounter_ = 0;
    decErrPow_ = 0.f;
    for (Biquad* b : {&aaRef0_, &aaRef1_, &aaErr0_, &aaErr1_, &up0_, &up1_}) b->reset();

    recoveryFrames_ = static_cast<int>(sampleRate_ * 0.25f);
    controlFrames_ = 0;
    switch (static_cast<Mode>(mode)) {
        case Mode::SecPathId:
            controlGuard_.reidentify();
            // 진입하거나 리셋을 요청하면 처음부터 다시 식별
            fx_.resetSecondaryPath();
            fx_.resetControl();
            reidentificationNeeded_ = false;
            break;
        case Mode::FxLmsFeedforward:
        case Mode::FxLmsFeedback:
            // 식별된 2차 경로는 유지하고 제어 필터만 초기화.
            // 라이브 ŝ 는 품질 저하 구간에도 계속 바뀌므로 마지막 검증 모델을 쓴다.
            fx_.resetControl();
            fx_.useVerifiedPath();
            break;
        default:
            break;
    }
    mNeedsErrorMic_.store(0.f);
}

void AncProcessor::invalidateAdaptivePath() {
    const bool hadIdentification = fx_.hasSecondaryPath() || fx_.identificationSeconds() > 0.f;
    fx_.resetControl();
    fx_.resetSecondaryPath();
    decimCounter_ = 0;
    heldOut_ = decErrPow_ = 0.f;
    for (Biquad* b : {&aaRef0_, &aaRef1_, &aaErr0_, &aaErr1_, &up0_, &up1_}) b->reset();
    recoveryFrames_ = static_cast<int>(sampleRate_ * 0.25f);
    reidentificationNeeded_ = reidentificationNeeded_ || hadIdentification;
    mWeightNorm_ = 0.f;
    mIdResidualDb_ = 0.f;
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

void AncProcessor::controlFailure(int reason, float y, float norm) {
    ++divergenceCount_;
    mDivergences_ = static_cast<float>(divergenceCount_);
    controlMetrics_[reason + 7].store(controlMetrics_[reason + 7].load() + 1.f);
    controlMetrics_[1] = static_cast<float>(reason);
    controlMetrics_[2] = static_cast<float>(frame_ / sampleRate_);
    controlMetrics_[3] = std::clamp(param(kMu), 0.f, 0.5f);
    controlMetrics_[4] = gain_;
    controlMetrics_[5] = toDb(errPow_);
    // Preserve NaN/Inf for diagnosis; Kotlin formats them as abnormal values.
    controlMetrics_[6] = y; controlMetrics_[7] = norm;
    controlMetrics_[12] = controlMetrics_[11].load();
    const bool stopped = controlGuard_.failure(reason, frame_ / sampleRate_);
    fx_.resetControl();
    heldOut_ = 0.f; up0_.reset(); up1_.reset();
    if (stopped) invalidateAdaptivePath();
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

    const bool healthCheck = ++healthCounter_ >= kHealthPeriod;
    const bool badOutput = !std::isfinite(y) || std::fabs(y) > kDivergeLimit;
    const float norm = healthCheck || badOutput ? fx_.weightNorm() : 0.f;
    const int reason = !std::isfinite(y) || !std::isfinite(norm) ? 1 :
        std::fabs(y) > kDivergeLimit ? 2 : healthCheck && norm > kWeightNormLimit ? 3 : 0;
    if (healthCheck) healthCounter_ = 0;
    if (reason) {
        controlFailure(reason, y, norm);
        return 0.f;
    }
    fx_.commitOutput(y);

    return y;
}

float AncProcessor::adaptiveStep(int mode, float ref, float err, bool haveSeparateErr) {
    if (controlGuard_.latched) return 0.f;
    const float r = aaRef1_.process(aaRef0_.process(ref));
    const float e = aaErr1_.process(aaErr0_.process(err));
    // S-path ID: 비유한 입력은 안티에일리어싱 필터 상태에 남아 이후 모든 샘플을 NaN으로 만든다.
    // 필터·모델을 함께 무효화하고 정상 입력 복구 대기 후 처음부터 다시 식별한다.
    // (FB/FF에서는 기존대로 제어 출력의 비유한 감지가 fault latch로 처리한다.)
    if (mode == static_cast<int>(Mode::SecPathId) && (!std::isfinite(r) || !std::isfinite(e))) {
        invalidateAdaptivePath();
        return 0.f;
    }
    if (++decimCounter_ >= decim_) {
        decimCounter_ = 0;
        heldOut_ = adaptiveDecimated(mode, r, e, haveSeparateErr);
    }
    if (controlGuard_.latched) return 0.f;
    // 0차 홀드 후 저역통과로 보간
    return up1_.process(up0_.process(heldOut_));
}

void AncProcessor::process(const float* in, int inCh, float* out, int outCh, int frames, bool inputComplete) {
    const uint32_t request = modeRequest_.load(std::memory_order_relaxed);
    int mode = static_cast<int>(request & 0xFFu);
    const bool reset = resetRequested_.exchange(false);
    const bool controlRequest = mode == static_cast<int>(Mode::FxLmsFeedback) ||
                                mode == static_cast<int>(Mode::FxLmsFeedforward);
    // FB/FF 진입 판정. UI가 '준비됨'을 읽은 뒤 이 콜백 전에 상태가 바뀌었을 수 있다.
    //  품질 미달(상태 6, 검증 모델 유지 중): 바로 거절하지 않고 기존 모드(S-path ID)를 계속하며
    //    요청을 대기시킨다. 대기 중 품질이 회복되면 그 콜백에서 진입하고, kModeHoldSeconds 동안
    //    회복되지 않으면 거절(사유 1)한다. 실기기에서 화면 터치 순간의 짧은 미달로 FB 요청이
    //    반복 거절된 문제(20261129-003 실기기 CSV) 때문에 둔 대기다.
    //  S-path ID 중 검증 모델 해제: 즉시 거절(사유 2).
    // Off 등 다른 모드에서 경로 없이 들어온 FB/FF는 기존대로 무음 대기(제어 정지 상태 2)로 둔다.
    int rejectReason = 0;
    bool hold = false;
    if (controlRequest && mode != activeMode_) {
        if (fx_.qualityFailing() && activeMode_ >= 0) {
            if (holdRequest_ != request) { holdRequest_ = request; holdFrames_ = 0; }  // 새 요청마다 대기 시간을 새로 잰다
            holdFrames_ += frames;
            if (holdFrames_ >= static_cast<int64_t>(kModeHoldSeconds * sampleRate_)) rejectReason = 1;
            else hold = true;
        } else if (activeMode_ == static_cast<int>(Mode::SecPathId) && !fx_.hasSecondaryPath()) {
            rejectReason = 2;
        }
    }
    if (!hold) holdRequest_ = 0;
    mModeHolding_.store(hold ? 1.f : 0.f);
    if (hold) mode = activeMode_;  // 요청 워드는 그대로 두고 이번 콜백은 기존 모드로 처리
    if (rejectReason != 0) {
        // 제어를 시작하지 않고 기존 모드(S-path ID)를 계속하며, 이 요청만 되돌리고 사유를 알린다.
        // 요청 번호까지 비교하는 CAS라서, UI가 그사이 새 요청을 넣었다면 되돌리지 않고
        // 다음 콜백에서 그 새 요청을 처리한다(같은 모드의 재요청도 번호가 달라 보존된다).
        const int keep = activeMode_ >= 0 ? activeMode_ : static_cast<int>(Mode::SecPathId);
        uint32_t expected = request;
        modeRequest_.compare_exchange_strong(expected, (request & ~0xFFu) | static_cast<uint32_t>(keep),
                                             std::memory_order_relaxed);
        mModeRejects_.store(mModeRejects_.load() + 1.f);
        mModeRejectReason_.store(static_cast<float>(rejectReason));
        mModeRejectSeq_.store(static_cast<float>(request >> 8));
        mode = keep;
    }
    if (mode != activeMode_ || reset) {
        enterMode(mode);
        activeMode_ = mode;
        mActiveMode_.store(static_cast<float>(mode));
    }

    const float gainTarget = std::clamp(param(kGain), 0.f, 0.5f);
    const int delay = std::clamp(static_cast<int>(param(kDelaySamples)), 0, delay_.size() - 1);
    updateFilters(std::clamp(param(kLpfHz), 20.f, 0.45f * sampleRate_));
    const float toneHz = std::clamp(param(kToneHz), 10.f, 0.45f * sampleRate_);
    const double toneInc = kTwoPi * toneHz / sampleRate_;
    const float toneOffset = param(kTonePhaseDeg) / kRadToDeg;
    const float probeLevel = std::clamp(param(kProbeLevel), 0.f, kOutputCeiling);
    const bool haveSeparateErr = inCh >= 2;
    const float referenceOffset = mode == static_cast<int>(Mode::Tone) ? toneOffset : 0.f;
    const bool adaptiveMode = mode >= static_cast<int>(Mode::SecPathId) &&
                              mode <= static_cast<int>(Mode::FxLmsFeedback);
    if (measurementGap_ || (!inputComplete && inputWasComplete_) || adaptiveGain_ != gainTarget) {
        invalidateAdaptivePath();
        // Any active burst measurement spanning a gap is invalid.
        probeState_ = ProbeState::Baseline;
        probeCounter_ = 0; probeNoiseAcc_ = 0.0; probeArmed_ = false;
    }
    adaptiveGain_ = gainTarget;
    inputWasComplete_ = inputComplete;
    if (!inputComplete) recoveryFrames_ = static_cast<int>(sampleRate_ * 0.25f);
    const bool controlMode = mode == static_cast<int>(Mode::FxLmsFeedback) ||
                             mode == static_cast<int>(Mode::FxLmsFeedforward);
    mNeedsErrorMic_ = adaptiveMode && (!inputComplete || recoveryFrames_ > 0) ? 3.f :
        mode == static_cast<int>(Mode::FxLmsFeedforward) && !haveSeparateErr ? 1.f :
        controlMode && !fx_.hasSecondaryPath() ? 2.f : 0.f;
    if (measurementGap_ || !inputComplete || measuredHz_ != toneHz ||
        measuredOffset_ != referenceOffset || measuredGain_ != gainTarget) {
        toneMeasurement_.reset();
        measuredHz_ = toneHz;
        measuredOffset_ = referenceOffset;
        measuredGain_ = gainTarget;
        measurementGap_ = false;
    }

    for (int i = 0; i < frames; ++i) {
        const float x0 = in[i * inCh];
        const float x1 = haveSeparateErr ? in[i * inCh + 1] : x0;

        inPow_ += levelSmooth_ * (x0 * x0 - inPow_);
        errPow_ += levelSmooth_ * (x1 * x1 - errPow_);
        gain_ += gainSmooth_ * (gainTarget - gain_);

        // Reference includes the selected Tone offset, but is not hardware/DAC time aligned.
        const float tp = static_cast<float>(tonePhase_);
        const float c = std::cos(tp + referenceOffset);
        const float s = std::sin(tp + referenceOffset);
        if (inputComplete) toneMeasurement_.process(x0, c, s);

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
                y = s;
                break;
            case Mode::LatencyProbe:
                y = inputComplete ? probeStep(x0, probeLevel) : 0.f;
                applyGain = false;
                break;
            case Mode::SecPathId:
            case Mode::FxLmsFeedforward:
            case Mode::FxLmsFeedback:
                if (inputComplete && recoveryFrames_ <= 0) {
                    y = adaptiveStep(mode, x0, x1, haveSeparateErr);
                }
                break;
            case Mode::Off:
            default:
                y = 0.f;
                break;
        }

        tonePhase_ += toneInc;
        if (tonePhase_ >= kTwoPi) tonePhase_ -= kTwoPi;

        if (controlMode && controlGuard_.latched) y = 0.f;
        if (controlMode && !controlGuard_.latched && inputComplete && recoveryFrames_ <= 0 &&
            fx_.hasSecondaryPath() && (mode != static_cast<int>(Mode::FxLmsFeedforward) || haveSeparateErr)) ++controlFrames_;
        float o = applyGain ? y * gain_ : y;
        if (controlMode && std::isfinite(o) && std::fabs(o) > kOutputCeiling)
            controlMetrics_[11].store(controlMetrics_[11].load() + 1.f);
        if (!std::isfinite(o)) o = 0.f;
        o = std::clamp(o, -kOutputCeiling, kOutputCeiling);
        outPow_ += levelSmooth_ * (o * o - outPow_);

        float* frameOut = out + i * outCh;
        for (int ch = 0; ch < outCh; ++ch) frameOut[ch] = o;
        ++frame_;
        if (inputComplete && recoveryFrames_ > 0) --recoveryFrames_;
    }

    controlMetrics_[0] = controlGuard_.latched ? 3.f : !controlMode ? 0.f :
        !inputComplete || recoveryFrames_ > 0 || !fx_.hasSecondaryPath() ||
        (mode == static_cast<int>(Mode::FxLmsFeedforward) && !haveSeparateErr) ? 1.f : 2.f;
    controlMetrics_[13] = static_cast<float>(controlFrames_ / sampleRate_);
    const int idState = fx_.identificationState();
    const bool buffering = !inputComplete || recoveryFrames_ > 0;
    // 6: 검증 모델은 보관 중이지만 마지막 식별 품질이 기준 미달 → UI와 네이티브 모두 FB/FF 진입을 보류한다.
    // (FB/FF 중에는 진입 게이트 때문에 qualityFailing()이 항상 거짓이다.)
    mSecondaryState_ = adaptiveMode && buffering ? 5.f :
        fx_.hasSecondaryPath() ? (fx_.qualityFailing() ? 6.f : 2.f) :
        mode == static_cast<int>(Mode::SecPathId) ? static_cast<float>(idState == 0 ? 1 : idState) :
        reidentificationNeeded_ ? 4.f : 0.f;
    mIdentificationSeconds_ = fx_.identificationSeconds();
    mRecoveryMs_ = recoveryFrames_ * 1000.f / sampleRate_;
    mWeightNorm_ = fx_.weightNorm();
    mInRmsDb_.store(toDb(inPow_), std::memory_order_relaxed);
    mOutRmsDb_.store(toDb(outPow_), std::memory_order_relaxed);
    mErrRmsDb_.store(toDb(haveSeparateErr ? errPow_ : decErrPow_), std::memory_order_relaxed);
    mToneAmpDb_.store(toneMeasurement_.amplitudeDb, std::memory_order_relaxed);
    mTonePhase_.store(toneMeasurement_.phaseDeg, std::memory_order_relaxed);
    mPhaseStatus_.store(static_cast<float>(toneMeasurement_.status), std::memory_order_relaxed);
    mPhaseSpeed_.store(toneMeasurement_.speedDegPerSecond, std::memory_order_relaxed);
    mToneFraction_.store(toneMeasurement_.toneFraction, std::memory_order_relaxed);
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
    m.phaseStatus = mPhaseStatus_.load();
    m.phaseSpeed = mPhaseSpeed_.load();
    m.toneFraction = mToneFraction_.load();
    m.weightNorm = mWeightNorm_.load();
    m.idResidualDb = mIdResidualDb_.load();
    m.divergences = mDivergences_.load();
    m.needsErrorMic = mNeedsErrorMic_.load();
    m.decimatedRate = sampleRate_ / static_cast<float>(decim_);
    m.errRmsDb = mErrRmsDb_.load();
    m.secondaryState = mSecondaryState_.load();
    m.identificationSeconds = mIdentificationSeconds_.load();
    m.recoveryMs = mRecoveryMs_.load();
    m.controlState = controlMetrics_[0].load();
    m.faultReason = controlMetrics_[1].load();
    m.faultSeconds = controlMetrics_[2].load();
    m.faultMu = controlMetrics_[3].load();
    m.faultGain = controlMetrics_[4].load();
    m.faultInputDb = controlMetrics_[5].load();
    m.faultOutput = controlMetrics_[6].load();
    m.faultNorm = controlMetrics_[7].load();
    m.nonfiniteCount = controlMetrics_[8].load();
    m.outputLimitCount = controlMetrics_[9].load();
    m.normLimitCount = controlMetrics_[10].load();
    m.clippedFrames = controlMetrics_[11].load();
    m.faultClippedFrames = controlMetrics_[12].load();
    m.controlSeconds = controlMetrics_[13].load();
    m.modeRejects = mModeRejects_.load();
    m.modeRejectReason = mModeRejectReason_.load();
    m.modeRejectSeq = mModeRejectSeq_.load();
    m.activeMode = mActiveMode_.load();
    m.modeHolding = mModeHolding_.load();

    return m;
}

}  // namespace anc

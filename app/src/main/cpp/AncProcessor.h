#pragma once

#include <array>
#include <atomic>
#include <cstdint>

#include "AdaptiveFilter.h"
#include "ControlGuard.h"
#include "MeasurementDiagnostics.h"

namespace anc {

/** Kotlin AncMode.id 와 일치 */
enum class Mode : int {
    Off = 0,
    Monitor = 1,           // 패스스루
    Invert = 2,            // 위상 반전 + 지연 + LPF (고정 개방 루프)
    Tone = 3,              // 테스트 톤 + lock-in 측정
    LatencyProbe = 4,      // 왕복 지연 측정
    SecPathId = 5,         // 2차 경로 식별
    FxLmsFeedforward = 6,  // 참조(ch0) + 오차(ch1)
    FxLmsFeedback = 7,     // 오차 마이크 하나 (내부 모델 제어)
};

/** Kotlin ParamId 와 일치 */
enum Param : int {
    kGain = 0,
    kDelaySamples,
    kLpfHz,
    kToneHz,
    kTonePhaseDeg,
    kMu,
    kLeakage,
    kProbeLevel,
    kIdMu,
    kParamCount
};

struct ProcessorMetrics {
    float inRmsDb, outRmsDb;
    float probeLastMs, probeMedianMs, probeCount;
    float toneAmpDb, tonePhaseDeg, phaseStatus, phaseSpeed, toneFraction;
    float weightNorm, idResidualDb, divergences;
    float needsErrorMic, decimatedRate, errRmsDb;
    float secondaryState, identificationSeconds, recoveryMs;
    float controlState, faultReason, faultSeconds, faultMu, faultGain, faultInputDb, faultOutput, faultNorm, nonfiniteCount, outputLimitCount, normLimitCount, clippedFrames, faultClippedFrames, controlSeconds;
    /** 네이티브가 거절한 FB/FF 요청 수(누적)와 마지막 사유: 0 없음, 1 식별 품질 미달(상태 6), 2 검증 모델 해제(재식별 필요). */
    float modeRejects, modeRejectReason;
    /** 마지막으로 거절한 요청 번호(setMode 반환값)와 오디오 스레드가 실제로 실행 중인 모드. */
    float modeRejectSeq, activeMode;
    /** FB/FF 요청이 품질 회복을 기다리는 중이면 1 (최대 kModeHoldSeconds). */
    float modeHolding;
};

class AncProcessor {
public:
    /** 출력 하드 리미트 (풀스케일 대비). 청력 보호용 상한. */
    static constexpr float kOutputCeiling = 0.5f;
    /** 품질 미달(상태 6) 중 들어온 FB/FF 요청을 품질 회복까지 기다리는 최대 시간. 진단 휴리스틱. */
    static constexpr float kModeHoldSeconds = 1.0f;

    AncProcessor();

    /** 스트림 시작 전에 호출 (메모리 할당, 실시간 스레드에서 호출 금지). */
    void prepare(int sampleRate, int inputChannels);

    /**
     * 모드 요청. 반환값은 요청 번호(1부터 증가)이며 거절 통지(modeRejectSeq)를 이 요청에 연결할 때 쓴다.
     * 요청 번호와 모드를 한 워드에 담아, 오디오 스레드의 거절 되돌림(CAS)이 더 새 요청을 지우지 않게 한다.
     * 요청 번호는 2^24 미만에서 쓰인다(측정값 float 정밀도).
     */
    uint32_t setMode(int mode) {
        uint32_t seq;
        do {  // 0은 "번호 없음"이므로 순환 시 건너뛴다
            seq = (requestSeq_.fetch_add(1, std::memory_order_relaxed) + 1) & 0xFFFFFFu;
        } while (seq == 0);
        modeRequest_.store((seq << 8) | (static_cast<uint32_t>(mode) & 0xFFu), std::memory_order_relaxed);
        return seq;
    }
    int mode() const { return static_cast<int>(modeRequest_.load(std::memory_order_relaxed) & 0xFFu); }
    void setParam(int id, float value);
    float param(int id) const;
    void requestReset() { resetRequested_.store(true); }
    friend struct AncProcessorTestAccess;  // 테스트 전용(앱 빌드에는 정의 없음)

    /** 실시간 안전: 할당/락 없음. in 은 inCh 인터리브, out 은 outCh 인터리브. */
    void process(const float* in, int inCh, float* out, int outCh, int frames, bool inputComplete = true);

    ProcessorMetrics metrics() const;
    // Called only on the audio thread. Incomplete input is not a valid phase observation.
    void notifyInputDiscontinuity() { measurementGap_ = true; }
    /** 진단/테스트용. 오디오 스레드(또는 단일 스레드 테스트)에서만 읽을 것. */
    const FxLms& adaptive() const { return fx_; }


private:
    void enterMode(int mode);
    void invalidateAdaptivePath();
    void controlFailure(int reason, float y, float norm);
    void updateFilters(float lpfHz);
    float probeStep(float x, float level);
    float adaptiveStep(int mode, float ref, float err, bool haveSeparateErr);
    float adaptiveDecimated(int mode, float ref, float err, bool haveSeparateErr);

    // 파라미터 (UI 스레드 → 오디오 스레드)
    std::array<std::atomic<float>, kParamCount> params_{};
    std::atomic<uint32_t> modeRequest_{static_cast<uint32_t>(Mode::Off)};  // (요청 번호 << 8) | 모드
    std::atomic<uint32_t> requestSeq_{0};
    std::atomic<bool> resetRequested_{false};

    // 오디오 스레드 상태
    float sampleRate_ = 48000.f;
    int inputChannels_ = 1;
    int activeMode_ = -1;
    uint32_t holdRequest_ = 0;   // 대기 중인 요청 워드(0 = 없음)
    int64_t holdFrames_ = 0;
    int64_t frame_ = 0;
    float gain_ = 0.f;
    float gainSmooth_ = 0.001f;
    float levelSmooth_ = 0.001f;
    float inPow_ = 0.f, outPow_ = 0.f, errPow_ = 0.f;
    float lastLpfHz_ = -1.f;

    // Invert
    History delay_;
    Biquad invertLpf0_, invertLpf1_;

    // Tone / lock-in
    double tonePhase_ = 0.0;
    ToneMeasurement toneMeasurement_;
    float measuredHz_ = -1.f, measuredOffset_ = -1.f, measuredGain_ = -1.f;
    bool measurementGap_ = false;

    // Latency probe
    enum class ProbeState { Baseline, Emit, Listen, Cooldown };
    ProbeState probeState_ = ProbeState::Baseline;
    int probeCounter_ = 0;
    double probeNoiseAcc_ = 0.0;
    float probeThreshold_ = 0.f;
    int64_t probeEmitFrame_ = 0;
    bool probeArmed_ = false;
    int probeBurstLen_ = 96;
    std::array<float, 5> probeResults_{};
    int probeResultCount_ = 0;
    int probeResultPos_ = 0;

    // 적응 처리 (데시메이션된 속도에서 동작)
    FxLms fx_;
    ControlGuard controlGuard_;
    int64_t controlFrames_ = 0;
    std::array<std::atomic<float>, 14> controlMetrics_{};
    int decim_ = 4;
    int decimCounter_ = 0;
    float heldOut_ = 0.f;
    Biquad aaRef0_, aaRef1_, aaErr0_, aaErr1_, up0_, up1_;
    int divergenceCount_ = 0;
    int healthCounter_ = 0;
    int recoveryFrames_ = 0;
    float adaptiveGain_ = -1.f;
    bool inputWasComplete_ = true, reidentificationNeeded_ = false;
    std::atomic<float> mSecondaryState_{0.f}, mIdentificationSeconds_{0.f}, mRecoveryMs_{0.f};
    float decErrPow_ = 0.f;

    // 메트릭 (오디오 스레드 → UI)
    std::atomic<float> mInRmsDb_{-120.f}, mOutRmsDb_{-120.f}, mErrRmsDb_{-120.f};
    std::atomic<float> mProbeLast_{-1.f}, mProbeMedian_{-1.f}, mProbeCount_{0.f};
    std::atomic<float> mToneAmpDb_{-120.f}, mTonePhase_{0.f};
    std::atomic<float> mPhaseStatus_{0.f}, mPhaseSpeed_{0.f}, mToneFraction_{0.f};
    std::atomic<float> mWeightNorm_{0.f}, mIdResidualDb_{0.f}, mDivergences_{0.f};
    std::atomic<float> mNeedsErrorMic_{0.f};
    std::atomic<float> mModeRejects_{0.f}, mModeRejectReason_{0.f}, mModeRejectSeq_{0.f}, mActiveMode_{-1.f}, mModeHolding_{0.f};
};

}  // namespace anc

#pragma once

#include <oboe/Oboe.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

#include "AncProcessor.h"
#include "InputBufferPolicy.h"

namespace anc {

/** Kotlin AudioMetrics 인덱스와 일치 */
enum MetricIndex : int {
    kMRunning = 0,
    kMSampleRate,
    kMFramesPerBurst,
    kMBufferSize,
    kMOutLowLatency,
    kMOutExclusive,
    kMInLowLatency,
    kMInExclusive,
    kMInChannels,
    kMXRuns,
    kMOutLatencyMs,
    kMInRmsDb,
    kMOutRmsDb,
    kMProbeLastMs,
    kMProbeMedianMs,
    kMProbeCount,
    kMToneAmpDb,
    kMTonePhaseDeg,
    kMCpuLoad,
    kMWeightNorm,
    kMIdResidualDb,
    kMDivergences,
    kMRequirement,
    kMDisconnected,
    kMInputUnderruns,
    kMDecimatedRate,
    kMErrRmsDb,
    kMMissingFrames, kMDiscardedFrames, kMDiscardEvents, kMMissingPercent,
    kMElapsedSeconds, kMPhaseStatus, kMPhaseSpeed, kMToneFraction,
    kMDiscontinuities, kMClockPpm, kMClockState, kMInputXRuns,
    kMStartupDiscarded, kMReadErrors,
    kMInputBurst, kMInputCushion, kMPrimingFrames, kMBufferPriming,
    kMSecondaryState, kMIdentificationSeconds, kMRecoveryMs, kMCallbackFrames,
    kMReadFallback, kMQueryMismatches, kMLastAvailable, kMLastReadFrames,
    kMLastGapReason, kMLastGapSeconds, kMLastReadError,
    kMControlState, kMFaultReason, kMFaultSeconds, kMFaultMu, kMFaultGain, kMFaultInputDb, kMFaultOutput, kMFaultNorm, kMNonfiniteCount, kMOutputLimitCount, kMNormLimitCount, kMClippedFrames, kMFaultClippedFrames, kMControlSeconds,
    kMModeRejects, kMModeRejectReason, kMModeRejectSeq, kMActiveMode, kMModeHolding,
    kMetricCount
};

/**
 * 출력 스트림의 데이터 콜백 안에서 입력 스트림을 non-blocking 으로 읽는 전이중 엔진.
 * (oboe::FullDuplexStream 과 같은 방식: 시작 직후 입력을 비워 지연 누적을 막는다.)
 */
class NativeAudioEngine : public oboe::AudioStreamDataCallback,
                          public oboe::AudioStreamErrorCallback {
public:
    oboe::Result start(int inputDeviceId, int outputDeviceId, int inputChannels);
    void stop();

    AncProcessor& processor() { return processor_; }
    void fillMetrics(float* out, int count);

    oboe::DataCallbackResult onAudioReady(oboe::AudioStream* stream, void* audioData,
                                          int32_t numFrames) override;
    void onErrorAfterClose(oboe::AudioStream* stream, oboe::Result error) override;

private:
    void closeStreams();
    void noteInputGap(int reason);

    std::mutex lock_;
    std::shared_ptr<oboe::AudioStream> input_;
    std::shared_ptr<oboe::AudioStream> output_;
    AncProcessor processor_;

    std::vector<float> inputBuffer_;
    int inputCapacityFrames_ = 0;
    int drainCallbacks_ = 0;
    InputBufferPolicy inputPolicy_;
    bool waitingForInput_ = false, streamReadStarted_ = false;
    int callbackGapMask_ = 0;
    float callbackSeconds_ = 0.f;
    std::atomic<bool> readFallback_{false};
    std::atomic<int> queryMismatches_{0}, lastAvailable_{-1}, lastReadFrames_{0};
    std::atomic<int> lastGapReason_{0}, lastReadError_{0};
    std::atomic<float> lastGapSeconds_{0.f};
    std::atomic<int> inputBurst_{0}, inputCushion_{0}, callbackFrames_{0};
    std::atomic<int64_t> primingFrames_{0};
    std::atomic<bool> bufferPriming_{true};

    std::atomic<bool> running_{false};
    std::atomic<bool> disconnected_{false};
    std::atomic<int> inputUnderruns_{0};
    std::atomic<float> cpuLoad_{0.f};
    std::atomic<int64_t> missingFrames_{0}, discardedFrames_{0}, requestedFrames_{0};
    std::atomic<int64_t> elapsedFrames_{0}, startupDiscarded_{0};
    std::atomic<int> discardEvents_{0}, discontinuities_{0}, readErrors_{0};
    std::atomic<bool> measurementResetRequested_{false};
    // UI polling thread, protected by lock_. Never query timestamps from the audio callback.
    ClockDriftMeasurement clockDrift_;
    int lastInputXRuns_ = -1, lastOutputXRuns_ = -1;
};

}  // namespace anc

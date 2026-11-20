#pragma once

#include <oboe/Oboe.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

#include "AncProcessor.h"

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

    std::mutex lock_;
    std::shared_ptr<oboe::AudioStream> input_;
    std::shared_ptr<oboe::AudioStream> output_;
    AncProcessor processor_;

    std::vector<float> inputBuffer_;
    int inputCapacityFrames_ = 0;
    int drainCallbacks_ = 0;

    std::atomic<bool> running_{false};
    std::atomic<bool> disconnected_{false};
    std::atomic<int> inputUnderruns_{0};
    std::atomic<float> cpuLoad_{0.f};
};

}  // namespace anc

#include "NativeAudioEngine.h"

#include <android/log.h>

#include <algorithm>
#include <chrono>
#include <cstring>

#define LOG_TAG "AncEngine"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace anc {

namespace {
constexpr int kDrainCallbacks = 20;
constexpr int kOutputChannels = 2;
}  // namespace

oboe::Result NativeAudioEngine::start(int inputDeviceId, int outputDeviceId, int inputChannels) {
    std::lock_guard<std::mutex> guard(lock_);
    if (running_) return oboe::Result::OK;
    closeStreams();
    disconnected_ = false;
    inputUnderruns_ = 0;

    // 1) 출력: 기기 기본 샘플레이트로 열어 리샘플링(=추가 지연)을 피한다.
    oboe::AudioStreamBuilder outBuilder;
    outBuilder.setDirection(oboe::Direction::Output)
        ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
        ->setSharingMode(oboe::SharingMode::Exclusive)
        ->setFormat(oboe::AudioFormat::Float)
        ->setChannelCount(kOutputChannels)
        ->setUsage(oboe::Usage::Media)
        ->setContentType(oboe::ContentType::Music)
        ->setDeviceId(outputDeviceId)
        ->setDataCallback(this)
        ->setErrorCallback(this);

    oboe::Result r = outBuilder.openStream(output_);
    if (r != oboe::Result::OK) {
        LOGE("output open failed: %s", oboe::convertToText(r));
        closeStreams();
        return r;
    }
    const int sampleRate = output_->getSampleRate();

    // 2) 입력: 출력과 같은 샘플레이트, 처리(AGC/NS) 없는 원신호 요청
    oboe::AudioStreamBuilder inBuilder;
    inBuilder.setDirection(oboe::Direction::Input)
        ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
        ->setSharingMode(oboe::SharingMode::Exclusive)
        ->setFormat(oboe::AudioFormat::Float)
        ->setChannelCount(std::clamp(inputChannels, 1, 2))
        ->setSampleRate(sampleRate)
        ->setInputPreset(oboe::InputPreset::Unprocessed)
        ->setDeviceId(inputDeviceId)
        ->setFormatConversionAllowed(true)
        ->setChannelConversionAllowed(true)
        ->setSampleRateConversionQuality(oboe::SampleRateConversionQuality::Medium)
        ->setErrorCallback(this);

    r = inBuilder.openStream(input_);
    if (r != oboe::Result::OK) {
        LOGE("input open failed: %s", oboe::convertToText(r));
        closeStreams();
        return r;
    }

    // 출력 버퍼를 2 burst 로 줄여 지연 최소화 (underrun 이 잦으면 늘려야 함)
    output_->setBufferSizeInFrames(output_->getFramesPerBurst() * 2);

    inputCapacityFrames_ =
        std::max({input_->getBufferCapacityInFrames(), output_->getBufferCapacityInFrames(), 4096});
    inputBuffer_.assign(static_cast<size_t>(inputCapacityFrames_ * input_->getChannelCount()), 0.f);
    drainCallbacks_ = kDrainCallbacks;

    processor_.prepare(sampleRate, input_->getChannelCount());

    LOGI("out: %d Hz, burst %d, buf %d, perf %d, share %d | in: %d ch, perf %d, share %d",
         sampleRate, output_->getFramesPerBurst(), output_->getBufferSizeInFrames(),
         static_cast<int>(output_->getPerformanceMode()),
         static_cast<int>(output_->getSharingMode()), input_->getChannelCount(),
         static_cast<int>(input_->getPerformanceMode()),
         static_cast<int>(input_->getSharingMode()));

    r = input_->requestStart();
    if (r == oboe::Result::OK) r = output_->requestStart();
    if (r != oboe::Result::OK) {
        LOGE("start failed: %s", oboe::convertToText(r));
        closeStreams();
        return r;
    }
    running_ = true;
    return oboe::Result::OK;
}

void NativeAudioEngine::stop() {
    std::lock_guard<std::mutex> guard(lock_);
    closeStreams();
    running_ = false;
}

void NativeAudioEngine::closeStreams() {
    // 출력(콜백 보유)을 먼저 멈춰야 콜백이 입력 스트림을 건드리지 않는다.
    if (output_) {
        output_->stop();
        output_->close();
        output_.reset();
    }
    if (input_) {
        input_->stop();
        input_->close();
        input_.reset();
    }
}

oboe::DataCallbackResult NativeAudioEngine::onAudioReady(oboe::AudioStream* stream,
                                                         void* audioData, int32_t numFrames) {
    const auto t0 = std::chrono::steady_clock::now();
    auto* out = static_cast<float*>(audioData);
    const int outCh = stream->getChannelCount();
    auto input = input_;
    if (!input) {
        std::memset(out, 0, sizeof(float) * numFrames * outCh);
        return oboe::DataCallbackResult::Continue;
    }
    const int inCh = input->getChannelCount();

    // 시작 직후: 입력에 쌓인 데이터를 버려 입력 측 지연을 최소화
    if (drainCallbacks_ > 0) {
        --drainCallbacks_;
        while (true) {
            const auto rd = input->read(inputBuffer_.data(), inputCapacityFrames_, 0);
            if (!rd || rd.value() <= 0) break;
        }
        std::memset(out, 0, sizeof(float) * numFrames * outCh);
        return oboe::DataCallbackResult::Continue;
    }

    // 입력이 너무 많이 쌓였으면(지연 누적) 초과분을 버린다.
    auto avail = input->getAvailableFrames();
    if (avail && avail.value() > numFrames * 2) {
        int excess = avail.value() - numFrames;
        while (excess > 0) {
            const int chunk = std::min(excess, inputCapacityFrames_);
            auto rd = input->read(inputBuffer_.data(), chunk, 0);
            if (!rd || rd.value() <= 0) break;
            excess -= rd.value();
        }
    }

    int offset = 0;
    while (offset < numFrames) {
        const int chunk = std::min(numFrames - offset, inputCapacityFrames_);
        auto rd = input->read(inputBuffer_.data(), chunk, 0);
        const int got = rd ? rd.value() : 0;
        if (got < chunk) {
            std::fill(inputBuffer_.begin() + got * inCh, inputBuffer_.begin() + chunk * inCh, 0.f);
            inputUnderruns_.fetch_add(1, std::memory_order_relaxed);
        }
        processor_.process(inputBuffer_.data(), inCh, out + offset * outCh, outCh, chunk);
        offset += chunk;
    }

    const auto t1 = std::chrono::steady_clock::now();
    const double used = std::chrono::duration<double>(t1 - t0).count();
    const double budget = static_cast<double>(numFrames) / stream->getSampleRate();
    const float load = static_cast<float>(used / budget);
    cpuLoad_.store(cpuLoad_.load(std::memory_order_relaxed) * 0.95f + load * 0.05f,
                   std::memory_order_relaxed);
    return oboe::DataCallbackResult::Continue;
}

void NativeAudioEngine::onErrorAfterClose(oboe::AudioStream*, oboe::Result error) {
    LOGE("stream closed by error: %s", oboe::convertToText(error));
    // 장치 분리(이어폰 뽑힘) 등. Kotlin 이 이 플래그를 보고 stop() 을 호출한다.
    disconnected_ = true;
}

void NativeAudioEngine::fillMetrics(float* m, int count) {
    if (count < kMetricCount) return;
    std::fill(m, m + count, 0.f);

    const ProcessorMetrics pm = processor_.metrics();
    m[kMInRmsDb] = pm.inRmsDb;
    m[kMOutRmsDb] = pm.outRmsDb;
    m[kMProbeLastMs] = pm.probeLastMs;
    m[kMProbeMedianMs] = pm.probeMedianMs;
    m[kMProbeCount] = pm.probeCount;
    m[kMToneAmpDb] = pm.toneAmpDb;
    m[kMTonePhaseDeg] = pm.tonePhaseDeg;
    m[kMWeightNorm] = pm.weightNorm;
    m[kMIdResidualDb] = pm.idResidualDb;
    m[kMDivergences] = pm.divergences;
    m[kMRequirement] = pm.needsErrorMic;
    m[kMDecimatedRate] = pm.decimatedRate;
    m[kMErrRmsDb] = pm.errRmsDb;
    m[kMDisconnected] = disconnected_ ? 1.f : 0.f;
    m[kMInputUnderruns] = static_cast<float>(inputUnderruns_.load());
    m[kMCpuLoad] = cpuLoad_.load();
    m[kMOutLatencyMs] = -1.f;

    std::lock_guard<std::mutex> guard(lock_);
    m[kMRunning] = (running_ && output_ && !disconnected_) ? 1.f : 0.f;
    if (!output_ || !input_ || disconnected_) return;

    m[kMSampleRate] = static_cast<float>(output_->getSampleRate());
    m[kMFramesPerBurst] = static_cast<float>(output_->getFramesPerBurst());
    m[kMBufferSize] = static_cast<float>(output_->getBufferSizeInFrames());
    m[kMOutLowLatency] =
        output_->getPerformanceMode() == oboe::PerformanceMode::LowLatency ? 1.f : 0.f;
    m[kMOutExclusive] = output_->getSharingMode() == oboe::SharingMode::Exclusive ? 1.f : 0.f;
    m[kMInLowLatency] =
        input_->getPerformanceMode() == oboe::PerformanceMode::LowLatency ? 1.f : 0.f;
    m[kMInExclusive] = input_->getSharingMode() == oboe::SharingMode::Exclusive ? 1.f : 0.f;
    m[kMInChannels] = static_cast<float>(input_->getChannelCount());

    auto xr = output_->getXRunCount();
    if (xr) m[kMXRuns] = static_cast<float>(xr.value());
    auto lat = output_->calculateLatencyMillis();
    if (lat) m[kMOutLatencyMs] = static_cast<float>(lat.value());
}

}  // namespace anc

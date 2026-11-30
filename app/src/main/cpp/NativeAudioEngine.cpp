#include "NativeAudioEngine.h"

#include <android/log.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <ctime>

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
    missingFrames_ = 0; discardedFrames_ = 0; requestedFrames_ = 0;
    elapsedFrames_ = 0; startupDiscarded_ = 0;
    discardEvents_ = 0; discontinuities_ = 0; readErrors_ = 0;
    measurementResetRequested_ = false;
    cpuLoad_ = 0.f;
    primingFrames_ = 0;
    bufferPriming_ = true;
    callbackFrames_ = 0;
    waitingForInput_ = streamReadStarted_ = false;
    callbackGapMask_ = 0; callbackSeconds_ = 0.f;
    readFallback_ = false; queryMismatches_ = 0;
    lastAvailable_ = -1; lastReadFrames_ = 0;
    lastGapReason_ = lastReadError_ = 0; lastGapSeconds_ = 0.f;
    clockDrift_.reset();
    lastInputXRuns_ = lastOutputXRuns_ = -1;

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
    inputPolicy_.prepare(input_->getFramesPerBurst(), output_->getFramesPerBurst(),
                         input_->getBufferCapacityInFrames());
    inputBurst_ = input_->getFramesPerBurst();
    inputCushion_ = inputPolicy_.cushionFor(output_->getFramesPerBurst());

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

void NativeAudioEngine::noteInputGap(int reason) {
    // One discontinuity event per callback, even when multiple causes overlap.
    if (callbackGapMask_ == 0) {
        discontinuities_.fetch_add(1, std::memory_order_relaxed);
        processor_.notifyInputDiscontinuity();
    }
    callbackGapMask_ |= reason;
    lastGapReason_ = callbackGapMask_;
    lastGapSeconds_ = callbackSeconds_;
}

oboe::DataCallbackResult NativeAudioEngine::onAudioReady(oboe::AudioStream* stream,
                                                         void* audioData, int32_t numFrames) {
    const auto t0 = std::chrono::steady_clock::now();
    callbackFrames_ = numFrames;
    callbackGapMask_ = 0;
    auto* out = static_cast<float*>(audioData);
    const int outCh = stream->getChannelCount();
    auto input = input_;
    if (!input) {
        std::memset(out, 0, sizeof(float) * numFrames * outCh);
        return oboe::DataCallbackResult::Continue;
    }
    const int inCh = input->getChannelCount();
    elapsedFrames_.fetch_add(numFrames, std::memory_order_relaxed);
    callbackSeconds_ = static_cast<float>(elapsedFrames_.load()) / stream->getSampleRate();
    if (measurementResetRequested_.exchange(false, std::memory_order_relaxed)) {
        noteInputGap(8); // Observed hardware XRun.
        inputPolicy_.reprime();
    }

    // 시작 직후: 입력에 쌓인 데이터를 버려 입력 측 지연을 최소화
    if (drainCallbacks_ > 0) {
        --drainCallbacks_;
        // Bound work even if input continues arriving during this callback.
        for (int attempt = 0; attempt < 4; ++attempt) {
            const auto rd = input->read(inputBuffer_.data(), inputCapacityFrames_, 0);
            if (!rd) { lastReadError_ = static_cast<int>(rd.error()); readErrors_.fetch_add(1, std::memory_order_relaxed); break; }
            if (rd.value() <= 0) break;
            startupDiscarded_.fetch_add(rd.value(), std::memory_order_relaxed);
        }
        std::memset(out, 0, sizeof(float) * numFrames * outCh);
        return oboe::DataCallbackResult::Continue;
    }

    int available = -1;
    if (inputPolicy_.trustsAvailability()) {
        const auto avail = input->getAvailableFrames();
        if (avail) available = avail.value();
        lastAvailable_ = available;
    }
    const auto plan = inputPolicy_.plan(available, numFrames);
    inputCushion_ = available >= 0 ? inputPolicy_.cushionFor(numFrames) : -1;
    bufferPriming_ = plan.wait;
    if (plan.wait) {
        // Deliberate priming is separate from a failed read, and cannot train ANC.
        if (!waitingForInput_ && streamReadStarted_) noteInputGap(4);
        // Initial priming is expected; it is not a runtime discontinuity.
        waitingForInput_ = true;
        primingFrames_.fetch_add(numFrames, std::memory_order_relaxed);
        std::fill(inputBuffer_.begin(), inputBuffer_.end(), 0.f);
        for (int offset = 0; offset < numFrames;) {
            const int chunk = std::min(numFrames - offset, inputCapacityFrames_);
            processor_.process(inputBuffer_.data(), inCh, out + offset * outCh, outCh, chunk, false);
            offset += chunk;
        }
        return oboe::DataCallbackResult::Continue;
    }
    waitingForInput_ = false;
    int trimBudget = plan.discard;
    bool callbackComplete = true;
    int offset = 0;
    while (offset < numFrames) {
        const int chunk = std::min(numFrames - offset, inputCapacityFrames_);
        const auto result = readProtectedInput(inputBuffer_.data(), inCh, chunk,
                inputCapacityFrames_, trimBudget, available < 0 ? -1 : std::max(0, available - offset),
                [&](float* destination, int frames) {
                    const auto rd = input->read(destination, frames, 0);
                    return rd ? rd.value() : static_cast<int>(rd.error());
                });
        trimBudget = 0; // At most one extra read per callback.
        const int got = result.frames;
        lastReadFrames_ = got;
        requestedFrames_.fetch_add(chunk, std::memory_order_relaxed);
        if (result.error < 0) {
            lastReadError_ = result.error;
            readErrors_.fetch_add(1, std::memory_order_relaxed);
            noteInputGap(32);
        }
        if (result.discarded > 0) {
            discardedFrames_.fetch_add(result.discarded, std::memory_order_relaxed);
            discardEvents_.fetch_add(1, std::memory_order_relaxed);
            noteInputGap(1);
        }
        if (result.availabilityMismatch && inputPolicy_.trustsAvailability()) {
            queryMismatches_.fetch_add(1, std::memory_order_relaxed);
            inputPolicy_.rejectAvailability();
            readFallback_ = true;
            noteInputGap(16);
        }
        if (got < chunk) {
            std::fill(inputBuffer_.begin() + got * inCh, inputBuffer_.begin() + chunk * inCh, 0.f);
            inputUnderruns_.fetch_add(1, std::memory_order_relaxed);
            missingFrames_.fetch_add(chunk - got, std::memory_order_relaxed);
            noteInputGap(2);
        }
        callbackComplete = callbackComplete && got == chunk;
        processor_.process(inputBuffer_.data(), inCh, out + offset * outCh, outCh, chunk, got == chunk);
        offset += chunk;
    }

    if (callbackComplete) streamReadStarted_ = true;
    inputPolicy_.observeRead(callbackComplete);
    bufferPriming_ = inputPolicy_.priming();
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
    m[kMXRuns] = m[kMInputXRuns] = -1.f;
    m[kMMissingFrames] = static_cast<float>(missingFrames_.load());
    m[kMDiscardedFrames] = static_cast<float>(discardedFrames_.load());
    m[kMDiscardEvents] = static_cast<float>(discardEvents_.load());
    const int64_t requested = requestedFrames_.load();
    m[kMMissingPercent] = requested > 0 ? static_cast<float>(100.0 * missingFrames_.load() / requested) : 0.f;
    m[kMStartupDiscarded] = static_cast<float>(startupDiscarded_.load());
    m[kMReadErrors] = static_cast<float>(readErrors_.load());
    m[kMDiscontinuities] = static_cast<float>(discontinuities_.load());
    m[kMPhaseStatus] = pm.phaseStatus;
    m[kMPhaseSpeed] = pm.phaseSpeed;
    m[kMToneFraction] = pm.toneFraction;
    m[kMInputBurst] = static_cast<float>(inputBurst_.load());
    m[kMInputCushion] = static_cast<float>(inputCushion_.load());
    m[kMPrimingFrames] = static_cast<float>(primingFrames_.load());
    m[kMBufferPriming] = bufferPriming_ ? 1.f : 0.f;
    m[kMSecondaryState] = pm.secondaryState;
    m[kMIdentificationSeconds] = pm.identificationSeconds;
    m[kMRecoveryMs] = pm.recoveryMs;
    m[kMCallbackFrames] = static_cast<float>(callbackFrames_.load());
    m[kMReadFallback] = readFallback_ ? 1.f : 0.f;
    m[kMQueryMismatches] = static_cast<float>(queryMismatches_.load());
    m[kMLastAvailable] = static_cast<float>(lastAvailable_.load());
    m[kMLastReadFrames] = static_cast<float>(lastReadFrames_.load());
    m[kMLastGapReason] = static_cast<float>(lastGapReason_.load());
    m[kMLastGapSeconds] = lastGapSeconds_.load();
    m[kMLastReadError] = static_cast<float>(lastReadError_.load());
    m[kMControlState] = pm.controlState;
    m[kMFaultReason] = pm.faultReason;
    m[kMFaultSeconds] = pm.faultSeconds;
    m[kMFaultMu] = pm.faultMu;
    m[kMFaultGain] = pm.faultGain;
    m[kMFaultInputDb] = pm.faultInputDb;
    m[kMFaultOutput] = pm.faultOutput;
    m[kMFaultNorm] = pm.faultNorm;
    m[kMNonfiniteCount] = pm.nonfiniteCount;
    m[kMOutputLimitCount] = pm.outputLimitCount;
    m[kMNormLimitCount] = pm.normLimitCount;
    m[kMClippedFrames] = pm.clippedFrames;
    m[kMFaultClippedFrames] = pm.faultClippedFrames;
    m[kMControlSeconds] = pm.controlSeconds;
    m[kMModeRejects] = pm.modeRejects;
    m[kMModeRejectReason] = pm.modeRejectReason;
    m[kMModeRejectSeq] = pm.modeRejectSeq;
    m[kMActiveMode] = pm.activeMode;
    m[kMModeHolding] = pm.modeHolding;


    std::lock_guard<std::mutex> guard(lock_);
    m[kMRunning] = (running_ && output_ && !disconnected_) ? 1.f : 0.f;
    if (!output_ || !input_ || disconnected_) return;

    m[kMSampleRate] = static_cast<float>(output_->getSampleRate());
    m[kMElapsedSeconds] = static_cast<float>(elapsedFrames_.load()) / output_->getSampleRate();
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
    if (xr) {
        m[kMXRuns] = static_cast<float>(xr.value());
        if (lastOutputXRuns_ >= 0 && xr.value() > lastOutputXRuns_) measurementResetRequested_ = true;
        lastOutputXRuns_ = xr.value();
    }
    const auto inXr = input_->getXRunCount();
    if (inXr) {
        m[kMInputXRuns] = static_cast<float>(inXr.value());
        if (lastInputXRuns_ >= 0 && inXr.value() > lastInputXRuns_) measurementResetRequested_ = true;
        lastInputXRuns_ = inXr.value();
    }
    int64_t inPosition = 0, inTime = 0, outPosition = 0, outTime = 0;
    const auto inTs = input_->getTimestamp(CLOCK_MONOTONIC, &inPosition, &inTime);
    const auto outTs = output_->getTimestamp(CLOCK_MONOTONIC, &outPosition, &outTime);
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    const int64_t nowNs = static_cast<int64_t>(now.tv_sec) * 1000000000LL + now.tv_nsec;
    const bool fresh = std::abs(nowNs - inTime) < 2000000000LL &&
                       std::abs(nowNs - outTime) < 2000000000LL;
    if (inTs == oboe::Result::OK && outTs == oboe::Result::OK && fresh) {
        clockDrift_.observe(inPosition, inTime, outPosition, outTime,
                            input_->getSampleRate(), output_->getSampleRate());
        m[kMClockState] = clockDrift_.valid ? 1.f : 0.f;
        m[kMClockPpm] = clockDrift_.ppm;
    } else {
        clockDrift_.reset();
        m[kMClockState] = (inTs == oboe::Result::ErrorUnimplemented || outTs == oboe::Result::ErrorUnimplemented)
                ? 2.f : 0.f;
    }
    auto lat = output_->calculateLatencyMillis();
    if (lat) m[kMOutLatencyMs] = static_cast<float>(lat.value());
}

}  // namespace anc

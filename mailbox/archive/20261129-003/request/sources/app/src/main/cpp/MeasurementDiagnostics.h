#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace anc {

// Audio-thread only; fixed storage and no allocation or locks.
// Status: 0 settling, 1 weak/off-frequency, 2 varying, 3 stable.
class ToneMeasurement {
public:
    void prepare(float sampleRate) {
        rate_ = sampleRate;
        alpha_ = 1.f - std::exp(-1.f / (0.3f * rate_));
        hop_ = std::max(1, static_cast<int>(rate_ * 0.05f));
        reset();
    }

    void reset() {
        i_ = q_ = power_ = 0.f;
        frames_ = ticks_ = count_ = pos_ = 0;
        previous_ = unwrapped_ = 0.f;
        amplitudeDb = -120.f;
        phaseDeg = speedDegPerSecond = toneFraction = 0.f;
        status = 0;
    }

    void process(float sample, float referenceCos, float referenceSin) {
        if (!std::isfinite(sample)) { reset(); return; }
        i_ += alpha_ * (sample * referenceCos - i_);
        q_ += alpha_ * (sample * referenceSin - q_);
        power_ += alpha_ * (sample * sample - power_);
        ++frames_;
        if (++ticks_ < hop_) return;
        ticks_ = 0;
        const float amplitudeSquared = 4.f * (i_ * i_ + q_ * q_);
        amplitudeDb = amplitudeSquared > 1e-12f ? 10.f * std::log10(amplitudeSquared) : -120.f;
        toneFraction = std::clamp(0.5f * amplitudeSquared / std::max(power_, 1e-12f), 0.f, 1.f);
        phaseDeg = std::atan2(i_, q_) * 57.29577951f;
        // Thresholds are measurement heuristics, not a calibrated SNR/confidence score.
        if (frames_ < static_cast<int64_t>(rate_ * 1.5f)) {
            status = 0;
            count_ = pos_ = 0;
            return;
        }
        if (amplitudeDb < -80.f || toneFraction < 0.1f) {
            status = 1;
            speedDegPerSecond = 0.f;
            count_ = pos_ = 0;
            return;
        }
        if (count_ == 0) unwrapped_ = 0.f;
        else unwrapped_ += std::remainder(phaseDeg - previous_, 360.f);
        previous_ = phaseDeg;
        history_[pos_] = unwrapped_;
        pos_ = (pos_ + 1) % static_cast<int>(history_.size());
        count_ = std::min(count_ + 1, static_cast<int>(history_.size()));
        if (count_ < static_cast<int>(history_.size())) {
            status = 0;
            return;
        }
        const float seconds = (history_.size() - 1) * hop_ / rate_;
        speedDegPerSecond = (unwrapped_ - history_[pos_]) / seconds;
        const auto bounds = std::minmax_element(history_.begin(), history_.end());
        status = std::fabs(speedDegPerSecond) <= 5.f && (*bounds.second - *bounds.first) <= 10.f ? 3 : 2;
    }

    float amplitudeDb = -120.f, phaseDeg = 0.f, speedDegPerSecond = 0.f, toneFraction = 0.f;
    int status = 0;

private:
    float rate_ = 48000.f, alpha_ = 0.f;
    float i_ = 0.f, q_ = 0.f, power_ = 0.f;
    float previous_ = 0.f, unwrapped_ = 0.f;
    int hop_ = 2400, ticks_ = 0, count_ = 0, pos_ = 0;
    int64_t frames_ = 0;
    std::array<float, 21> history_{}; // 1 s of circularly unwrapped phase.
};

// Polled off the real-time thread. Uses timestamp frame rates, not callback arrival times.
class ClockDriftMeasurement {
public:
    void reset() { haveBase_ = valid = false; ppm = 0.f; }
    void observe(int64_t inFrame, int64_t inNs, int64_t outFrame, int64_t outNs,
                 double inNominal, double outNominal) {
        if (!haveBase_ || inFrame < inFrame_ || outFrame < outFrame_ || inNs < inNs_ || outNs < outNs_) {
            inFrame_ = inFrame; inNs_ = inNs; outFrame_ = outFrame; outNs_ = outNs;
            haveBase_ = true; valid = false;
            return;
        }
        const double inSeconds = (inNs - inNs_) * 1e-9;
        const double outSeconds = (outNs - outNs_) * 1e-9;
        if (inSeconds < 5.0 || outSeconds < 5.0) return;
        const double inRate = (inFrame - inFrame_) / inSeconds;
        const double outRate = (outFrame - outFrame_) / outSeconds;
        valid = inRate > 0 && outRate > 0 && inNominal > 0 && outNominal > 0;
        if (valid) {
            const double value = ((inRate / inNominal) / (outRate / outNominal) - 1.0) * 1e6;
            valid = std::isfinite(value) && std::fabs(value) < 10000.0;
            ppm = valid ? static_cast<float>(value) : 0.f;
        }
        inFrame_ = inFrame; inNs_ = inNs; outFrame_ = outFrame; outNs_ = outNs;
    }
    bool valid = false;
    float ppm = 0.f;
private:
    bool haveBase_ = false;
    int64_t inFrame_ = 0, inNs_ = 0, outFrame_ = 0, outNs_ = 0;
};

} // namespace anc

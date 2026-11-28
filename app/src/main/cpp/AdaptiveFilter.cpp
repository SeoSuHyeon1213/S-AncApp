#include "AdaptiveFilter.h"

#include <cmath>

namespace anc {

namespace {
constexpr float kPi = 3.14159265358979f;
constexpr float kEps = 1e-6f;
// 제어 필터 NLMS 정규화 하한. 신호가 작을 때 스텝이 폭주하는 것을 막는다.
constexpr float kControlEps = 1e-4f;
constexpr int kEnergyRefreshPeriod = 4096;
constexpr float kPowSmooth = 0.001f;
}  // namespace

float dot(const float* a, const float* b, int n) {
    float s0 = 0.f, s1 = 0.f, s2 = 0.f, s3 = 0.f;
    int i = 0;
    for (; i + 4 <= n; i += 4) {
        s0 += a[i] * b[i];
        s1 += a[i + 1] * b[i + 1];
        s2 += a[i + 2] * b[i + 2];
        s3 += a[i + 3] * b[i + 3];
    }
    for (; i < n; ++i) s0 += a[i] * b[i];
    return (s0 + s1) + (s2 + s3);
}

void Biquad::setLowpass(float sampleRate, float cutoffHz, float q) {
    const float fc = std::clamp(cutoffHz, 10.f, 0.45f * sampleRate);
    const float w0 = 2.f * kPi * fc / sampleRate;
    const float cw = std::cos(w0);
    const float alpha = std::sin(w0) / (2.f * q);
    const float a0 = 1.f + alpha;
    b0_ = (1.f - cw) * 0.5f / a0;
    b1_ = (1.f - cw) / a0;
    b2_ = b0_;
    a1_ = -2.f * cw / a0;
    a2_ = (1.f - alpha) / a0;
}

// ---------------------------------------------------------------------------

void FxLms::configure(int controlTaps, int secondaryTaps, float sampleRate) {
    idSampleRate_ = std::max(1.f, sampleRate);
    w_.assign(static_cast<size_t>(std::max(1, controlTaps)), 0.f);
    s_.assign(static_cast<size_t>(std::max(1, secondaryTaps)), 0.f);
    x_.resize(controlTaps);
    xf_.resize(controlTaps);
    xs_.resize(secondaryTaps);
    u_.resize(secondaryTaps);
    resetControl();
    resetSecondaryPath();
}

void FxLms::resetControl() {
    std::fill(w_.begin(), w_.end(), 0.f);
    x_.clear();
    xs_.clear();
    xf_.clear();
    u_.clear();
    xfEnergy_ = 0.f;
    uEnergy_ = 0.f;
    energyRefresh_ = 0;
    warmup_ = 0;
}

void FxLms::resetSecondaryPath() {
    std::fill(s_.begin(), s_.end(), 0.f);
    u_.clear();
    uEnergy_ = 0.f;
    idResidualPow_ = 0.f;
    idErrorPow_ = 0.f;
    hasSecPath_ = false;
    idFrames_ = idGoodFrames_ = 0;
}

void FxLms::pushOutput(float u) {
    const float old = u_.oldest();
    uEnergy_ += u * u - old * old;
    u_.push(u);
    if (uEnergy_ < 0.f) uEnergy_ = 0.f;
}

float FxLms::identify(float e, float mu) {
    const int m = u_.size();
    const float* u = u_.data();
    const float estimate = dot(s_.data(), u, m);
    const float r = e - estimate;
    const float g = mu * r / (uEnergy_ + kEps);
    for (int k = 0; k < m; ++k) s_[k] += g * u[k];

    idResidualPow_ += kPowSmooth * (r * r - idResidualPow_);
    idErrorPow_ += kPowSmooth * (e * e - idErrorPow_);
    ++idFrames_;
    // Conservative readiness heuristic: 3 s of valid observations, including
    // 1 continuous second below -12 dB residual, with audible modelled energy.
    const bool good = std::isfinite(r) && mu > 0.f && uEnergy_ > 1e-5f &&
                      idErrorPow_ > 1e-8f && idResidualRatio() < 0.06309573f &&
                      dot(s_.data(), s_.data(), m) > 1e-12f;
    idGoodFrames_ = good ? idGoodFrames_ + 1 : 0;
    hasSecPath_ = idFrames_ >= static_cast<int64_t>(3.f * idSampleRate_) &&
                  idGoodFrames_ >= static_cast<int64_t>(idSampleRate_);
    return r;
}

float FxLms::nextIdNoise(float level) {
    // xorshift32 → [-1, 1) 균등 분포
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    const float v = (static_cast<float>(rng_) * (1.f / 2147483648.f) - 1.f) * level;
    pushOutput(v);
    if (++energyRefresh_ >= kEnergyRefreshPeriod) {
        energyRefresh_ = 0;
        uEnergy_ = dot(u_.data(), u_.data(), u_.size());
    }
    return v;
}

float FxLms::estimateSecondaryOutput() const {
    return dot(s_.data(), u_.data(), u_.size());
}

float FxLms::control(float x) {
    // x'(n) = Σ ŝ_k x(n-1-k): xs_ 의 최신값이 아직 x(n-1) 인 상태에서 계산
    const float xf = dot(s_.data(), xs_.data(), xs_.size());
    const float old = xf_.oldest();
    xfEnergy_ += xf * xf - old * old;
    if (xfEnergy_ < 0.f) xfEnergy_ = 0.f;
    xf_.push(xf);
    xs_.push(x);
    x_.push(x);

    if (++energyRefresh_ >= kEnergyRefreshPeriod) {
        energyRefresh_ = 0;  // 누적 오차 제거
        xfEnergy_ = dot(xf_.data(), xf_.data(), xf_.size());
        uEnergy_ = dot(u_.data(), u_.data(), u_.size());
    }
    return dot(w_.data(), x_.data(), x_.size());
}

void FxLms::adapt(float e, float mu, float leakage) {
    const int l = xf_.size();
    // 리셋 직후 x' 창이 다 차기 전에는 정규화가 부정확해 발산하기 쉽다 → 대기
    if (warmup_ < l) {
        ++warmup_;
        return;
    }
    const float* xf = xf_.data();
    const float g = mu * e / (xfEnergy_ + kControlEps);
    const float keep = 1.f - leakage;
    for (int k = 0; k < l; ++k) w_[k] = keep * w_[k] - g * xf[k];
}

void FxLms::commitOutput(float y) { pushOutput(y); }

float FxLms::weightNorm() const {
    return std::sqrt(dot(w_.data(), w_.data(), static_cast<int>(w_.size())));
}

}  // namespace anc

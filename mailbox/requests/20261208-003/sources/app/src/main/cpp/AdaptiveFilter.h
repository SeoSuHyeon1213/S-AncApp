#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace anc {

float dot(const float* a, const float* b, int n);

/**
 * 고정 길이 신호 이력. data()[k] == x(n-k), k ∈ [0, size).
 * 버퍼를 두 번 기록하는 방식으로 항상 연속 메모리 창을 제공한다(내적 벡터화에 유리).
 */
class History {
public:
    explicit History(int n = 1) { resize(n); }

    void resize(int n) {
        n_ = n < 1 ? 1 : n;
        buf_.assign(static_cast<size_t>(2 * n_), 0.f);
        pos_ = 0;
    }
    void clear() {
        std::fill(buf_.begin(), buf_.end(), 0.f);
        pos_ = 0;
    }
    void push(float x) {
        pos_ = (pos_ == 0) ? n_ - 1 : pos_ - 1;
        buf_[pos_] = x;
        buf_[pos_ + n_] = x;
    }
    const float* data() const { return buf_.data() + pos_; }
    float oldest() const { return data()[n_ - 1]; }
    int size() const { return n_; }

private:
    std::vector<float> buf_;
    int n_ = 1;
    int pos_ = 0;
};

/** RBJ 2차 IIR (Transposed Direct Form II). */
class Biquad {
public:
    void setLowpass(float sampleRate, float cutoffHz, float q = 0.70710678f);
    void reset() { z1_ = z2_ = 0.f; }
    float process(float x) {
        const float y = b0_ * x + z1_;
        z1_ = b1_ * x - a1_ * y + z2_;
        z2_ = b2_ * x - a2_ * y;
        return y;
    }

private:
    float b0_ = 1.f, b1_ = 0.f, b2_ = 0.f, a1_ = 0.f, a2_ = 0.f;
    float z1_ = 0.f, z2_ = 0.f;
};

/**
 * FxLMS 적응 필터 + 2차 경로(S: 출력 → 오차 마이크) 추정기.
 *
 * 2차 경로 규약: e(n) ≈ Σ_k ŝ_k · u(n-1-k)   (u = 이 클래스가 출력한 신호)
 * 즉 같은 샘플 안에서 출력한 값은 다음 샘플부터 오차에 나타난다고 가정한다.
 *
 * 부호 규약: e(n) = d(n) + (S*y)(n)  →  w ← (1-leak)·w − μ·e(n)·x'(n) / (‖x'‖² + ε)
 */
class FxLms {
public:
    void configure(int controlTaps, int secondaryTaps, float sampleRate = 12000.f);
    void resetControl();
    void resetSecondaryPath();

    // ---- 2차 경로 식별 ----
    /** 지금 측정한 오차 샘플로 ŝ 갱신. 잔차를 반환. */
    float identify(float e, float mu);
    /** 다음 출력 샘플용 백색 잡음(진폭 level)을 만들고 이력에 기록. */
    float nextIdNoise(float level);

    // ---- 제어 ----
    /** (Ŝ*y)(n): 지금까지 출력한 y 가 오차 마이크에 만든 성분의 추정치 */
    float estimateSecondaryOutput() const;
    /** 참조 x(n) 으로 상쇄 신호 y(n) 계산. */
    float control(float x);
    /** 오차 e(n) 으로 W 갱신. control() 직후 호출. */
    void adapt(float e, float mu, float leakage);
    /** 실제로 출력한 y(n) 을 이력에 기록. */
    void commitOutput(float y);

    float weightNorm() const;
    /** 식별 잔차 / 오차 전력 비 (작을수록 모델이 정확). */
    float idResidualRatio() const { return idResidualPow_ / (idErrorPow_ + 1e-12f); }
    /** 검증된 ŝ 가 있는가 (품질 기준 통과 후 kConfirmSeconds 동안 유지된 모델). */
    bool hasSecondaryPath() const { return hasSecPath_; }
    /** 검증 모델은 있지만 지금 식별 품질이 기준 미달 (라이브 ŝ 는 신뢰 불가). */
    bool qualityFailing() const { return hasSecPath_ && idBadFrames_ > 0; }
    /** 제어(FB/FF) 진입 시 호출: 라이브 ŝ 대신 마지막 검증 모델을 사용. */
    void useVerifiedPath();
    float identificationSeconds() const { return static_cast<float>(idFrames_) / idSampleRate_; }
    int identificationState() const {
        return hasSecPath_ ? 2 : idFrames_ == 0 ? 0 : identificationSeconds() >= 10.f ? 3 : 1;
    }
    int controlTaps() const { return static_cast<int>(w_.size()); }
    int secondaryTaps() const { return static_cast<int>(s_.size()); }
    /** 현재 사용 중인 ŝ (식별 중에는 라이브, 제어 중에는 검증 모델의 복사본). */
    const std::vector<float>& secondaryPath() const { return s_; }
    const std::vector<float>& verifiedPath() const { return verified_; }
    /** 비유한 입력·잔차·전력 오버플로로 식별을 처음부터 다시 시작한 횟수 (진단·테스트용). */
    int64_t nonFiniteResets() const { return nonFiniteResets_; }

private:
    friend struct FxLmsTestAccess;  // 회귀 테스트 전용 (tools/measurement_tests), 앱 코드에서는 정의하지 않음

    void pushOutput(float u);

    std::vector<float> w_;   // 제어 필터, L 탭
    std::vector<float> s_;   // 2차 경로 추정치, M 탭
    std::vector<float> verified_;   // 마지막 검증 ŝ
    std::vector<float> candidate_;  // 검증 대기 중인 ŝ 복사본
    History x_;              // 참조 x, L, 최신 = x(n)
    History xs_;             // 필터링용 참조, M, 최신 = x(n-1)
    History xf_;             // filtered-x x', L
    History u_;              // 출력 이력, M, 최신 = u(n-1)
    float xfEnergy_ = 0.f;
    float uEnergy_ = 0.f;
    int energyRefresh_ = 0;
    int warmup_ = 0;
    uint32_t rng_ = 0x12345678u;
    float idResidualPow_ = 0.f;
    float idErrorPow_ = 0.f;
    bool hasSecPath_ = false;
    bool hasCandidate_ = false;
    float idSampleRate_ = 12000.f;
    float candResidualPow_ = 0.f;   // 후보 ŝ 자체의 잔차 전력 (검증 대기 중에만 갱신)
    int64_t idFrames_ = 0, idGoodFrames_ = 0, idBadFrames_ = 0, candidateFrames_ = 0;
    int64_t nonFiniteResets_ = 0;
};

}  // namespace anc

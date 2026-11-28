#pragma once
#include <algorithm>
#include <cstring>

namespace anc {

// Audio-thread-only policy. A packet arriving slightly early is not a backlog.
class InputBufferPolicy {
public:
    struct Plan { bool wait; int discard; };
    void prepare(int inputBurst, int outputBurst, int capacity) {
        burst_ = std::max({1, inputBurst, outputBurst});
        cushion_ = std::max(burst_, 2 * std::max(1, outputBurst));
        capacity_ = std::max(1, capacity);
        prime_ = true;
        trustAvailability_ = true;
    }
    int cushionFor(int needed) const {
        return std::min(cushion_, std::max(0, capacity_ - needed));
    }
    Plan plan(int available, int needed) {
        if (needed <= 0) return {false, 0};
        // Some backends cannot report availability. Let nonblocking read decide.
        if (!trustAvailability_ || available < 0 || needed > capacity_) return {false, 0};
        const int target = needed + cushionFor(needed);
        if ((prime_ && available < target) || available < needed) {
            prime_ = true;
            return {true, 0};
        }
        prime_ = false;
        const int highWater = std::min(capacity_, target + 2 * burst_);
        return {false, highWater > target && available >= highWater ? available - target : 0};
    }
    void observeRead(bool complete) { prime_ = !complete; }
    void reprime() { prime_ = true; }
    bool priming() const { return prime_; }
    bool trustsAvailability() const { return trustAvailability_; }
    void rejectAvailability() { trustAvailability_ = false; prime_ = true; }
private:
    int burst_ = 1, cushion_ = 1, capacity_ = 1;
    bool prime_ = true, trustAvailability_ = true;
};

// Reserve the audio payload first. Never drain it away based on an optimistic
// availability counter. A single optional extra read keeps the newest payload.
struct ProtectedReadResult {
    int frames = 0, discarded = 0, error = 0;
    bool availabilityMismatch = false;
};
template<class Read>
ProtectedReadResult readProtectedInput(float* buffer, int channels, int needed,
                                      int capacity, int trimBudget, int advertised, Read read) {
    ProtectedReadResult result;
    const int first = read(buffer, needed);
    if (first < 0) { result.error = first; return result; }
    result.frames = first;
    if (first < needed) {
        result.availabilityMismatch = advertised >= needed;
        return result;
    }
    const int extra = std::min(trimBudget, capacity - needed);
    if (extra <= 0) return result;
    const int more = read(buffer + needed * channels, extra);
    if (more < 0) { result.error = more; result.availabilityMismatch = true; return result; }
    result.discarded = more;
    result.availabilityMismatch = more < extra;
    if (more > 0) {
        std::memmove(buffer, buffer + more * channels, sizeof(float) * needed * channels);
    }
    return result;
}

} // namespace anc

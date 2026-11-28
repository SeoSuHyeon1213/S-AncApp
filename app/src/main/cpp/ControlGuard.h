#pragma once
#include <array>
#include <cmath>
namespace anc {
// Audio-thread only. Three failures in a sliding 10 s window, or one nonfinite.
class ControlGuard {
public:
    bool latched = false;
    void reidentify() { latched=false; count_=0; }
    bool failure(int reason, double seconds) {
        if (latched) return true;
        if (reason==1) return latched=true;
        int keep=0;
        for (int i=0;i<count_;++i) if(seconds-times_[i]<=10.0) times_[keep++]=times_[i];
        count_=keep;
        times_[count_++]=seconds;
        return latched=count_>=3;
    }
private:
    std::array<double,3> times_{};
    int count_=0;
};
} // namespace anc

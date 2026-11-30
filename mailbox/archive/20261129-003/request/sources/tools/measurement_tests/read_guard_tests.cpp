#include "AncProcessor.h"
#include "InputBufferPolicy.h"
#include <algorithm>
#include <cmath>

void check(bool,const char*);

void runReadGuardTests() {
    float buffer[4096]{};
    int position=0,calls=0;
    auto reader=[&](float* out,int requested) {
        ++calls;
        const int got=std::min(requested,96-position);
        for(int i=0;i<got;++i) out[i]=static_cast<float>(100+position+i);
        position+=got;
        return got;
    };
    auto r=anc::readProtectedInput(buffer,1,96,4096,672,960,reader);
    check(r.frames==96 && r.discarded==0 && r.availabilityMismatch && calls==2 && buffer[0]==100 && buffer[95]==195,
          "optimistic availability cannot discard the current audio payload");

    anc::InputBufferPolicy policy;
    policy.prepare(96,96,4096);
    int total=0,totalDiscarded=0,mismatches=0,maxCalls=0;
    for(int frame=0;frame<1000;++frame) {
        int remaining=96,callCount=0;
        const auto plan=policy.plan(960,96);
        auto fake=[&](float* out,int requested) {
            ++callCount;
            const int got=std::min(requested,remaining);
            std::fill(out,out+got,0.1f);
            remaining-=got;
            return got;
        };
        const auto result=anc::readProtectedInput(buffer,1,96,4096,plan.discard,960,fake);
        if(result.availabilityMismatch && policy.trustsAvailability()) {
            ++mismatches;policy.rejectAvailability();
        }
        policy.observeRead(result.frames==96);
        total+=result.frames;totalDiscarded+=result.discarded;maxCalls=std::max(maxCalls,callCount);
    }
    check(total==96000 && totalDiscarded==0 && mismatches==1 && maxCalls==2 && !policy.trustsAvailability(),
          "persistent overstated availability triggers one fallback, not discard/underrun runaway");
    policy.prepare(96,96,4096);
    check(policy.trustsAvailability(),"new stream rechecks availability after a guarded session");

    position=0; calls=0;
    auto numbered=[&](float* out,int requested) {
        ++calls;
        for(int i=0;i<requested;++i) out[i]=static_cast<float>(position++);
        return requested;
    };
    r=anc::readProtectedInput(buffer,1,4,16,6,16,numbered);
    check(r.frames==4 && r.discarded==6 && !r.availabilityMismatch && buffer[0]==6 && buffer[3]==9 && calls==2,
          "real backlog retains the newest contiguous payload and counts actual discarded frames");
    position=0;calls=0;
    auto partial=[&](float* out,int requested) {
        ++calls;
        const int got=std::min(requested,7-position);
        for(int i=0;i<got;++i) out[i]=static_cast<float>(position++);
        return got;
    };
    r=anc::readProtectedInput(buffer,1,4,16,6,16,partial);
    check(r.frames==4 && r.discarded==3 && r.availabilityMismatch && buffer[0]==3 && buffer[3]==6,
          "short trim keeps a valid payload and counts only the three frames really discarded");
    position=0;calls=0;
    auto stereo=[&](float* out,int requested) {
        ++calls;
        for(int i=0;i<requested;++i) {out[2*i]=static_cast<float>(position+i);out[2*i+1]=100.f+position+i;}
        position+=requested;return requested;
    };
    r=anc::readProtectedInput(buffer,2,4,16,3,16,stereo);
    check(r.discarded==3 && buffer[0]==3 && buffer[1]==103 && buffer[6]==6 && buffer[7]==106,
          "stereo trim preserves channel order and frame alignment");
    calls=0;
    auto extraError=[&](float* out,int requested) {
        ++calls;if(calls>1)return -899;
        for(int i=0;i<requested;++i)out[i]=0.2f;
        return requested;
    };
    r=anc::readProtectedInput(buffer,1,4,16,6,16,extraError);
    check(r.frames==4 && r.error==-899 && r.availabilityMismatch && buffer[0]==0.2f,
          "extra read API error preserves the already reserved payload");
    calls=0;
    r=anc::readProtectedInput(buffer,1,4,16,6,16,[&](float*,int){++calls;return -895;});
    check(r.frames==0 && r.error==-895 && calls==1,"primary API error is distinguishable from empty input");
    calls=0;
    r=anc::readProtectedInput(buffer,1,4,16,6,16,[&](float* out,int){++calls;out[0]=1;out[1]=2;return 2;});
    check(r.frames==2 && r.discarded==0 && r.availabilityMismatch && calls==1,
          "short primary read cannot be followed by a destructive trim");
    buffer[4]=123.f;position=0;calls=0;
    r=anc::readProtectedInput(buffer,1,4,4,999,999,numbered);
    check(r.frames==4 && r.discarded==0 && calls==1 && buffer[4]==123.f,
          "capacity-limited buffer never overflows when trimming is requested");
    position=0;calls=0;
    r=anc::readProtectedInput(buffer,1,4,16,0,-1,numbered);
    check(r.frames==4 && r.discarded==0 && calls==1 && !r.availabilityMismatch,
          "unsupported availability uses one nonblocking payload read");

    anc::AncProcessor p;p.prepare(48000,1);p.setMode(static_cast<int>(anc::Mode::Tone));
    float in[96]{},out[192]{};
    p.process(in,1,out,2,96,false);
    for(int i=0;i<1500;++i)p.process(in,1,out,2,96,true);
    check(p.metrics().secondaryState==0,"initial priming without calibration stays uncalibrated, not reidentify");
}

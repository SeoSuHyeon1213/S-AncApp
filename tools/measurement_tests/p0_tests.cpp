#include "AncProcessor.h"
#include "InputBufferPolicy.h"
#include <cmath>
#include <vector>
#include <limits>

void check(bool, const char*);
constexpr double p0Pi = 3.14159265358979323846;

static void testPacketStream(int packet, int callback, int ticks) {
    anc::InputBufferPolicy policy;
    policy.prepare(packet, callback, 4096);
    std::vector<int> arrivals(ticks + 2);
    const int period = packet / callback;
    for (int i=0, n=0; i<ticks; i+=period, ++n) {
        const int jitter = n % 1000 == 500 ? 1 : 0;
        arrivals[i+jitter] += packet;
    }
    int available=0, waits=0, drops=0, shorts=0;
    bool started=false;
    for (int t=0; t<ticks; ++t) {
        available += arrivals[t];
        auto plan = policy.plan(available, callback);
        if (plan.wait) { if (started) ++waits; continue; }
        started=true;
        available -= plan.discard;
        drops += plan.discard;
        const int read=std::min(available,callback);
        available-=read;
        shorts += read != callback;
        policy.observeRead(read==callback);
    }
    check(started && waits==0 && drops==0 && shorts==0,
          packet==192 ? "60 s 192-frame packets/96-frame callbacks with jitter: no drop/short read" :
                        "60 s 384-frame packets/96-frame callbacks with jitter: no drop/short read");
}

static void identifySynthetic(anc::FxLms& fx, int frames, bool silence=false, bool unrelated=false) {
    anc::History plant(64);
    unsigned random=7;
    for (int n=0; n<frames; ++n) {
        random=1664525u*random+1013904223u;
        const float disturbance=unrelated ? (static_cast<int>(random>>16)-32768)/32768.f : 0.f;
        const float e = silence ? 0.f : 0.2f * plant.data()[4]+disturbance;
        fx.identify(e,0.05f);
        plant.push(fx.nextIdNoise(1.f));
    }
}

static void trainProcessor(anc::AncProcessor& p) {
    p.prepare(48000,1);
    p.setMode(static_cast<int>(anc::Mode::SecPathId));
    anc::History plant(2048);
    for (int n=0;n<48000*8;++n) {
        const float in=0.2f*plant.data()[959];
        float out=0;
        p.process(&in,1,&out,1,1);
        plant.push(out);
    }
}

void runP0Tests() {
    anc::InputBufferPolicy policy;
    policy.prepare(192,96,4096);
    check(policy.plan(192,96).wait,"prime waits for requested frames plus cushion");
    auto plan=policy.plan(384,96);
    check(!plan.wait && plan.discard==0,"normal input packet is preserved");
    plan=policy.plan(960,96);
    check(!plan.wait && plan.discard==672,"large backlog trimmed while retaining 192-frame cushion");
    check(policy.plan(0,96).wait,"insufficient availability requests reprime without failed read");
    check(policy.plan(192,96).wait,"reprime restores cushion before reading");
    check(!policy.plan(384,96).wait,"reprime completes once cushion recovered");
    policy.prepare(192,96,96);
    check(!policy.plan(96,96).wait && policy.cushionFor(96)==0,"small-capacity stream does not wait forever");
    check(!policy.plan(-1,96).wait,"unsupported availability falls back to read");
    policy.observeRead(false);
    check(policy.priming(),"unexpected partial read re-arms priming");
    testPacketStream(192,96,30000);
    testPacketStream(384,96,30000);

    anc::FxLms fx;
    fx.configure(32,64,1000);
    fx.identify(0.1f,0.05f);
    check(!fx.hasSecondaryPath(),"one identification sample never makes ANC ready");
    fx.resetSecondaryPath();
    identifySynthetic(fx,2000);
    check(!fx.hasSecondaryPath(),"good short identification cannot bypass minimum duration");
    fx.resetSecondaryPath();
    identifySynthetic(fx,6000);
    check(fx.hasSecondaryPath() && fx.identificationState()==2,"converged synthetic path reaches ready state");
    fx.resetSecondaryPath();
    identifySynthetic(fx,11000,true);
    check(!fx.hasSecondaryPath() && fx.identificationState()==3,"silent path rejected despite zero residual");
    fx.resetSecondaryPath();
    identifySynthetic(fx,11000,false,true);
    check(!fx.hasSecondaryPath(),"uncorrelated disturbance cannot pass identification gate");

    anc::AncProcessor p;
    p.prepare(48000,1);
    p.setMode(static_cast<int>(anc::Mode::FxLmsFeedback));
    float in=0.01f, out=1;
    for(int n=0;n<48000;++n) p.process(&in,1,&out,1,1);
    check(out==0 && p.metrics().needsErrorMic==2,"native FB gate stays silent without quality path");
    p.setMode(static_cast<int>(anc::Mode::SecPathId));
    float incomplete[96]{}, blockedOut[96];
    p.process(incomplete,1,blockedOut,1,96,false);
    bool silent=true; for(float x:blockedOut) silent &= x==0;
    check(silent && p.metrics().identificationSeconds==0 && p.metrics().secondaryState==5,
          "incomplete input cannot emit ID noise or train the path");
    trainProcessor(p);
    check(p.metrics().secondaryState==2,"full production processor identifies 20 ms acoustic loopback");
    p.setMode(static_cast<int>(anc::Mode::FxLmsFeedback));
    p.process(&in,1,&out,1,1);
    check(p.metrics().secondaryState==5,"mode switch waits for output/input history to settle");
    for(int n=0;n<16000;++n) p.process(&in,1,&out,1,1);
    check(p.metrics().secondaryState==2 && std::isfinite(out),"ready path survives ID to FB transition");
    p.notifyInputDiscontinuity();
    p.process(&in,1,&out,1,1);
    check(out==0 && p.metrics().recoveryMs>0,"gap immediately mutes control and begins recovery");
    for(int n=0;n<16000;++n) p.process(&in,1,&out,1,1);
    check(p.metrics().secondaryState==4 && p.metrics().needsErrorMic==2 && out==0,
          "gap invalidates path and requires reidentification after recovery");
    trainProcessor(p);
    check(p.metrics().secondaryState==2,"fresh identification restores readiness after gap");
    p.setParam(anc::kGain,0.1f);
    p.process(&in,1,&out,1,1);
    check(p.metrics().secondaryState!=2,"gain edit invalidates calibration");
    p.prepare(48000,1);
    p.setMode(static_cast<int>(anc::Mode::FxLmsFeedback));
    for(int n=0;n<16000;++n) p.process(&in,1,&out,1,1);
    check(p.metrics().secondaryState!=2 && out==0,"stream restart cannot reuse old calibration");
    anc::ControlGuard guard;
    check(!guard.failure(2,0) && !guard.failure(3,1), "first two finite failures permit a bounded retry");
    check(guard.failure(2,10), "third failure at sliding 10-second boundary latches stop");
    check(guard.failure(2,100), "latched fault never expires automatically");
    guard.reidentify();
    check(!guard.latched && !guard.failure(2,20) && !guard.failure(2,31), "reidentification clears latch and old failures expire");
    check(!guard.failure(3,32) && guard.failure(2,33), "mixed finite failure reasons share the same budget");
    guard.reidentify();
    check(guard.failure(1,0), "one nonfinite event immediately latches stop");

    trainProcessor(p);
    p.setMode(static_cast<int>(anc::Mode::FxLmsFeedback));
    in=0.01f;
    for(int n=0;n<16000;++n) p.process(&in,1,&out,1,1);
    check(p.metrics().controlState==2, "FB readiness is reported as observation, not proven stable ANC");
    in=std::numeric_limits<float>::quiet_NaN();
    for(int n=0;n<4096;++n) p.process(&in,1,&out,1,1);
    auto fault=p.metrics();
    check(fault.controlState==3 && out==0 && fault.divergences==1 && fault.nonfiniteCount==1,
          "production processor immediately silences and latches a nonfinite failure");
    check(fault.faultReason==1 && fault.faultSeconds>0 && fault.faultMu>0 && fault.faultGain>0 && fault.secondaryState!=2,
          "failure snapshot and invalidated calibration are published");
    in=0.01f;
    p.requestReset();
    for(int n=0;n<16000;++n) p.process(&in,1,&out,1,1);
    check(p.metrics().controlState==3 && out==0 && p.metrics().divergences==1,
          "controller reset cannot bypass a latched fault or repeat failures");
    p.setMode(static_cast<int>(anc::Mode::FxLmsFeedforward));
    for(int n=0;n<16000;++n) p.process(&in,1,&out,1,1);
    check(p.metrics().controlState==3 && out==0, "switching FB to FF cannot bypass the fault");
    p.setMode(static_cast<int>(anc::Mode::SecPathId));
    p.process(&in,1,&out,1,1);
    check(p.metrics().controlState==0 && p.metrics().secondaryState!=2 && p.metrics().faultReason==1,
          "explicit reidentification clears stop but retains diagnostic history");
    p.setMode(static_cast<int>(anc::Mode::FxLmsFeedback));
    for(int n=0;n<16000;++n) p.process(&in,1,&out,1,1);
    check(p.metrics().controlState==1 && out==0, "early return to FB stays silent until fresh quality identification");

    p.setMode(static_cast<int>(anc::Mode::SecPathId));
    anc::History freshPlant(2048);
    for(int n=0;n<48000*8;++n) {
        in=0.2f*freshPlant.data()[959];
        p.process(&in,1,&out,1,1);
        freshPlant.push(out);
    }
    check(p.metrics().secondaryState==2 && p.metrics().faultReason==1,
          "fresh identification in the same stream restores readiness and preserves fault evidence");
    p.setMode(static_cast<int>(anc::Mode::FxLmsFeedback));
    in=0.01f;
    for(int n=0;n<16000;++n) p.process(&in,1,&out,1,1);
    check(p.metrics().controlState==2 && p.metrics().divergences==1,
          "explicit FB selection after successful reidentification resumes observation");

    trainProcessor(p);
    p.setMode(static_cast<int>(anc::Mode::FxLmsFeedforward));
    float pair[2];
    for(int n=0;n<96000 && p.metrics().controlState!=3;++n) {
        pair[0]=0.1f*std::sin(static_cast<float>(2*p0Pi*200*n/48000));
        pair[1]=10000.f*std::sin(static_cast<float>(2*p0Pi*200*n/48000));
        p.process(pair,2,&out,1,1);
    }
    fault=p.metrics();
    check(fault.controlState==3 && out==0 && fault.divergences==3 && fault.nonfiniteCount==0,
          "finite unstable FF is stopped after three failures, without indefinite reset retries");
    check(fault.outputLimitCount+fault.normLimitCount==3 && fault.faultReason>=2 && fault.faultNorm>0,
          "finite output and norm threshold failures retain distinct counters and snapshot");

}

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

static float noiseSample(unsigned& random) {
    random=1664525u*random+1013904223u;
    return (static_cast<int>(random>>16)-32768)/32768.f;
}

static float relativeDistance(const std::vector<float>& a, const std::vector<float>& b) {
    double diff=0, ref=0;
    for (size_t i=0; i<a.size(); ++i) { diff+=(a[i]-b[i])*(a[i]-b[i]); ref+=b[i]*b[i]; }
    return static_cast<float>(std::sqrt(diff/(ref+1e-30)));
}

// FxLms identification against a 4-sample, gain-0.2 plant at a 12 kHz decimated rate.
struct IdRig {
    anc::FxLms fx;
    anc::History plant{64};
    unsigned random=11;
    IdRig() { fx.configure(32,64,12000); }
    void step(float disturbance) {
        fx.identify(0.2f*plant.data()[4]+disturbance*noiseSample(random),0.05f);
        plant.push(fx.nextIdNoise(1.f));
    }
};

static void testReadinessHysteresis() {
    constexpr int rate=12000;
    {
        IdRig rig;
        for (int n=0; n<44000; ++n) rig.step(0.f);
        check(rig.fx.hasSecondaryPath() && !rig.fx.qualityFailing(),
              "burst test precondition: path verified before the burst");
        // 50 ms burst (speech, bump).
        bool alwaysReady=true, sawFailing=false, verifiedFrozen=true;
        std::vector<float> atFail;
        for (int n=0; n<rate/20; ++n) {
            rig.step(1.f);
            alwaysReady = alwaysReady && rig.fx.hasSecondaryPath();
            if (rig.fx.qualityFailing() && atFail.empty()) { atFail=rig.fx.verifiedPath(); sawFailing=true; }
            if (!atFail.empty()) verifiedFrozen = verifiedFrozen && rig.fx.verifiedPath()==atFail;
        }
        check(alwaysReady && sawFailing && 10*std::log10(rig.fx.idResidualRatio()) > -12.f,
              "50 ms burst degrades live residual but keeps verified readiness");
        check(verifiedFrozen && relativeDistance(rig.fx.secondaryPath(), atFail) > 0.01f,
              "burst-perturbed live model is never promoted over the verified one");
        for (int n=0; n<3*rate; ++n) rig.step(0.f);
        check(rig.fx.hasSecondaryPath() && !rig.fx.qualityFailing(), "quality recovers after burst");
    }
    {
        IdRig rig;
        for (int n=0; n<44000; ++n) rig.step(0.f);
        check(rig.fx.hasSecondaryPath(), "revoke test precondition: path verified before noise");
        int n=0;
        while (!rig.fx.qualityFailing() && n<rate) { rig.step(1.f); ++n; }
        check(rig.fx.qualityFailing(), "sustained noise is detected as failing quality");
        // First failing frame counted as 1 bad frame; revoke at 2 s * 12 kHz bad frames.
        for (int k=1; k<2*rate-1; ++k) rig.step(1.f);
        check(rig.fx.hasSecondaryPath(), "readiness held one frame before the 2 s revoke boundary");
        rig.step(1.f);
        check(!rig.fx.hasSecondaryPath(), "readiness revoked exactly at 2 s of continuous failure");
    }
}

// Real processor fixture: 20 ms acoustic loopback, identified to 'ready' in S-path ID.
struct SwitchRig {
    static constexpr int sid=static_cast<int>(anc::Mode::SecPathId), fb=static_cast<int>(anc::Mode::FxLmsFeedback);
    anc::AncProcessor p;
    anc::History plant{2048};
    unsigned random;
    float out=0;
    explicit SwitchRig(unsigned seed) : random(seed) {
        p.prepare(48000,1);
        p.setMode(sid);
        for (int n=0; n<48000*8; ++n) step(0.f);
    }
    void step(float disturbance) {
        const float in=0.2f*plant.data()[959]+disturbance*noiseSample(random);
        p.process(&in,1,&out,1,1);
        plant.push(out);
    }
    // Disturbance burst from 'ready' until quality starts failing (the UI still shows 2).
    bool dip(float disturbance) {
        int n=0;
        while (!p.adaptive().qualityFailing() && n<4800) { step(disturbance); ++n; }
        return p.adaptive().qualityFailing() && p.adaptive().hasSecondaryPath();
    }
    bool holding() { auto m=p.metrics(); return m.modeHolding==1 && m.activeMode==sid && m.controlState==0 && m.controlSeconds==0; }
};

// The UI reads 'ready' (2), then a short dip (e.g. the touch on the screen) makes quality fail
// before the audio thread handles the FB request. Native holds the request while S-path ID keeps
// running, and enters FB with the verified model as soon as quality passes again (within 1 s).
static void testSwitchHoldThenEnter() {
    SwitchRig r(5);
    check(r.p.metrics().secondaryState==2 && r.p.metrics().modeRejects==0, "hold test precondition: UI reads ready");
    check(r.dip(0.05f), "short dip makes quality fail after the UI read ready");
    const std::vector<float> verifiedAtRequest=r.p.adaptive().verifiedPath();
    const float idSeconds=r.p.metrics().identificationSeconds;
    const uint32_t seq=r.p.setMode(SwitchRig::fb);
    for (int n=0; n<480; ++n) r.step(0.05f);   // the dip lasts a little longer (10 ms)
    check(r.p.mode()==SwitchRig::fb && r.holding() && r.p.metrics().modeRejects==0 && r.p.metrics().secondaryState==6,
          "FB request during a quality dip is held: request kept, S-path ID continues, no reject");
    int k=0;
    bool heldClean=true;
    while (r.p.metrics().activeMode!=SwitchRig::fb && k<48000*2) {
        heldClean = heldClean && (r.p.adaptive().qualityFailing() ? r.holding() : true) &&
                    r.p.adaptive().verifiedPath()==verifiedAtRequest && r.p.metrics().modeRejects==0;
        r.step(0.f); ++k;
    }
    check(heldClean && r.p.metrics().identificationSeconds > idSeconds,
          "while held, identification keeps running and the verified model stays frozen");
    check(r.p.metrics().activeMode==SwitchRig::fb && 480 + k < 48000*anc::AncProcessor::kModeHoldSeconds &&
          r.p.metrics().modeRejects==0 && r.p.metrics().modeHolding==0 && r.p.metrics().modeRejectSeq==0,
          "held FB request enters as soon as quality recovers, within the hold time and without a reject");
    bool finite=true;
    for (int n=0; n<48000*2; ++n) { r.step(0.f); finite = finite && std::isfinite(r.out); }
    check(r.p.mode()==SwitchRig::fb && r.p.metrics().needsErrorMic==0 && r.p.metrics().controlSeconds > 1.5f && finite &&
          r.p.adaptive().secondaryPath()==verifiedAtRequest && seq>0,
          "FB entered after the hold controls with the verified model, not the perturbed live model");
}

// Quality keeps failing: the held request is rejected after kModeHoldSeconds (reason 1).
// A new press restarts the wait; a different request cancels the hold without a reject.
static void testSwitchHoldTimeout() {
    {
        SwitchRig r(7);
        check(r.dip(0.05f), "timeout test precondition: sustained disturbance makes quality fail");
        const uint32_t first=r.p.setMode(SwitchRig::fb);
        bool held=true;
        for (int n=0; n<48000*6/10; ++n) { r.step(0.05f); held = held && r.holding() && r.p.metrics().modeRejects==0; }
        const uint32_t second=r.p.setMode(SwitchRig::fb);   // pressed again while waiting
        int n=0;
        while (r.p.metrics().modeRejects==0 && n<48000*2) { r.step(0.05f); held = held && (r.p.metrics().modeRejects>0 || r.holding()); ++n; }
        check(held && second>first, "sustained failure keeps the request held without control until the timeout");
        check(r.p.metrics().modeRejects==1 && n >= 48000*anc::AncProcessor::kModeHoldSeconds - 2 &&
              n <= 48000*anc::AncProcessor::kModeHoldSeconds + 2,
              "a new press restarts the hold timer: reject comes 1 s after the latest press");
        check(r.p.metrics().modeRejectReason==1 && r.p.metrics().modeRejectSeq==static_cast<float>(second) &&
              r.p.mode()==SwitchRig::sid && r.p.metrics().activeMode==SwitchRig::sid && r.p.metrics().modeHolding==0 &&
              r.p.adaptive().hasSecondaryPath(),
              "hold timeout rejects with reason 1 for the latest request and reverts to S-path ID before the 2 s revoke");
    }
    {
        SwitchRig r(11);
        check(r.dip(0.05f), "cancel test precondition: quality fails");
        r.p.setMode(SwitchRig::fb);
        for (int n=0; n<4800; ++n) r.step(0.05f);
        check(r.holding(), "cancel test: FB request held");
        r.p.setMode(SwitchRig::sid);   // user picks S-path ID again while waiting
        for (int n=0; n<48000*15/10; ++n) r.step(0.05f);
        check(r.p.mode()==SwitchRig::sid && r.p.metrics().modeHolding==0 && r.p.metrics().modeRejects==0 &&
              r.p.metrics().activeMode==SwitchRig::sid,
              "a different request cancels the hold without a reject");
    }
}

namespace anc {
// Test-only access declared as a friend of AncProcessor (not defined in the app build).
struct AncProcessorTestAccess {
    static void setSeq(AncProcessor& p, uint32_t v) { p.requestSeq_.store(v); }
};
}  // namespace anc

static void testRequestSeqSkipsZero() {
    anc::AncProcessor p;
    p.prepare(48000,1);
    anc::AncProcessorTestAccess::setSeq(p, 0xFFFFFEu);
    const uint32_t last=p.setMode(static_cast<int>(anc::Mode::SecPathId));
    const uint32_t wrapped=p.setMode(static_cast<int>(anc::Mode::FxLmsFeedback));
    check(last==0xFFFFFFu && wrapped==1u && p.mode()==static_cast<int>(anc::Mode::FxLmsFeedback),
          "request sequence wraps from 2^24-1 to 1, never 0 (0 means no request)");
}

// Stale 'ready' FB request arriving after the 2 s revoke: the verified model is gone while
// the processor is still in S-path ID. Native must reject (reason 2) and keep identifying,
// instead of entering FB silently and stopping identification.
static void testSwitchAfterRevoke() {
    const int sid=static_cast<int>(anc::Mode::SecPathId), fb=static_cast<int>(anc::Mode::FxLmsFeedback);
    anc::AncProcessor p;
    p.prepare(48000,1);
    p.setMode(sid);
    anc::History plant(2048);
    unsigned random=9;
    float out=0;
    auto step=[&](float disturbance) {
        const float in=0.2f*plant.data()[959]+disturbance*noiseSample(random);
        p.process(&in,1,&out,1,1);
        plant.push(out);
    };
    for (int n=0; n<48000*8; ++n) step(0.f);
    check(p.metrics().secondaryState==2, "revoke switch test precondition: ready");
    int n=0;
    while (p.adaptive().hasSecondaryPath() && n<48000*4) { step(0.05f); ++n; }
    check(!p.adaptive().hasSecondaryPath() && n>48000*2-48 && p.mode()==sid,
          "sustained disturbance revokes the verified model after about 2 s in S-path ID");
    const float idSeconds=p.metrics().identificationSeconds;
    const uint32_t seq=p.setMode(fb);   // stale 'ready' request
    step(0.05f);
    check(p.mode()==sid && p.metrics().modeRejects==1 && p.metrics().modeRejectReason==2 &&
          p.metrics().modeRejectSeq==static_cast<float>(seq) && p.metrics().activeMode==sid,
          "FB request after revoke is rejected with reason 2 and reverts to S-path ID");
    bool emitted=false, neverControl=true;
    for (int k=0; k<4800; ++k) {
        step(0.05f);
        emitted = emitted || out!=0.f;
        neverControl = neverControl && p.mode()==sid && p.metrics().controlState==0 && p.metrics().controlSeconds==0;
    }
    check(emitted && neverControl && p.metrics().identificationSeconds > idSeconds,
          "after the revoke reject, identification keeps emitting probe noise and no control starts");
    for (int k=0; k<48000*8 && p.metrics().secondaryState!=2; ++k) step(0.f);
    check(p.metrics().secondaryState==2 && p.mode()==sid, "re-identification after revoke reaches ready");
    p.setMode(fb);
    for (int k=0; k<48000; ++k) step(0.f);
    check(p.mode()==fb && p.metrics().modeRejects==1 && p.metrics().needsErrorMic==0 &&
          p.metrics().modeRejectSeq==static_cast<float>(seq),
          "FB after re-identification is accepted without a new reject");
}

namespace anc {
// Test-only access declared as a friend of FxLms (not defined in the app build).
struct FxLmsTestAccess {
    static bool pending(const FxLms& f) { return f.hasCandidate_; }
    static std::vector<float>& candidate(FxLms& f) { return f.candidate_; }
};
}  // namespace anc

static void trainProcessor(anc::AncProcessor& p);

// The 0.25 s confirmation must judge the frozen candidate, not the adapting live model.
static void testCandidateOwnResidual() {
    IdRig rig;
    int n=0;
    while (!anc::FxLmsTestAccess::pending(rig.fx) && n<60000) { rig.step(0.f); ++n; }
    check(anc::FxLmsTestAccess::pending(rig.fx) && !rig.fx.hasSecondaryPath(),
          "candidate test precondition: first candidate pending, nothing verified yet");
    // Corrupt only the frozen copy: the live model still predicts well, the copy does not.
    auto& c=anc::FxLmsTestAccess::candidate(rig.fx);
    for (float& v : c) v*=0.3f;
    const std::vector<float> corrupted=c;
    bool liveAlwaysGood=true, promotedCorrupted=false, discarded=false;
    for (int k=0; k<3000+12; ++k) {   // the whole 0.25 s window at 12 kHz plus margin
        rig.step(0.f);
        liveAlwaysGood = liveAlwaysGood && 10*std::log10(rig.fx.idResidualRatio()) < -12.f;
        if (rig.fx.hasSecondaryPath() && rig.fx.verifiedPath()==corrupted) promotedCorrupted=true;
        if (anc::FxLmsTestAccess::candidate(rig.fx)!=corrupted) discarded=true;
    }
    check(liveAlwaysGood && !promotedCorrupted && discarded,
          "live model passing alone does not promote a candidate whose own residual fails");
    for (int k=0; k<12000 && !rig.fx.hasSecondaryPath(); ++k) rig.step(0.f);
    check(rig.fx.hasSecondaryPath() && relativeDistance(rig.fx.verifiedPath(), corrupted) > 0.5f &&
          relativeDistance(rig.fx.verifiedPath(), rig.fx.secondaryPath()) < 0.05f,
          "a fresh, well-predicting candidate is promoted afterwards");
}

// NaN/Inf and float overflow of the power terms invalidate the model; normal input re-identifies.
static void testNonFiniteRecovery() {
    const float bad[]={std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 1e20f};
    const char* names[]={"NaN error input invalidates verified model without poisoning power accumulators",
                         "Inf error input invalidates verified model without poisoning power accumulators",
                         "finite input whose power overflows float invalidates verified model"};
    for (int i=0; i<3; ++i) {
        IdRig rig;
        for (int n=0; n<44000; ++n) rig.step(0.f);
        const bool readyBefore=rig.fx.hasSecondaryPath();
        rig.fx.identify(bad[i],0.05f);
        check(readyBefore && !rig.fx.hasSecondaryPath() && rig.fx.nonFiniteResets()==1 &&
              std::isfinite(rig.fx.idResidualRatio()) && rig.fx.identificationSeconds()==0.f, names[i]);
        bool finiteModel=true;
        for (float v : rig.fx.secondaryPath()) finiteModel = finiteModel && std::isfinite(v);
        for (int n=0; n<60000; ++n) rig.step(0.f);
        check(finiteModel && rig.fx.hasSecondaryPath() && !rig.fx.qualityFailing() &&
              10*std::log10(rig.fx.idResidualRatio()) < -12.f && rig.fx.nonFiniteResets()==1,
              "normal input after a non-finite reset re-identifies to ready");
    }
    // Processor level: a NaN microphone sample must not stay in the anti-alias filter state.
    anc::AncProcessor p;
    trainProcessor(p);
    check(p.metrics().secondaryState==2, "processor NaN test precondition: ready");
    anc::History plant(2048);
    float out=0;
    const float nan=std::numeric_limits<float>::quiet_NaN();
    p.process(&nan,1,&out,1,1);
    plant.push(out);
    check(!p.adaptive().hasSecondaryPath() && std::isfinite(out), "processor NaN input invalidates the S-path and outputs finite silence");
    bool finite=true;
    for (int n=0; n<48000*8; ++n) {
        const float in=0.2f*plant.data()[959];
        p.process(&in,1,&out,1,1);
        plant.push(out);
        finite = finite && std::isfinite(out);
    }
    check(finite && p.metrics().secondaryState==2 && std::isfinite(p.metrics().idResidualDb),
          "processor re-identifies to ready after a NaN input sample");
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
    testReadinessHysteresis();
    testSwitchHoldThenEnter();
    testSwitchHoldTimeout();
    testRequestSeqSkipsZero();
    testSwitchAfterRevoke();
    testCandidateOwnResidual();
    testNonFiniteRecovery();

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
    const float rejectsBefore=p.metrics().modeRejects;
    p.setMode(static_cast<int>(anc::Mode::FxLmsFeedback));
    for(int n=0;n<16000;++n) p.process(&in,1,&out,1,1);
    check(p.mode()==static_cast<int>(anc::Mode::SecPathId) && p.metrics().controlState==0 &&
          p.metrics().modeRejects==rejectsBefore+1 && p.metrics().modeRejectReason==2,
          "early return to FB from S-path ID without a verified model is rejected and identification continues");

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

#include "AncProcessor.h"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

constexpr double pi = 3.14159265358979323846;
void check(bool ok, const char* name) {
    if (!ok) { std::cerr << "FAIL: " << name << '\n'; std::exit(1); }
    std::cout << "PASS: " << name << '\n';
}
void feed(anc::ToneMeasurement& meter, double hz, double refHz, double phase, double amplitude, double seconds) {
    for (int n = 0; n < static_cast<int>(48000 * seconds); ++n) {
        const double t = n / 48000.0;
        meter.process(static_cast<float>(amplitude * std::sin(2*pi*hz*t+phase)),
                      static_cast<float>(std::cos(2*pi*refHz*t)),
                      static_cast<float>(std::sin(2*pi*refHz*t)));
    }
}
void render(anc::AncProcessor& p, int start, int frames, double hz, double phase, bool complete = true) {
    std::vector<float> in(96), out(192);
    for (int offset = 0; offset < frames; offset += 96) {
        const int size = std::min(96, frames-offset);
        for (int j=0; j<size; ++j) in[j] = 0.05f * std::sin(2*pi*hz*(start+offset+j)/48000.0+phase);
        p.process(in.data(), 1, out.data(), 2, size, complete);
    }
}
void runP0Tests();
void runReadGuardTests();
int main() {
    anc::ToneMeasurement m;
    m.prepare(48000);
    feed(m, 100, 100, 2.9, 0.05, 4);
    check(m.status == 3 && std::fabs(m.phaseDeg-2.9*180/pi) < 1,
          "fixed 100 Hz phase is stable, including near wrap boundary");
    check(std::fabs(m.amplitudeDb - 20*std::log10(0.05)) < 0.2, "tone peak amplitude is preserved");
    m.reset();
    feed(m, 300, 300, -2.9, 0.05, 4);
    check(m.status == 3 && std::fabs(m.phaseDeg+2.9*180/pi) < 1, "fixed 300 Hz phase");
    m.reset();
    feed(m, 100.1, 100, 2.9, 0.05, 6);
    check(m.status == 2 && std::fabs(m.speedDegPerSecond-36) < 1,
          "0.1 Hz mismatch reads +36 deg/s across +/-180 wrap");
    m.reset();
    feed(m, 99.9, 100, 0, 0.05, 6);
    check(m.status == 2 && std::fabs(m.speedDegPerSecond+36) < 1, "negative drift sign");
    m.reset();
    feed(m, 100, 100, 0, 0.000001, 4);
    check(m.status == 1, "weak tone does not report stable phase");
    m.reset();
    feed(m, 1000, 100, 0, 0.05, 4);
    check(m.status == 1, "strong off-frequency input rejected");
    m.reset();
    check(m.status == 0 && m.speedDegPerSecond == 0, "reset invalidates old phase/drift");

    anc::AncProcessor p;
    p.prepare(48000, 1);
    p.setMode(static_cast<int>(anc::Mode::Tone));
    render(p, 0, 192000, 100, 0);
    check(p.metrics().phaseStatus == 3, "production processor publishes stable phase");
    p.notifyInputDiscontinuity();
    render(p, 192000, 96, 100, 0);
    check(p.metrics().phaseStatus == 0, "discard notification invalidates phase immediately");
    render(p, 192096, 144000, 100, 0);
    check(p.metrics().phaseStatus == 3, "phase recovers after continuous input");
    render(p, 336096, 96, 100, 0, false);
    check(p.metrics().phaseStatus == 0 && p.metrics().toneAmpDb <= -119,
          "incomplete zero-padded block is excluded from phase observation");
    p.prepare(48000, 1);
    p.setMode(static_cast<int>(anc::Mode::Tone));
    p.setParam(anc::kTonePhaseDeg, 90);
    render(p, 0, 192000, 100, pi/2);
    check(p.metrics().phaseStatus == 3 && std::fabs(p.metrics().tonePhaseDeg) < 1,
          "phase reference includes selected 90 degree output offset");
    p.setParam(anc::kToneHz, 300);
    render(p, 192000, 96, 300, pi/2);
    check(p.metrics().phaseStatus == 0, "frequency edit restarts settling");
    render(p, 192096, 144000, 300, pi/2);
    p.setParam(anc::kGain, 0.1f);
    render(p, 336096, 96, 300, pi/2);
    check(p.metrics().phaseStatus == 0, "gain edit restarts settling");

    anc::ClockDriftMeasurement clock;
    clock.observe(0, 1000000000, 0, 2000000000, 48000, 48000);
    check(!clock.valid, "clock estimate waits for baseline");
    clock.observe(240024, 6000000000, 240000, 7000000000, 48000, 48000);
    check(clock.valid && std::fabs(clock.ppm-100) < 0.01, "timestamp rates detect +100 ppm");
    clock.observe(1, 1, 1, 1, 48000, 48000);
    check(!clock.valid, "timestamp regression invalidates old estimate");
    clock.reset();
    clock.observe(0, 0, 0, 0, 44100, 48000);
    clock.observe(220500, 5000000000, 240000, 5000000000, 44100, 48000);
    check(clock.valid && std::fabs(clock.ppm) < 0.01, "different nominal rates normalized");
    runP0Tests();
    runReadGuardTests();
    std::cout << "All measurement tests passed.\n";
}

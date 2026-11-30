// Turbocharger and TurboSound on synthetic exhaust/throttle traces: spool lag, the wastegate's cap, the blow-off
// valve firing on a lift under boost (and not at light load), compressor surge without a blow-off valve, and the
// rendered audio (finite, bounded, no allocation). Writes demo WAVs to the directory given as the first argument.

#include "../../include/turbo_sound.h"
#include "../../include/turbocharger.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <new>
#include <string>
#include <vector>

static size_t g_allocations = 0;
void *operator new(size_t size) {
    ++g_allocations;
    if (void *p = std::malloc(size == 0 ? 1 : size)) return p;
    throw std::bad_alloc();
}
void *operator new[](size_t size) { return operator new(size); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, size_t) noexcept { std::free(p); }
void operator delete[](void *p, size_t) noexcept { std::free(p); }

namespace {

constexpr double kStep = 1.0 / 10000.0;  // simulation step
constexpr int kSubsteps = 8;             // fluid substeps per step

bool g_ok = true;
void check(bool condition, const char *what) {
    std::printf("  %-4s %s\n", condition ? "ok" : "FAIL", what);
    g_ok = g_ok && condition;
}

// A 3 L engine's exhaust at a given rpm and throttle opening: flow roughly proportional to both, hotter under load.
void feed(Turbocharger &t, double rpm, double opening) {
    const double flow = (0.03 + 0.97 * opening) * rpm / 6500.0 * 7.0;  // mol/s, ~7 at full load
    const double temperature = 450.0 + 650.0 * opening * std::min(rpm / 3000.0, 1.0);
    for (int i = 0; i < kSubsteps; ++i) t.addExhaust(flow * kStep / kSubsteps, temperature);
}

// Runs `seconds` at a fixed rpm and opening; returns the controls of every step.
std::vector<std::vector<double>> run(Turbocharger &t, double seconds, double rpm, double opening) {
    std::vector<std::vector<double>> out;
    const int steps = static_cast<int>(seconds / kStep);
    for (int i = 0; i < steps; ++i) {
        feed(t, rpm, opening);
        t.process(kStep, opening);
        std::vector<double> c(Turbocharger::ControlCount);
        t.getControls(c.data());
        out.push_back(c);
    }
    return out;
}

Turbocharger::Parameters defaults() {
    Turbocharger::Parameters p;
    p.spoolFlow = 2.5;  // mol/s
    p.spoolTime = 0.8;
    p.maxBoost = units::pressure(0.8, units::bar);
    return p;
}

bool writeWav(const std::string &path, const std::vector<float> &s) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    auto w32 = [&](uint32_t v) { f.write(reinterpret_cast<const char *>(&v), 4); };
    auto w16 = [&](uint16_t v) { f.write(reinterpret_cast<const char *>(&v), 2); };
    const auto bytes = static_cast<uint32_t>(s.size() * 2);
    f.write("RIFF", 4); w32(36 + bytes); f.write("WAVE", 4);
    f.write("fmt ", 4); w32(16); w16(1); w16(1); w32(44100); w32(88200); w16(2); w16(16);
    f.write("data", 4); w32(bytes);
    for (float x : s) {
        const auto v = static_cast<int16_t>(std::lround(std::clamp(x, -1.0f, 1.0f) * 32000.0f));
        f.write(reinterpret_cast<const char *>(&v), 2);
    }
    return static_cast<bool>(f);
}

// A pull, a lift (blow-off or surge), a second pull and a coast; controls resampled to 44.1 kHz and rendered.
bool renderDemo(bool blowOffValve, const std::string &path, size_t *allocations, float *peak, bool *finite) {
    Turbocharger::Parameters p = defaults();
    p.blowOffValve = blowOffValve;
    Turbocharger t;
    t.initialize(p);
    TurboSound sound;
    sound.initialize(p.whineFrequency, 44100.0, 7);

    struct Phase { double seconds, rpm0, rpm1, opening; };
    const Phase phases[] = {{1.0, 900, 900, 0.0}, {4.0, 2500, 6500, 1.0}, {2.0, 6000, 3500, 0.0},
                            {3.0, 3500, 5500, 1.0}, {2.0, 4000, 2000, 0.0}};
    std::vector<float> audio;
    audio.reserve(static_cast<size_t>(13.0 * 44100));
    float controls[Turbocharger::ControlCount];
    double c[Turbocharger::ControlCount];
    double audioClock = 0;
    *allocations = 0;
    *peak = 0;
    *finite = true;
    for (const Phase &ph : phases) {
        const int steps = static_cast<int>(ph.seconds / kStep);
        for (int i = 0; i < steps; ++i) {
            const double rpm = ph.rpm0 + (ph.rpm1 - ph.rpm0) * i / steps;
            feed(t, rpm, ph.opening);
            t.process(kStep, ph.opening);
            t.getControls(c);
            for (int k = 0; k < Turbocharger::ControlCount; ++k) controls[k] = static_cast<float>(c[k]);
            audioClock += kStep * 44100.0;
            const size_t before = g_allocations;
            while (audioClock >= 1.0) {
                const float y = sound.render(controls);
                *finite = *finite && std::isfinite(y);
                *peak = std::max(*peak, std::fabs(y));
                audio.push_back(y);
                audioClock -= 1.0;
            }
            *allocations += g_allocations - before;
        }
    }
    return writeWav(path, audio);
}

}  // namespace

int main(int argc, char **argv) {
    const std::string outDir = argc > 1 ? argv[1] : ".";
    std::printf("Turbocharger model\n");

    {  // spool: lag, then monotonic rise to a steady state (wastegate out of the way)
        Turbocharger::Parameters p = defaults();
        p.maxBoost = units::pressure(5.0, units::bar);
        Turbocharger t;
        t.initialize(p);
        run(t, 1.0, 2500, 0.1);
        const double light = t.getShaftFraction();
        const auto pull = run(t, 4.0, 4500, 1.0);
        const double after100ms = pull[1000][Turbocharger::ShaftSpeed];
        const double final = t.getShaftFraction();
        bool monotonic = true;
        for (size_t i = 1; i < pull.size(); ++i) {
            monotonic = monotonic && pull[i][Turbocharger::ShaftSpeed] >= pull[i - 1][Turbocharger::ShaftSpeed] - 1e-9;
        }
        std::printf("  shaft: light load %.2f, 0.1 s into a full-load pull %.2f, after 4 s %.2f\n", light,
            after100ms, final);
        check(light < 0.35, "light load keeps the shaft slow");
        check(after100ms < light + 0.5 * (final - light), "the shaft lags the load (under half way after 0.1 s)");
        check(monotonic, "the shaft speeds up monotonically under constant load");
        check(final > 0.6, "full load spools the shaft");
    }
    {  // wastegate caps boost
        Turbocharger::Parameters p = defaults();
        p.maxBoost = units::pressure(0.5, units::bar);
        Turbocharger capped;
        capped.initialize(p);
        run(capped, 6.0, 6500, 1.0);
        p.maxBoost = units::pressure(5.0, units::bar);
        Turbocharger free;
        free.initialize(p);
        run(free, 6.0, 6500, 1.0);
        const double cap = capped.getBoost() / units::pressure(1.0, units::bar);
        const double uncapped = free.getBoost() / units::pressure(1.0, units::bar);
        std::printf("  boost at 6500 rpm, full load: set point 0.5 bar -> %.2f bar (wastegate %.2f); "
            "unrestricted %.2f bar\n", cap, capped.getWastegate(), uncapped);
        check(std::fabs(cap - 0.5) < 0.06, "the wastegate holds boost at its set point");
        check(capped.getWastegate() > 0.05, "the wastegate is open at the set point");
        check(uncapped > cap + 0.2, "without the cap boost goes higher");
    }
    {  // blow-off on a lift under boost, not at light load; surge without a blow-off valve
        Turbocharger t;
        t.initialize(defaults());
        run(t, 4.0, 6000, 1.0);
        const auto lift = run(t, 0.5, 6000, 0.0);
        double blowOff = 0, flutter = 0;
        for (const auto &c : lift) {
            blowOff = std::max(blowOff, c[Turbocharger::BlowOff]);
            flutter = std::max(flutter, c[Turbocharger::Flutter]);
        }
        std::printf("  lift from full boost: blow-off %.2f, flutter %.2f\n", blowOff, flutter);
        check(blowOff > 0.5 && flutter == 0, "the blow-off valve fires on a lift under boost");

        Turbocharger light;
        light.initialize(defaults());
        run(light, 4.0, 1500, 0.25);
        const double lightBoost = light.getBoost() / units::pressure(1.0, units::bar);
        const auto liftLight = run(light, 0.5, 1500, 0.0);
        double blowOffLight = 0;
        for (const auto &c : liftLight) blowOffLight = std::max(blowOffLight, c[Turbocharger::BlowOff]);
        std::printf("  lift at light load (%.2f bar before the lift): blow-off %.2f\n", lightBoost, blowOffLight);
        check(blowOffLight == 0, "no blow-off without boost to vent");

        Turbocharger::Parameters p = defaults();
        p.blowOffValve = false;
        Turbocharger surge;
        surge.initialize(p);
        run(surge, 4.0, 6000, 1.0);
        const auto surgeLift = run(surge, 0.5, 6000, 0.0);
        double surgeFlutter = 0, surgeBlowOff = 0;
        for (const auto &c : surgeLift) {
            surgeFlutter = std::max(surgeFlutter, c[Turbocharger::Flutter]);
            surgeBlowOff = std::max(surgeBlowOff, c[Turbocharger::BlowOff]);
        }
        std::printf("  lift without a blow-off valve: flutter %.2f, blow-off %.2f\n", surgeFlutter, surgeBlowOff);
        check(surgeFlutter > 0.5 && surgeBlowOff == 0, "without a blow-off valve the compressor surges instead");
    }

    std::printf("TurboSound\n");
    for (bool bov : {true, false}) {
        size_t allocations;
        float peak;
        bool finite;
        const std::string path = outDir + (bov ? "/turbo_blow_off.wav" : "/turbo_flutter.wav");
        const bool written = renderDemo(bov, path, &allocations, &peak, &finite);
        std::printf("  %s: peak %.2f, allocations while rendering %zu\n", path.c_str(), double(peak), allocations);
        check(written, "demo written");
        check(finite && peak < 2.0f, "output finite and bounded");
        check(allocations == 0, "render() does not allocate");
    }

    std::printf("\n%s\n", g_ok ? "PASS" : "FAIL");
    return g_ok ? 0 : 1;
}

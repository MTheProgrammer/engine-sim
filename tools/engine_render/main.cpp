// Headless renderer: an engine script through the simulator and synthesizer, to a WAV file.
//
//   engine_render <engine.mr> <out.wav> [--scenario pull|idle|diesel|free] [--seed N] [--report S]
//                 [--volume V] [--leveling V] [--muffling V] [--block V] [--mechanical V] [--timing V] [--intake V]
//                 [--pipe V] [--sources PREFIX] [--gas-steps N]
//
// --sources also writes PREFIX_exhaust.wav, PREFIX_intake.wav and PREFIX_engine.wav (Synthesizer::AudioSources).
// --gas-steps sets the steps of the gas flow in each simulation step (8 by default; fewer cost less).
// The options from --volume to --pipe override the script's sound settings (Synthesizer::AudioParameters).
//
// <engine.mr> is a script with a `main` node (set_engine / set_vehicle / set_transmission), as a path relative to
// assets/ or absolute. The dynamometer holds the crank at each moment's rpm (hold mode) while the throttle follows the
// scenario, which is how an embedding host drives the simulator. The free scenario lets the engine run on its own
// instead (no dynamometer, transmission in neutral): it is cranked by the starter, idles, revs up to wherever its
// governor or limiter holds it, and drops back to idle. Audio is rendered on this thread after every frame,
// so the output is deterministic for a given build and seed. The run itself is headless_run.cpp.

#include "headless_run.h"

#include "../common/wav.h"
#include "piston_engine_simulator.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

int main(int argc, char **argv) {
    const char *usage = "usage: %s <engine.mr> <out.wav> [--scenario pull|idle|diesel|free] [--seed N] [--report S]\n"
        "    [--volume V] [--leveling V] [--muffling V] [--block V] [--mechanical V] [--timing V] [--intake V]\n"
        "    [--pipe V] [--sources PREFIX] [--gas-steps N]\n";
    if (argc < 3) {
        std::fprintf(stderr, usage, argv[0]);
        return 2;
    }
    const std::string script = argv[1], outPath = argv[2];
    std::string scenarioName = "pull", sourcesPrefix;
    unsigned seed = 1;
    int gasSteps = 0;  // 0: as it is
    double reportInterval = 1.0;
    using Audio = Synthesizer::AudioParameters;
    const struct { const char *name; float Audio::*parameter; } audioOptions[] = {
        {"--volume", &Audio::volume}, {"--leveling", &Audio::leveling}, {"--muffling", &Audio::turboMuffling},
        {"--block", &Audio::blockVolume}, {"--mechanical", &Audio::mechanicalVolume},
        {"--timing", &Audio::timingVolume}, {"--intake", &Audio::intakeVolume}, {"--pipe", &Audio::pipeVolume},
    };
    std::vector<std::pair<float Audio::*, float>> overrides;
    for (int i = 3; i + 1 < argc; i += 2) {
        if (std::strcmp(argv[i], "--scenario") == 0) scenarioName = argv[i + 1];
        else if (std::strcmp(argv[i], "--sources") == 0) sourcesPrefix = argv[i + 1];
        else if (std::strcmp(argv[i], "--seed") == 0) seed = static_cast<unsigned>(std::atoi(argv[i + 1]));
        else if (std::strcmp(argv[i], "--gas-steps") == 0) gasSteps = std::atoi(argv[i + 1]);
        else if (std::strcmp(argv[i], "--report") == 0) reportInterval = std::atof(argv[i + 1]);
        else {
            const auto option = std::find_if(std::begin(audioOptions), std::end(audioOptions),
                [&](const auto &o) { return std::strcmp(argv[i], o.name) == 0; });
            if (option == std::end(audioOptions)) {
                std::fprintf(stderr, usage, argv[0]);
                return 2;
            }
            overrides.push_back({option->parameter, static_cast<float>(std::atof(argv[i + 1]))});
        }
    }
    const std::vector<headless::Key> keys = headless::scenario(scenarioName);
    if (keys.empty()) {
        std::fprintf(stderr, "unknown scenario %s\n", scenarioName.c_str());
        return 2;
    }

    headless::Run run;
    std::string error;
    if (!run.load(script, ENGINE_SIM_ES_DIR, ENGINE_SIM_ASSETS_DIR, seed, &error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    Engine *engine = run.engine();
    Simulator *sim = run.simulator();
    if (gasSteps > 0) static_cast<PistonEngineSimulator *>(sim)->setFluidSimulationSteps(gasSteps);
    Audio audio = sim->synthesizer().getAudioParameters();
    for (const auto &[parameter, value] : overrides) audio.*parameter = value;
    sim->synthesizer().setAudioParameters(audio);

    std::printf("%s, scenario %s, %.0f s, simulation %.0f Hz\n", script.c_str(), scenarioName.c_str(),
        keys.back().time, engine->getSimulationFrequency());
    std::printf("   t s   throttle   target rpm        rpm   manifold kPa     afr   torque Nm%s\n",
        engine->getTurbochargerCount() > 0 ? "   turbo 0: boost kPa  shaft  exhaust mol/s     K   turbine kPa  wastegate" : "");
    double nextReport = 0, simulated = 0;
    const auto wall0 = std::chrono::steady_clock::now();
    run.play(keys, [&](double t, const headless::Key &k) {
        simulated = t;
        if (t < nextReport) return;
        std::printf("%6.1f   %8.2f   %10.0f   %8.0f   %12.1f   %5.1f   %9.0f", t, k.throttle, k.rpm < 0 ? 0.0 : k.rpm,
            engine->getRpm(), engine->getManifoldPressure() / 1000.0, engine->getIntakeAfr(),
            k.rpm >= 0 ? sim->getFilteredDynoTorque() : 0.0);
        if (engine->getTurbochargerCount() > 0) {
            const Turbocharger *turbo = engine->getTurbocharger(0);
            std::printf("              %8.1f   %4.2f       %8.2f  %5.0f      %8.1f       %4.2f", turbo->getBoost() / 1000.0,
                turbo->getShaftFraction(), turbo->getExhaustFlow(), turbo->getExhaustTemperature(),
                turbo->getTurbinePressure() / 1000.0, turbo->getWastegate());
        }
        std::printf("\n");
        nextReport += reportInterval;
    });
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - wall0).count();

    const std::vector<int16_t> &out = run.audio();
    int peak = 0;
    size_t clipped = 0;
    for (int16_t s : out) {
        peak = std::max(peak, std::abs(int(s)));
        if (s == INT16_MAX || s == INT16_MIN) ++clipped;
    }
    if (!wav::write(outPath, out, headless::AudioSampleRate)) {
        std::fprintf(stderr, "cannot write %s\n", outPath.c_str());
        return 1;
    }
    if (!sourcesPrefix.empty()) {
        const std::pair<const char *, const std::vector<int16_t> *> sources[] = {
            {"_exhaust.wav", &run.exhaustAudio()}, {"_intake.wav", &run.intakeAudio()}, {"_engine.wav", &run.engineAudio()},
        };
        for (const auto &[suffix, samples] : sources) {
            if (!wav::write(sourcesPrefix + suffix, *samples, headless::AudioSampleRate)) {
                std::fprintf(stderr, "cannot write %s%s\n", sourcesPrefix.c_str(), suffix);
                return 1;
            }
        }
    }
    std::printf("wrote %s: %.2f s of audio, peak %d, clipped samples %zu; %.2f s simulated in %.2f s (%.1f x real "
        "time)\n", outPath.c_str(), double(out.size()) / headless::AudioSampleRate, peak, clipped, simulated, wall,
        simulated / wall);
    return 0;
}

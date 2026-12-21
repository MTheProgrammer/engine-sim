// Headless renderer: an engine script through the simulator and synthesizer, to a WAV file.
//
//   engine_render <engine.mr> <out.wav> [--scenario pull|idle|diesel|free] [--seed N] [--report S]
//
// <engine.mr> is a script with a `main` node (set_engine / set_vehicle / set_transmission), as a path relative to
// assets/ or absolute. The dynamometer holds the crank at each moment's rpm (hold mode) while the throttle follows the
// scenario, which is how an embedding host drives the simulator. The free scenario lets the engine run on its own
// instead (no dynamometer, transmission in neutral): it is cranked by the starter, idles, revs up to wherever its
// governor or limiter holds it, and drops back to idle. Audio is rendered on this thread after every frame,
// so the output is deterministic for a given build and seed.

#include "compiler.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

struct Key {
    double time;      // s of simulated time
    double throttle;  // 0..1
    double rpm;       // dyno hold speed; Free / Crank: no dynamometer (Crank: starter on)
};

constexpr double Free = -1, Crank = -2;

// Linear between keys; a throttle step is two keys at the same time.
std::vector<Key> scenario(const std::string &name) {
    if (name == "idle") return {{0, 0, 850}, {6, 0, 850}};
    if (name == "diesel") {
        // A pull through a diesel's (lower) rev range, held by the dynamometer.
        return {
            {0.0, 0.0, 750},   {2.0, 0.0, 750},   {2.0, 1.0, 1000}, {9.0, 1.0, 4500}, {9.0, 0.0, 3000},
            {10.0, 0.0, 1800}, {10.0, 0.5, 1800}, {12.0, 0.5, 1800}, {12.0, 0.0, 1800}, {14.0, 0.0, 750},
        };
    }
    if (name == "free") {
        return {
            {0.0, 0.0, Crank}, {1.5, 0.0, Crank}, {1.5, 0.0, Free}, {5.0, 0.0, Free}, {5.0, 1.0, Free},
            {9.0, 1.0, Free},  {9.0, 0.3, Free},  {11.0, 0.3, Free}, {11.0, 0.0, Free}, {15.0, 0.0, Free},
        };
    }
    // pull: idle, tip-in, a wide-open pull through the rev range, a lift-off, a second pull from mid-range,
    // a part-throttle cruise, and a coast down.
    return {
        {0.0, 0.0, 850},  {2.0, 0.0, 850},  {2.0, 0.3, 850},  {3.0, 0.3, 2000}, {3.0, 1.0, 2000},
        {8.0, 1.0, 6500}, {8.0, 0.0, 6500}, {10.0, 0.0, 3500}, {10.0, 1.0, 3500}, {13.0, 1.0, 5500},
        {13.0, 0.08, 5500}, {14.0, 0.08, 3000}, {16.0, 0.08, 3000}, {16.0, 0.0, 3000}, {18.0, 0.0, 1200},
    };
}

Key sample(const std::vector<Key> &keys, double t) {
    if (t <= keys.front().time) return keys.front();
    for (size_t i = 1; i < keys.size(); ++i) {
        if (t < keys[i].time) {
            const Key &a = keys[i - 1], &b = keys[i];
            const double f = (t - a.time) / (b.time - a.time);
            if (a.rpm < 0 || b.rpm < 0) return {t, a.throttle + (b.throttle - a.throttle) * f, a.rpm};
            return {t, a.throttle + (b.throttle - a.throttle) * f, a.rpm + (b.rpm - a.rpm) * f};
        }
    }
    return keys.back();
}

// PCM16 .wav, first channel.
bool readWav(const std::string &path, std::vector<int16_t> *out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::vector<unsigned char> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) != 0 || std::memcmp(d.data() + 8, "WAVE", 4) != 0) {
        return false;
    }
    auto u16 = [&](size_t o) { return static_cast<unsigned>(d[o] | d[o + 1] << 8); };
    auto u32 = [&](size_t o) { return u16(o) | u16(o + 2) << 16; };
    unsigned channels = 0, bits = 0;
    for (size_t o = 12; o + 8 <= d.size();) {
        const size_t size = u32(o + 4);
        if (std::memcmp(&d[o], "fmt ", 4) == 0) {
            channels = u16(o + 10);
            bits = u16(o + 22);
        }
        else if (std::memcmp(&d[o], "data", 4) == 0) {
            if (channels == 0 || bits != 16) return false;
            const size_t frames = std::min(size, d.size() - o - 8) / (2 * channels);
            out->resize(frames);
            for (size_t i = 0; i < frames; ++i) {
                (*out)[i] = static_cast<int16_t>(u16(o + 8 + i * 2 * channels));
            }
            return true;
        }
        o += 8 + size + (size & 1);
    }
    return false;
}

bool writeWav(const std::string &path, const std::vector<int16_t> &s, int rate) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    auto w32 = [&](uint32_t v) { f.write(reinterpret_cast<const char *>(&v), 4); };
    auto w16 = [&](uint16_t v) { f.write(reinterpret_cast<const char *>(&v), 2); };
    const auto bytes = static_cast<uint32_t>(s.size() * 2);
    f.write("RIFF", 4); w32(36 + bytes); f.write("WAVE", 4);
    f.write("fmt ", 4); w32(16); w16(1); w16(1); w32(static_cast<uint32_t>(rate));
    w32(static_cast<uint32_t>(rate * 2)); w16(2); w16(16);
    f.write("data", 4); w32(bytes);
    f.write(reinterpret_cast<const char *>(s.data()), bytes);
    return static_cast<bool>(f);
}

}  // namespace

int main(int argc, char **argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <engine.mr> <out.wav> [--scenario pull|idle|diesel|free] [--seed N] [--report S]\n", argv[0]);
        return 2;
    }
    const std::string script = argv[1], outPath = argv[2];
    std::string scenarioName = "pull";
    unsigned seed = 1;
    double reportInterval = 1.0;
    for (int i = 3; i + 1 < argc; i += 2) {
        if (std::strcmp(argv[i], "--scenario") == 0) scenarioName = argv[i + 1];
        else if (std::strcmp(argv[i], "--seed") == 0) seed = static_cast<unsigned>(std::atoi(argv[i + 1]));
        else if (std::strcmp(argv[i], "--report") == 0) reportInterval = std::atof(argv[i + 1]);
    }

    // A main script that imports the engine and runs its `main` node.
    namespace fs = std::filesystem;
    const fs::path work = fs::temp_directory_path() / ("engine_render_" + std::to_string(seed) + "_"
        + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(work);
    const fs::path mainPath = work / "main.mr";
    {
        std::ofstream m(mainPath);
        m << "import \"engine_sim.mr\"\nimport \"" << script << "\"\n\nmain()\n";
    }

    es_script::Compiler compiler;
    compiler.initialize();
    compiler.addSearchPath(std::string(ENGINE_SIM_ES_DIR) + "/");
    compiler.addSearchPath(std::string(ENGINE_SIM_ASSETS_DIR) + "/");
    compiler.setErrorLogPath((work / "error_log.log").string());
    if (!compiler.compile(mainPath.string().c_str())) {
        std::fprintf(stderr, "compile failed, see %s\n", (work / "error_log.log").string().c_str());
        return 1;
    }
    const es_script::Compiler::Output output = compiler.execute();
    compiler.destroy();
    if (output.engine == nullptr || output.vehicle == nullptr || output.transmission == nullptr) {
        std::fprintf(stderr, "the script must set an engine, a vehicle and a transmission (its main node)\n");
        return 1;
    }
    Engine *engine = output.engine;

    Simulator *sim = engine->createSimulator(output.vehicle, output.transmission);
    sim->setSimulationFrequency(static_cast<int>(engine->getSimulationFrequency()));
    Synthesizer &synth = sim->synthesizer();
    engine->setRandomSeed(seed);
    synth.setNoiseSeed(seed);
    Synthesizer::AudioParameters audio = synth.getAudioParameters();
    audio.inputSampleNoise = static_cast<float>(engine->getInitialJitter());
    audio.airNoise = static_cast<float>(engine->getInitialNoise());
    audio.dF_F_mix = static_cast<float>(engine->getInitialHighFrequencyGain());
    synth.setAudioParameters(audio);
    for (int i = 0; i < engine->getExhaustSystemCount(); ++i) {
        ImpulseResponse *ir = engine->getExhaustSystem(i)->getImpulseResponse();
        std::vector<int16_t> samples;
        if (!readWav(ir->getFilename(), &samples)) {
            std::fprintf(stderr, "cannot read impulse response %s\n", ir->getFilename().c_str());
            return 1;
        }
        synth.initializeImpulseResponse(samples.data(), static_cast<unsigned>(samples.size()),
            static_cast<float>(ir->getVolume()), i);
    }

    // Start the crank turning the way the starter turns it (negative). The dynamometer holds whichever direction the
    // crank already spins; from a standstill it would drive the engine backwards, running the cycle in reverse
    // (exhaust gas pumped out through the intake).
    for (int i = 0; i < engine->getCrankshaftCount(); ++i) {
        engine->getCrankshaft(i)->m_body.v_theta = -engine->getStarterSpeed();
    }
    engine->getIgnitionModule()->m_enabled = true;
    sim->m_dyno.m_enabled = true;
    sim->m_dyno.m_hold = true;

    const std::vector<Key> keys = scenario(scenarioName);
    const double duration = keys.back().time;
    const double frame = 1.0 / 60.0;
    std::vector<int16_t> out;
    std::vector<int16_t> block(4096);
    double t = 0, nextReport = 0;
    const auto wall0 = std::chrono::steady_clock::now();
    std::printf("%s, scenario %s, %.0f s, simulation %.0f Hz\n", script.c_str(), scenarioName.c_str(), duration,
        engine->getSimulationFrequency());
    std::printf("   t s   throttle   target rpm        rpm   manifold kPa     afr   torque Nm%s\n",
        engine->getTurbochargerCount() > 0 ? "   turbo 0: boost kPa  shaft  exhaust mol/s     K" : "");
    while (t < duration) {
        const Key k = sample(keys, t);
        engine->setSpeedControl(k.throttle);
        sim->m_dyno.m_enabled = k.rpm >= 0;
        sim->m_starterMotor.m_enabled = k.rpm == Crank;
        if (k.rpm >= 0) sim->m_dyno.m_rotationSpeed = k.rpm * 2 * M_PI / 60.0;

        sim->startFrame(frame);
        const int steps = sim->getFrameIterationCount();
        while (sim->simulateStep()) {}
        t += steps / static_cast<double>(engine->getSimulationFrequency());

        // Render everything this frame wrote, handing the consumed input back each time (what the audio thread
        // does). renderAudio() blocks until there is input, so it is only called while some is waiting.
        sim->endFrame();
        while (synth.m_inputChannels[0].data.size() > 0) {
            synth.renderAudio();
            sim->endFrame();
            int n;
            while ((n = sim->readAudioOutput(static_cast<int>(block.size()), block.data())) > 0) {
                out.insert(out.end(), block.begin(), block.begin() + n);
                if (n < static_cast<int>(block.size())) break;
            }
        }

        if (t >= nextReport) {
            std::printf("%6.1f   %8.2f   %10.0f   %8.0f   %12.1f   %5.1f   %9.0f", t, k.throttle, k.rpm < 0 ? 0.0 : k.rpm,
                engine->getRpm(), engine->getManifoldPressure() / 1000.0, engine->getIntakeAfr(),
                k.rpm >= 0 ? sim->getFilteredDynoTorque() : 0.0);
            if (engine->getTurbochargerCount() > 0) {
                const Turbocharger *turbo = engine->getTurbocharger(0);
                std::printf("              %8.1f   %4.2f       %8.2f  %5.0f", turbo->getBoost() / 1000.0,
                    turbo->getShaftFraction(), turbo->getExhaustFlow(), turbo->getExhaustTemperature());
            }
            std::printf("\n");
            nextReport += reportInterval;
        }
    }
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - wall0).count();

    int16_t peak = 0;
    size_t clipped = 0;
    for (int16_t s : out) {
        peak = std::max<int16_t>(peak, static_cast<int16_t>(std::abs(int(s))));
        if (s == INT16_MAX || s == INT16_MIN) ++clipped;
    }
    if (!writeWav(outPath, out, 44100)) {
        std::fprintf(stderr, "cannot write %s\n", outPath.c_str());
        return 1;
    }
    std::printf("wrote %s: %.2f s of audio, peak %d, clipped samples %zu; %.2f s simulated in %.2f s (%.1f x real "
        "time)\n", outPath.c_str(), double(out.size()) / 44100.0, int(peak), clipped, t, wall, t / wall);

    sim->destroy();
    fs::remove_all(work);
    return 0;
}

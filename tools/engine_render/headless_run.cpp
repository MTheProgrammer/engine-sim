#include "headless_run.h"

#include "compiler.h"

#include "../common/wav.h"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <random>
#include <fstream>

namespace headless {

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
        // On its own (no dynamometer, neutral): cranked by the starter, idling, revved up to wherever its governor
        // or limiter holds it, and back to idle.
        return {
            {0.0, 0.0, Crank}, {1.5, 0.0, Crank}, {1.5, 0.0, Free}, {5.0, 0.0, Free}, {5.0, 1.0, Free},
            {9.0, 1.0, Free},  {9.0, 0.3, Free},  {11.0, 0.3, Free}, {11.0, 0.0, Free}, {15.0, 0.0, Free},
        };
    }
    if (name == "pull") {
        // Idle, tip-in, a wide-open pull through the rev range, a lift-off, a second pull from mid-range, a
        // part-throttle cruise, and a coast down.
        return {
            {0.0, 0.0, 850},  {2.0, 0.0, 850},  {2.0, 0.3, 850},  {3.0, 0.3, 2000}, {3.0, 1.0, 2000},
            {8.0, 1.0, 6500}, {8.0, 0.0, 6500}, {10.0, 0.0, 3500}, {10.0, 1.0, 3500}, {13.0, 1.0, 5500},
            {13.0, 0.08, 5500}, {14.0, 0.08, 3000}, {16.0, 0.08, 3000}, {16.0, 0.0, 3000}, {18.0, 0.0, 1200},
        };
    }
    return {};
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

Run::Run() = default;

Run::~Run() {
    unload();
}

void Run::unload() {
    if (m_simulator != nullptr) {
        m_simulator->releaseSimulation();
        delete m_simulator;
    }
    delete m_vehicle;
    delete m_transmission;
    if (m_engine != nullptr) {
        m_engine->destroy();
        delete m_engine;
    }
    m_simulator = nullptr;
    m_vehicle = nullptr;
    m_transmission = nullptr;
    m_engine = nullptr;
    for (std::vector<int16_t> *audio : { &m_audio, &m_exhaustAudio, &m_intakeAudio, &m_engineAudio }) audio->clear();
}

bool Run::load(const std::string &script, const std::string &esDir, const std::string &assetsDir, unsigned seed,
    std::string *error)
{
    unload();

    // A main script that imports the engine and runs its `main` node.
    namespace fs = std::filesystem;
    // A folder of its own: runs started together (parallel tests) must not write each other's script.
    std::random_device random;
    fs::path work;
    do {
        work = fs::temp_directory_path() / ("engine_sim_headless_" + std::to_string(random()) + std::to_string(random()));
    } while (!fs::create_directory(work));
    const fs::path mainPath = work / "main.mr", logPath = work / "error_log.log";
    {
        std::ofstream m(mainPath);
        m << "import \"engine_sim.mr\"\nimport \"" << script << "\"\n\nmain()\n";
    }

    es_script::Compiler compiler;
    compiler.initialize();
    compiler.addSearchPath(esDir + "/");
    compiler.addSearchPath(assetsDir + "/");
    compiler.setErrorLogPath(logPath.string());
    const bool compiled = compiler.compile(mainPath.string().c_str());
    es_script::Compiler::Output output;
    if (compiled) output = compiler.execute();
    compiler.destroy();
    if (!compiled) {
        {
            std::ifstream log(logPath);  // closed before its folder is removed: Windows does not delete open files
            *error = "compile failed:\n"
                + std::string((std::istreambuf_iterator<char>(log)), std::istreambuf_iterator<char>());
        }
        fs::remove_all(work);
        return false;
    }
    fs::remove_all(work);

    m_engine = output.engine;
    m_vehicle = output.vehicle;
    m_transmission = output.transmission;
    if (m_engine == nullptr || m_vehicle == nullptr || m_transmission == nullptr) {
        *error = "the script must set an engine, a vehicle and a transmission (its main node)";
        // Without all three there is no simulator to load them into; what was made is left to the process's end.
        m_engine = nullptr;
        m_vehicle = nullptr;
        m_transmission = nullptr;
        return false;
    }

    m_simulator = m_engine->createSimulator(m_vehicle, m_transmission);
    m_simulator->setSimulationFrequency(static_cast<int>(m_engine->getSimulationFrequency()));
    m_engine->setRandomSeed(seed);

    Synthesizer &synth = m_simulator->synthesizer();
    synth.setNoiseSeed(seed);
    Synthesizer::AudioParameters audio = synth.getAudioParameters();
    audio.inputSampleNoise = static_cast<float>(m_engine->getInitialJitter());
    audio.airNoise = static_cast<float>(m_engine->getInitialNoise());
    audio.dF_F_mix = static_cast<float>(m_engine->getInitialHighFrequencyGain());
    synth.setAudioParameters(audio);
    for (int i = 0; i < m_engine->getExhaustSystemCount(); ++i) {
        ImpulseResponse *ir = m_engine->getExhaustSystem(i)->getImpulseResponse();
        std::vector<int16_t> samples;
        if (!wav::read(ir->getFilename(), &samples)) {
            *error = "cannot read impulse response " + ir->getFilename();
            unload();
            return false;
        }
        synth.initializeImpulseResponse(samples.data(), static_cast<unsigned>(samples.size()),
            static_cast<float>(ir->getVolume()), i);
    }

    // Start the crank turning the way the starter turns it (negative). The dynamometer holds whichever direction the
    // crank already spins; from a standstill it would drive the engine backwards, running the cycle in reverse
    // (exhaust gas pumped out through the intake).
    for (int i = 0; i < m_engine->getCrankshaftCount(); ++i) {
        m_engine->getCrankshaft(i)->m_body.v_theta = -m_engine->getStarterSpeed();
    }
    m_engine->getIgnitionModule()->m_enabled = true;
    m_simulator->m_dyno.m_enabled = true;
    m_simulator->m_dyno.m_hold = true;
    return true;
}

void Run::play(const std::vector<Key> &keys, const std::function<void(double, const Key &)> &onFrame) {
    constexpr double Pi = 3.14159265358979323846;
    const double duration = keys.back().time;
    const double frame = 1.0 / 60.0;
    Synthesizer &synth = m_simulator->synthesizer();
    std::vector<int16_t> *const outputs[] = { &m_audio, &m_exhaustAudio, &m_intakeAudio, &m_engineAudio };
    constexpr int BlockSize = 4096;
    std::vector<int16_t> blocks[4];
    for (std::vector<int16_t> &block : blocks) block.resize(BlockSize);
    const Synthesizer::AudioSources sources = { blocks[0].data(), blocks[1].data(), blocks[2].data(), blocks[3].data() };
    double t = 0;
    while (t < duration) {
        const Key k = sample(keys, t);
        m_engine->setSpeedControl(k.throttle);
        m_simulator->m_dyno.m_enabled = k.rpm >= 0;
        m_simulator->m_starterMotor.m_enabled = k.rpm == Crank;
        if (k.rpm >= 0) m_simulator->m_dyno.m_rotationSpeed = k.rpm * 2 * Pi / 60.0;

        m_simulator->startFrame(frame);
        const int steps = m_simulator->getFrameIterationCount();
        while (m_simulator->simulateStep()) {}
        t += steps / static_cast<double>(m_engine->getSimulationFrequency());

        // Render everything this frame wrote, handing the consumed input back each time (what the audio thread
        // does). renderAudio() blocks until there is input, so it is only called while some is waiting.
        m_simulator->endFrame();
        while (synth.pendingInputSamples() > 0) {
            synth.renderAudio();
            synth.endInputBlock();
            int n;
            while ((n = m_simulator->readAudioOutput(BlockSize, sources)) > 0) {
                for (int i = 0; i < 4; ++i) {
                    outputs[i]->insert(outputs[i]->end(), blocks[i].begin(), blocks[i].begin() + n);
                }
                if (n < BlockSize) break;
            }
        }

        if (onFrame) onFrame(t, k);
    }
}

double Run::fullLoadTorque(double rpm) {
    constexpr double Settle = 1.5, Measure = 1.0;  // s; a turbocharger spools up in the first
    double sum = 0;
    int count = 0;
    play({{0, 1.0, rpm}, {Settle + Measure, 1.0, rpm}}, [&](double t, const Key &) {
        if (t < Settle) return;
        sum += units::convert(m_simulator->getFilteredDynoTorque(), units::Nm);
        ++count;
    });
    for (std::vector<int16_t> *audio : { &m_audio, &m_exhaustAudio, &m_intakeAudio, &m_engineAudio }) audio->clear();
    return (count > 0) ? sum / count : 0;
}

}  // namespace headless

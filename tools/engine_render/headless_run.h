// An engine script run without the application: compiled, simulated through a throttle / speed scenario, and its
// audio rendered on the calling thread (so a run repeats exactly for a given build and seed). The renderer
// (main.cpp) and the end-to-end tests (test/headless_tests.cpp) are built on it.
#ifndef ENGINE_SIM_HEADLESS_RUN_H
#define ENGINE_SIM_HEADLESS_RUN_H

#include "engine_sim.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace headless {

struct Key {
    double time;      // s of simulated time
    double throttle;  // pedal, 0..1
    double rpm;       // dyno hold speed; Free / Crank: no dynamometer (Crank: starter on)
};

constexpr double Free = -1, Crank = -2;
constexpr int AudioSampleRate = 44100;

// "pull", "idle", "diesel" or "free"; empty for another name. Linear between keys; a step is two keys at one time.
std::vector<Key> scenario(const std::string &name);
Key sample(const std::vector<Key> &keys, double t);

class Run {
    public:
        Run();
        ~Run();
        Run(const Run &) = delete;
        Run &operator=(const Run &) = delete;

        // <script> has a `main` node (set_engine / set_vehicle / set_transmission); a path relative to assetsDir or
        // absolute. esDir holds the script library (es/). False with *error set when it cannot be loaded.
        bool load(const std::string &script, const std::string &esDir, const std::string &assetsDir, unsigned seed,
            std::string *error);

        // Plays the scenario from t = 0 to its last key. onFrame is called after every 1/60 s frame with the simulated
        // time and the key applied during it.
        void play(const std::vector<Key> &keys, const std::function<void(double, const Key &)> &onFrame = nullptr);

        // The torque (Nm) at full throttle with the dynamometer holding this speed: the mean over the engine's cycles
        // once it has settled.
        double fullLoadTorque(double rpm);

        Engine *engine() const { return m_engine; }
        Simulator *simulator() const { return m_simulator; }
        const std::vector<int16_t> &audio() const { return m_audio; }

        // The same moments by where they come from (Synthesizer::AudioSources).
        const std::vector<int16_t> &exhaustAudio() const { return m_exhaustAudio; }
        const std::vector<int16_t> &intakeAudio() const { return m_intakeAudio; }
        const std::vector<int16_t> &engineAudio() const { return m_engineAudio; }

    private:
        void unload();

        Engine *m_engine = nullptr;
        Vehicle *m_vehicle = nullptr;
        Transmission *m_transmission = nullptr;
        Simulator *m_simulator = nullptr;
        std::vector<int16_t> m_audio, m_exhaustAudio, m_intakeAudio, m_engineAudio;
};

}  // namespace headless

#endif /* ENGINE_SIM_HEADLESS_RUN_H */

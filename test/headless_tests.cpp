// End-to-end: real engine scripts compiled and run through the simulator and synthesizer (tools/engine_render's
// headless_run). Built only by the headless project, which has the script compiler.
#include <gtest/gtest.h>

#include "headless_run.h"

#include "engine_layout.h"
#include "piston_engine_simulator.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

struct Sample {
    double t, rpm, torque, manifold, boost, afr;
};

struct Result {
    std::vector<Sample> samples;  // one per frame
    std::vector<int16_t> audio;
    bool finite = true;

    // The frame nearest t.
    const Sample &at(double t) const {
        return *std::min_element(samples.begin(), samples.end(), [t](const Sample &a, const Sample &b) {
            return std::fabs(a.t - t) < std::fabs(b.t - t);
        });
    }

    double peak(double t0, double t1, double Sample::*field) const {
        double best = -1E300;
        for (const Sample &s : samples) {
            if (s.t >= t0 && s.t <= t1) best = std::max(best, s.*field);
        }
        return best;
    }

    double rms(double t0, double t1) const {
        const size_t i0 = static_cast<size_t>(t0 * headless::AudioSampleRate);
        const size_t i1 = std::min(audio.size(), static_cast<size_t>(t1 * headless::AudioSampleRate));
        double sum = 0;
        for (size_t i = i0; i < i1; ++i) sum += double(audio[i]) * audio[i];
        return (i1 > i0) ? std::sqrt(sum / double(i1 - i0)) : 0.0;
    }
};

Result run(const std::string &script, const std::string &scenario, unsigned seed = 1) {
    Result result;
    headless::Run r;
    std::string error;
    if (!r.load(script, ENGINE_SIM_ES_DIR, ENGINE_SIM_ASSETS_DIR, seed, &error)) {
        ADD_FAILURE() << script << ": " << error;
        return result;
    }
    Engine *engine = r.engine();
    r.play(headless::scenario(scenario), [&](double t, const headless::Key &) {
        Sample s;
        s.t = t;
        s.rpm = engine->getRpm();
        s.torque = units::convert(r.simulator()->getFilteredDynoTorque(), units::Nm);
        s.manifold = engine->getManifoldPressure();
        s.boost = (engine->getTurbochargerCount() > 0) ? engine->getTurbocharger(0)->getBoost() : 0.0;
        s.afr = engine->getIntakeAfr();
        result.finite = result.finite && std::isfinite(s.rpm) && std::isfinite(s.torque)
            && std::isfinite(s.manifold) && std::isfinite(s.boost);
        result.samples.push_back(s);
    });
    result.audio = r.audio();
    return result;
}

const double kAtm = units::pressure(1.0, units::atm);

const char *const GmLs = "engines/atg-video-2/07_gm_ls.mr";

void load(headless::Run *run, const std::string &script) {
    std::string error;
    ASSERT_TRUE(run->load(script, ENGINE_SIM_ES_DIR, ENGINE_SIM_ASSETS_DIR, 1, &error)) << script << ": " << error;
}

// Loads the GM LS with `text` added after `anchor` in its script.
void loadChanged(headless::Run *run, const std::string &anchor, const std::string &text) {
    namespace fs = std::filesystem;
    std::stringstream script;
    script << std::ifstream(std::string(ENGINE_SIM_ASSETS_DIR) + "/" + GmLs).rdbuf();
    std::string changed = script.str();
    const size_t place = changed.find(anchor);
    ASSERT_NE(place, std::string::npos) << anchor;
    changed.insert(place + anchor.size(), text);

    const std::string name = ::testing::UnitTest::GetInstance()->current_test_info()->name();
    const fs::path folder = fs::temp_directory_path() / ("engine_sim_" + name);
    fs::create_directories(folder);
    std::ofstream(folder / "changed.mr") << changed;
    std::string error;
    const bool loaded = run->load((folder / "changed.mr").generic_string(), ENGINE_SIM_ES_DIR, ENGINE_SIM_ASSETS_DIR, 1, &error);
    fs::remove_all(folder);
    ASSERT_TRUE(loaded) << error;
}

PistonEngineSimulator *simulator(const headless::Run &run) {
    return static_cast<PistonEngineSimulator *>(run.simulator());
}

int loudest(const std::vector<int16_t> &audio, double t0, double t1) {
    int peak = 0;
    const size_t end = std::min(audio.size(), static_cast<size_t>(t1 * headless::AudioSampleRate));
    for (size_t i = static_cast<size_t>(t0 * headless::AudioSampleRate); i < end; ++i) {
        peak = std::max(peak, std::abs(static_cast<int>(audio[i])));
    }
    return peak;
}

}  // namespace

TEST(HeadlessTests, UnknownScriptFailsToLoad) {
    headless::Run r;
    std::string error;
    EXPECT_FALSE(r.load("engines/no_such_engine.mr", ENGINE_SIM_ES_DIR, ENGINE_SIM_ASSETS_DIR, 1, &error));
    EXPECT_FALSE(error.empty());
}

TEST(HeadlessTests, RunsRepeatExactlyAndFollowTheSeed) {
    const Result a = run("engines/atg-video-2/03_2jz_gte.mr", "idle", 1);
    const Result b = run("engines/atg-video-2/03_2jz_gte.mr", "idle", 1);
    const Result c = run("engines/atg-video-2/03_2jz_gte.mr", "idle", 2);

    ASSERT_FALSE(a.audio.empty());
    EXPECT_EQ(a.audio, b.audio);
    EXPECT_NE(a.audio, c.audio);
}

TEST(HeadlessTests, NaturallyAspiratedPull) {
    const Result r = run("engines/atg-video-2/03_2jz.mr", "pull");
    ASSERT_FALSE(r.samples.empty());
    EXPECT_TRUE(r.finite);

    // Idle: the plate nearly shut, the manifold well under atmospheric.
    EXPECT_LT(r.at(1.9).manifold, 0.7 * kAtm);

    // Wide open: the manifold at about atmospheric (never above it), and a 3 L six's torque.
    EXPECT_NEAR(r.at(6.0).manifold, kAtm, 0.08 * kAtm);
    EXPECT_GT(r.at(6.0).torque, 180.0);
    EXPECT_LT(r.at(6.0).torque, 400.0);

    // The dynamometer holds the scenario's speed.
    EXPECT_NEAR(r.at(6.0).rpm, 4700.0, 150.0);

    // Lifted off at speed: the engine brakes.
    EXPECT_LT(r.at(9.0).torque, 0.0);

    // It is heard, louder under load than at idle.
    EXPECT_GT(r.rms(1.0, 2.0), 50.0);
    EXPECT_GT(r.rms(5.0, 7.0), r.rms(1.0, 2.0));
}

TEST(HeadlessTests, TurbochargedPullMakesBoostAndTorque) {
    const Result na = run("engines/atg-video-2/03_2jz.mr", "pull");
    const Result turbo = run("engines/atg-video-2/03_2jz_gte.mr", "pull");
    ASSERT_FALSE(turbo.samples.empty());
    EXPECT_TRUE(turbo.finite);

    // No boost at idle; on boost by the middle of the pull, and capped by the wastegate.
    EXPECT_LT(turbo.at(1.9).boost, units::pressure(0.1, units::bar));
    const double boost = turbo.peak(5.0, 8.0, &Sample::boost);
    EXPECT_GT(boost, units::pressure(0.4, units::bar));
    EXPECT_LT(boost, units::pressure(1.5, units::bar));

    // Lifting off vents it.
    EXPECT_LT(turbo.at(9.8).boost, 0.5 * boost);

    // Full load stays about stoichiometric (the intake mixes fuel into the charge in proportion).
    EXPECT_GT(turbo.at(6.0).afr, 11.0);
    EXPECT_LT(turbo.at(6.0).afr, 16.0);

    // The engine breathes the boost: the manifold is above atmospheric, and it out-pulls the 2JZ-GE. About the
    // factory's 431 Nm.
    EXPECT_GT(turbo.at(6.0).manifold, 1.5 * kAtm);
    EXPECT_GT(turbo.at(6.0).torque, 1.1 * na.at(6.0).torque);
    EXPECT_NEAR(turbo.at(6.0).torque, 431.0, 60.0);
}

TEST(HeadlessTests, IdleIsQuieterThanFullLoadAndNothingClips) {
    const Result r = run("engines/atg-video-2/03_2jz.mr", "pull");
    const double idle = r.rms(1.0, 2.0), full = r.rms(7.0, 7.9);
    EXPECT_GT(idle, 300.0);
    EXPECT_LT(idle, 0.5 * full);
    const auto clipped = std::count_if(r.audio.begin(), r.audio.end(),
        [](int16_t s) { return s == INT16_MAX || s == INT16_MIN; });
    EXPECT_LT(double(clipped), 0.0005 * double(r.audio.size()));
}

TEST(HeadlessTests, ThrottlePlateTakesTimeToTravel) {
    // The control is set once per frame; a plate that jumped with it was heard as a click in the intake.
    headless::Run r;
    std::string error;
    ASSERT_TRUE(r.load("engines/atg-video-2/02_subaru_ej25_uh.mr", ENGINE_SIM_ES_DIR, ENGINE_SIM_ASSETS_DIR, 1, &error))
        << error;
    r.play({{0.0, 0.0, 2000}, {0.2, 0.0, 2000}});
    EXPECT_NEAR(r.engine()->getThrottle(), 1.0, 1E-6);

    r.engine()->setSpeedControl(1.0);
    double previous = r.engine()->getThrottle(), largestStep = 0;
    r.simulator()->startFrame(0.1);
    while (r.simulator()->simulateStep()) {
        largestStep = std::max(largestStep, std::fabs(r.engine()->getThrottle() - previous));
        previous = r.engine()->getThrottle();
    }
    EXPECT_LT(largestStep, 0.01);
    EXPECT_LT(previous, 0.02);  // open all the same, a tenth of a second later
}

TEST(HeadlessTests, DieselKnockIsGradualAndVaries) {
    headless::Run r;
    std::string error;
    ASSERT_TRUE(r.load("engines/diesel/03_vw_passat_19_tdi_afn.mr", ENGINE_SIM_ES_DIR, ENGINE_SIM_ASSETS_DIR, 1, &error))
        << error;
    r.play({{0.0, 0.0, 850}, {1.0, 0.0, 850}});

    // The steepest pressure rise of each of one cylinder's cycles.
    const double dt = 1.0 / r.engine()->getSimulationFrequency();
    CombustionChamber *chamber = r.engine()->getChamber(0);
    std::vector<double> rises;
    double previous = chamber->m_system.pressure(), steepest = 0;
    bool active = false;
    for (int frame = 0; frame < 90; ++frame) {
        r.simulator()->startFrame(1.0 / 60);
        while (r.simulator()->simulateStep()) {
            const double p = chamber->m_system.pressure();
            if (chamber->m_dieselEvent.active) steepest = std::max(steepest, p - previous);
            else if (active) {
                rises.push_back(steepest / dt / units::bar / 1000.0);  // bar/ms
                steepest = 0;
            }
            active = chamber->m_dieselEvent.active;
            previous = p;
        }
        r.simulator()->endFrame();
        while (r.simulator()->synthesizer().pendingInputSamples() > 0) {
            r.simulator()->synthesizer().renderAudio();
            r.simulator()->synthesizer().endInputBlock();
            int16_t block[4096];
            while (r.simulator()->readAudioOutput(4096, block) > 0) { /* discarded */ }
        }
    }
    ASSERT_GE(rises.size(), 6u);
    const auto [low, high] = std::minmax_element(rises.begin(), rises.end());
    EXPECT_GT(*low, 10.0);
    EXPECT_LT(*high, 65.0);
    EXPECT_GT(*high, 1.1 * *low);
}

TEST(HeadlessTests, OverrunCracklesAfterAPull) {
    // A pull with the pipes hot, then the throttle shut and the engine left to itself.
    int pops[2] = { 0, 0 };
    for (const bool afterburn : { false, true }) {
        headless::Run r;
        std::string error;
        ASSERT_TRUE(r.load("engines/atg-video-2/03_2jz_gte.mr", ENGINE_SIM_ES_DIR, ENGINE_SIM_ASSETS_DIR, 1, &error))
            << error;
        Engine *engine = r.engine();
        for (int i = 0; i < engine->getExhaustSystemCount(); ++i) {
            EXPECT_EQ(engine->getExhaustSystem(i)->getAfterburn(), 1.0);  // the scripts' default
            if (!afterburn) engine->getExhaustSystem(i)->setAfterburn(0.0);
        }

        std::vector<char> burning(static_cast<size_t>(engine->getCylinderCount()), 0);
        const auto countPops = [&](double, const headless::Key &) {
            for (size_t i = 0; i < burning.size(); ++i) {
                const char now = engine->getChamber(static_cast<int>(i))->m_afterburn.active;
                if (now && !burning[i]) ++pops[afterburn];
                burning[i] = now;
            }
        };
        r.play({{0.0, 1.0, 4500}, {3.0, 1.0, 5500}}, countPops);
        EXPECT_EQ(pops[afterburn], 0);  // not while it pulls

        double lowest = 1E9;
        r.play({{0.0, 0.0, headless::Free}, {1.2, 0.0, headless::Free}}, [&](double t, const headless::Key &k) {
            countPops(t, k);
            if (t > 0.4) lowest = std::min(lowest, engine->getManifoldPressure());
        });
        EXPECT_GT(lowest, units::pressure(14.0, units::kPa));  // the overrun air valve
        EXPECT_LT(lowest, units::pressure(30.0, units::kPa));
    }
    EXPECT_EQ(pops[false], 0);
    EXPECT_GT(pops[true], 0);
}

TEST(HeadlessTests, NoSilenceBetweenLoadAndOverrun) {
    // Every cylinder's pulse used to vanish at once on its way from blowing out to sucking in.
    headless::Run r;
    std::string error;
    ASSERT_TRUE(r.load("engines/atg-video-2/02_subaru_ej25_uh.mr", ENGINE_SIM_ES_DIR, ENGINE_SIM_ASSETS_DIR, 1, &error))
        << error;
    Synthesizer::AudioParameters audio = r.simulator()->synthesizer().getAudioParameters();
    audio.leveling = 0;
    audio.blockVolume = audio.intakeVolume = audio.mechanicalVolume = 0;
    r.simulator()->synthesizer().setAudioParameters(audio);

    r.play({{0.0, 1.0, 3000}, {2.0, 1.0, 5000}});
    const size_t lift = r.audio().size();
    r.play({{0.0, 0.0, headless::Free}, {1.0, 0.0, headless::Free}});
    const auto level = [&](double t0, double t1) {
        double sum = 0;
        const size_t a = lift + static_cast<size_t>(t0 * headless::AudioSampleRate);
        const size_t b = std::min(r.audio().size(), lift + static_cast<size_t>(t1 * headless::AudioSampleRate));
        for (size_t i = a; i < b; ++i) sum += double(r.audio()[i]) * r.audio()[i];
        return std::sqrt(sum / double(b - a));
    };
    double quietest = 1E9;
    for (double t = 0; t < 0.4; t += 0.02) quietest = std::min(quietest, level(t, t + 0.06));
    EXPECT_GT(quietest, 0.9 * level(0.5, 0.95));  // it was 0.65
}

TEST(HeadlessTests, DieselStartsIdlesAndIsGoverned) {
    const Result r = run("engines/diesel/03_vw_passat_19_tdi_afn.mr", "free");
    ASSERT_FALSE(r.samples.empty());
    EXPECT_TRUE(r.finite);

    // Cranked for 1.5 s, then on its own: it has caught and idles (the pump's idle governor holds it) by 5 s.
    const double idle = r.at(4.9).rpm;
    EXPECT_GT(idle, 600.0);
    EXPECT_LT(idle, 1300.0);

    // Full pedal with no load: it runs up to the governed speed and no further.
    const double top = r.peak(5.0, 9.0, &Sample::rpm);
    EXPECT_GT(top, 3500.0);
    EXPECT_LT(top, 5800.0);

    // Pedal released: back to idle, still running.
    EXPECT_NEAR(r.at(14.9).rpm, idle, 300.0);
}

TEST(HeadlessTests, DieselPullBoostsAndRunsLean) {
    const Result r = run("engines/diesel/03_vw_passat_19_tdi_afn.mr", "diesel");
    ASSERT_FALSE(r.samples.empty());
    EXPECT_TRUE(r.finite);

    // No throttle: the manifold is at least atmospheric even at idle, and above it on boost.
    EXPECT_GT(r.at(1.9).manifold, 0.9 * kAtm);
    EXPECT_GT(r.peak(4.0, 9.0, &Sample::manifold), 1.3 * kAtm);

    // Torque of a 1.9 TDI (factory: 235 Nm), and a diesel's lean mixture at full load.
    const double torque = r.peak(3.0, 9.0, &Sample::torque);
    EXPECT_GT(torque, 130.0);
    EXPECT_LT(torque, 330.0);
    EXPECT_GT(r.at(6.0).afr, 14.5);
}

TEST(HeadlessTests, DisplacementFromTheGeometry) {
    struct Case { const char *script; double litres; };
    // The 2JZ is 86 x 86 mm x 6; the radial 5 x 5.5 in x 9 (its slave rods' strokes differ slightly from the
    // master's).
    const Case cases[] = {
        {"engines/atg-video-2/03_2jz.mr", 2.997},
        {"engines/atg-video-2/09_radial_9.mr", 15.93},
        {"engines/atg-video-1/08_radial_5.mr", 8.848},
        {"engines/atg-video-2/07_gm_ls.mr", 5.329},              // a V8: 3.78 x 3.622 in, shared crank pins
        {"engines/atg-video-2/02_subaru_ej25_uh.mr", 2.457},     // a boxer: 99.5 x 79 mm x 4
        {"engines/mcg-sports-cars/dodge_viper_gts.mr", 7.990},
        {"engines/mcg-sports-cars/lamborghini_diablo_vt.mr", 5.992},
        {"engines/mcg-sports-cars/porsche_911_turbo.mr", 3.600},
        {"engines/mcg-sports-cars/subaru_ez30.mr", 3.000},
    };
    for (const Case &c : cases) {
        headless::Run r;
        std::string error;
        ASSERT_TRUE(r.load(c.script, ENGINE_SIM_ES_DIR, ENGINE_SIM_ASSETS_DIR, 1, &error)) << error;
        r.engine()->calculateDisplacement();
        const double litres = units::convert(r.engine()->getDisplacement(), units::L);
        EXPECT_NEAR(litres, c.litres, 0.02 * c.litres) << c.script;
    }
}

TEST(HeadlessTests, TunedPipesShapeTheTorque) {
    const auto torque = [](bool tuned, double rpm) {
        headless::Run r;
        std::string error;
        EXPECT_TRUE(r.load("engines/atg-video-2/07_gm_ls.mr", ENGINE_SIM_ES_DIR, ENGINE_SIM_ASSETS_DIR, 1, &error))
            << error;
        if (r.simulator() == nullptr) return 0.0;
        if (tuned) static_cast<PistonEngineSimulator *>(r.simulator())->setPipeTuning(true);
        return r.fullLoadTorque(rpm);
    };
    // The waves help at some speeds and cost at others; they don't make another engine of it.
    const double ratio = torque(true, 3500) / torque(false, 3500);
    EXPECT_GT(ratio, 0.85);
    EXPECT_LT(ratio, 1.15);
    EXPECT_GT(std::fabs(ratio - 1), 1E-4);
}

TEST(HeadlessTests, FewerGasStepsKeepTheTorque) {
    const auto torque = [](int steps) {
        headless::Run r;
        std::string error;
        EXPECT_TRUE(r.load("engines/atg-video-2/03_2jz_gte.mr", ENGINE_SIM_ES_DIR, ENGINE_SIM_ASSETS_DIR, 1, &error))
            << error;
        if (r.simulator() == nullptr) return 0.0;
        static_cast<PistonEngineSimulator *>(r.simulator())->setFluidSimulationSteps(steps);
        return r.fullLoadTorque(4500);
    };
    const double full = torque(8);
    EXPECT_GT(full, 100);
    EXPECT_NEAR(torque(4) / full, 1.0, 0.03);
}

TEST(HeadlessTests, TunedTorqueHoldsAtFewerGasSteps) {
    // Waves that made energy would run away with longer steps.
    const auto torque = [](int steps) {
        headless::Run r;
        load(&r, "engines/atg-video-2/10_lfa_v10.mr");
        if (r.simulator() == nullptr) return 0.0;
        simulator(r)->setPipeTuning(true);
        simulator(r)->setFluidSimulationSteps(steps);
        return r.fullLoadTorque(5000);
    };
    const double reference = torque(8);
    EXPECT_GT(reference, 100.0);
    EXPECT_NEAR(torque(2), reference, 0.15 * reference);
}

TEST(HeadlessTests, AScriptSetsTheMechanicalVolume) {
    headless::Run r;
    loadChanged(&r, "name: \"GM LS\",", " mechanical_volume: 0.25,");
    ASSERT_NE(r.simulator(), nullptr);
    EXPECT_FLOAT_EQ(r.simulator()->synthesizer().getAudioParameters().mechanicalVolume, 0.25f);
}

TEST(HeadlessTests, AScriptSetsTheTimingDrive) {
    headless::Run r;
    load(&r, GmLs);  // sets neither
    ASSERT_NE(r.simulator(), nullptr);
    EXPECT_FLOAT_EQ(r.simulator()->synthesizer().getAudioParameters().timingVolume, 1.0f);
    EXPECT_EQ(r.engine()->getTimingTeeth(), 21);

    loadChanged(&r, "name: \"GM LS\",", " timing_volume: 6.5, timing_teeth: 34,");
    ASSERT_NE(r.simulator(), nullptr);
    EXPECT_FLOAT_EQ(r.simulator()->synthesizer().getAudioParameters().timingVolume, 6.5f);
    EXPECT_FLOAT_EQ(r.simulator()->synthesizer().getAudioParameters().mechanicalVolume, 1.0f);
    EXPECT_EQ(r.engine()->getTimingTeeth(), 34);
}

TEST(HeadlessTests, AScriptNamesTheTimingDrive) {
    headless::Run r;
    loadChanged(&r, "name: \"GM LS\",", " timing_teeth: 34,");
    ASSERT_NE(r.engine(), nullptr);
    EXPECT_EQ(r.engine()->getTimingDrive(), Engine::TimingDrive::Chain);
    load(&r, "engines/diesel/02_i6_59_truck.mr");
    EXPECT_EQ(r.engine()->getTimingDrive(), Engine::TimingDrive::Gears);
    load(&r, "engines/atg-video-2/03_2jz.mr");
    EXPECT_EQ(r.engine()->getTimingDrive(), Engine::TimingDrive::Belt);
}

TEST(HeadlessTests, GearsMesh) {
    // Where they touch, one has a tooth and the other a gap, wherever the crankshaft is.
    const auto tooth = [](const EngineLayout::Gear &g, double at, double crank) {
        const double x = (at - g.angle(crank)) * g.teeth / (2 * constants::pi);
        return x - std::floor(x);
    };
    EngineLayout::Gear pinion;
    pinion.radius = 0.02;
    pinion.teeth = 21;
    const double at = 0.7;
    const EngineLayout::Vec way = { std::cos(at), std::sin(at) };
    const EngineLayout::Gear wheel = EngineLayout::mesh(pinion, way * 0.05, 0.03, 32);
    const EngineLayout::Gear ring = EngineLayout::meshRing(wheel, EngineLayout::Vec(), 0.08, 84);
    EXPECT_NEAR(wheel.ratio, -21.0 / 32, 1E-12);
    EXPECT_NEAR(ring.ratio, -21.0 / 84, 1E-12);
    for (double crank = 0; crank < 7; crank += 0.13) {
        double sum = tooth(pinion, at, crank) + tooth(wheel, at + constants::pi, crank);
        EXPECT_NEAR(sum - std::floor(sum), 0.5, 1E-6);
        const double apart = tooth(ring, at, crank) - tooth(wheel, at, crank);
        EXPECT_NEAR(apart - std::floor(apart), 0.5, 1E-6);
    }
}

TEST(HeadlessTests, TheTimingDriveDoesNotWhistle) {
    // How far the drive's tone, at 21 x crank speed, is above the sound around it (dB) as the EJ25 pulls from 5600 to
    // 6500 rpm. At ten times the volume, as it once was, it passed for a turbocharger.
    const auto tone = [](float timingVolume) {  // negative: the script's
        headless::Run r;
        load(&r, "engines/atg-video-2/01_subaru_ej25_eh.mr");
        if (r.simulator() == nullptr) return 0.0;
        Synthesizer::AudioParameters audio = r.simulator()->synthesizer().getAudioParameters();
        if (timingVolume >= 0) audio.timingVolume = timingVolume;
        r.simulator()->synthesizer().setAudioParameters(audio);
        std::vector<headless::Key> keys;
        for (const headless::Key &key : headless::scenario("pull")) {
            if (key.time <= 8.0) keys.push_back(key);
        }
        r.play(keys);

        // The spectrum over the crankshaft's angle, where the tone stands still: orders 18 to 24, in short windows.
        constexpr double Pi = 3.14159265358979, Rate = headless::AudioSampleRate, Step = 0.05;
        constexpr int Orders = 121, Middle = 60, Window = 4410;
        const std::vector<int16_t> &x = r.audio();
        std::vector<double> power(Orders, 0.0);
        const size_t end = std::min(x.size(), static_cast<size_t>(8.0 * Rate));
        for (size_t start = static_cast<size_t>(7.0 * Rate); start + Window <= end; start += Window / 2) {
            for (int i = 0; i < Orders; ++i) {
                double re = 0, im = 0;
                for (int j = 0; j < Window; ++j) {
                    const double t = static_cast<double>(start + j) / Rate - 3.0;  // the pull is from 3 s to 8 s
                    const double revolutions = (2000 * t + 450 * t * t) / 60;
                    const double phase = 2 * Pi * (21 + (i - Middle) * Step) * revolutions;
                    const double v = x[start + j] * (0.5 - 0.5 * std::cos(2 * Pi * j / Window));
                    re += v * std::cos(phase);
                    im += v * std::sin(phase);
                }
                power[i] += re * re + im * im;
            }
        }
        double at = 0, around = 0;
        int count = 0;
        for (int i = 0; i < Orders; ++i) {
            const int off = std::abs(i - Middle);
            if (off <= 4) at = std::max(at, power[i]);
            if (off >= 12) {
                around += power[i];
                ++count;
            }
        }
        return 10 * std::log10(at / (around / count));
    };
    EXPECT_LT(tone(-1), 6.0);
    EXPECT_LT(tone(1), 6.0);
    EXPECT_GT(tone(10), 15.0);  // and this would hear it
}

TEST(HeadlessTests, AScriptTunesThePipes) {
    headless::Run r;
    loadChanged(&r, "exhaust_system_parameters es_params(", " pipe_tuning: 1.0,");
    ASSERT_NE(r.engine(), nullptr);
    for (int i = 0; i < r.engine()->getCylinderCount(); ++i) EXPECT_TRUE(r.engine()->getChamber(i)->getPipeTuning());
}

TEST(HeadlessTests, HardValvesDoNotDrownTheEngine) {
    // The VTEC's lobes end at a slope: its valves land several times harder than other engines'.
    const auto level = [](float mechanicalVolume) {
        headless::Run r;
        load(&r, "engines/atg-video-1/05_honda_vtec.mr");
        if (r.simulator() == nullptr) return 0.0;
        Synthesizer::AudioParameters audio = r.simulator()->synthesizer().getAudioParameters();
        audio.mechanicalVolume = mechanicalVolume;
        r.simulator()->synthesizer().setAudioParameters(audio);
        r.play({{0, 1.0, 7500}, {1.5, 1.0, 7500}});
        double sum = 0;
        const std::vector<int16_t> &engine = r.engineAudio();
        const size_t start = engine.size() / 2;
        for (size_t i = start; i < engine.size(); ++i) sum += double(engine[i]) * engine[i];
        return std::sqrt(sum / double(engine.size() - start));
    };
    const double without = level(0);
    EXPECT_GT(without, 0.0);
    EXPECT_LT(level(1), 5 * without);
}

TEST(HeadlessTests, AnEngineAtRestIsSilent) {
    headless::Run r;
    load(&r, GmLs);
    ASSERT_NE(r.engine(), nullptr);
    r.engine()->getIgnitionModule()->m_enabled = false;
    r.play({{0, 0.0, 0}, {3, 0.0, 0}}, [&](double, const headless::Key &) { r.simulator()->m_starterMotor.m_enabled = false; });
    EXPECT_LE(loudest(r.engineAudio(), 2, 3), 1);
}

TEST(HeadlessTests, ANewStepRateLeavesTheMeanPressure) {
    // The turbocharged engine's collectors are far above one atmosphere.
    headless::Run r;
    load(&r, "engines/atg-video-2/03_2jz_gte.mr");
    ASSERT_NE(r.simulator(), nullptr);
    simulator(r)->setPipeTuning(true);
    r.play({{0, 1.0, 5000}, {2, 1.0, 5000}});
    const double before = simulator(r)->getMeanExhaustPressure(0);
    EXPECT_GT(before, 1.2 * kAtm);
    r.simulator()->setSimulationFrequency(r.engine()->getSimulationFrequency() * 9 / 10);
    EXPECT_NEAR(simulator(r)->getMeanExhaustPressure(0), before, 0.25 * before);
}

TEST(HeadlessTests, MeasuringTorqueLeavesNoSound) {
    headless::Run r;
    load(&r, GmLs);
    ASSERT_NE(r.simulator(), nullptr);
    r.fullLoadTorque(3000);
    r.play({{0, 1.0, 3000}, {0.2, 1.0, 3000}});
    EXPECT_GT(r.audio().size(), 0u);
    EXPECT_EQ(r.audio().size(), r.exhaustAudio().size());
    EXPECT_EQ(r.audio().size(), r.intakeAudio().size());
    EXPECT_EQ(r.audio().size(), r.engineAudio().size());
}

// Every script in assets/engines runs on its own, but for radial.mr, a library of parts.
std::vector<std::string> bundledEngines() {
    namespace fs = std::filesystem;
    std::vector<std::string> scripts;
    for (const fs::directory_entry &file : fs::recursive_directory_iterator(fs::path(ENGINE_SIM_ASSETS_DIR) / "engines")) {
        if (file.path().extension() != ".mr" || file.path().filename() == "radial.mr") continue;
        scripts.push_back(fs::relative(file.path(), ENGINE_SIM_ASSETS_DIR).generic_string());
    }
    std::sort(scripts.begin(), scripts.end());
    return scripts;
}

class BundledEngines : public ::testing::TestWithParam<std::string> {};

TEST_P(BundledEngines, Loads) {
    headless::Run r;
    load(&r, GetParam());
}

TEST_P(BundledEngines, HaveALayoutToDraw) {
    using Vec = EngineLayout::Vec;
    headless::Run r;
    load(&r, GetParam());
    ASSERT_NE(r.engine(), nullptr);
    const EngineLayout layout(r.engine());
    const auto check = [](const EngineLayout::Path &path, size_t least) {
        EXPECT_GE(path.size(), least);
        for (const Vec &p : path) {
            ASSERT_TRUE(std::isfinite(p.x) && std::isfinite(p.y));
            ASSERT_LT(p.length(), 2.0);
        }
    };
    ASSERT_EQ(layout.getBanks().size(), static_cast<size_t>(r.engine()->getCylinderBankCount()));
    for (const EngineLayout::Bank &bank : layout.getBanks()) {
        check(bank.runner, 2);
        check(bank.header, 2);
        check(bank.tailpipe, layout.isRadial() ? 0 : 2);
        check(bank.chargePipe, layout.isRadial() ? 0 : 2);
    }

    // Belts and chains touch every sprocket; the camshafts and the pump turn at half the crankshaft's speed.
    const bool gears = r.engine()->getTimingDrive() == Engine::TimingDrive::Gears;
    EXPECT_EQ(layout.getGears().empty(), !gears);
    EXPECT_EQ(layout.getLoops().size(), gears ? 0 : layout.getBanks().size());
    for (const EngineLayout::Loop &loop : layout.getLoops()) {
        check(loop.path, 3);
        for (const EngineLayout::Gear &sprocket : loop.sprockets) {
            double nearest = 1E9;
            for (const Vec &p : loop.path) nearest = std::min(nearest, std::fabs((p - sprocket.center).length() - sprocket.radius));
            EXPECT_LT(nearest, 1E-3);
        }
    }
    if (gears && !layout.isRadial()) {
        EXPECT_NEAR(layout.getGears().back().ratio, 0.5, 1E-9);
    }
    EXPECT_EQ(layout.hasPump(), r.engine()->isCompressionIgnition());
    if (layout.hasPump()) {
        EXPECT_NEAR(layout.getPump().ratio, 0.5, 1E-9);
    }
}

INSTANTIATE_TEST_SUITE_P(Scripts, BundledEngines, ::testing::ValuesIn(bundledEngines()),
    [](const ::testing::TestParamInfo<std::string> &info) {
        std::string name = info.param;
        std::replace_if(name.begin(), name.end(), [](char c) { return !std::isalnum(static_cast<unsigned char>(c)); }, '_');
        return name;
    });

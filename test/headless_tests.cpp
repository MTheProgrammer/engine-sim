// End-to-end: real engine scripts compiled and run through the simulator and synthesizer (tools/engine_render's
// headless_run). Built only by the headless project, which has the script compiler.
#include <gtest/gtest.h>

#include "headless_run.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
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

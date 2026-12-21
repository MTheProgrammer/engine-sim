#include <gtest/gtest.h>

#include "../include/crankshaft.h"
#include "../include/function.h"
#include "../include/injection_pump.h"
#include "../include/units.h"

namespace {

// A pump with a flat 40 mg full-load quantity, idling at 900 rpm and governed at 4500 rpm with 500 rpm of droop.
struct PumpFixture {
    Crankshaft crankshaft;
    Function fullLoadFuel;
    InjectionPump pump;

    static constexpr double FullLoad = 40E-6;  // kg

    PumpFixture() {
        // Sampled as a script's map is: every 500 rpm, each sample reaching as far as its neighbours.
        fullLoadFuel.initialize(13, units::rpm(500));
        for (int rpm = 0; rpm <= 6000; rpm += 500) {
            fullLoadFuel.addSample(units::rpm(rpm), FullLoad);
        }

        InjectionPump::Parameters params;
        params.crankshaft = &crankshaft;
        params.fullLoadFuel = &fullLoadFuel;
        params.injectionRate = 20E-3;
        params.idleSpeed = units::rpm(900);
        params.idleGovernorGain = 4.0;
        params.governedSpeed = units::rpm(4500);
        params.governorDroop = units::rpm(500);
        pump.initialize(params);
    }

    ~PumpFixture() {
        fullLoadFuel.destroy();
    }

    double demandAt(double rpm, double pedal) {
        crankshaft.m_body.v_theta = -units::rpm(rpm);  // the engine turns in the negative direction
        return pump.getFuelDemand(pedal);
    }
};

}  // namespace

TEST(InjectionPumpTests, PedalMetersTheFuelInTheWorkingRange) {
    PumpFixture f;
    EXPECT_DOUBLE_EQ(f.demandAt(2500, 0.0), 0.0);
    EXPECT_DOUBLE_EQ(f.demandAt(2500, 0.5), 0.5);
    EXPECT_DOUBLE_EQ(f.demandAt(2500, 1.0), 1.0);

    // Out-of-range pedal positions are clamped.
    EXPECT_DOUBLE_EQ(f.demandAt(2500, 1.5), 1.0);
    EXPECT_DOUBLE_EQ(f.demandAt(2500, -0.5), 0.0);

    EXPECT_NEAR(f.pump.getInjectionQuantity(0.5), 0.5 * PumpFixture::FullLoad, 1E-12);
}

TEST(InjectionPumpTests, IdleGovernorAddsFuelBelowIdle) {
    PumpFixture f;

    // At or above idle with the pedal up: nothing.
    EXPECT_DOUBLE_EQ(f.demandAt(900, 0.0), 0.0);
    EXPECT_DOUBLE_EQ(f.demandAt(1200, 0.0), 0.0);

    // Below idle the fuel rises with the shortfall, reaching full fuel a quarter (1 / gain) below idle.
    EXPECT_NEAR(f.demandAt(810, 0.0), 0.4, 1E-9);
    EXPECT_GT(f.demandAt(700, 0.0), f.demandAt(810, 0.0));
    EXPECT_DOUBLE_EQ(f.demandAt(675, 0.0), 1.0);
    EXPECT_DOUBLE_EQ(f.demandAt(200, 0.0), 1.0);  // cranking

    // The pedal still wins when it asks for more.
    EXPECT_DOUBLE_EQ(f.demandAt(810, 0.8), 0.8);
}

TEST(InjectionPumpTests, HighIdleGovernorCutsTheFuel) {
    PumpFixture f;

    // Full fuel up to the droop below the governed speed, tapering to none at it and beyond.
    EXPECT_DOUBLE_EQ(f.demandAt(4000, 1.0), 1.0);
    EXPECT_NEAR(f.demandAt(4250, 1.0), 0.5, 1E-9);
    EXPECT_DOUBLE_EQ(f.demandAt(4500, 1.0), 0.0);
    EXPECT_DOUBLE_EQ(f.demandAt(5500, 1.0), 0.0);
    EXPECT_DOUBLE_EQ(f.pump.getInjectionQuantity(1.0), 0.0);
}

TEST(InjectionPumpTests, DirectionOfRotationDoesNotMatter) {
    PumpFixture f;
    f.crankshaft.m_body.v_theta = units::rpm(810);
    const double forwards = f.pump.getFuelDemand(0.0);
    f.crankshaft.m_body.v_theta = -units::rpm(810);
    EXPECT_DOUBLE_EQ(f.pump.getFuelDemand(0.0), forwards);
}

TEST(InjectionPumpTests, WithoutAFuelMapNothingIsInjected) {
    Crankshaft crankshaft;
    InjectionPump::Parameters params;
    params.crankshaft = &crankshaft;
    InjectionPump pump;
    pump.initialize(params);

    EXPECT_DOUBLE_EQ(pump.getInjectionQuantity(1.0), 0.0);

    // No governors configured: the demand is the pedal's at any speed.
    crankshaft.m_body.v_theta = units::rpm(8000);
    EXPECT_DOUBLE_EQ(pump.getFuelDemand(0.7), 0.7);
}

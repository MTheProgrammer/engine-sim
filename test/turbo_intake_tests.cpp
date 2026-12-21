#include <gtest/gtest.h>

#include "../include/fuel.h"
#include "../include/intake.h"
#include "../include/turbocharger.h"
#include "../include/units.h"

namespace {

constexpr double kStep = 1.0 / 10000.0;

Intake::Parameters intakeParameters(bool premixFuel) {
    Intake::Parameters params;
    params.volume = units::volume(1.5, units::L);
    params.CrossSectionArea = units::area(25.0, units::cm2);
    params.InputFlowK = GasSystem::k_carb(600.0);
    params.IdleFlowK = GasSystem::k_carb(0.0);
    params.RunnerFlowRate = GasSystem::k_carb(200.0);
    params.IdleThrottlePlatePosition = 0.0;
    params.PremixFuel = premixFuel;
    return params;
}

// A second of hot, plentiful exhaust: enough to bring the turbo fully on boost.
void spool(Turbocharger &turbo, double seconds) {
    const int steps = static_cast<int>(seconds / kStep);
    for (int i = 0; i < steps; ++i) {
        turbo.addExhaust(10.0 * turbo.getParameters().spoolFlow * kStep, 1100.0);
        turbo.process(kStep, 1.0);
    }
}

void settle(Intake &intake, double seconds) {
    const int steps = static_cast<int>(seconds / kStep);
    for (int i = 0; i < steps; ++i) {
        intake.process(kStep);
    }
}

}  // namespace

TEST(FuelTests, IgnitionDelayShortensWithHeatAndPressure) {
    Fuel fuel;
    Fuel::Parameters params;
    fuel.initialize(params);

    const double atm = units::pressure(1.0, units::atm);
    const double hot = fuel.ignitionDelay(900.0, 40 * atm);

    // Compressed air near top dead centre in a diesel: a fraction of a millisecond.
    EXPECT_GT(hot, 0.1E-3);
    EXPECT_LT(hot, 1.0E-3);

    EXPECT_GT(fuel.ignitionDelay(700.0, 40 * atm), hot);
    EXPECT_GT(fuel.ignitionDelay(900.0, 20 * atm), hot);

    // Cold intake air does not light within any engine cycle.
    EXPECT_GT(fuel.ignitionDelay(300.0, atm), 1.0);

    // Out-of-range states are "never", not a division by zero.
    EXPECT_GT(fuel.ignitionDelay(0.0, atm), 1E6);
    EXPECT_GT(fuel.ignitionDelay(900.0, 0.0), 1E6);
}

TEST(TurboIntakeTests, TurboWithoutIntakeIsHeardOnly) {
    Turbocharger turbo;
    turbo.initialize(Turbocharger::Parameters());
    spool(turbo, 3.0);

    ASSERT_GT(turbo.getBoost(), units::pressure(0.3, units::bar));
    EXPECT_DOUBLE_EQ(turbo.getChargePressure(), units::pressure(1.0, units::atm));
    EXPECT_DOUBLE_EQ(turbo.getExhaustBackPressure(), units::pressure(1.0, units::atm));
}

TEST(TurboIntakeTests, WastegateHoldsTheSetPoint) {
    Turbocharger::Parameters params;
    params.maxPressureRatio = 3.0;
    params.maxBoost = units::pressure(0.8, units::bar);
    Turbocharger turbo;
    turbo.initialize(params);
    spool(turbo, 8.0);

    EXPECT_NEAR(turbo.getBoost(), params.maxBoost, 0.1 * params.maxBoost);
    EXPECT_GT(turbo.getWastegate(), 0.0);
}

TEST(TurboIntakeTests, BoostedIntakeFillsToTheChargePressure) {
    Turbocharger turbo;
    turbo.initialize(Turbocharger::Parameters());
    turbo.setBoostsIntake(true);
    spool(turbo, 3.0);
    const double charge = turbo.getChargePressure();
    ASSERT_GT(charge, units::pressure(1.3, units::atm));

    Intake::Parameters params = intakeParameters(false);
    Intake boosted, atmospheric;
    boosted.initialize(params);
    atmospheric.initialize(params);
    boosted.setTurbocharger(&turbo);
    boosted.m_throttle = 0.0;  // plate open
    atmospheric.m_throttle = 0.0;

    settle(boosted, 0.5);
    settle(atmospheric, 0.5);

    EXPECT_NEAR(boosted.m_system.pressure(), charge, 0.05 * charge);
    EXPECT_NEAR(atmospheric.m_system.pressure(), units::pressure(1.0, units::atm), units::pressure(0.02, units::atm));

    // Air only: a diesel's intake carries no fuel.
    EXPECT_DOUBLE_EQ(boosted.m_system.n_fuel(), 0.0);
    EXPECT_DOUBLE_EQ(boosted.m_totalFuelInjected, 0.0);
}

TEST(TurboIntakeTests, IntercoolerCoolsTheCharge) {
    Turbocharger::Parameters params;
    Turbocharger hot, cooled;
    hot.initialize(params);
    params.intercoolerEffectiveness = 0.8;
    cooled.initialize(params);
    hot.setBoostsIntake(true);
    cooled.setBoostsIntake(true);
    spool(hot, 3.0);
    spool(cooled, 3.0);

    EXPECT_GT(hot.getChargeTemperature(), units::celcius(60.0));
    EXPECT_LT(cooled.getChargeTemperature(), hot.getChargeTemperature() - 20.0);
    EXPECT_GT(cooled.getChargeTemperature(), units::celcius(25.0));
}

TEST(TurboIntakeTests, PremixingIntakeCarriesFuel) {
    Intake intake;
    Intake::Parameters params = intakeParameters(true);
    intake.initialize(params);
    intake.m_throttle = 0.0;

    // Draw the plenum down so fresh mixture flows in.
    intake.m_system.changePressure(-units::pressure(0.5, units::atm));
    settle(intake, 0.2);

    EXPECT_GT(intake.m_system.n_fuel(), 0.0);
    EXPECT_GT(intake.m_totalFuelInjected, 0.0);
}

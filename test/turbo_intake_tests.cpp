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

// Hot exhaust of an engine at full load, `flow` times the turbo's spool flow, and the engine drawing as much air.
void spool(Turbocharger &turbo, double seconds, double flow = 3.0) {
    const double amount = flow * turbo.getParameters().spoolFlow * kStep;
    const int steps = static_cast<int>(seconds / kStep);
    for (int i = 0; i < steps; ++i) {
        turbo.addExhaust(amount, 1100.0);
        if (turbo.boostsIntake()) turbo.drawCharge(amount, units::celcius(25.0));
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
    ASSERT_GT(turbo.getChargePressure(), units::pressure(1.3, units::atm));

    Intake::Parameters params = intakeParameters(false);
    Intake boosted, atmospheric;
    boosted.initialize(params);
    atmospheric.initialize(params);
    boosted.setTurbocharger(&turbo);
    boosted.m_throttle = 0.0;  // plate open
    atmospheric.m_throttle = 0.0;

    // The charge pipes fill the plenum, and the compressor fills them again.
    const int steps = static_cast<int>(0.5 / kStep);
    for (int i = 0; i < steps; ++i) {
        turbo.addExhaust(3.0 * turbo.getParameters().spoolFlow * kStep, 1100.0);
        boosted.process(kStep);
        turbo.process(kStep, 1.0);
    }
    settle(atmospheric, 0.5);
    const double charge = turbo.getChargePressure();
    ASSERT_GT(charge, units::pressure(1.3, units::atm));

    EXPECT_NEAR(boosted.m_system.pressure(), charge, 0.05 * charge);
    EXPECT_NEAR(atmospheric.m_system.pressure(), units::pressure(1.0, units::atm), units::pressure(0.02, units::atm));

    // Air only: a diesel's intake carries no fuel.
    EXPECT_DOUBLE_EQ(boosted.m_system.n_fuel(), 0.0);
    EXPECT_DOUBLE_EQ(boosted.m_totalFuelInjected, 0.0);
}

TEST(TurboIntakeTests, TheEngineBreathesWhatTheCompressorPumped) {
    Turbocharger::Parameters turboParams;
    turboParams.blowOffValve = false;
    Turbocharger turbo;
    turbo.initialize(turboParams);
    turbo.setBoostsIntake(true);

    Intake::Parameters params = intakeParameters(false);
    Intake intake;
    intake.initialize(params);
    intake.setTurbocharger(&turbo);
    intake.m_throttle = 0.0;

    // Nothing leaves the plenum here: all the air that passed the compressor is in the pipes or in the plenum.
    const double before = turbo.getCharge().n() + intake.m_system.n();
    double pumped = 0;
    for (int i = 0; i < 20000; ++i) {
        turbo.addExhaust(2.0 * turboParams.spoolFlow * kStep, 1100.0);
        intake.process(kStep);
        turbo.process(kStep, 1.0);
        pumped += turbo.getAirFlow() * kStep;
    }

    ASSERT_GT(pumped, 0.05);
    EXPECT_NEAR(turbo.getCharge().n() + intake.m_system.n() - before, pumped, 1E-6 * pumped);
}

TEST(TurboIntakeTests, ShutPipesHoldNoMoreThanTheCompressorCan) {
    // An engine drawing nothing: the flow stops at the pressure the shaft speed can hold.
    Turbocharger::Parameters params;
    params.maxBoost = 0;  // no wastegate
    Turbocharger turbo;
    turbo.initialize(params);
    turbo.setBoostsIntake(true);
    for (int i = 0; i < 50000; ++i) {
        turbo.addExhaust(params.spoolFlow * kStep, 1100.0);
        turbo.process(kStep, 1.0);
    }

    EXPECT_NEAR(turbo.getAirFlow(), 0.0, 0.05 * params.spoolFlow);
    EXPECT_GT(turbo.getBoost(), units::pressure(0.1, units::bar));
    EXPECT_LT(turbo.getShaftFraction(), 1.3);
}

TEST(TurboIntakeTests, BackPressureFollowsTheFlow) {
    Turbocharger low, high;
    low.initialize(Turbocharger::Parameters());
    high.initialize(Turbocharger::Parameters());
    low.setBoostsIntake(true);
    high.setBoostsIntake(true);
    spool(low, 6.0, 0.5);
    spool(high, 6.0, 3.0);

    EXPECT_LT(low.getExhaustBackPressure(), units::pressure(1.3, units::atm));
    EXPECT_GT(high.getExhaustBackPressure(), units::pressure(1.6, units::atm));

    // Too little exhaust to matter: hardly any boost, but the engine still breathes through the compressor.
    EXPECT_LT(low.getBoost(), units::pressure(0.2, units::bar));
    EXPECT_GT(low.getBoost(), units::pressure(-0.1, units::bar));
}

TEST(TurboIntakeTests, VariableGeometryHoldsBoostWithLessBackPressure) {
    Turbocharger::Parameters params;
    Turbocharger wastegated, variable;
    wastegated.initialize(params);
    params.variableGeometry = true;
    variable.initialize(params);
    wastegated.setBoostsIntake(true);
    variable.setBoostsIntake(true);
    spool(wastegated, 8.0, 4.0);
    spool(variable, 8.0, 4.0);

    EXPECT_NEAR(wastegated.getBoost(), params.maxBoost, 0.1 * params.maxBoost);
    EXPECT_NEAR(variable.getBoost(), params.maxBoost, 0.1 * params.maxBoost);
    EXPECT_LT(variable.getExhaustBackPressure(), wastegated.getExhaustBackPressure());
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

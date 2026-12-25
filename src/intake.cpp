#include "../include/intake.h"

#include "../include/units.h"
#include "../include/turbocharger.h"
#include "../include/utilities.h"

#include <cmath>

Intake::Intake() {
    m_inputFlowK = 0;
    m_idleFlowK = 0;
    m_flow = 0;
    m_throttle = 1.0;
    m_idleThrottlePlatePosition = 0.0;
    m_crossSectionArea = 0.0;
    m_flowRate = 0;
    m_totalFuelInjected = 0;
    m_molecularAfr = 0;
    m_runnerLength = 0;
    m_velocityDecay = 0;
    m_premixFuel = true;
    m_overrunPressure = 0;
    m_turbocharger = nullptr;
}

Intake::~Intake() {
    /* void */
}

void Intake::initialize(Parameters &params) {
    const double width = std::sqrt(params.CrossSectionArea);
    m_system.initialize(
        units::pressure(1.0, units::atm),
        params.volume,
        units::celcius(25.0));
    m_system.setGeometry(
        width,
        params.volume / params.CrossSectionArea,
        1.0,
        0.0);

    m_atmosphere.initialize(
        units::pressure(1.0, units::atm),
        units::volume(1000.0, units::m3),
        units::celcius(25.0));
    m_atmosphere.setGeometry(
        units::distance(100.0, units::m),
        units::distance(100.0, units::m),
        1.0,
        0.0);

    m_inputFlowK = params.InputFlowK;
    m_molecularAfr = params.MolecularAfr;
    m_idleFlowK = params.IdleFlowK;
    m_idleThrottlePlatePosition = params.IdleThrottlePlatePosition;
    m_runnerLength = params.RunnerLength;
    m_crossSectionArea = params.CrossSectionArea;
    m_velocityDecay = params.VelocityDecay;
    m_runnerFlowRate = params.RunnerFlowRate;
    m_premixFuel = params.PremixFuel;
    m_overrunPressure = params.OverrunPressure;
}

void Intake::destroy() {
    /* void */
}

namespace {
    // Air (taken as 3 parts inert to 1 of oxygen) with `afr` mol of it per mol of fuel; no fuel at all without one.
    GasSystem::Mix airFuelMix(double afr, bool withFuel) {
        const double p_air = withFuel ? afr / (1 + afr) : 1.0;
        GasSystem::Mix mix;
        mix.p_fuel = 1 - p_air;
        mix.p_inert = p_air * 0.75;
        mix.p_o2 = p_air * 0.25;
        return mix;
    }
}

void Intake::process(double dt) {
    // What comes past the throttle plate: the carburettor's (or port injection's) mixture, slightly rich of ideal,
    // or air alone when the fuel is injected into the cylinders (a diesel).
    constexpr double MainCircuitRichness = 0.8;  // air per fuel, as a share of the ideal
    constexpr double IdleCircuitAfr = 2.0;       // mol of air per mol of fuel: the idle circuit is very rich
    const double mainAfr = MainCircuitRichness * m_molecularAfr * 4;
    const GasSystem::Mix mainMix = airFuelMix(mainAfr, m_premixFuel);
    const GasSystem::Mix idleMix = airFuelMix(IdleCircuitAfr, true);

    const double throttle = getThrottlePlatePosition();
    const double flowAttenuation = std::cos(throttle * constants::pi / 2);

    GasSystem::FlowParameters flowParams;
    flowParams.crossSectionArea_0 = units::area(10, units::m2);
    flowParams.crossSectionArea_1 = m_crossSectionArea;
    flowParams.direction_x = 0.0;
    flowParams.direction_y = -1.0;
    flowParams.dt = dt;
    flowParams.system_0 = &m_atmosphere;
    flowParams.system_1 = &m_system;

    m_atmosphere.reset(sourcePressure(), sourceTemperature(), mainMix);
    double overrunValve = 0;
    if (m_overrunPressure > 0) {
        // Fully open a quarter below the set pressure, this large beside the open throttle.
        constexpr double OverrunValveSize = 0.25;
        overrunValve = OverrunValveSize * clamp((m_overrunPressure - m_system.pressure()) / (0.25 * m_overrunPressure));
    }

    flowParams.k_flow = std::fmax(flowAttenuation, overrunValve) * m_inputFlowK;
    m_flow = m_system.flow(flowParams);

    // The idle circuit bypasses the plate; an air-only intake has none.
    double idleCircuitFlow = 0.0;
    if (m_premixFuel) {
        m_atmosphere.reset(sourcePressure(), sourceTemperature(), idleMix);
        flowParams.k_flow = m_idleFlowK;
        idleCircuitFlow = m_system.flow(flowParams);
    }

    m_system.dissipateExcessVelocity();
    m_system.updateVelocity(dt, m_velocityDecay);

    if (m_turbocharger != nullptr) {
        // The air came out of the turbo's charge pipes (the fuel did not), or was pushed back into them.
        m_turbocharger->drawCharge((1.0 - mainMix.p_fuel) * m_flow, m_system.temperature());
        m_turbocharger->drawCharge((1.0 - idleMix.p_fuel) * idleCircuitFlow, m_system.temperature());
    }

    if (m_flow > 0) {
        m_totalFuelInjected += mainMix.p_fuel * m_flow;
    }

    if (idleCircuitFlow > 0) {
        m_totalFuelInjected += idleMix.p_fuel * idleCircuitFlow;
    }
}

double Intake::sourcePressure() const {
    return (m_turbocharger != nullptr)
        ? m_turbocharger->getChargePressure()
        : units::pressure(1.0, units::atm);
}

double Intake::sourceTemperature() const {
    return (m_turbocharger != nullptr)
        ? m_turbocharger->getChargeTemperature()
        : units::celcius(25.0);
}

#include "../include/turbocharger.h"

#include "../include/constants.h"
#include "../include/units.h"

#include <algorithm>
#include <cmath>

namespace {
    constexpr double kAmbientTemperature = 298.0;
    constexpr double kAtmosphere = units::pressure(1.0, units::atm);

    // The gases are the simulation's: diatomic. Molar heat capacity at constant pressure, and the exponent of an
    // isentropic change, T2 / T1 = (P2 / P1)^kIsentropic.
    constexpr double kHeatCapacity = 3.5 * constants::R;
    constexpr double kIsentropic = 2.0 / 7.0;

    // The design point, where boost reaches the wastegate's set point with the wastegate shut: the exhaust flow (per
    // spoolFlow) and its temperature.
    constexpr double kDesignFlow = 1.5;
    constexpr double kDesignTemperature = 1100.0;

    // Limits of a believable turbine efficiency (it is worked out from the back pressure at the design point).
    constexpr double kMinTurbineEfficiency = 0.2;
    constexpr double kMaxTurbineEfficiency = 0.85;

    // The turbine housing's volume, as the time its gas takes to pass the turbine at the design point (s).
    constexpr double kHousingTime = 0.008;

    // Wide open, the wastegate passes this many times the turbine's flow besides it; so much does a variable turbine
    // gain with its vanes open.
    constexpr double kWastegateSize = 2.5;
    constexpr double kVaneSize = 2.5;

    // The compressor: its flow at full shaft speed against no pressure (per spoolFlow), and how quickly the air in it
    // follows a change of pressure (s).
    constexpr double kMaxAirFlow = 8.0;
    constexpr double kAirFlowTime = 0.003;
    // The least work it does on the air, as a share of the work at little flow: free flow is not free.
    constexpr double kFreeFlowWork = 0.5;

    // Shaft losses, as shares of the turbine's power at the design point: the bearings', and a stalled compressor's
    // (at full speed, below kStallFlow of the flow it can pass).
    constexpr double kBearingLoss = 0.03;
    constexpr double kStallLoss = 0.3;
    constexpr double kStallFlow = 0.1;

    // The turbine loses its grip on the gas as the shaft overspeeds: no work left at this speed.
    constexpr double kRunawaySpeed = 1.3;

    // Throttle opening above which the blow-off valve re-arms, and below which a closing throttle opens it.
    constexpr double kArmOpening = 0.5;
    constexpr double kFireOpening = 0.2;

    // Smoothing times (s) of the reported exhaust flow and temperature, and of the throttle's opening.
    constexpr double kFlowTime = 0.05;
    constexpr double kTemperatureTime = 0.2;
    constexpr double kOpeningTime = 0.03;

    // Time in which the charge pipes empty through the open blow-off valve, or back through a surging compressor (s).
    constexpr double kBlowOffVentTime = 0.12;
    constexpr double kSurgeBleedTime = 0.45;

    // The wastegate's actuator: opening per unit of overshoot of the set point, at once and per second.
    constexpr double kWastegateGain = 4.0;
    constexpr double kWastegateRate = 4.0;
    // The vanes' actuator is gentler: opening them first lets the gas held up in the exhaust rush through the turbine,
    // which speeds it up before it slows down, and a hasty actuator hunts.
    constexpr double kVaneGain = 1.5;
    constexpr double kVaneRate = 2.0;

    // Surge (flutter at 1): the share of its pressure the stalled compressor can no longer hold.
    constexpr double kSurgeCollapse = 0.6;

    // A closing throttle fires the blow-off valve (or surge) only above this fraction of the boost set point; the
    // event's size is that fraction, to this limit; the events die away with these times (s).
    constexpr double kEventThreshold = 0.25;
    constexpr double kEventLimit = 1.2;
    constexpr double kBlowOffDecayTime = 0.35;
    constexpr double kFlutterDecayTime = 0.7;

    // Sound: the whine that remains with the throttle shut, and the flutter's rate (Hz) from a light surge to a
    // full one.
    constexpr double kWhineClosedThrottle = 0.35;
    constexpr double kFlutterRateLight = 26.0;
    constexpr double kFlutterRateFull = 14.0;

    double approach(double value, double target, double dt, double tau) {
        return value + (target - value) * (1.0 - std::exp(-dt / tau));
    }

    // Flow through an opening from P0, T0 to P1, T1 (mol/s; negative the other way).
    double orifice(double k, double P0, double T0, double P1, double T1) {
        static const double limit = GasSystem::chokedFlowLimit(5);
        static const double choked = GasSystem::chokedFlowRate(5);
        return GasSystem::flowRate(k, P0, P1, T0, T1, GasSystem::heatCapacityRatio(5), limit, choked);
    }

    // The opening through which `volume` empties in about `time`, at ambient temperature.
    double emptyingK(double volume, double time) {
        return volume / (time * GasSystem::chokedFlowRate(5) * std::sqrt(constants::R * kAmbientTemperature));
    }

    // Isentropic temperature rise of ambient air compressed by `ratio`, as a share of its temperature.
    double head(double ratio) {
        return (ratio > 1.0) ? std::pow(ratio, kIsentropic) - 1.0 : 0.0;
    }

    double energyPerMol(double temperature) {
        return GasSystem::kineticEnergyPerMol(temperature, 5);
    }

    GasSystem::Mix air() {
        GasSystem::Mix mix;
        mix.p_inert = 0.75;
        mix.p_o2 = 0.25;
        return mix;
    }
}

Turbocharger::Turbocharger() {
    m_index = -1;
    m_boostsIntake = false;
    m_stepAmount = m_stepEnergy = 0;
    m_flow = m_airFlow = 0;
    m_temperature = kAmbientTemperature;
    m_turbinePower = m_compressorPower = 0;
    m_energy = m_shaft = m_boost = m_wastegateIntegral = m_wastegate = m_opening = 0;
    m_armed = false;
    m_blowOff = m_flutter = 0;

    initialize(Parameters());
}

Turbocharger::~Turbocharger() {
    /* void */
}

void Turbocharger::initialize(const Parameters &params) {
    m_params = params;

    // The design point: a shut wastegate, and the turbine just carrying the compressor at the set point (or near the
    // most the compressor can do, if the set point is beyond it).
    const double reachable = 0.9 * std::max(params.maxPressureRatio - 1.0, 0.01) * kAtmosphere;
    const double boost = (params.maxBoost > 0) ? std::min(params.maxBoost, reachable) : reachable;
    const double flow = kDesignFlow * params.spoolFlow;
    const double efficiency = std::clamp(params.compressorEfficiency, 0.1, 1.0);
    const double work = kHeatCapacity * kAmbientTemperature * head(1.0 + boost / kAtmosphere) / efficiency;
    m_designPower = (1.0 + kBearingLoss) * work * flow;

    // The turbine passes that flow at the back pressure asked for, and turns enough of the drop into work.
    const double backPressure = kAtmosphere + std::max(params.backPressureRatio, 0.1) * boost;
    const double drop = kHeatCapacity * kDesignTemperature * (1.0 - std::pow(kAtmosphere / backPressure, kIsentropic));
    m_turbineEfficiency = std::clamp(m_designPower / (flow * drop), kMinTurbineEfficiency, kMaxTurbineEfficiency);
    m_turbineK = flow / orifice(1.0, backPressure, kDesignTemperature, kAtmosphere, kAmbientTemperature);
    m_wastegateK = (params.variableGeometry ? kVaneSize : kWastegateSize) * m_turbineK;

    m_maxHead = head(std::max(params.maxPressureRatio, 1.01));
    m_maxAirFlow = kMaxAirFlow * params.spoolFlow;
    // Standing still it is a hole in the pipe: its full flow at a tenth of an atmosphere.
    m_compressorK = m_maxAirFlow
        / orifice(1.0, kAtmosphere, kAmbientTemperature, 0.9 * kAtmosphere, kAmbientTemperature);
    m_surgeK = emptyingK(params.chargeVolume, kSurgeBleedTime);
    m_blowOffK = emptyingK(params.chargeVolume, kBlowOffVentTime);

    const double housing = kHousingTime * flow * constants::R * kDesignTemperature / backPressure;
    m_housing.initialize(kAtmosphere, housing, kAmbientTemperature);
    m_charge.initialize(kAtmosphere, params.chargeVolume, kAmbientTemperature, air());
}

void Turbocharger::addExhaust(double amount, double temperature) {
    if (amount > 0) {
        m_stepAmount += amount;
        m_stepEnergy += amount * temperature;
        m_housing.gainN(amount, energyPerMol(temperature));
    }
    else if (amount < 0) {
        m_housing.loseN(std::min(-amount, 0.5 * m_housing.n()), m_housing.kineticEnergyPerMol());
    }
}

void Turbocharger::drawCharge(double amount, double temperature) {
    if (amount > 0) {
        m_charge.loseN(std::min(amount, 0.5 * m_charge.n()), m_charge.kineticEnergyPerMol());
    }
    else if (amount < 0) {
        m_charge.gainN(-amount, energyPerMol(temperature), air());
    }
}

void Turbocharger::process(double dt, double throttleOpening) {
    if (dt <= 0) return;

    const double flow = m_stepAmount / dt;
    const double temperature = (m_stepAmount > 0) ? m_stepEnergy / m_stepAmount : m_temperature;
    m_stepAmount = m_stepEnergy = 0;
    m_flow = approach(m_flow, flow, dt, kFlowTime);
    m_temperature = approach(m_temperature, temperature, dt, kTemperatureTime);
    m_opening = approach(m_opening, std::clamp(throttleOpening, 0.0, 1.0), dt, kOpeningTime);

    // Heard only: no intake draws from the pipes, so an engine breathing what it exhausts is assumed.
    if (!m_boostsIntake) drawCharge(m_flow * dt, kAmbientTemperature);

    processTurbine(dt);
    processCompressor(dt);
    processShaft(dt);

    // The wastegate's actuator: opens with the overshoot, integrating, so boost settles at the set point.
    if (m_params.maxBoost > 0) {
        const double overshoot = (m_boost - m_params.maxBoost) / m_params.maxBoost;
        const double gain = m_params.variableGeometry ? kVaneGain : kWastegateGain;
        const double rate = m_params.variableGeometry ? kVaneRate : kWastegateRate;
        m_wastegateIntegral = std::clamp(m_wastegateIntegral + dt * rate * overshoot, 0.0, 1.0);
        m_wastegate = std::clamp(m_wastegateIntegral + gain * overshoot, 0.0, 1.0);
    }

    // Blow-off / surge: a throttle closing under boost.
    if (m_opening > kArmOpening) {
        m_armed = true;
    }
    else if (m_armed && m_opening < kFireOpening) {
        m_armed = false;
        const double size = (m_params.maxBoost > 0) ? m_boost / m_params.maxBoost : 0.0;
        if (size > kEventThreshold) {
            if (m_params.blowOffValve) m_blowOff = std::max(m_blowOff, std::min(size, kEventLimit));
            else m_flutter = std::max(m_flutter, std::min(size, kEventLimit));
        }
    }
    m_blowOff *= std::exp(-dt / kBlowOffDecayTime);
    m_flutter *= std::exp(-dt / kFlutterDecayTime);
}

void Turbocharger::processTurbine(double dt) {
    const double pressure = m_housing.pressure();
    const double temperature = m_housing.temperature();

    const double bypassK = m_params.variableGeometry ? 0.0 : m_wastegate * m_wastegateK;
    const double turbineK = m_turbineK + (m_params.variableGeometry ? m_wastegate * m_wastegateK : 0.0);
    const double turbine = orifice(turbineK, pressure, temperature, kAtmosphere, kAmbientTemperature);
    const double wastegate = orifice(bypassK, pressure, temperature, kAtmosphere, kAmbientTemperature);
    const double out = (turbine + wastegate) * dt;
    if (out > 0) {
        m_housing.loseN(std::min(out, 0.5 * m_housing.n()), m_housing.kineticEnergyPerMol());
    }
    else if (out < 0) {
        m_housing.gainN(-out, energyPerMol(kAmbientTemperature));
    }

    m_turbinePower = 0;
    if (turbine > 0) {
        const double grip = std::clamp((kRunawaySpeed - m_shaft) / (kRunawaySpeed - 1.0), 0.0, 1.0);
        m_turbinePower = grip * m_turbineEfficiency * turbine * kHeatCapacity * temperature
            * (1.0 - std::pow(kAtmosphere / pressure, kIsentropic));
    }
}

void Turbocharger::processCompressor(double dt) {
    const double pressure = m_charge.pressure();
    const double temperature = m_charge.temperature();

    // At a given shaft speed the compressor holds some pressure (its head, rising with the square of the speed) with
    // hardly any flow, and passes more the less it has to push against. Pressed beyond what it holds, it leaks back.
    const double needed = head(pressure / kAtmosphere);
    const double held = m_maxHead * m_energy * (1.0 - kSurgeCollapse * std::min(m_flutter, 1.0));
    double flow = 0;
    if (needed > held) {
        const double heldPressure = kAtmosphere * std::pow(1.0 + held, 1.0 / kIsentropic);
        flow = -orifice(m_surgeK, pressure, temperature, heldPressure, kAmbientTemperature);
    }
    else {
        if (held > 0) flow = m_maxAirFlow * m_shaft * std::cbrt(1.0 - needed / held);
        if (pressure < kAtmosphere) {
            flow += orifice(m_compressorK, kAtmosphere, kAmbientTemperature, pressure, temperature);
        }
    }
    m_airFlow = approach(m_airFlow, flow, dt, kAirFlowTime);

    // The work done heats the air; the intercooler takes a share of that heat back out.
    const double efficiency = std::clamp(m_params.compressorEfficiency, 0.1, 1.0);
    const double rise = kAmbientTemperature * std::max(needed, kFreeFlowWork * held) / efficiency;
    m_compressorPower = std::max(m_airFlow, 0.0) * kHeatCapacity * rise;
    const double cooling = std::clamp(m_params.intercoolerEffectiveness, 0.0, 1.0);
    drawCharge(-m_airFlow * dt, kAmbientTemperature + (1.0 - cooling) * rise);

    if (m_params.blowOffValve && m_opening < kFireOpening && m_charge.pressure() > kAtmosphere) {
        drawCharge(
            dt * orifice(m_blowOffK, m_charge.pressure(), m_charge.temperature(), kAtmosphere, kAmbientTemperature),
            kAmbientTemperature);
    }

    m_boost = m_charge.pressure() - kAtmosphere;
}

void Turbocharger::processShaft(double dt) {
    const double stall = (m_shaft > 0)
        ? std::clamp(1.0 - m_airFlow / (kStallFlow * m_maxAirFlow * m_shaft), 0.0, 1.0)
        : 0.0;
    const double loss = m_designPower * m_energy * (kBearingLoss + kStallLoss * stall);
    const double inertia = m_designPower * std::max(m_params.spoolTime, 0.01);  // J at full speed
    m_energy = std::max(m_energy + dt * (m_turbinePower - m_compressorPower - loss) / inertia, 0.0);
    m_shaft = std::sqrt(m_energy);
}

double Turbocharger::getChargePressure() const {
    return m_boostsIntake ? m_charge.pressure() : kAtmosphere;
}

double Turbocharger::getChargeTemperature() const {
    return m_boostsIntake ? m_charge.temperature() : kAmbientTemperature;
}

double Turbocharger::getExhaustBackPressure() const {
    return m_boostsIntake ? m_housing.pressure() : kAtmosphere;
}

double Turbocharger::getExhaustBackTemperature() const {
    return m_boostsIntake ? m_housing.temperature() : kAmbientTemperature;
}

TurboControls Turbocharger::getControls() const {
    const double v = m_params.volume;
    TurboControls controls;
    controls.shaftSpeed = static_cast<float>(m_shaft);
    controls.whine = static_cast<float>(v * m_params.whineVolume * m_energy * (kWhineClosedThrottle + (1.0 - kWhineClosedThrottle) * m_opening));
    controls.whoosh = static_cast<float>(v * m_params.whooshVolume * m_energy * m_opening);
    controls.blowOff = static_cast<float>(v * m_params.blowOffVolume * m_blowOff);
    controls.flutter = static_cast<float>(v * m_params.flutterVolume * m_flutter);
    controls.flutterRate = static_cast<float>(kFlutterRateLight - (kFlutterRateLight - kFlutterRateFull) * std::min(m_flutter, 1.0));
    controls.wastegate = m_params.variableGeometry ? 0.0f : static_cast<float>(v * m_params.wastegateVolume * m_wastegate * m_opening * m_energy);
    controls.bypass = m_params.variableGeometry ? 0.0f : static_cast<float>(m_wastegate);
    return controls;
}

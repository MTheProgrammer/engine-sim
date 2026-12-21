#include "../include/turbocharger.h"

#include <algorithm>
#include <cmath>

namespace {
    // Exhaust gas temperature at which the turbine delivers its full rated energy, and ambient (no energy).
    constexpr double kReferenceTemperature = 1100.0;
    constexpr double kAmbientTemperature = 298.0;

    // Throttle opening above which the blow-off valve re-arms, and below which a closing throttle fires it.
    constexpr double kArmOpening = 0.5;
    constexpr double kFireOpening = 0.2;

    // Smoothing times (s): the exhaust pulses' flow and temperature as the shaft sees them, the throttle's opening,
    // boost building behind an open throttle, and boost leaving once the throttle shuts: through the blow-off
    // valve, or back through the surging compressor.
    constexpr double kFlowTime = 0.05;
    constexpr double kTemperatureTime = 0.2;
    constexpr double kOpeningTime = 0.03;
    constexpr double kBoostRiseTime = 0.05;
    constexpr double kBlowOffVentTime = 0.12;
    constexpr double kSurgeBleedTime = 0.45;

    // The share of the turbine's drive a fully open wastegate takes away, and how fast the wastegate moves:
    // openings per second for boost at twice its set point.
    constexpr double kWastegateBypass = 0.9;
    constexpr double kWastegateRate = 4.0;

    // The shaft slows this many times more slowly than it spools, and surge (flutter at 1) brakes it this much more.
    constexpr double kSpoolDownRatio = 2.5;
    constexpr double kSurgeBraking = 3.0;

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
}

Turbocharger::Turbocharger() {
    m_index = -1;
    m_boostsIntake = false;
    m_stepAmount = m_stepEnergy = 0;
    m_flow = 0;
    m_temperature = kAmbientTemperature;
    m_energy = m_shaft = m_boost = m_wastegate = m_opening = 0;
    m_armed = false;
    m_blowOff = m_flutter = 0;
}

Turbocharger::~Turbocharger() {
    /* void */
}

void Turbocharger::initialize(const Parameters &params) {
    m_params = params;
}

void Turbocharger::addExhaust(double amount, double temperature) {
    if (amount <= 0) return;
    m_stepAmount += amount;
    m_stepEnergy += amount * temperature;
}

void Turbocharger::process(double dt, double throttleOpening) {
    if (dt <= 0) return;

    // The exhaust pulses smoothed to the shaft's view of them.
    const double flow = m_stepAmount / dt;
    const double temperature = (m_stepAmount > 0) ? m_stepEnergy / m_stepAmount : m_temperature;
    m_stepAmount = m_stepEnergy = 0;
    m_flow = approach(m_flow, flow, dt, kFlowTime);
    m_temperature = approach(m_temperature, temperature, dt, kTemperatureTime);
    m_opening = approach(m_opening, std::clamp(throttleOpening, 0.0, 1.0), dt, kOpeningTime);

    // Shaft energy: the turbine's share of the exhaust enthalpy against the compressor's load, which grows with the
    // same flow, so the free-running energy saturates; below the spool flow the turbine barely turns it (a threshold,
    // as a turbo comes on boost). Cold exhaust (idle, overrun) carries little energy. The wastegate bypasses the
    // turbine.
    const double heat = std::clamp(
        (m_temperature - kAmbientTemperature) / (kReferenceTemperature - kAmbientTemperature), 0.0, 1.0);
    const double flow2 = m_flow * m_flow;
    const double flowShare = flow2 / (flow2 + m_params.spoolFlow * m_params.spoolFlow);
    const double target = heat * flowShare * (1.0 - kWastegateBypass * m_wastegate);
    const double surgeBrake = 1.0 + kSurgeBraking * m_flutter;
    const double tau = (target > m_energy)
        ? m_params.spoolTime
        : kSpoolDownRatio * m_params.spoolTime / surgeBrake;
    m_energy = approach(m_energy, target, dt, tau);
    m_shaft = std::sqrt(std::max(m_energy, 0.0));

    // Boost upstream of the throttle: the compressor's pressure rise while air flows through; once the throttle
    // shuts, the blow-off valve vents it quickly, or it bleeds back through the surging compressor.
    const double compressorBoost = (m_params.maxPressureRatio - 1.0) * units::pressure(1.0, units::atm) * m_energy;
    const bool open = m_opening > kFireOpening;
    if (open) {
        m_boost = approach(m_boost, compressorBoost, dt, kBoostRiseTime);
    }
    else {
        m_boost = approach(m_boost, 0.0, dt, m_params.blowOffValve ? kBlowOffVentTime : kSurgeBleedTime);
    }

    // Wastegate: opens in proportion to the overshoot, integrating, so boost settles at the set point.
    if (m_params.maxBoost > 0) {
        m_wastegate += dt * kWastegateRate * (m_boost - m_params.maxBoost) / m_params.maxBoost;
        m_wastegate = std::clamp(m_wastegate, 0.0, 1.0);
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

double Turbocharger::getChargePressure() const {
    const double atmosphere = units::pressure(1.0, units::atm);
    return m_boostsIntake
        ? atmosphere + std::max(m_boost, 0.0)
        : atmosphere;
}

double Turbocharger::getChargeTemperature() const {
    if (!m_boostsIntake) return kAmbientTemperature;

    // Compression heats the air by the isentropic rise over the compressor's efficiency; the intercooler takes a
    // share of that heat back out.
    const double ratio = getChargePressure() / units::pressure(1.0, units::atm);
    const double efficiency = std::clamp(m_params.compressorEfficiency, 0.1, 1.0);
    const double compressed =
        kAmbientTemperature * (1.0 + (std::pow(ratio, 0.4 / 1.4) - 1.0) / efficiency);
    const double cooling = std::clamp(m_params.intercoolerEffectiveness, 0.0, 1.0);
    return compressed - cooling * (compressed - kAmbientTemperature);
}

double Turbocharger::getExhaustBackPressure() const {
    const double atmosphere = units::pressure(1.0, units::atm);
    return m_boostsIntake
        ? atmosphere + m_params.backPressureRatio * std::max(m_boost, 0.0)
        : atmosphere;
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
    controls.wastegate = static_cast<float>(v * m_params.wastegateVolume * m_wastegate * m_opening * m_energy);
    return controls;
}

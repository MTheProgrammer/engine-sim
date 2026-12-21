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
    m_flow = approach(m_flow, flow, dt, 0.05);
    m_temperature = approach(m_temperature, temperature, dt, 0.2);
    m_opening = approach(m_opening, std::clamp(throttleOpening, 0.0, 1.0), dt, 0.03);

    // Shaft energy: the turbine's share of the exhaust enthalpy against the compressor's load, which grows with the
    // same flow, so the free-running energy saturates; below the spool flow the turbine barely turns it (a threshold,
    // as a turbo comes on boost). Cold exhaust (idle, overrun) carries little energy. The wastegate bypasses the
    // turbine.
    const double heat = std::clamp(
        (m_temperature - kAmbientTemperature) / (kReferenceTemperature - kAmbientTemperature), 0.0, 1.0);
    const double flow2 = m_flow * m_flow;
    const double flowShare = flow2 / (flow2 + m_params.spoolFlow * m_params.spoolFlow);
    const double target = heat * flowShare * (1.0 - 0.9 * m_wastegate);
    const double surgeBrake = 1.0 + 3.0 * m_flutter;
    const double tau = (target > m_energy)
        ? m_params.spoolTime
        : 2.5 * m_params.spoolTime / surgeBrake;
    m_energy = approach(m_energy, target, dt, tau);
    m_shaft = std::sqrt(std::max(m_energy, 0.0));

    // Boost upstream of the throttle: the compressor's pressure rise while air flows through; once the throttle
    // shuts, the blow-off valve vents it quickly, or it bleeds back through the surging compressor.
    const double compressorBoost = (m_params.maxPressureRatio - 1.0) * units::pressure(1.0, units::atm) * m_energy;
    const bool open = m_opening > kFireOpening;
    if (open) {
        m_boost = approach(m_boost, compressorBoost, dt, 0.05);
    }
    else {
        m_boost = approach(m_boost, 0.0, dt, m_params.blowOffValve ? 0.12 : 0.45);
    }

    // Wastegate: opens in proportion to the overshoot, integrating, so boost settles at the set point.
    if (m_params.maxBoost > 0) {
        m_wastegate += dt * 4.0 * (m_boost - m_params.maxBoost) / m_params.maxBoost;
        m_wastegate = std::clamp(m_wastegate, 0.0, 1.0);
    }

    // Blow-off / surge: a throttle closing under boost.
    if (m_opening > kArmOpening) {
        m_armed = true;
    }
    else if (m_armed && m_opening < kFireOpening) {
        m_armed = false;
        const double size = (m_params.maxBoost > 0) ? m_boost / m_params.maxBoost : 0.0;
        if (size > 0.25) {
            if (m_params.blowOffValve) m_blowOff = std::max(m_blowOff, std::min(size, 1.2));
            else m_flutter = std::max(m_flutter, std::min(size, 1.2));
        }
    }
    m_blowOff *= std::exp(-dt / 0.35);
    m_flutter *= std::exp(-dt / 0.7);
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
    controls.whine = static_cast<float>(v * m_params.whineVolume * m_energy * (0.35 + 0.65 * m_opening));
    controls.whoosh = static_cast<float>(v * m_params.whooshVolume * m_energy * m_opening);
    controls.blowOff = static_cast<float>(v * m_params.blowOffVolume * m_blowOff);
    controls.flutter = static_cast<float>(v * m_params.flutterVolume * m_flutter);
    controls.flutterRate = static_cast<float>(26.0 - 12.0 * std::min(m_flutter, 1.0));
    controls.wastegate = static_cast<float>(v * m_params.wastegateVolume * m_wastegate * m_opening * m_energy);
    return controls;
}

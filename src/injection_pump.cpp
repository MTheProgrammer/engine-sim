#include "../include/injection_pump.h"

#include "../include/utilities.h"

#include <cmath>

InjectionPump::InjectionPump() {
    /* void */
}

void InjectionPump::initialize(const Parameters &params) {
    m_params = params;
}

double InjectionPump::getFuelDemand(double pedal) const {
    const double speed = std::fabs(m_params.crankshaft->m_body.v_theta);

    // Low-idle governor: more fuel the further the engine falls below idle.
    double idle = 0.0;
    if (m_params.idleSpeed > 0) {
        idle = clamp(m_params.idleGovernorGain * (m_params.idleSpeed - speed) / m_params.idleSpeed);
    }

    double demand = std::fmax(clamp(pedal), idle);

    // High-idle governor: the fuel tapers off up to the governed speed.
    if (m_params.governedSpeed > 0) {
        const double droop = std::fmax(m_params.governorDroop, 1E-6);
        demand *= clamp((m_params.governedSpeed - speed) / droop);
    }

    return demand;
}

double InjectionPump::getInjectionQuantity(double pedal) const {
    if (m_params.fullLoadFuel == nullptr) return 0.0;

    const double speed = std::fabs(m_params.crankshaft->m_body.v_theta);
    return getFuelDemand(pedal) * std::fmax(m_params.fullLoadFuel->sampleTriangle(speed), 0.0);
}

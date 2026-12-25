#include "../include/direct_throttle_linkage.h"

#include "../include/engine.h"

#include <cmath>

DirectThrottleLinkage::DirectThrottleLinkage() {
    m_gamma = 1.0;
    m_throttlePosition = 1.0;
    m_linkagePosition = 1.0;
    m_platePosition = 1.0;
}

DirectThrottleLinkage::~DirectThrottleLinkage() {
    /* void */
}

void DirectThrottleLinkage::initialize(const Parameters &params) {
    m_gamma = params.gamma;
}

void DirectThrottleLinkage::setSpeedControl(double s) {
    Throttle::setSpeedControl(s);
    m_throttlePosition = 1 - std::pow(s, m_gamma);
}

void DirectThrottleLinkage::update(double dt, Engine *engine) {
    Throttle::update(dt, engine);

    // The plate takes some time to travel: the control is set once per frame, in steps, and a plate that jumped with
    // it would slam the air in the intake (heard as a click). Two lags in a row, so it starts and stops smoothly.
    // It opens as fast as it is stamped on; it shuts more gently (a foot lifting, the dashpot).
    constexpr double OpeningTime = 0.012, ClosingTime = 0.035;
    const double plateTime = (m_throttlePosition > m_platePosition) ? ClosingTime : OpeningTime;
    const double s = dt / (plateTime + dt);
    m_linkagePosition += s * (m_throttlePosition - m_linkagePosition);
    m_platePosition += s * (m_linkagePosition - m_platePosition);

    engine->setThrottle(m_platePosition);
}

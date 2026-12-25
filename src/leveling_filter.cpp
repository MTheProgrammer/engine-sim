#include "../include/leveling_filter.h"

#include <cmath>

LevelingFilter::LevelingFilter() {
    m_peak = 30000.0;
    m_attenuation = 1.0;
    p_target = 30000.0;
    p_minLevel = 0.0;
    p_maxLevel = 1.0;
    p_reference = 30000.0;
    p_strength = 1.0;
    p_release = 0.999f;
}

LevelingFilter::~LevelingFilter() {
    /* void */
}

float LevelingFilter::f(float sample) {
    m_peak = p_release * m_peak;
    if (std::abs(sample) > m_peak) {
        m_peak = std::abs(sample);
    }

    if (m_peak == 0) return 0;

    // Nothing gets louder than the target: what exceeds the reference is levelled fully.
    const float raw_attenuation = (m_peak >= p_reference)
        ? p_target / m_peak
        : (p_target / p_reference) * std::pow(p_reference / m_peak, p_strength);

    float attenuation = raw_attenuation;
    if (attenuation < p_minLevel) attenuation = p_minLevel;
    else if (attenuation > p_maxLevel) attenuation = p_maxLevel;

    m_attenuation = 0.9f * m_attenuation + 0.1f * attenuation;

    return sample * m_attenuation;
}

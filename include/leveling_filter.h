#ifndef ATG_ENGINE_SIM_LEVELING_FILTER_H
#define ATG_ENGINE_SIM_LEVELING_FILTER_H

#include "filter.h"

#include "function.h"

// Brings a signal towards p_target by its recent peak. p_strength is how far: 1, every level becomes the target; 0,
// one fixed gain (p_target / p_reference) up to the reference; between, quieter passages stay that much quieter.
class LevelingFilter : public Filter {
    public:
        LevelingFilter();
        virtual ~LevelingFilter();

        virtual float f(float sample);
        float getAttenuation() const { return m_attenuation; }

    protected:
        float m_peak;
        float m_attenuation;

    public:
        float p_maxLevel;
        float p_minLevel;
        float p_target;
        float p_reference;      // the input's peak at full level
        float p_strength;
        float p_release;        // the peak's decay per sample
};

#endif /* ATG_ENGINE_SIM_LEVELING_FILTER_H */

#ifndef ATG_ENGINE_SIM_RANDOM_H
#define ATG_ENGINE_SIM_RANDOM_H

#include <cstdint>

// A small seeded generator (xorshift32) for the simulation's and the synthesizer's noise. Each user owns one, so
// nothing is shared between the simulation and audio threads (as rand() was) and a run repeats for given seeds.
class Random {
    public:
        explicit Random(uint32_t seed = 1) { setSeed(seed); }

        void setSeed(uint32_t seed) {
            // Spread the seed's bits (seeds are small consecutive numbers); xorshift's state must not be zero.
            m_state = seed * 2654435761u;
            if (m_state == 0) m_state = 1;
        }

        uint32_t next() {
            m_state ^= m_state << 13;
            m_state ^= m_state >> 17;
            m_state ^= m_state << 5;
            return m_state;
        }

        // 0..1
        double uniform() { return next() * (1.0 / 4294967295.0); }

        // -1..1
        double bipolar() { return 2.0 * uniform() - 1.0; }

    private:
        uint32_t m_state;
};

#endif /* ATG_ENGINE_SIM_RANDOM_H */

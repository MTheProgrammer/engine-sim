#ifndef ATG_ENGINE_SIM_EXHAUST_PIPES_H
#define ATG_ENGINE_SIM_EXHAUST_PIPES_H

#include "random.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// The pressure waves in one exhaust system, for its sound: each cylinder's gas leaves its port as a wave down its
// header; the headers meet at a collector, where a wave goes partly on into the tailpipe and partly back up every
// header; at the open end of the tailpipe most of it turns back. Hence a pipe's resonances, and the rhythm of headers
// of unequal length. A strong wave steepens on its way (its crest travels faster than its foot), which gives the
// rasp of an engine under load, and the gas rushing out of the end hisses.
//
// The waves are driven by the simulated gas. They act back on the cylinders where the simulator says so
// (PistonEngineSimulator::setPipeTuning).
class ExhaustPipes {
    public:
        struct Parameters {
            std::vector<double> headerLengths;  // m, one per cylinder
            double headerArea = 1.0E-3;         // m^2
            double tailpipeLength = 3.0;        // m
            double tailpipeArea = 2.0E-3;       // m^2
            double portReflection = 0.85;       // of a returning wave; 1 when portFlow answers to it (returning())
        };

    public:
        void initialize(const Parameters &params, double sampleRate, uint32_t seed);

        // One simulation step. portFlow: the gas leaving each cylinder, in m^3/s at atmospheric pressure;
        // temperature: of the gas in the headers (K). Returns the sound pressure at some distance from the open end:
        // the change of the flow out of it, as the pressure (Pa) of a wave of 200 Hz in a pipe of 81 cm^2.
        double step(const double *portFlow, double temperature);

        // The wave (Pa) that comes back up a header to its port in the next step.
        double returning(size_t header) const { return m_atPort[header]; }

        double soundSpeed() const { return m_soundSpeed; }  // in the headers (m/s)

    protected:
        // Of a jet at this speed (m/s), in the units of step(). soundSpeed: in its gas.
        double hiss(double speed, double soundSpeed);

        // A wave on its way through a pipe.
        class Line {
            public:
                void initialize(double longestDelay, double sampleRate);
                // Takes the wave at one end, returns it at the other, `delay` samples later. steepening: how much
                // sooner per Pa.
                double step(double in, double delay, double steepening);

            protected:
                std::vector<double> m_history;
                size_t m_write = 0;
                double m_last = 0;
                double m_smoothing = 1;
                double m_delay = -1;  // samples; negative: not known yet
        };

        Parameters m_params;
        double m_sampleRate = 10000;
        std::vector<Line> m_down, m_up;       // the headers', from the port and back to it
        Line m_tailDown, m_tailUp;
        std::vector<double> m_atPort;         // what comes back up to each port
        double m_atCollector = 0;             // what comes back up the tailpipe
        std::vector<double> m_fromCollector;  // what goes back up each header
        std::vector<double> m_arriving;
        double m_reflected = 0;
        double m_lastOutflow = 0;
        double m_meanFlow = 0;
        double m_hiss = 0;
        double m_soundSpeed = 0;
        Random m_noise;
};

#endif /* ATG_ENGINE_SIM_EXHAUST_PIPES_H */

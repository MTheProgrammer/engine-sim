#ifndef ATG_ENGINE_SIM_EXHAUST_SYSTEM_H
#define ATG_ENGINE_SIM_EXHAUST_SYSTEM_H

#include "part.h"

#include "gas_system.h"
#include "impulse_response.h"

class Turbocharger;

class ExhaustSystem : public Part {
    friend class Engine;

    public:
        struct Parameters {
            double length;
            double collectorCrossSectionArea;
            double outletFlowRate;
            double primaryTubeLength;
            double tailpipeLength = 0;  // collector to open end, for the sound (ExhaustPipes); 0: `length`
            double primaryFlowRate;
            double velocityDecay;
            double audioVolume;

            // How readily unburnt fuel lights in the hot headers (the crackle on the overrun): 1, as in a sports
            // exhaust; 0, never.
            double afterburn = 1.0;

            // The waves in the pipes act back on the cylinders: the lengths of the headers and the tailpipe shape the
            // torque. Not 0: they do.
            double pipeTuning = 0;

            ImpulseResponse *impulseResponse;
        };

    public:
        ExhaustSystem();
        virtual ~ExhaustSystem();

        void initialize(const Parameters &params);
        virtual void destroy();

        void process(double dt);

        inline int getIndex() const { return m_index; }
        inline double getLength() const { return m_length; }
        inline double getFlow() const { return m_flow; }
        inline double getAudioVolume() const { return m_audioVolume; }
        inline double getPrimaryFlowRate() const { return m_primaryFlowRate; }
        inline double getCollectorCrossSectionArea() const { return m_collectorCrossSectionArea; }
        inline double getPrimaryTubeLength() const { return m_primaryTubeLength; }
        inline double getTailpipeLength() const { return m_tailpipeLength; }
        inline double getVelocityDecay() const { return m_velocityDecay; }
        inline bool getPipeTuning() const { return m_pipeTuning; }
        inline double getAfterburn() const { return m_afterburn; }
        inline void setAfterburn(double afterburn) { m_afterburn = afterburn; }
        inline ImpulseResponse *getImpulseResponse() const { return m_impulseResponse; }

        inline GasSystem *getSystem() { return &m_system; }

        // The turbocharger this exhaust drives (several exhaust systems may share one), or none.
        inline void setTurbocharger(Turbocharger *turbocharger) { m_turbocharger = turbocharger; }
        inline Turbocharger *getTurbocharger() const { return m_turbocharger; }

    protected:
        GasSystem m_atmosphere;
        GasSystem m_system;

        ImpulseResponse *m_impulseResponse;
        Turbocharger *m_turbocharger;

        double m_length;
        double m_primaryTubeLength;
        double m_tailpipeLength;
        double m_collectorCrossSectionArea;
        double m_primaryFlowRate;
        double m_outletFlowRate;
        double m_audioVolume;
        double m_velocityDecay;
        double m_afterburn;
        bool m_pipeTuning;
        int m_index;

        double m_flow;
};

#endif /* ATG_ENGINE_SIM_EXHAUST_SYSTEM_H */

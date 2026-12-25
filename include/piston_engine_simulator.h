#ifndef ATG_ENGINE_SIM_PISTON_ENGINE_SIMULATOR_H
#define ATG_ENGINE_SIM_PISTON_ENGINE_SIMULATOR_H

#include "simulator.h"

#include "combustion_chamber.h"
#include "delay_filter.h"
#include "exhaust_pipes.h"
#include "derivative_filter.h"
#include "random.h"
#include "turbo_sound.h"
#include "vehicle_drag_constraint.h"

#include "scs.h"

#include <atomic>
#include <vector>

class PistonEngineSimulator : public Simulator {
    public:
        PistonEngineSimulator();
        virtual ~PistonEngineSimulator() override;

        virtual void loadSimulation(Engine *engine, Vehicle *vehicle, Transmission *transmission) override;

        virtual double getTotalExhaustFlow() const override;
        virtual void endFrame() override;
        virtual void destroy() override;

        // Steps of the gas flow in each step of the mechanism: most of the simulation's cost. 8 unless set; may change
        // while it runs, from any thread, so that a host can give distant engines fewer. It holds from the next step on.
        void setFluidSimulationSteps(int steps) { m_fluidSimulationSteps = (steps > 1) ? steps : 1; }
        int getFluidSimulationSteps() const { return m_fluidSimulationSteps; }
        int getFluidSimulationFrequency() const { return m_fluidSimulationSteps * getSimulationFrequency(); }

        virtual double getAverageOutputSignal() const override;

        // Whether the waves in the exhaust pipes act back on the cylinders, for every exhaust system. A loaded engine
        // starts with what its script says (pipe_tuning of exhaust_system).
        void setPipeTuning(bool tuned);

        // The pressure that the waves in an exhaust system's pipes travel at, over about 0.1 s.
        double getMeanExhaustPressure(int exhaustSystem) const {
            return m_pipes[static_cast<size_t>(exhaustSystem)].meanPressure;
        }

        DerivativeFilter m_derivativeFilter;

    protected:
        virtual void simulateStep_() override;
        virtual void writeToSynthesizer() override;
        virtual void simulationFrequencyChanged() override;

        void placeAndInitialize();
        void initializeDelayFilters();
        void initializeSound();
        void initializePipes();
        void updatePipeTuning();
        double exhaustGain(int cylinder) const;  // a cylinder's exhaust pressure (Pa) to the synthesizer's input
        void placeCylinder(int i);

    protected:
        // The rigid-body system holds pointers into these: sized once in loadSimulation, emptied in destroy.
        std::vector<atg_scs::FixedPositionConstraint> m_crankConstraints;
        std::vector<atg_scs::ClutchConstraint> m_crankshaftLinks;
        std::vector<atg_scs::RotationFrictionConstraint> m_crankshaftFrictionConstraints;
        std::vector<atg_scs::LineConstraint> m_cylinderWallConstraints;
        std::vector<atg_scs::LinkConstraint> m_linkConstraints;
        atg_scs::RigidBody m_vehicleMass;
        VehicleDragConstraint m_vehicleDrag;

        std::vector<DelayFilter> m_delayFilters;      // one per cylinder: its exhaust pulse's travel time
        std::vector<double> m_exhaustSamples;         // this step's, one per exhaust system

        struct Pipes {
            ExhaustPipes waves;
            ExhaustPipes tuning;            // those that act on the cylinders, driven by the flow they allow
            double meanPressure = 0;        // in the collector, over many cycles
            std::vector<int> cylinders;     // that this exhaust system serves
            std::vector<double> portFlow;   // this step's, one per cylinder of these
            double gain = 0;                // Pa to the synthesizer's input
        };
        std::vector<Pipes> m_pipes;                   // one per exhaust system
        std::vector<double> m_pipeSamples;            // this step's, likewise
        std::vector<TurboControls> m_turboControls;   // this step's, one per turbocharger
        double m_airDrawn;                            // this step's, into the intakes (mol)

        double m_lastGasPressure[EngineNoiseInput::Places];  // summed over the cylinders there, Pa
        bool m_gasPressureKnown;    // the last step's
        double m_airFlow[2];        // into the intakes, mol/s: smoothed once and twice

        // What strikes the block in a cylinder: its valves, and its piston on the wall.
        struct Impacts {
            double intakeLift = 0, exhaustLift = 0;  // the last step's
            double sideForce = 0;                    // likewise, of the gas on the piston
            int side = 0;                            // of the cylinder the piston is on: 1, -1 or not known yet
        };
        std::vector<Impacts> m_impacts;  // one per cylinder
        Random m_impactNoise;

        void addImpacts(int cylinder, EngineNoiseInput *noise);

        std::atomic<int> m_fluidSimulationSteps;
};

#endif /* ATG_ENGINE_SIM_PISTON_ENGINE_SIMULATOR_H */

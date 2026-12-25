#ifndef ATG_ENGINE_SIM_COMBUSTION_CHAMBER_H
#define ATG_ENGINE_SIM_COMBUSTION_CHAMBER_H

#include <vector>
#include "scs.h"

#include "piston.h"
#include "gas_system.h"
#include "cylinder_head.h"
#include "units.h"
#include "fuel.h"
#include "random.h"

class Engine;
class CombustionChamber : public atg_scs::ForceGenerator {
    public:
        struct Parameters {
            ::Piston *Piston;
            CylinderHead *Head;
            ::Fuel *Fuel;
            Function *MeanPistonSpeedToTurbulence;

            double StartingPressure;
            double StartingTemperature;
            double CrankcasePressure;
        };

        struct FlameEvent {
            double lit_n = 0;
            double total_n = 0;
            double percentageLit = 0;
            double efficiency = 1.0;
            double flameSpeed = 0.0;

            double lastVolume = 0.0;
            double travel_x = 0.0;
            double travel_y = 0.0;
            GasSystem::Mix globalMix;
        };

        // A diesel combustion event: fuel injected into hot compressed air, lighting by itself after the ignition
        // delay, burning first in a premixed spike and then as fast as it mixes with the air.
        struct DieselEvent {
            bool active = false;
            bool ignited = false;
            double injectionRemaining = 0;  // kg still to inject
            double injectionRate = 0;       // kg/s
            double delayIntegral = 0;       // Livengood-Wu: ignition at about 1
            double injected_n = 0;          // mol injected
            double burned_n = 0;            // mol burned
            double premixed_n = 0;          // mol left for the premixed burn
            double burnTime = 0;            // since ignition
            double ignitionThreshold = 1;   // of the delay integral: varies from cycle to cycle, as ...
            double premixedShare = 1;       // ... does the size of the premixed burn
            double trapped_o2_n = 0;        // mol O2 in the cylinder when the injection started
        };

        // Unburnt fuel lighting in the header: a pocket of it at a time, by the heat of the pipe.
        struct Afterburn {
            double wallTemperature = units::celcius(25.0);
            bool active = false;
            double fuel_n = 0;  // mol still to burn of the pocket
            double time = 0;    // since it lit
        };

        struct FrictionModelParams {
            double frictionCoeff = 0.06;
            double breakawayFriction = units::force(50, units::N);
            double breakawayFrictionVelocity = units::distance(0.1, units::m);
            double viscousFrictionCoefficient = units::force(20, units::N);
        };

    public:
        CombustionChamber();
        virtual ~CombustionChamber();

        void initialize(const Parameters &params);
        void destroy();
        void setEngine(Engine *engine) { m_engine = engine; }
        void setRandomSeed(uint32_t seed) { m_random.setSeed(seed); }  // the burn's cycle-to-cycle variation
        virtual void apply(atg_scs::SystemState *system);

        CylinderHead *getCylinderHead() const { return m_head; }
        Piston *getPiston() const { return m_piston; }

        double getFrictionForce() const;
        double getVolume() const;
        double pistonSpeed() const;
        double calculateMeanPistonSpeed() const;
        double calculateFiringPressure() const;

        bool isLit() const { return m_lit; }
        bool popLitLastFrame();

        void ignite();
        void startInjection(double fuelMass, double injectionRate);
        bool isInjecting() const { return m_dieselEvent.active && m_dieselEvent.injectionRemaining > 0; }
        double getLastInjectionMass() const { return m_lastInjectionMass; }
        double getTotalInjectedMass() const { return m_totalInjectedMass; }
        void resetTotalInjectedMass() { m_totalInjectedMass = 0; }
        void update(double dt);
        void flow(double dt);

        // Whether the port empties into a pipe that carries waves (true) or into a header that is one volume of gas.
        // The latter's inertia and pressure are the waves' business then: only the port itself is left of it.
        void setPipeTuning(bool tuned);
        bool getPipeTuning() const { return m_pipeTuning; }
        // What the port meets there.
        struct PipeState {
            double wave = 0;                                         // coming back to the port, about ...
            double meanPressure = units::pressure(1.0, units::atm);  // ... this pressure
            double soundSpeed = 343.0 * units::m / units::sec;       // of the gas in it
        };
        void setPipeState(const PipeState &state) { m_pipe = state; }
        // What went into the pipe since the last step: the volume (m^3) that makes the same wave there.
        double takePipeFlow() { const double v = m_pipeFlow; m_pipeFlow = 0; return v; }

        double lastEventAfr() const;

        double getLastIterationExhaustFlow() const { return m_exhaustFlow; }

        void resetLastTimestepExhaustFlow() { m_lastTimestepTotalExhaustFlow = 0; }
        double getLastTimestepExhaustFlow() const { return m_lastTimestepTotalExhaustFlow; }

        void resetLastTimestepIntakeFlow() { m_lastTimestepTotalIntakeFlow = 0; }
        double getLastTimestepIntakeFlow() const { return m_lastTimestepTotalIntakeFlow; }

        Function *m_meanPistonSpeedToTurbulence;
        GasSystem m_system;
        GasSystem m_intakeRunnerAndManifold;
        GasSystem m_exhaustRunnerAndPrimary;
        FlameEvent m_flameEvent;
        DieselEvent m_dieselEvent;
        Afterburn m_afterburn;
        bool m_lit;

        FrictionModelParams m_frictionModel;

        double m_peakTemperature;
        double m_nBurntFuel;

    protected:
        double calculateFrictionForce(double v) const;
        void updateCycleStates();
        void updateDieselEvent(double dt);
        double burnFuel(double n_fuel);
        double burnFuel(GasSystem *system, double n_fuel);
        double freshCharge() const;
        void updateAfterburn(double dt);
        void flowIntoPipe(GasSystem *collector, double dt);

        double m_lastInjectionMass;
        double m_totalInjectedMass;
        double m_lastEventAfr;
        bool m_injecting;     // a diesel: its events are injections

        bool m_pipeTuning;
        PipeState m_pipe;
        double m_pipeFlow;

        double m_intakeFlowRate;
        double m_exhaustFlowRate;

        double m_manifoldToRunnerFlowRate;
        double m_primaryToCollectorFlowRate;
        double m_cylinderCrossSectionSurfaceArea;
        double m_cylinderWidthApproximation;

        double m_lastTimestepTotalExhaustFlow;
        double m_lastTimestepTotalIntakeFlow;
        double m_exhaustFlow;

        double m_crankcasePressure;
        double m_largestVolume;  // the cylinder's, at the bottom of the stroke

        std::vector<double> m_pressure;
        std::vector<double> m_pistonSpeed;
        static constexpr int StateSamples = 256;

        bool m_litLastFrame;
        Random m_random;

        Piston *m_piston;
        CylinderHead *m_head;
        Engine *m_engine;
        Fuel *m_fuel;
};

#endif /* ATG_ENGINE_SIM_COMBUSTION_CHAMBER_H */

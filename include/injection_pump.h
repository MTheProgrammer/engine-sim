#ifndef ATG_ENGINE_SIM_INJECTION_PUMP_H
#define ATG_ENGINE_SIM_INJECTION_PUMP_H

#include "crankshaft.h"
#include "function.h"

// A diesel's injection pump. An engine that has one is a compression-ignition engine: its ignition module's events
// (the timing curve gives the start of injection) start an injection of the quantity this pump meters instead of a
// spark, and the fuel lights by compression (CombustionChamber::startInjection). The pump also governs the speed:
// a low-idle governor that adds fuel as the engine falls below idle, and a high-idle governor that tapers the fuel
// off towards the governed speed.
class InjectionPump {
    public:
        struct Parameters {
            Crankshaft *crankshaft = nullptr;
            Function *fullLoadFuel = nullptr;   // fuel mass per injection at full pedal against crank speed
            double injectionRate = 0.0;          // injector flow, kg/s: the injection lasts quantity / rate
            double idleSpeed = 0.0;              // low-idle governor set point (0: none)
            double idleGovernorGain = 4.0;       // full fuel at (1 / gain) below the idle speed
            double governedSpeed = 0.0;          // high-idle: no fuel at this speed (0: ungoverned) ...
            double governorDroop = 0.0;          // ... tapering from full fuel this far below it
        };

    public:
        InjectionPump();

        void initialize(const Parameters &params);

        double getInjectionRate() const { return m_params.injectionRate; }

        // The share of the full-load quantity (0..1) at the given pedal position (0..1) and the crank's speed.
        double getFuelDemand(double pedal) const;

        // Fuel mass for one injection at the given pedal position, governed.
        double getInjectionQuantity(double pedal) const;

    protected:
        Parameters m_params;
};

#endif /* ATG_ENGINE_SIM_INJECTION_PUMP_H */

#ifndef ATG_ENGINE_SIM_IGNITION_MODULE_H
#define ATG_ENGINE_SIM_IGNITION_MODULE_H

#include "part.h"

#include "crankshaft.h"
#include "function.h"
#include "units.h"

class IgnitionModule : public Part {
    public:
        struct Parameters {
            int cylinderCount;
            Crankshaft *crankshaft;
            Function *timingCurve;
            double revLimit = units::rpm(6000.0);
            double limiterDuration = 0.5 * units::sec;

            // Diesel injection pump: the "ignition events" start fuel injection (the timing curve gives the start of
            // injection), and the fuel lights by compression. The pump meters the fuel and governs the speed.
            bool compressionIgnition = false;
            Function *fullLoadFuel = nullptr;   // fuel mass per injection at full pedal against crank speed
            double injectionRate = 0.0;          // injector flow, kg/s: the injection lasts quantity / rate
            double idleSpeed = 0.0;              // low-idle governor set point
            double idleGovernorGain = 4.0;       // full fuel at (1 / gain) below the idle speed
            double governedSpeed = 0.0;          // high-idle: no fuel at this speed ...
            double governorDroop = 0.0;          // ... tapering from full fuel this far below it
        };

        struct SparkPlug {
            double angle = 0;
            bool ignitionEvent = false;
            bool enabled = false;
        };

    public:
        IgnitionModule();
        virtual ~IgnitionModule();

        virtual void destroy();

        void initialize(const Parameters &params);
        void setFiringOrder(int cylinderIndex, double angle);
        void reset();
        void update(double dt);

        bool getIgnitionEvent(int index) const;
        void resetIgnitionEvents();

        double getTimingAdvance();

        bool isCompressionIgnition() const { return m_compressionIgnition; }
        double getInjectionRate() const { return m_injectionRate; }

        // Fuel mass for one injection at the given pedal position (0..1), governed.
        double getInjectionQuantity(double pedal) const;
        double getFuelDemand(double pedal) const;

        bool m_enabled;

    protected:
        SparkPlug *getPlug(int i);

        Function *m_timingCurve;
        SparkPlug *m_plugs;
        Crankshaft *m_crankshaft;
        int m_cylinderCount;

        double m_lastCrankshaftAngle;
        double m_revLimit;
        double m_revLimitTimer;
        double m_limiterDuration;

        bool m_compressionIgnition;
        Function *m_fullLoadFuel;
        double m_injectionRate;
        double m_idleSpeed;
        double m_idleGovernorGain;
        double m_governedSpeed;
        double m_governorDroop;
};

#endif /* ATG_ENGINE_SIM_IGNITION_MODULE_H */

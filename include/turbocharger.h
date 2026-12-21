#ifndef ATG_ENGINE_SIM_TURBOCHARGER_H
#define ATG_ENGINE_SIM_TURBOCHARGER_H

#include "units.h"

// A turbocharger. Its shaft spools from the exhaust gas leaving the exhaust systems it is attached to (molar flow and
// collector temperature), its boost is capped by a wastegate, and closing the throttle under boost vents the charge
// through a blow-off valve, or surges the compressor (flutter) without one.
//
// By itself it is a sound source only: the engine breathes at atmospheric pressure. An intake that names it as its
// `turbo` draws its air at the boost pressure instead (heated by the compression, cooled again by an intercooler),
// and the exhaust systems driving it then vent against the turbine's back pressure.
//
// Each simulation step it publishes ControlCount control values, which the synthesizer turns into audio (TurboSound).
class Turbocharger {
    public:
        struct Parameters {
            // Exhaust flow (through the exhaust systems driving it) at which the free-running shaft reaches half of
            // its full energy (s^2 = 0.5); boost comes on around it. Lower spools earlier. Molar flow (scripts:
            // units.scfm).
            double spoolFlow = 100 * units::scfm;

            // Time constant of the shaft spooling up; it coasts down about 2.5x slower.
            double spoolTime = 0.8 * units::sec;

            // Shaft speed at full energy (s = 1); for reporting.
            double maxShaftSpeed = units::rpm(150000);

            // Compressor pressure ratio at full shaft speed, if the wastegate stayed shut.
            double maxPressureRatio = 2.2;

            // Wastegate set point (gauge pressure).
            double maxBoost = 0.8 * units::bar;

            // A blow-off valve vents the charge when the throttle closes under boost; without one the compressor
            // surges (flutter).
            bool blowOffValve = true;

            // Pitch of the audible compressor whine at full shaft speed.
            double whineFrequency = 7000.0;

            // Charge air (only when an intake draws from it): the compressor's isentropic efficiency, the
            // intercooler's effectiveness (0: none, 1: back to ambient), and the turbine's back pressure in the
            // exhaust per unit of boost.
            double compressorEfficiency = 0.7;
            double intercoolerEffectiveness = 0.0;
            double backPressureRatio = 0.8;

            double volume = 1.0;
            double whineVolume = 1.0;
            double whooshVolume = 1.0;
            double blowOffVolume = 1.0;
            double flutterVolume = 1.0;
            double wastegateVolume = 1.0;
        };

        // The values the synthesizer receives each step, in this order.
        enum Control {
            ShaftSpeed,     // s: 0..1 of full shaft speed (the whine's pitch)
            Whine,          // amplitude
            Whoosh,         // amplitude
            BlowOff,        // amplitude
            Flutter,        // amplitude
            FlutterRate,    // Hz
            Wastegate,      // amplitude
            ControlCount
        };

    public:
        Turbocharger();
        ~Turbocharger();

        void initialize(const Parameters &params);
        const Parameters &getParameters() const { return m_params; }

        // Exhaust gas that left an attached exhaust system during one fluid substep (amount in mol, collector
        // temperature in K).
        void addExhaust(double amount, double temperature);

        // Once per simulation step, after the fluid substeps; throttleOpening is 0 (closed) .. 1 (open).
        void process(double dt, double throttleOpening);

        void getControls(double *controls) const;

        double getShaftFraction() const { return m_shaft; }
        double getShaftSpeed() const { return m_shaft * m_params.maxShaftSpeed; }
        double getBoost() const { return m_boost; }  // gauge pressure upstream of the throttle
        double getWastegate() const { return m_wastegate; }
        double getExhaustFlow() const { return m_flow; }  // mol/s, smoothed
        double getExhaustTemperature() const { return m_temperature; }

        // Boosting: an intake draws from this turbo (otherwise it is heard only).
        void setBoostsIntake(bool boosts) { m_boostsIntake = boosts; }
        bool boostsIntake() const { return m_boostsIntake; }

        // Absolute pressure and temperature of the air the intake draws (after the intercooler), and the pressure
        // the exhaust vents against. Atmospheric when the turbo does not boost the intake.
        double getChargePressure() const;
        double getChargeTemperature() const;
        double getExhaustBackPressure() const;

        int getIndex() const { return m_index; }
        void setIndex(int index) { m_index = index; }

    protected:
        Parameters m_params;
        int m_index;
        bool m_boostsIntake;

        double m_stepAmount;        // this step's exhaust, mol
        double m_stepEnergy;        // this step's exhaust amount x temperature, mol K

        double m_flow;              // smoothed exhaust flow, mol/s
        double m_temperature;       // smoothed exhaust temperature, K
        double m_energy;            // shaft energy, s^2
        double m_shaft;             // s
        double m_boost;             // Pa (gauge)
        double m_wastegate;         // 0..1
        double m_opening;           // smoothed throttle opening

        bool m_armed;               // the throttle has been open since the last blow-off / surge
        double m_blowOff;           // envelope
        double m_flutter;           // envelope
};

#endif /* ATG_ENGINE_SIM_TURBOCHARGER_H */

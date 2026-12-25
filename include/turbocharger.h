#ifndef ATG_ENGINE_SIM_TURBOCHARGER_H
#define ATG_ENGINE_SIM_TURBOCHARGER_H

#include "gas_system.h"
#include "turbo_sound.h"
#include "units.h"

// A turbocharger as two finite volumes of gas joined by a shaft:
//
//   exhaust systems -> [turbine housing] -> turbine, wastegate -> atmosphere
//   atmosphere -> compressor -> intercooler -> [charge pipes] -> throttle, blow-off valve
//
// Gas is conserved: what the engine draws from the charge pipes the compressor has to have pumped in, and what leaves
// the cylinders piles up before the turbine until the turbine and the wastegate have passed it. The shaft gains the
// work the turbine takes from the gas passing it and loses the compressor's work and friction, so lag, boost and the
// exhaust's back pressure all follow from the flows. The sizes (turbine, compressor, inertia) come from the
// parameters: see initialize().
//
// By itself it is a sound source only: the engine breathes at atmospheric pressure, and the turbo's compressor pumps
// as much as the exhaust brings. An intake that names it as its `turbo` draws its air from the charge pipes instead,
// and the exhaust systems driving it then vent into the turbine housing.
//
// Each simulation step it publishes its TurboControls, which the synthesizer turns into audio (TurboSound).
class Turbocharger {
    public:
        struct Parameters {
            // Sizes the turbine and the compressor: boost reaches the wastegate's set point at about 1.5x this exhaust
            // flow. Lower spools earlier, and chokes the engine more at high rpm. Molar flow (scripts: units.scfm).
            double spoolFlow = 100 * units::scfm;

            // The shaft's inertia, as the time the turbine's power at the set point takes to bring it to full speed.
            double spoolTime = 0.8 * units::sec;

            // Shaft speed at s = 1; for reporting.
            double maxShaftSpeed = units::rpm(150000);

            // Compressor pressure ratio at full shaft speed (s = 1) and little flow; it falls off as the flow rises.
            double maxPressureRatio = 2.2;

            // Wastegate set point (gauge pressure).
            double maxBoost = 0.8 * units::bar;

            // The turbine holds the set point by opening its vanes (VNT, VGT) instead of a wastegate: all the gas
            // still works, against less back pressure.
            bool variableGeometry = false;

            // A blow-off valve vents the charge when the throttle closes under boost; without one the compressor
            // surges (flutter).
            bool blowOffValve = true;

            // Pitch of the audible compressor whine at full shaft speed.
            double whineFrequency = TurboSound::DefaultWhineFrequency;

            // The compressor's isentropic efficiency, the intercooler's effectiveness (0: none, 1: back to ambient),
            // and the turbine's back pressure per unit of boost where boost reaches the set point (it sets the
            // turbine's efficiency; elsewhere the back pressure follows from the flow).
            double compressorEfficiency = 0.7;
            double intercoolerEffectiveness = 0.0;
            double backPressureRatio = 0.8;

            // The pipes and the intercooler between the compressor and the throttle.
            double chargeVolume = 4.0 * units::L;

            // How much of the exhaust's sound the turbine takes: 0, none; 1, a usual turbine (Synthesizer).
            double exhaustMuffling = 1.0;

            double volume = 1.0;
            double whineVolume = 1.0;
            double whooshVolume = 1.0;
            double blowOffVolume = 1.0;
            double flutterVolume = 1.0;
            double wastegateVolume = 1.0;
        };

    public:
        Turbocharger();
        ~Turbocharger();

        void initialize(const Parameters &params);
        const Parameters &getParameters() const { return m_params; }

        // Exhaust gas that left an attached exhaust system during one fluid substep (amount in mol, collector
        // temperature in K). Negative: gas drawn back from the turbine housing.
        void addExhaust(double amount, double temperature);

        // Air an intake drew from the charge pipes during one fluid substep (mol). Negative: air pushed back.
        void drawCharge(double amount, double temperature);

        // Once per simulation step, after the fluid substeps; throttleOpening is 0 (closed) .. 1 (open).
        void process(double dt, double throttleOpening);

        // What the synthesizer renders for this step.
        TurboControls getControls() const;

        double getShaftFraction() const { return m_shaft; }
        double getShaftSpeed() const { return m_shaft * m_params.maxShaftSpeed; }
        double getBoost() const { return m_boost; }  // gauge pressure upstream of the throttle
        double getWastegate() const { return m_wastegate; }  // or the vanes, 0 (shut) .. 1 (open)
        double getExhaustFlow() const { return m_flow; }  // mol/s, smoothed
        double getExhaustTemperature() const { return m_temperature; }

        double getAirFlow() const { return m_airFlow; }  // through the compressor, mol/s
        double getTurbinePressure() const { return m_housing.pressure(); }  // absolute, before the turbine
        double getPipeTemperature() const { return m_charge.temperature(); }

        // The gas in the charge pipes and in the turbine housing.
        const GasSystem &getCharge() const { return m_charge; }
        const GasSystem &getHousing() const { return m_housing; }

        // Boosting: an intake draws from this turbo (otherwise it is heard only).
        void setBoostsIntake(bool boosts) { m_boostsIntake = boosts; }
        bool boostsIntake() const { return m_boostsIntake; }

        // Absolute pressure and temperature of the air the intake draws (after the intercooler), and the pressure
        // the exhaust vents against. Atmospheric when the turbo does not boost the intake.
        double getChargePressure() const;
        double getChargeTemperature() const;
        double getExhaustBackPressure() const;
        double getExhaustBackTemperature() const;

        int getIndex() const { return m_index; }
        void setIndex(int index) { m_index = index; }

    protected:
        Parameters m_params;
        int m_index;
        bool m_boostsIntake;

        void processTurbine(double dt);
        void processCompressor(double dt);
        void processShaft(double dt);

        GasSystem m_housing;        // before the turbine
        GasSystem m_charge;         // after the compressor

        // Sizes, from the parameters (initialize).
        double m_turbineK;          // flow constants of the turbine and of the open wastegate (or vanes)
        double m_wastegateK;
        double m_compressorK;       // of the compressor standing still, and of the blow-off valve
        double m_surgeK;
        double m_blowOffK;
        double m_turbineEfficiency;
        double m_maxAirFlow;        // through the compressor at full shaft speed against no pressure, mol/s
        double m_maxHead;           // the compressor's isentropic temperature rise at full speed, of ambient
        double m_designPower;       // the turbine's at the set point, W

        double m_stepAmount;        // this step's exhaust, mol
        double m_stepEnergy;        // this step's exhaust amount x temperature, mol K

        double m_flow;              // smoothed exhaust flow, mol/s
        double m_temperature;       // smoothed exhaust temperature, K
        double m_airFlow;           // through the compressor, mol/s
        double m_turbinePower;      // W
        double m_compressorPower;   // W
        double m_energy;            // shaft energy, s^2
        double m_shaft;             // s
        double m_boost;             // Pa (gauge)
        double m_wastegateIntegral;
        double m_wastegate;         // 0..1
        double m_opening;           // smoothed throttle opening

        bool m_armed;               // the throttle has been open since the last blow-off / surge
        double m_blowOff;           // envelope
        double m_flutter;           // envelope
};

#endif /* ATG_ENGINE_SIM_TURBOCHARGER_H */

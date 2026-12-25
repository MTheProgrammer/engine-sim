#ifndef ATG_ENGINE_FUEL_H
#define ATG_ENGINE_FUEL_H

#include "units.h"

#include "function.h"

#include <string>

class Fuel {
    public:
        struct Parameters {
            std::string name = "Gasoline";
            double molecularMass =
                units::mass(100.0, units::g);
            double energyDensity =
                units::energy(48.1, units::kJ) / units::mass(1.0, units::g);
            double density =
                units::mass(0.755, units::kg) / units::volume(1.0, units::L);
            double molecularAfr = 25 / 2.0;
            double burningEfficiencyRandomness = 0.5;
            double lowEfficiencyAttenuation = 0.6;
            double maxBurningEfficiency = 0.8;
            double maxTurbulenceEffect = 2.0;
            double maxDilutionEffect = 50.0;
            Function *turbulenceToFlameSpeedRatio = nullptr;

            // Stoichiometry for GasSystem::react (octane's by default).
            double o2PerFuel = 25.0 / 2;
            double productsPerReactants = (16.0 + 18.0) / (25 + 2);

            // Compression ignition (used only on an engine with an InjectionPump).
            // Ignition delay: tau = A * (P / 1 atm)^-n * exp(T_a / T) (Wolfer).
            double ignitionDelayA = 0.08 * units::sec / 1000.0;
            double ignitionDelayPressureExponent = 1.02;
            double ignitionDelayActivationTemperature = 4650.0;
            // Share of the fuel injected during the delay that burns at once when it ignites (the premixed spike)
            // in a very lean cylinder; less the richer it is.
            double premixedBurnFraction = 0.8;
            // Time constant of the premixed burn.
            double premixedBurnTime = 0.45 * units::sec / 1000.0;
            // Mixing-controlled burn rate (1/s) per unit of in-cylinder turbulence.
            double diffusionBurnRate = 120.0;
            // Heat taken by the injected fuel as it evaporates.
            double latentHeat = units::energy(250.0, units::kJ) / units::mass(1.0, units::kg);
        };

        Fuel();
        ~Fuel();

        void initialize(const Parameters &params);

        inline double getMolecularMass() const { return m_molecularMass; }
        inline double getEnergyDensity() const { return m_energyDensity; }
        inline double getDensity() const { return m_density; }
        inline double getBurningEfficiencyRandomness() const { return m_burningEfficiencyRandomness; }
        inline double getLowEfficiencyAttenuation() const { return m_lowEfficiencyAttenuation;  }
        inline double getMaxBurningEfficiency() const { return m_maxBurningEfficiency; }
        inline double getMaxTurbulenceEffect() const { return m_maxTurbulenceEffect; }
        inline double getMaxDilutionEffect() const { return m_maxDilutionEffect; }
        inline double getO2PerFuel() const { return m_o2PerFuel; }
        inline double getProductsPerReactants() const { return m_productsPerReactants; }
        inline double getPremixedBurnFraction() const { return m_premixedBurnFraction; }
        inline double getPremixedBurnTime() const { return m_premixedBurnTime; }
        inline double getDiffusionBurnRate() const { return m_diffusionBurnRate; }
        inline double getLatentHeat() const { return m_latentHeat; }

        // Auto-ignition delay (s) of this fuel in air at temperature T and pressure P.
        double ignitionDelay(double T, double P) const;

        double flameSpeed(
            double turbulence,
            double molecularAfr,
            double T,
            double P,
            double firingPressure,
            double motoringPressure) const;
        virtual double laminarBurningVelocity(double molecularAfr, double T, double P) const;

        double getMolecularAfr() const { return m_molecularAfr; }

    protected:
        std::string m_name;
        double m_molecularMass;
        double m_energyDensity;
        double m_density;
        double m_molecularAfr;
        double m_maxBurningEfficiency;
        double m_burningEfficiencyRandomness;
        double m_lowEfficiencyAttenuation;
        double m_maxTurbulenceEffect;
        double m_maxDilutionEffect;
        double m_o2PerFuel;
        double m_productsPerReactants;
        double m_ignitionDelayA;
        double m_ignitionDelayPressureExponent;
        double m_ignitionDelayActivationTemperature;
        double m_premixedBurnFraction;
        double m_premixedBurnTime;
        double m_diffusionBurnRate;
        double m_latentHeat;

        Function *m_turbulenceToFlameSpeedRatio;
};

#endif /* ATG_ENGINE_FUEL_H */

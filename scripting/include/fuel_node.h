#ifndef ATG_ENGINE_SIM_FUEL_NODE_H
#define ATG_ENGINE_SIM_FUEL_NODE_H

#include "object_reference_node.h"

#include "engine_context.h"
#include "function_node.h"

#include "engine_sim.h"

#include <map>
#include <vector>

namespace es_script {

    class FuelNode : public ObjectReferenceNode<FuelNode> {
    public:
        FuelNode() { /* void */ }
        virtual ~FuelNode() { /* void */ }

        void generate(Fuel *fuel, EngineContext *context) const {
            Fuel::Parameters params = m_parameters;
            params.turbulenceToFlameSpeedRatio =
                m_turbulenceToFlameSpeedRatio->generate(context);

            fuel->initialize(params);
        }

    protected:
        virtual void registerInputs() {
            addInput(
                "turbulence_to_flame_speed_ratio",
                &m_turbulenceToFlameSpeedRatio,
                InputTarget::Type::Object);
            addInput("name", &m_parameters.name);
            addInput("molecular_mass", &m_parameters.molecularMass);
            addInput("energy_density", &m_parameters.energyDensity);
            addInput("density", &m_parameters.density);
            addInput("molecular_afr", &m_parameters.molecularAfr);
            addInput("max_burning_efficiency", &m_parameters.maxBurningEfficiency);
            addInput("burning_efficiency_randomness", &m_parameters.burningEfficiencyRandomness);
            addInput("low_efficiency_attenuation", &m_parameters.lowEfficiencyAttenuation);
            addInput("max_turbulence_effect", &m_parameters.maxTurbulenceEffect);
            addInput("max_dilution_effect", &m_parameters.maxDilutionEffect);
            addInput("o2_per_fuel", &m_parameters.o2PerFuel);
            addInput("products_per_reactants", &m_parameters.productsPerReactants);
            addInput("ignition_delay_a", &m_parameters.ignitionDelayA);
            addInput("ignition_delay_pressure_exponent", &m_parameters.ignitionDelayPressureExponent);
            addInput("ignition_delay_activation_temperature", &m_parameters.ignitionDelayActivationTemperature);
            addInput("premixed_burn_fraction", &m_parameters.premixedBurnFraction);
            addInput("premixed_burn_time", &m_parameters.premixedBurnTime);
            addInput("diffusion_burn_rate", &m_parameters.diffusionBurnRate);
            addInput("latent_heat", &m_parameters.latentHeat);

            ObjectReferenceNode<FuelNode>::registerInputs();
        }

        virtual void _evaluate() {
            setOutput(this);

            // Read inputs
            readAllInputs();
        }

        FunctionNode *m_turbulenceToFlameSpeedRatio = nullptr;
        Fuel::Parameters m_parameters;
    };

} /* namespace es_script */

#endif /* ATG_ENGINE_SIM_FUEL_NODE_H */

#ifndef ATG_ENGINE_SIM_TURBOCHARGER_NODE_H
#define ATG_ENGINE_SIM_TURBOCHARGER_NODE_H

#include "object_reference_node.h"

#include "engine_context.h"

#include "engine_sim.h"

namespace es_script {

    // A turbocharger an exhaust system drives (its `turbo` input). `enabled: false` is "no turbocharger", the
    // exhaust system's default; several exhaust systems may share one turbocharger.
    class TurbochargerNode : public ObjectReferenceNode<TurbochargerNode> {
    public:
        TurbochargerNode() { /* void */ }
        virtual ~TurbochargerNode() { /* void */ }

        bool isEnabled() const { return m_enabled; }
        const Turbocharger::Parameters &getParameters() const { return m_parameters; }

    protected:
        virtual void registerInputs() {
            addInput("enabled", &m_enabled);
            addInput("spool_flow", &m_parameters.spoolFlow);
            addInput("spool_time", &m_parameters.spoolTime);
            addInput("max_shaft_speed", &m_parameters.maxShaftSpeed);
            addInput("max_pressure_ratio", &m_parameters.maxPressureRatio);
            addInput("max_boost", &m_parameters.maxBoost);
            addInput("variable_geometry", &m_parameters.variableGeometry);
            addInput("blow_off_valve", &m_parameters.blowOffValve);
            addInput("whine_frequency", &m_parameters.whineFrequency);
            addInput("compressor_efficiency", &m_parameters.compressorEfficiency);
            addInput("intercooler_effectiveness", &m_parameters.intercoolerEffectiveness);
            addInput("back_pressure_ratio", &m_parameters.backPressureRatio);
            addInput("charge_volume", &m_parameters.chargeVolume);
            addInput("exhaust_muffling", &m_parameters.exhaustMuffling);
            addInput("volume", &m_parameters.volume);
            addInput("whine_volume", &m_parameters.whineVolume);
            addInput("whoosh_volume", &m_parameters.whooshVolume);
            addInput("blow_off_volume", &m_parameters.blowOffVolume);
            addInput("flutter_volume", &m_parameters.flutterVolume);
            addInput("wastegate_volume", &m_parameters.wastegateVolume);

            ObjectReferenceNode<TurbochargerNode>::registerInputs();
        }

        virtual void _evaluate() {
            setOutput(this);

            // Read inputs
            readAllInputs();
        }

        bool m_enabled = false;
        Turbocharger::Parameters m_parameters;
    };

} /* namespace es_script */

#endif /* ATG_ENGINE_SIM_TURBOCHARGER_NODE_H */

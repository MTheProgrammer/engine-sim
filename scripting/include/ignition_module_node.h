#ifndef ATG_ENGINE_SIM_IGNITION_MODULE_NODE_H
#define ATG_ENGINE_SIM_IGNITION_MODULE_NODE_H

#include "object_reference_node.h"

#include "engine_context.h"
#include "function_node.h"

#include "engine_sim.h"

#include <map>

namespace es_script {

    class IgnitionModuleNode : public ObjectReferenceNode<IgnitionModuleNode> {
    public:
        struct Post {
            IgnitionWireNode *wire;
            double angle;
        };

    public:
        IgnitionModuleNode() { /* void */ }
        virtual ~IgnitionModuleNode() { /* void */ }

        void generate(Engine *engine, EngineContext *context) const {
            IgnitionModule::Parameters params;
            params.crankshaft = engine->getCrankshaft(0);
            params.cylinderCount = engine->getCylinderCount();
            params.revLimit = m_revLimit;
            params.timingCurve = m_timingCurve->generate(context);
            params.cylinderCount = engine->getCylinderCount();
            params.limiterDuration = m_limiterDuration;
            engine->getIgnitionModule()->initialize(params);

            // compression_ignition: the module's events start injections, metered by a pump (a diesel).
            if (m_compressionIgnition) {
                InjectionPump::Parameters pump;
                pump.crankshaft = engine->getCrankshaft(0);
                pump.fullLoadFuel = (m_fullLoadFuel != nullptr)
                    ? m_fullLoadFuel->generate(context)
                    : nullptr;
                pump.injectionRate = m_injectionRate;
                pump.idleSpeed = m_idleSpeed;
                pump.idleGovernorGain = m_idleGovernorGain;
                pump.governedSpeed = m_governedSpeed;
                pump.governorDroop = m_governorDroop;
                engine->setInjectionPump(pump);
            }

            for (const Post &post : m_posts) {
                std::set<IgnitionWireNode::Connection> connections =
                    post.wire->getConnections();
                for (const IgnitionWireNode::Connection &connection : connections) {
                    const int index = context->getCylinderIndex(
                        connection.first,
                        connection.second
                    );

                    engine->getIgnitionModule()->setFiringOrder(index, post.angle);
                }
            }
        }

        void connect(IgnitionWireNode *wire, double angle) {
            m_posts.push_back({ wire, angle });
        }

    protected:
        virtual void registerInputs() {
            addInput("timing_curve", &m_timingCurve);
            addInput("rev_limit", &m_revLimit);
            addInput("limiter_duration", &m_limiterDuration);
            addInput("compression_ignition", &m_compressionIgnition);
            addInput("full_load_fuel", &m_fullLoadFuel);
            addInput("injection_rate", &m_injectionRate);
            addInput("idle_speed", &m_idleSpeed);
            addInput("idle_governor_gain", &m_idleGovernorGain);
            addInput("governed_speed", &m_governedSpeed);
            addInput("governor_droop", &m_governorDroop);

            ObjectReferenceNode<IgnitionModuleNode>::registerInputs();
        }

        virtual void _evaluate() {
            setOutput(this);

            // Read inputs
            readAllInputs();
        }

        double m_revLimit = 0.0;
        FunctionNode *m_timingCurve = nullptr;
        double m_limiterDuration = 0.0;
        bool m_compressionIgnition = false;
        FunctionNode *m_fullLoadFuel = nullptr;
        double m_injectionRate = 0.0;
        double m_idleSpeed = 0.0;
        double m_idleGovernorGain = 0.0;
        double m_governedSpeed = 0.0;
        double m_governorDroop = 0.0;
        std::vector<Post> m_posts;
    };

} /* namespace es_script */

#endif /* ATG_ENGINE_SIM_IGNITION_MODULE_NODE_H */

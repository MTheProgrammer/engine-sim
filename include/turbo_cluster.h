#ifndef ATG_ENGINE_SIM_TURBO_CLUSTER_H
#define ATG_ENGINE_SIM_TURBO_CLUSTER_H

#include "ui_element.h"

#include "engine.h"
#include "labeled_gauge.h"

// The turbocharger's state: shaft speed, wastegate (or vanes) opening, pressure before the turbine and charge air
// temperature. Boost has its own gauge (RightGaugeCluster). Of several turbochargers it shows the first.
class TurboCluster : public UiElement {
    public:
        TurboCluster();
        virtual ~TurboCluster();

        virtual void initialize(EngineSimApplication *app);
        virtual void render();

        // Sets the scales; the engine must have a turbocharger. metric: kPa and Celsius, otherwise psi and Fahrenheit.
        void setEngine(Engine *engine, bool metric);

    protected:
        LabeledGauge *addGauge(const char *title, const char *unit);

        Engine *m_engine;
        bool m_metric;

        LabeledGauge *m_shaftGauge;
        LabeledGauge *m_wastegateGauge;
        LabeledGauge *m_turbineGauge;
        LabeledGauge *m_chargeGauge;
};

#endif /* ATG_ENGINE_SIM_TURBO_CLUSTER_H */

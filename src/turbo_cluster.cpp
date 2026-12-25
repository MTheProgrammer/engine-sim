#include "../include/turbo_cluster.h"

#include "../include/constants.h"
#include "../include/engine_sim_application.h"
#include "../include/turbocharger.h"
#include "../include/units.h"

#include <algorithm>
#include <climits>
#include <cmath>

namespace {
    constexpr float kShortenAngle = (float)units::angle(1.0, units::deg);
}

TurboCluster::TurboCluster() {
    m_engine = nullptr;
    m_metric = false;
    m_shaftGauge = nullptr;
    m_wastegateGauge = nullptr;
    m_turbineGauge = nullptr;
    m_chargeGauge = nullptr;
}

TurboCluster::~TurboCluster() {
    /* void */
}

LabeledGauge *TurboCluster::addGauge(const char *title, const char *unit) {
    LabeledGauge *gauge = addElement<LabeledGauge>();
    gauge->m_title = title;
    gauge->m_unit = unit;
    gauge->m_precision = 0;
    gauge->setLocalPosition({ 0, 0 });
    gauge->m_gauge->m_maxMinorTick = INT_MAX;
    gauge->m_gauge->m_thetaMin = (float)constants::pi * 1.2f;
    gauge->m_gauge->m_thetaMax = -(float)constants::pi * 0.2f;
    gauge->m_gauge->m_needleWidth = 4.0f;
    gauge->m_gauge->m_gamma = 1.0f;
    gauge->m_gauge->m_needleKs = 1000.0f;
    gauge->m_gauge->m_needleKd = 50.0f;
    gauge->m_gauge->setBandCount(0);
    return gauge;
}

void TurboCluster::initialize(EngineSimApplication *app) {
    UiElement::initialize(app);

    m_shaftGauge = addGauge("TURBO", "krpm");
    m_wastegateGauge = addGauge("WASTEGATE", "%");
    m_wastegateGauge->m_spaceBeforeUnit = false;
    m_turbineGauge = addGauge("EX. PRESS.", "psi");
    m_chargeGauge = addGauge("CHARGE", "F");

    m_wastegateGauge->m_gauge->m_min = 0;
    m_wastegateGauge->m_gauge->m_max = 100;
    m_wastegateGauge->m_gauge->m_minorStep = 5;
    m_wastegateGauge->m_gauge->m_majorStep = 20;
}

void TurboCluster::setEngine(Engine *engine, bool metric) {
    m_engine = engine;
    m_metric = metric;
    if (m_engine == nullptr || m_engine->getTurbochargerCount() == 0) return;

    const Turbocharger::Parameters &params = m_engine->getTurbocharger(0)->getParameters();

    // Up to a fifth past the rated speed, in red past it.
    const float rated = (float)(units::toRpm(params.maxShaftSpeed) / 1000.0);
    const int top = std::max((int)std::ceil(rated * 1.2f / 20.0f) * 20, 20);
    m_shaftGauge->m_gauge->m_min = 0;
    m_shaftGauge->m_gauge->m_max = top;
    m_shaftGauge->m_gauge->m_minorStep = 10;
    m_shaftGauge->m_gauge->m_majorStep = 50;
    m_shaftGauge->m_gauge->setBandCount(1);
    m_shaftGauge->m_gauge->setBand(
        { m_app->getRed(), 1.05f * rated, (float)top, 3.0f, 6.0f, kShortenAngle, -kShortenAngle }, 0);

    m_wastegateGauge->m_title = params.variableGeometry ? "VANES" : "WASTEGATE";

    // Gauge pressure, like boost, to four times the boost set point; marked where it is over twice that.
    const float setPoint = (float)units::convert(std::max(params.maxBoost, 0.2 * units::bar), metric ? units::kPa : units::psi);
    const int major = metric ? 100 : 10;
    const int turbineTop = std::max((int)std::ceil(4.0f * setPoint / major), 2) * major;
    m_turbineGauge->m_unit = metric ? "kPa" : "psi";
    m_turbineGauge->m_gauge->m_min = 0;
    m_turbineGauge->m_gauge->m_max = turbineTop;
    m_turbineGauge->m_gauge->m_minorStep = major / 5;
    m_turbineGauge->m_gauge->m_majorStep = major;
    m_turbineGauge->m_gauge->setBandCount(1);
    m_turbineGauge->m_gauge->setBand(
        { m_app->getOrange(), 2.0f * setPoint, (float)turbineTop, 3.0f, 6.0f, kShortenAngle, -kShortenAngle }, 0);

    m_chargeGauge->m_unit = metric ? "C" : "F";
    m_chargeGauge->m_gauge->m_min = 0;
    m_chargeGauge->m_gauge->m_max = metric ? 200 : 400;
    m_chargeGauge->m_gauge->m_minorStep = metric ? 10 : 20;
    m_chargeGauge->m_gauge->m_majorStep = metric ? 50 : 100;
}

void TurboCluster::render() {
    if (m_engine != nullptr && m_engine->getTurbochargerCount() > 0) {
        const Turbocharger *turbo = m_engine->getTurbocharger(0);
        const double exhaust = turbo->getTurbinePressure() - units::pressure(1.0, units::atm);
        const double celsius = turbo->getPipeTemperature() - units::celcius(0.0);

        m_shaftGauge->m_gauge->m_value = (float)(units::toRpm(turbo->getShaftSpeed()) / 1000.0);
        m_wastegateGauge->m_gauge->m_value = 100.0f * (float)turbo->getWastegate();
        m_turbineGauge->m_gauge->m_value =
            (float)std::max(units::convert(exhaust, m_metric ? units::kPa : units::psi), 0.0);
        m_chargeGauge->m_gauge->m_value = (float)(m_metric ? celsius : celsius * 1.8 + 32.0);
    }

    Grid grid = { 2, 2 };
    m_shaftGauge->m_bounds = grid.get(m_bounds, 0, 0);
    m_wastegateGauge->m_bounds = grid.get(m_bounds, 1, 0);
    m_turbineGauge->m_bounds = grid.get(m_bounds, 0, 1);
    m_chargeGauge->m_bounds = grid.get(m_bounds, 1, 1);

    UiElement::render();
}

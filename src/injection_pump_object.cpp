#include "../include/injection_pump_object.h"

#include "../include/engine_sim_application.h"

#include <algorithm>

void InjectionPumpObject::draw(const ViewParameters *view) {
    InjectionPump *pump = m_engine->getInjectionPump();
    if (pump == nullptr || !m_layout->hasPump()) return;

    const double B = m_layout->getBore(), wall = 0.05 * B;
    const ysVector red = m_app->getRed(), dark = shade(red, 0.12);
    const Vec at = m_layout->getPump().center;
    const Vec top = at + Vec{ 0, 0.62 * B }, bottom = at - Vec{ 0, 0.5 * B };

    for (const EngineLayout::Bank &b : m_layout->getBanks()) {
        CombustionChamber *chamber = nullptr;
        if (foremostCylinder(b, view, &chamber) < 0 || chamber == nullptr) continue;

        // The line to the injector, which stands between the valves.
        const auto over = [&](double height) { return b.seat + b.axis * (height * b.unit); };
        const ysVector fuel = chamber->isInjecting() ? m_app->getForegroundColor() : red;
        const Vec inlet = over(1.75);
        EngineLayout::Path path;
        for (int i = 0; i <= 24; ++i) {
            const double t = i / 24.0, s = 1 - t;
            path.push_back(top * (s * s * s) + (top + Vec{ 0, 1.2 * B }) * (3 * s * s * t)
                + (inlet + b.intakeOut * (1.2 * B)) * (3 * s * t * t) + inlet * (t * t * t));
        }
        line(path, 0.035 * B, fuel, Beside);
        line({ over(0.9), inlet }, 0.14 * b.unit, red, Beside);
        line({ over(-0.02), over(0.9) }, 0.07 * b.unit, fuel, Beside);
    }

    line({ bottom, top }, 0.56 * B, red, Beside);
    line({ bottom + Vec{ 0, wall }, top - Vec{ 0, wall } }, 0.56 * B - 2 * wall, dark, Beside);

    // Full: the full-load quantity.
    const double demand = std::clamp(pump->getFuelDemand(m_engine->getSpeedControl()), 0.0, 1.0);
    const Vec foot = bottom + Vec{ 0, 2 * wall };
    if (demand > 0) {
        line({ foot, foot + (top - bottom - Vec{ 0, 4 * wall }) * demand }, 0.56 * B - 4 * wall, shade(red, 0.55), Beside);
    }
}

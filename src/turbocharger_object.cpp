#include "../include/turbocharger_object.h"

#include "../include/engine_sim_application.h"

#include <algorithm>
#include <cmath>

namespace {
    // Turns per second of a wheel as drawn, its shaft at full speed: a real one's would only flicker.
    constexpr double kDrawnSpeed = 2.5;
    constexpr int kBlades = 9;
}

void TurbochargerObject::generateGeometry() {
    m_angles.resize((size_t)m_engine->getTurbochargerCount(), 0.0);
    const double dt = m_app->getEngine()->GetFrameLength() * m_app->getSimulator()->getSimulationSpeed();
    for (size_t i = 0; i < m_angles.size(); ++i) {
        m_angles[i] = std::fmod(
            m_angles[i] - 2 * constants::pi * kDrawnSpeed * dt * m_engine->getTurbocharger((int)i)->getShaftFraction(),
            2 * constants::pi);
    }
}

void TurbochargerObject::draw(const ViewParameters *view) {
    if (m_layout->isRadial()) return;

    const double B = m_layout->getBore(), radius = 0.33 * B, wall = 0.06 * B;
    const ysVector orange = m_app->getOrange(), blue = m_app->getBlue(), grey = shade(m_app->getForegroundColor(), 0.6);
    std::vector<const Turbocharger *> drawn;
    for (const EngineLayout::Bank &b : m_layout->getBanks()) {
        const int foremost = foremostCylinder(b, view);
        if (foremost < 0) continue;

        // The foremost cylinder's, and behind it those of the bank's others.
        std::vector<const Turbocharger *> turbos;
        for (int i = -1; i < b.bank->getCylinderCount(); ++i) {
            const Turbocharger *turbo = b.head->getExhaustSystem((i < 0) ? foremost : i)->getTurbocharger();
            if (turbo == nullptr || std::find(drawn.begin(), drawn.end(), turbo) != drawn.end()) continue;
            drawn.push_back(turbo);
            turbos.push_back(turbo);
        }

        for (size_t i = turbos.size(); i-- > 0;) {
            const Turbocharger &turbo = *turbos[i];
            const double strength = std::pow(0.35, (double)i), angle = m_angles[(size_t)turbo.getIndex()];
            const Vec back = Vec{ b.tailSide * 0.3 * B, 0.2 * B } * (double)i;
            const Vec turbine = b.turbine + back, compressor = b.compressor + back;

            if (i == 0) {
                const double pipe = 0.3 * B;
                if (turbo.boostsIntake()) {
                    // Brighter with the boost, up to the most it makes.
                    const double boost = turbo.getBoost() / std::max(turbo.getParameters().maxBoost, 1.0);
                    const ysVector inside = shade(blue, 0.1 + 0.5 * std::clamp(boost, 0.0, 1.0));
                    tube(b.chargePipe, pipe, blue, inside, Behind);
                    if (turbo.getParameters().intercoolerEffectiveness > 0) {
                        const Vec half = { 0.55 * B, 0 };
                        line({ b.intercooler - half, b.intercooler + half }, 0.55 * B, blue, Behind);
                        line({ b.intercooler - half * 0.93, b.intercooler + half * 0.93 }, 0.47 * B, inside, Behind);
                        for (int fin = -4; fin <= 4; ++fin) {
                            const Vec at = b.intercooler + half * (fin * 0.2);
                            line({ at - Vec{ 0, 0.235 * B }, at + Vec{ 0, 0.235 * B } }, 0.025 * B, blue, Behind);
                        }
                    }
                }
                else {  // it is heard only: its air goes nowhere
                    const Vec out = { -b.tailSide, 0 };
                    tube({ compressor, compressor + out * (0.65 * B) }, pipe, blue, shade(blue, 0.1), Behind);
                }
            }

            line({ turbine, compressor }, 0.16 * B, shade(grey, strength), Beside);
            const auto housing = [&](const Vec &at, const ysVector &color) {
                disc(at, radius, shade(color, strength), Beside);
                disc(at, radius - wall, m_app->getBackgroundColor(), Beside);
                wheel(at, radius - 1.6 * wall, angle, shade(color, strength));
            };
            housing(turbine, orange);
            housing(compressor, blue);
        }
    }
}

void TurbochargerObject::wheel(const Vec &center, double radius, double angle, const ysVector &color) {
    for (int i = 0; i < kBlades; ++i) {
        const double a = angle + 2 * constants::pi * i / kBlades;
        const Vec root = { std::cos(a), std::sin(a) }, tip = { std::cos(a + 0.45), std::sin(a + 0.45) };
        line({ center + root * (0.2 * radius), center + root * (0.6 * radius), center + tip * radius }, 0.14 * radius,
            color, Beside);
    }
    disc(center, 0.28 * radius, color, Beside);
}

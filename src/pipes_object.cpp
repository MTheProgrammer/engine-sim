#include "../include/pipes_object.h"

#include "../include/engine_sim_application.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace {
    double diameter(double area) { return 2 * std::sqrt(std::max(area, 0.0) / constants::pi); }

    // How bright a pipe is inside with its valve this far open (m).
    double glow(double lift) { return 0.1 + 0.6 * std::clamp(lift / units::distance(8.0, units::mm), 0.0, 1.0); }
}

void PipesObject::draw(const ViewParameters *view) {
    const ysVector blue = m_app->getBlue(), orange = m_app->getOrange();
    std::vector<bool> drawn(m_layout->getPlenums().size(), false);

    if (m_layout->isRadial()) {
        const EngineLayout::Plenum &p = m_layout->getPlenums().front();
        const double width = 0.2 * m_layout->getBore();
        ring(p.center, p.radius - 0.5 * width, p.radius + 0.5 * width, blue, Behind);
        ring(p.center, p.radius - 0.34 * width, p.radius + 0.34 * width, shade(blue, 0.1), Behind);
    }

    for (const EngineLayout::Bank &b : m_layout->getBanks()) {
        const int cylinder = foremostCylinder(b, view);
        if (cylinder < 0) continue;

        const double port = 0.5 * b.unit;  // as high as the ports are drawn
        const ExhaustSystem *exhaust = b.head->getExhaustSystem(cylinder);
        if (!b.tailpipe.empty()) {
            const double pipe = std::clamp(diameter(exhaust->getCollectorCrossSectionArea()), port, 2.2 * port);
            tube(b.tailpipe, pipe, orange, shade(orange, 0.1), Behind);
        }
        tube(b.header, port, orange, shade(orange, glow(b.head->exhaustValveLift(cylinder))), Behind);
        tube(b.runner, port, blue, shade(blue, glow(b.head->intakeValveLift(cylinder))), Behind);

        if (!m_layout->isRadial() && !drawn[(size_t)b.plenum]) {
            drawn[(size_t)b.plenum] = true;
            drawPlenum(m_layout->getPlenums()[(size_t)b.plenum], *b.head->getIntake(cylinder));
        }
    }
}

void PipesObject::drawPlenum(const EngineLayout::Plenum &p, const Intake &intake) {
    const ysVector blue = m_app->getBlue();
    const double wall = 0.06 * m_layout->getBore();

    // Fed by a turbocharger, its mouth is where the charge pipe comes in, from below.
    const bool charged = intake.getTurbocharger() != nullptr;
    const Vec inlet = charged ? Vec{ 0, -1 } : p.inlet;
    const double throat = 1.1 * p.radius;
    if (!charged) {
        tube({ p.center + inlet * (0.8 * p.radius), p.center + inlet * (2.1 * p.radius) }, throat, blue,
            shade(blue, 0.1), Behind);
    }
    disc(p.center, p.radius, blue, Behind);
    // As full as it is of air: at one atmosphere half bright.
    const double pressure = intake.m_system.pressure() / units::pressure(1.0, units::atm);
    disc(p.center, p.radius - wall, shade(blue, 0.05 + 0.4 * std::min(pressure, 2.0)), Behind);

    if (!m_engine->isCompressionIgnition()) {  // a diesel has no throttle
        const double open = (1 - intake.getThrottlePlatePosition()) * constants::pi / 2;
        const Vec across = { -inlet.y, inlet.x };
        const Vec plate = across * std::cos(open) + inlet * std::sin(open);
        const Vec middle = p.center + inlet * (1.55 * p.radius);
        const double half = 0.34 * throat;
        line({ middle - plate * half, middle + plate * half }, 0.8 * wall, m_app->getForegroundColor(), Beside);
        disc(middle, 0.7 * wall, m_app->getForegroundColor(), Beside);
    }
}

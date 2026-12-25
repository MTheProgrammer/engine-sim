#include "../include/timing_drive_object.h"

#include "../include/engine_sim_application.h"

#include <algorithm>
#include <cmath>

void TimingDriveObject::draw(const ViewParameters *view) {
    const double crank = m_engine->getOutputCrankshaft()->m_body.theta;
    const ysVector green = m_app->getGreen();

    for (const EngineLayout::Gear &g : m_layout->getGears()) {
        gear(g, crank, green, Before);
        if (!g.internal) disc(g.center, 0.12 * g.radius, green, Before);
    }

    for (const EngineLayout::Loop &loop : m_layout->getLoops()) {
        for (const EngineLayout::Gear &g : loop.sprockets) {
            gear(g, crank, shade(green, 0.6), Before);
            disc(g.center, 0.12 * g.radius, shade(green, 0.6), Before);
        }

        // Its links or teeth go round with the sprockets': as many as fit.
        const EngineLayout::Gear &sprocket = loop.sprockets.front();
        const double pitch = 2 * constants::pi * sprocket.radius / sprocket.teeth;
        const int links = std::max(1, (int)std::lround(loop.length / pitch));
        const double turned = crank * sprocket.teeth / (2 * constants::pi);
        const double first = turned - std::floor(turned);
        const bool belt = m_engine->getTimingDrive() == Engine::TimingDrive::Belt;
        const double width = 0.05 * m_layout->getBore();
        line(loop.path, (belt ? 1.0 : 0.35) * width, green, Before, true);

        GeometryGenerator *gen = m_app->getGeometryGenerator();
        GeometryGenerator::GeometryIndices indices;
        GeometryGenerator::Line2dParameters params;
        params.lineWidth = (float)((belt ? 0.35 : 0.6) * loop.length / links);
        gen->startShape();
        for (int i = 0; i < links; ++i) {
            Vec along;
            const Vec p = loop.at((i + first) * loop.length / links, &along);
            const Vec across = { -along.y, along.x };  // inwards
            const Vec a = p + across * ((belt ? 0.0 : -0.5) * width), b = p + across * (0.5 * width);
            params.x0 = (float)a.x;
            params.y0 = (float)a.y;
            params.x1 = (float)b.x;
            params.y1 = (float)b.y;
            gen->generateLine2d(params);
        }
        gen->endShape(&indices);
        m_app->getShaders()->SetBaseColor(belt ? shade(green, 0.25) : green);
        m_app->drawGenerated(indices, Before);
    }
}

#include "../include/accessory_object.h"

#include "../include/engine_sim_application.h"
#include "../include/ui_utilities.h"

#include <algorithm>
#include <cmath>
#include <vector>

AccessoryObject::AccessoryObject() {
    m_engine = nullptr;
    m_layout = nullptr;
}

AccessoryObject::~AccessoryObject() {
    /* void */
}

void AccessoryObject::render(const ViewParameters *view) {
    if (view->Sublayer != 0 || !m_app->showsAccessories()) return;

    resetShader();
    draw(view);
    resetShader();
}

int AccessoryObject::foremostCylinder(
    const EngineLayout::Bank &bank, const ViewParameters *view, CombustionChamber **chamber)
{
    Piston *piston = getForemostPiston(bank.bank, view->Layer0);
    if (piston == nullptr) return -1;
    for (int i = 0; chamber != nullptr && i < m_engine->getCylinderCount(); ++i) {
        if (m_engine->getChamber(i)->getPiston() == piston) *chamber = m_engine->getChamber(i);
    }
    return piston->getCylinderIndex();
}

void AccessoryObject::line(
    const EngineLayout::Path &path, double width, const ysVector &color, int layer, bool closed)
{
    std::vector<Point> points;
    for (const Vec &p : path) points.push_back(Point((float)p.x, (float)p.y));
    if (closed && points.size() > 1) {
        points.push_back(points[0]);
        points.push_back(points[1]);
    }
    if (points.size() < 2) return;

    GeometryGenerator *gen = m_app->getGeometryGenerator();
    GeometryGenerator::GeometryIndices indices;
    GeometryGenerator::PathParameters params;
    params.p0 = params.p1 = points.data();
    params.n0 = (int)points.size();
    params.n1 = 0;
    params.width = (float)width;
    gen->startShape();
    if (!gen->startPath(params)) return;
    for (params.i = 1; params.i < params.n0; ++params.i) gen->generatePathSegment(params);
    gen->endShape(&indices);

    m_app->getShaders()->SetBaseColor(color);
    m_app->drawGenerated(indices, layer);
}

void AccessoryObject::tube(
    const EngineLayout::Path &path, double width, const ysVector &wall, const ysVector &inside, int layer)
{
    line(path, width, wall, layer);
    line(path, 0.68 * width, inside, layer);
}

void AccessoryObject::disc(const Vec &center, double radius, const ysVector &color, int layer) {
    GeometryGenerator::GeometryIndices indices;
    GeometryGenerator::Circle2dParameters params;
    params.center_x = (float)center.x;
    params.center_y = (float)center.y;
    params.radius = (float)radius;
    params.maxEdgeLength = std::min(m_app->pixelsToUnits(5.0f), (float)radius);
    m_app->getGeometryGenerator()->startShape();
    m_app->getGeometryGenerator()->generateCircle2d(params);
    m_app->getGeometryGenerator()->endShape(&indices);
    m_app->getShaders()->SetBaseColor(color);
    m_app->drawGenerated(indices, layer);
}

void AccessoryObject::ring(const Vec &center, double inner, double outer, const ysVector &color, int layer) {
    GeometryGenerator::GeometryIndices indices;
    GeometryGenerator::Ring2dParameters params;
    params.center_x = (float)center.x;
    params.center_y = (float)center.y;
    params.innerRadius = (float)inner;
    params.outerRadius = (float)outer;
    params.maxEdgeLength = std::min(m_app->pixelsToUnits(5.0f), (float)outer);
    m_app->getGeometryGenerator()->startShape();
    m_app->getGeometryGenerator()->generateRing2d(params);
    m_app->getGeometryGenerator()->endShape(&indices);
    m_app->getShaders()->SetBaseColor(color);
    m_app->drawGenerated(indices, layer);
}

void AccessoryObject::gear(const EngineLayout::Gear &g, double crank, const ysVector &color, int layer) {
    const double pitch = 2 * constants::pi * g.radius / g.teeth;
    const double tooth = std::min(0.55 * pitch, 0.3 * g.radius);  // from the foot of one to its tip
    const double side = g.internal ? -1.0 : 1.0;
    const double foot = g.radius - side * 0.5 * tooth, tip = g.radius + side * 0.5 * tooth;
    const double rim = std::max(0.14 * g.radius, (double)m_app->pixelsToUnits(1.5f));
    ring(g.center, std::min(foot, foot - side * rim), std::max(foot, foot - side * rim), color, layer);

    GeometryGenerator *gen = m_app->getGeometryGenerator();
    GeometryGenerator::GeometryIndices indices;
    GeometryGenerator::Line2dParameters params;
    params.lineWidth = (float)(0.45 * pitch);
    gen->startShape();
    for (int i = 0; i < g.teeth; ++i) {
        const double angle = g.angle(crank) + 2 * constants::pi * i / g.teeth;
        const double c = std::cos(angle), s = std::sin(angle), from = foot - side * 0.2 * tooth;
        params.x0 = (float)(g.center.x + c * from);
        params.y0 = (float)(g.center.y + s * from);
        params.x1 = (float)(g.center.x + c * tip);
        params.y1 = (float)(g.center.y + s * tip);
        gen->generateLine2d(params);
    }
    gen->endShape(&indices);
    m_app->getShaders()->SetBaseColor(color);
    m_app->drawGenerated(indices, layer);
}

ysVector AccessoryObject::shade(const ysVector &color, double strength) const {
    return mix(m_app->getBackgroundColor(), color, (float)std::clamp(strength, 0.0, 1.0));
}

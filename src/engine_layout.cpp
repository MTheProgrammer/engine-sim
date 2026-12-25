#include "../include/engine_layout.h"

#include "../include/constants.h"
#include "../include/engine.h"

#include <algorithm>
#include <cmath>

namespace {
    using Vec = EngineLayout::Vec;
    using Path = EngineLayout::Path;

    constexpr double kTwoPi = 2 * constants::pi;

    // The head's drawing (the model "CylinderHead"), in half bores: its ports' mouths and its camshafts.
    constexpr double kPortX = 1.4, kPortY = 0.68, kCamX = 0.5, kCamY = 1.99;
    constexpr double kRoller = units::distance(300.0, units::thou);

    // In bores.
    constexpr double kCamGear = 0.36;  // its radius; the crankshaft's is half of it

    Vec polar(double angle, double radius) { return { radius * std::cos(angle), radius * std::sin(angle) }; }

    Path curve(const Vec &a, const Vec &b, const Vec &c, const Vec &d) {
        constexpr int Steps = 24;
        Path path;
        for (int i = 0; i <= Steps; ++i) {
            const double t = i / static_cast<double>(Steps), s = 1 - t;
            path.push_back(a * (s * s * s) + b * (3 * s * s * t) + c * (3 * s * t * t) + d * (t * t * t));
        }
        return path;
    }

    // Straight between its corners, which are rounded.
    Path rounded(const std::vector<Vec> &corners, double radius) {
        Path path = { corners.front() };
        for (size_t i = 1; i + 1 < corners.size(); ++i) {
            const Vec in = corners[i] - corners[i - 1], out = corners[i + 1] - corners[i];
            const double r = std::min({ radius, 0.5 * in.length(), 0.5 * out.length() });
            const Vec from = corners[i] - in.unit() * r, to = corners[i] + out.unit() * r;
            for (int j = 0; j <= 8; ++j) {
                const double t = j / 8.0;
                path.push_back(from * ((1 - t) * (1 - t)) + corners[i] * (2 * t * (1 - t)) + to * (t * t));
            }
        }
        path.push_back(corners.back());
        return path;
    }

    // Where the driver's teeth are at a point of its pitch circle: 0 at a tooth, 0.5 in a gap.
    double toothAt(const EngineLayout::Gear &gear, double angle) {
        return (angle - gear.phase) * gear.teeth / kTwoPi;
    }
}

double EngineLayout::Vec::length() const { return std::hypot(x, y); }

EngineLayout::Vec EngineLayout::Vec::unit() const {
    const double l = length();
    return (l > 0) ? Vec{ x / l, y / l } : Vec();
}

EngineLayout::EngineLayout(Engine *engine) {
    placeBanks(engine);
    placePipes(engine);
    placeTimingDrive(engine);
}

void EngineLayout::placeBanks(Engine *engine) {
    Crankshaft *crank = engine->getOutputCrankshaft();
    m_crank = { crank->getPosX(), crank->getPosY() };
    m_throw = crank->getThrow();

    Vec axes;
    for (int i = 0; i < engine->getCylinderBankCount(); ++i) {
        Bank b;
        b.bank = engine->getCylinderBank(i);
        b.head = engine->getHead(i);
        b.unit = 0.5 * b.bank->getBore();
        b.axis = { b.bank->getDx(), b.bank->getDy() };
        b.bank->getPositionAboveDeck(
            b.head->getCombustionChamberVolume() / b.bank->boreSurfaceArea(), &b.seat.x, &b.seat.y);

        const Vec right = { b.axis.y, -b.axis.x };
        const double side = b.head->getFlipDisplay() ? 1.0 : -1.0;
        const auto place = [&](double x, double y) { return b.seat + right * x + b.axis * y; };
        b.intakeOut = right * side;
        b.exhaustOut = right * -side;
        b.intakePort = place(side * kPortX * b.unit, kPortY * b.unit);
        b.exhaustPort = place(-side * kPortX * b.unit, kPortY * b.unit);
        b.intakeCam = place(side * kCamX * b.unit,
            kCamY * b.unit + b.head->getIntakeCamshaft()->getBaseRadius() + kRoller);
        b.exhaustCam = place(-side * kCamX * b.unit,
            kCamY * b.unit + b.head->getExhaustCamshaft()->getBaseRadius() + kRoller);
        m_banks.push_back(b);

        m_bore = std::max(m_bore, b.bank->getBore());
        axes = axes + b.axis;
    }
    m_radial = m_banks.size() > 2 && axes.length() < 0.1 * static_cast<double>(m_banks.size());
}

void EngineLayout::placePipes(Engine *engine) {
    const double B = m_bore;
    const Vec up = { 0, 1 };

    if (m_radial) {
        // The mixture comes from a ring around the crankcase; each cylinder has a stub of an exhaust.
        Plenum ring;
        ring.center = m_crank;
        ring.radius = 2.1 * m_throw;
        for (size_t i = 0; i < m_banks.size(); ++i) {
            Bank &b = m_banks[i];
            ring.banks.push_back(static_cast<int>(i));
            const Vec foot = m_crank + (b.axis + b.intakeOut * 0.75).unit() * ring.radius;
            b.runner = curve(b.intakePort, b.intakePort + b.intakeOut * (0.5 * B), foot + b.axis * (0.8 * B), foot);
            const Vec end = b.exhaustPort + b.exhaustOut * (0.45 * B) + b.axis * (0.5 * B);
            b.header = curve(b.exhaustPort, b.exhaustPort + b.exhaustOut * (0.3 * B),
                b.exhaustPort + b.exhaustOut * (0.45 * B), end);
        }
        m_plenums.push_back(ring);
        return;
    }

    // The banks that share an intake share its plenum.
    std::vector<const Intake *> intakes;
    for (size_t i = 0; i < m_banks.size(); ++i) {
        const Intake *intake = m_banks[i].head->getIntake(0);
        const auto at = std::find(intakes.begin(), intakes.end(), intake);
        m_banks[i].plenum = static_cast<int>(at - intakes.begin());
        if (at == intakes.end()) {
            intakes.push_back(intake);
            m_plenums.push_back(Plenum());
            m_plenums.back().radius = std::clamp(0.35 * std::cbrt(intake->m_system.volume()), 0.3 * B, 0.5 * B);
        }
        m_plenums[static_cast<size_t>(m_banks[i].plenum)].banks.push_back(static_cast<int>(i));
    }
    for (Plenum &p : m_plenums) {
        const Bank &first = m_banks[static_cast<size_t>(p.banks.front())];
        if (p.banks.size() == 1) {
            p.center = first.intakePort + first.intakeOut * (1.15 * B)
                + up * (0.5 * B * (1 - std::fabs(first.intakeOut.y)));
            p.inlet = up;
            continue;
        }
        Vec ports, axes, outs;
        for (const int i : p.banks) {
            const Bank &b = m_banks[static_cast<size_t>(i)];
            ports = ports + b.intakePort * (1.0 / static_cast<double>(p.banks.size()));
            axes = axes + b.axis;
            outs = outs + b.intakeOut;
        }
        p.inlet = ((axes.length() > 0.1) ? axes : outs).unit();
        p.center = ports + p.inlet * (1.1 * B);
    }

    const double below = m_crank.y - (1.75 * m_throw + 0.35 * B);
    for (Bank &b : m_banks) {
        const Plenum &p = m_plenums[static_cast<size_t>(b.plenum)];
        const Vec into = (b.intakePort - p.center).unit();
        b.runner = curve(b.intakePort, b.intakePort + b.intakeOut * (0.6 * B), p.center + into * (p.radius + 0.4 * B),
            p.center + into * p.radius);

        // Out, down to the collector, and away to the side.
        const double sideways = std::fabs(b.exhaustOut.x) > 0.1 ? b.exhaustOut.x : b.axis.x;
        b.tailSide = (sideways < 0) ? -1.0 : 1.0;
        const Vec away = { b.tailSide, 0 };
        const double fall = 1.3 * B * (1 - 0.6 * std::max(0.0, -b.exhaustOut.y));
        const Vec collector = b.exhaustPort + b.exhaustOut * (0.85 * B * std::fabs(b.exhaustOut.x)) - up * fall;
        b.header = curve(b.exhaustPort, b.exhaustPort + b.exhaustOut * (0.8 * B), collector + up * (0.7 * B), collector);
        b.turbine = collector;
        b.compressor = collector - up * (0.78 * B);
        const Vec out = collector - up * (0.6 * B) + away * (1.5 * B);
        b.tailpipe = curve(collector, collector - up * (0.6 * B), collector - up * (0.6 * B) + away * (0.2 * B), out);

        const double from = b.compressor.x, to = p.center.x;
        const double level = std::min(below, b.compressor.y - 0.6 * B);
        b.chargePipe = rounded({ b.compressor, { from, level }, { to, level }, p.center - up * p.radius }, 0.35 * B);
        b.intercooler = { m_crank.x, level };
    }
}

void EngineLayout::placeTimingDrive(Engine *engine) {
    const double camRadius = kCamGear * m_bore;
    Gear crank;
    crank.center = m_crank;
    crank.radius = 0.5 * camRadius;
    crank.teeth = std::max(engine->getTimingTeeth(), 1);

    const bool gears = engine->getTimingDrive() == Engine::TimingDrive::Gears;
    m_hasPump = engine->isCompressionIgnition();

    if (gears && m_radial) {
        // A cam ring around the crankshaft, by an idler: against the crankshaft, once in n - 1 of its turns.
        const int slower = static_cast<int>(m_banks.size()) - 1;
        const double ring = 1.5 * m_throw;
        crank.radius = ring / slower;
        const double idler = 0.5 * (ring - crank.radius);
        const int teeth = std::max(1, static_cast<int>(std::lround(crank.teeth * idler / crank.radius)));
        m_gears.push_back(crank);
        m_gears.push_back(mesh(crank, m_crank + Vec{ 0, crank.radius + idler }, idler, teeth));
        m_gears.push_back(meshRing(m_gears.back(), m_crank, ring, crank.teeth * slower));
        m_hasPump = false;
        return;
    }

    if (gears) m_gears.push_back(crank);
    for (size_t i = 0; i < m_banks.size(); ++i) {
        const Bank &b = m_banks[i];
        const Vec middle = (b.intakeCam + b.exhaustCam) * 0.5;
        const Vec along = (middle - m_crank).unit();
        const double height = (middle - m_crank).length(), apart = 0.5 * (b.intakeCam - b.exhaustCam).length();

        if (!gears) {
            std::vector<Gear> sprockets = { crank };
            const auto add = [&](const Vec &center) {
                Gear g = crank;
                g.center = center;
                g.radius = camRadius;
                g.teeth = 2 * crank.teeth;
                g.ratio = 0.5;
                sprockets.push_back(g);
            };
            add(b.intakeCam);
            add(b.exhaustCam);
            if (m_hasPump && i == 0) {
                add(m_crank + b.intakeOut * (1.2 * m_bore) + b.axis * (0.9 * m_bore));
                m_pump = sprockets.back();
            }
            m_loops.push_back(loop(sprockets));
            continue;
        }

        // An odd number of equal idlers between the crankshaft and the camshafts, which turn the way it does. The last
        // one touches both: how large they are follows from it, and how many from that they are not to be larger than
        // the camshafts' gears by much.
        int count = 1;
        double idler = 0;
        for (;; count += 2) {
            double low = 0, high = (height - crank.radius) / (2 * count - 1);
            for (int step = 0; step < 60; ++step) {
                idler = 0.5 * (low + high);
                const double last = crank.radius + idler * (2 * count - 1);
                if (std::hypot(apart, height - last) > camRadius + idler) low = idler;
                else high = idler;
            }
            if (idler <= 1.2 * camRadius || count >= 15) break;
        }
        const int teeth = std::max(1, static_cast<int>(std::lround(crank.teeth * idler / crank.radius)));
        Gear last = crank;
        for (int j = 0; j < count; ++j) {
            last = mesh(last, m_crank + along * (crank.radius + idler * (2 * j + 1)), idler, teeth);
            m_gears.push_back(last);
            if (m_hasPump && i == 0 && j == 0) {
                const Vec aside = (b.intakeOut + b.axis * 0.25).unit();
                m_pump = mesh(last, last.center + aside * (idler + camRadius), camRadius, 2 * crank.teeth);
                m_gears.push_back(m_pump);
            }
        }
        for (const Vec &cam : { b.intakeCam, b.exhaustCam }) {
            m_gears.push_back(mesh(last, cam, camRadius, 2 * crank.teeth));
        }
    }
}

EngineLayout::Gear EngineLayout::mesh(const Gear &driver, const Vec &center, double radius, int teeth) {
    const Vec d = center - driver.center;
    const double contact = std::atan2(d.y, d.x);
    Gear g;
    g.center = center;
    g.radius = radius;
    g.teeth = teeth;
    g.ratio = -driver.ratio * driver.teeth / teeth;
    g.phase = contact + constants::pi - (0.5 - toothAt(driver, contact)) * kTwoPi / teeth;
    return g;
}

EngineLayout::Gear EngineLayout::meshRing(const Gear &driver, const Vec &center, double radius, int teeth) {
    const Vec d = driver.center - center;
    const double contact = std::atan2(d.y, d.x);
    Gear g;
    g.center = center;
    g.radius = radius;
    g.teeth = teeth;
    g.internal = true;
    g.ratio = driver.ratio * driver.teeth / teeth;
    g.phase = contact - (0.5 + toothAt(driver, contact)) * kTwoPi / teeth;
    return g;
}

EngineLayout::Loop EngineLayout::loop(const std::vector<Gear> &sprockets) {
    // The convex hull of their circles (Andrew's monotone chain).
    constexpr int Points = 72;
    Path points;
    for (const Gear &g : sprockets) {
        for (int i = 0; i < Points; ++i) points.push_back(g.center + polar(kTwoPi * i / Points, g.radius));
    }
    std::sort(points.begin(), points.end(), [](const Vec &a, const Vec &b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });

    Path hull(2 * points.size());
    size_t n = 0;
    const auto add = [&](const Vec &p, size_t least) {
        while (n >= least) {
            const Vec a = hull[n - 1] - hull[n - 2], b = p - hull[n - 2];
            if (a.x * b.y - a.y * b.x > 0) break;
            --n;
        }
        hull[n++] = p;
    };
    for (const Vec &p : points) add(p, 2);
    const size_t lower = n + 1;
    for (size_t i = points.size() - 1; i-- > 0;) add(points[i], lower);
    hull.resize(n - 1);  // the last is the first again

    Loop l;
    l.sprockets = sprockets;
    l.path = hull;
    for (size_t i = 0; i < hull.size(); ++i) l.length += (hull[(i + 1) % hull.size()] - hull[i]).length();
    return l;
}

EngineLayout::Vec EngineLayout::Loop::at(double distance, Vec *direction) const {
    double left = std::fmod(distance, length);
    if (left < 0) left += length;
    for (size_t i = 0; i < path.size(); ++i) {
        const Vec edge = path[(i + 1) % path.size()] - path[i];
        const double l = edge.length();
        if (left <= l || i + 1 == path.size()) {
            if (direction != nullptr) *direction = edge.unit();
            return path[i] + edge.unit() * std::min(left, l);
        }
        left -= l;
    }
    return Vec();
}

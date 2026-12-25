#ifndef ATG_ENGINE_SIM_ENGINE_LAYOUT_H
#define ATG_ENGINE_SIM_ENGINE_LAYOUT_H

#include <vector>

class CylinderBank;
class CylinderHead;
class Engine;

// Where the application draws the parts whose place no script gives: the timing drive, the pipes, turbochargers and the
// injection pump. A schematic front view: the sizes and routes suit the drawing, not a real engine's packaging; the
// teeth and speeds of the timing drive are right. Metres, in the crankshaft's plane; no part of the simulation.
class EngineLayout {
    public:
        struct Vec {
            double x = 0, y = 0;
            Vec operator+(const Vec &b) const { return { x + b.x, y + b.y }; }
            Vec operator-(const Vec &b) const { return { x - b.x, y - b.y }; }
            Vec operator*(double s) const { return { x * s, y * s }; }
            double dot(const Vec &b) const { return x * b.x + y * b.y; }
            double length() const;
            Vec unit() const;  // (0, 0) of a zero vector
        };
        using Path = std::vector<Vec>;

        // A gear or sprocket. With the crankshaft at `crank` it has a tooth at angle(crank).
        struct Gear {
            Vec center;
            double radius = 0;  // of the pitch circle
            int teeth = 1;
            double ratio = 1;   // turns per turn of the crankshaft; negative: the other way
            double phase = 0;
            bool internal = false;  // a ring, its teeth inside

            double angle(double crank) const { return phase + ratio * crank; }
        };

        struct Bank {
            CylinderBank *bank = nullptr;
            CylinderHead *head = nullptr;
            double unit = 0;  // half the bore: what the drawing of the head is scaled by
            Vec axis;         // from the crankshaft
            Vec seat;         // the middle of the head's lower face
            Vec intakePort, exhaustPort, intakeOut, exhaustOut;  // the ports' mouths, and the way out of them
            Vec intakeCam, exhaustCam;
            Path runner;      // from the intake's port to the plenum
            Path header;      // from the exhaust's port to the collector, or the turbine
            Path tailpipe;    // on from there
            Path chargePipe;  // from the compressor to the plenum, below the crankshaft
            Vec intercooler;  // on its way
            Vec turbine, compressor;
            double tailSide = 1;  // which way the tailpipe leaves: -1 or 1
            int plenum = 0;
        };

        struct Plenum {
            Vec center;
            double radius = 0;
            Vec inlet;  // the way to its mouth, where the throttle is
            std::vector<int> banks;
        };

        // A belt or a chain around its sprockets: closed, counterclockwise.
        struct Loop {
            std::vector<Gear> sprockets;  // the crankshaft's first
            Path path;
            double length = 0;

            // The point at `distance` along the path (any: it goes round), and the way on from it.
            Vec at(double distance, Vec *direction = nullptr) const;
        };

    public:
        explicit EngineLayout(Engine *engine);

        const std::vector<Bank> &getBanks() const { return m_banks; }
        const std::vector<Plenum> &getPlenums() const { return m_plenums; }
        const std::vector<Loop> &getLoops() const { return m_loops; }  // a belt's or a chain's drive
        const std::vector<Gear> &getGears() const { return m_gears; }  // a drive by gears
        bool isRadial() const { return m_radial; }
        bool hasPump() const { return m_hasPump; }
        const Gear &getPump() const { return m_pump; }  // the injection pump's gear or sprocket: half the crank's speed
        Vec getCrank() const { return m_crank; }
        double getBore() const { return m_bore; }

        // A gear of `radius` at `center` that meshes with `driver`, its teeth in the driver's gaps.
        static Gear mesh(const Gear &driver, const Vec &center, double radius, int teeth);
        // A ring around `driver`, driven by it from inside.
        static Gear meshRing(const Gear &driver, const Vec &center, double radius, int teeth);
        static Loop loop(const std::vector<Gear> &sprockets);

    protected:
        void placeBanks(Engine *engine);
        void placePipes(Engine *engine);
        void placeTimingDrive(Engine *engine);

        std::vector<Bank> m_banks;
        std::vector<Plenum> m_plenums;
        std::vector<Loop> m_loops;
        std::vector<Gear> m_gears;
        Gear m_pump;
        Vec m_crank;
        double m_bore = 0;   // the largest
        double m_throw = 0;  // of the crankshaft
        bool m_radial = false;
        bool m_hasPump = false;
};

#endif /* ATG_ENGINE_SIM_ENGINE_LAYOUT_H */

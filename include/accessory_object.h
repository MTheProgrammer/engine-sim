#ifndef ATG_ENGINE_SIM_ACCESSORY_OBJECT_H
#define ATG_ENGINE_SIM_ACCESSORY_OBJECT_H

#include "simulation_object.h"

#include "engine_layout.h"

class CombustionChamber;
class Engine;

// The parts of the engine that EngineLayout places: what they are drawn with. They show the cylinders that the other
// parts show, the foremost of the view's layer.
class AccessoryObject : public SimulationObject {
    public:
        AccessoryObject();
        virtual ~AccessoryObject();

        virtual void render(const ViewParameters *view);

        Engine *m_engine;
        const EngineLayout *m_layout;

    protected:
        using Vec = EngineLayout::Vec;

        // Drawing layers of the application: behind the engine, beside it, and before the crankshaft.
        static constexpr int Behind = 0x0, Beside = 0x34, Before = 0x36;

        virtual void draw(const ViewParameters *view) = 0;  // once per frame

        // Of the bank's foremost cylinder in this view: its index in the bank, or -1; its chamber.
        int foremostCylinder(const EngineLayout::Bank &bank, const ViewParameters *view, CombustionChamber **chamber = nullptr);

        void line(const EngineLayout::Path &path, double width, const ysVector &color, int layer, bool closed = false);
        // A pipe: its wall, and what is in it.
        void tube(const EngineLayout::Path &path, double width, const ysVector &wall, const ysVector &inside, int layer);
        void disc(const Vec &center, double radius, const ysVector &color, int layer);
        void ring(const Vec &center, double inner, double outer, const ysVector &color, int layer);
        void gear(const EngineLayout::Gear &gear, double crank, const ysVector &color, int layer);

        ysVector shade(const ysVector &color, double strength) const;  // 0: the background, 1: the color
};

#endif /* ATG_ENGINE_SIM_ACCESSORY_OBJECT_H */

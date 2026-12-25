#ifndef ATG_ENGINE_SIM_PIPES_OBJECT_H
#define ATG_ENGINE_SIM_PIPES_OBJECT_H

#include "accessory_object.h"

class Intake;

// The intake (runners, plenum, throttle) and the exhaust (header, collector, tailpipe). A runner and a header light up
// as their valves open.
class PipesObject : public AccessoryObject {
    protected:
        virtual void draw(const ViewParameters *view);

    private:
        void drawPlenum(const EngineLayout::Plenum &plenum, const Intake &intake);
};

#endif /* ATG_ENGINE_SIM_PIPES_OBJECT_H */

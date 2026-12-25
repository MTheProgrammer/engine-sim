#ifndef ATG_ENGINE_SIM_TIMING_DRIVE_OBJECT_H
#define ATG_ENGINE_SIM_TIMING_DRIVE_OBJECT_H

#include "accessory_object.h"

// The belt, chain or gears that turn the camshafts.
class TimingDriveObject : public AccessoryObject {
    protected:
        virtual void draw(const ViewParameters *view);
};

#endif /* ATG_ENGINE_SIM_TIMING_DRIVE_OBJECT_H */

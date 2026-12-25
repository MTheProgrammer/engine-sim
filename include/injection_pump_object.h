#ifndef ATG_ENGINE_SIM_INJECTION_PUMP_OBJECT_H
#define ATG_ENGINE_SIM_INJECTION_PUMP_OBJECT_H

#include "accessory_object.h"

// A diesel's injection pump, with a gauge of the fuel it meters, and the injector it feeds, which lights up as it injects.
class InjectionPumpObject : public AccessoryObject {
    protected:
        virtual void draw(const ViewParameters *view);
};

#endif /* ATG_ENGINE_SIM_INJECTION_PUMP_OBJECT_H */

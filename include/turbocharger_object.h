#ifndef ATG_ENGINE_SIM_TURBOCHARGER_OBJECT_H
#define ATG_ENGINE_SIM_TURBOCHARGER_OBJECT_H

#include "accessory_object.h"

#include <vector>

// The turbochargers: turbine and compressor on their shaft, and the pipe with the intercooler from the compressor to
// the intake that draws from it.
class TurbochargerObject : public AccessoryObject {
    public:
        virtual void generateGeometry();

    protected:
        virtual void draw(const ViewParameters *view);

    private:
        void wheel(const Vec &center, double radius, double angle, const ysVector &color);

        std::vector<double> m_angles;  // of the shafts, as drawn
};

#endif /* ATG_ENGINE_SIM_TURBOCHARGER_OBJECT_H */

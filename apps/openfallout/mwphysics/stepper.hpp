#ifndef OPENFALLOUT_MWPHYSICS_STEPPER_H
#define OPENFALLOUT_MWPHYSICS_STEPPER_H

#include "edge.hpp"
#include "trace.h"

class btCollisionObject;
class btCollisionWorld;

namespace osg
{
    class Vec3f;
}

namespace OFPhysics
{
    class Stepper
    {
    private:
        const btCollisionWorld* mColWorld;
        const btCollisionObject* mColObj;
        const Foot mFoot;

        ActorTracer mTracer, mUpStepper, mDownStepper;

    public:
        Stepper(const btCollisionWorld* colWorld, const btCollisionObject* colObj, const Foot& foot);

        /// `contact`: what the body ran into on its way
        bool step(const ActorTracer& contact, osg::Vec3f& position, osg::Vec3f& velocity, float& remainingTime,
            const bool& onGround, bool firstIteration);
    };
}

#endif

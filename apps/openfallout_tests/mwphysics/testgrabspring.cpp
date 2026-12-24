#include <apps/openfallout/mwphysics/grabspring.hpp>

#include <BulletCollision/CollisionShapes/btSphereShape.h>
#include <BulletDynamics/Dynamics/btRigidBody.h>

#include <gtest/gtest.h>

namespace
{
    using OFPhysics::GrabSpring;

    struct Body
    {
        btSphereShape mShape{ 1.f };
        btRigidBody mBody;

        explicit Body(btScalar mass)
            : mBody(mass, nullptr, &mShape, [&] {
                btVector3 inertia;
                mShape.calculateLocalInertia(mass, inertia);
                return inertia;
            }())
        {
        }
    };

    constexpr float step = 1.f / 60.f;

    FalloutScript::Grab::Spring zKey()
    {
        return FalloutScript::Grab::spring(FalloutScript::Grab::Settings{}, false, 1.f, false, 4);
    }

    TEST(OpenFalloutGrabSpringTest, the_spring_pulls_the_held_point_to_the_target_by_its_elasticity_over_the_step)
    {
        Body held(1.f);
        GrabSpring spring(held.mBody, btVector3(0, 0, 0), zKey(), 7.f);
        spring.setTarget(btVector3(1, 0, 0));
        spring.updateAction(nullptr, step);
        // the point is the centre: the impulse is the mass times the offset times the elasticity over the step
        EXPECT_NEAR(held.mBody.getLinearVelocity().x(), 1.f * 0.2f / step, 1e-3f);
        EXPECT_NEAR(held.mBody.getLinearVelocity().y(), 0.f, 1e-5f);
    }

    TEST(OpenFalloutGrabSpringTest, the_impulse_is_no_more_than_the_maximum_force_over_the_step)
    {
        Body held(1.f);
        GrabSpring spring(held.mBody, btVector3(0, 0, 0), zKey(), 7.f);
        spring.setTarget(btVector3(10, 0, 0));
        spring.updateAction(nullptr, step);
        // 750 Havok units of force, 7 units of the world each, for a step of one sixtieth of a second
        EXPECT_NEAR(held.mBody.getLinearVelocity().x(), step * 750.f * 7.f, 1e-3f);
    }

    TEST(OpenFalloutGrabSpringTest, each_step_damps_the_speed_of_the_body_and_the_spring_damps_what_is_left)
    {
        Body held(1.f);
        held.mBody.setLinearVelocity(btVector3(0, 0, 4));
        GrabSpring spring(held.mBody, btVector3(0, 0, 0), zKey(), 7.f);
        spring.updateAction(nullptr, step);
        // 4 times the object damping 0.75 is 3, and the spring damping 0.5 takes half of that away
        EXPECT_NEAR(held.mBody.getLinearVelocity().z(), 1.5f, 1e-4f);
    }
}

#include <apps/openfallout/mwphysics/collisiontype.hpp>
#include <apps/openfallout/mwphysics/edge.hpp>
#include <apps/openfallout/mwphysics/stepper.hpp>
#include <apps/openfallout/mwphysics/trace.h>

#include <components/falloutscript/characterbody.hpp>

#include <BulletCollision/BroadphaseCollision/btDbvtBroadphase.h>
#include <BulletCollision/CollisionDispatch/btCollisionDispatcher.h>
#include <BulletCollision/CollisionDispatch/btCollisionWorld.h>
#include <BulletCollision/CollisionDispatch/btDefaultCollisionConfiguration.h>
#include <BulletCollision/CollisionShapes/btBoxShape.h>
#include <BulletCollision/CollisionShapes/btBvhTriangleMeshShape.h>
#include <BulletCollision/CollisionShapes/btConvexHullShape.h>
#include <BulletCollision/CollisionShapes/btTriangleMesh.h>

#include <gtest/gtest.h>

#include <memory>

namespace
{
    using namespace OFPhysics;

    // A person who walks along x towards what stands at x = 0, on a floor at 0
    struct OpenFalloutEdgeTest : testing::Test
    {
        btDefaultCollisionConfiguration mConfiguration;
        btCollisionDispatcher mDispatcher{ &mConfiguration };
        btDbvtBroadphase mBroadphase;
        btCollisionWorld mWorld{ &mDispatcher, &mBroadphase, &mConfiguration };
        btConvexHullShape mHull;
        btBoxShape mFloor{ btVector3(500, 500, 10) };
        btTriangleMesh mTriangles;
        std::unique_ptr<btCollisionShape> mShape;
        btCollisionObject mActor;
        btCollisionObject mGround;
        btCollisionObject mObstacle;
        Foot mFoot;

        OpenFalloutEdgeTest()
        {
            namespace Body = FalloutScript::CharacterBody;
            const Body::Body body = Body::body(Body::noModelBound(), 1);
            mFoot = { static_cast<float>(body.mFoot), static_cast<float>(body.mMaxEdge),
                static_cast<float>(body.mHalfWidth), static_cast<float>(body.mHeight / 2) };
            for (const Body::Point& point : body.mHull)
                mHull.addPoint(btVector3(static_cast<btScalar>(point.mX), static_cast<btScalar>(point.mY),
                    static_cast<btScalar>(point.mZ - body.mHeight / 2)));
            mHull.setMargin(0.001);
            mActor.setCollisionShape(&mHull);
            mWorld.addCollisionObject(&mActor, CollisionType_Actor, CollisionType_World);
            mGround.setCollisionShape(&mFloor);
            mGround.getWorldTransform().setOrigin(btVector3(0, 0, -10));
            mWorld.addCollisionObject(&mGround, CollisionType_World, CollisionType_Actor);
        }

        ~OpenFalloutEdgeTest() override
        {
            for (btCollisionObject* object : { &mActor, &mGround, &mObstacle })
                if (object->getBroadphaseHandle() != nullptr)
                    mWorld.removeCollisionObject(object);
        }

        void addObstacle()
        {
            mObstacle.setCollisionShape(mShape.get());
            mWorld.addCollisionObject(&mObstacle, CollisionType_World, CollisionType_Actor);
        }

        void quad(const btVector3& a, const btVector3& b, const btVector3& c, const btVector3& d)
        {
            mTriangles.addTriangle(a, b, c);
            mTriangles.addTriangle(a, c, d);
        }

        void addMesh()
        {
            mShape = std::make_unique<btBvhTriangleMeshShape>(&mTriangles, true);
            addObstacle();
        }

        // The top of a box, and its face to the walker
        void addTop(btScalar height)
        {
            quad({ 0, -100, height }, { 200, -100, height }, { 200, 100, height }, { 0, 100, height });
        }

        void addFace(btScalar height) { quad({ 0, -100, 0 }, { 0, -100, height }, { 0, 100, height }, { 0, 100, 0 }); }

        // Where the feet are after walking 100 units
        osg::Vec3f walk() const
        {
            osg::Vec3f position(-50, 0, mFoot.mMiddle + 0.35f);
            Stepper stepper(&mWorld, &mActor, mFoot);
            for (int i = 0; i < 100; ++i)
            {
                osg::Vec3f velocity(60, 0, 0);
                float time = 1.f / 60;
                ActorTracer tracer;
                tracer.doTrace(&mActor, position, position + velocity * time, &mWorld);
                if (tracer.mFraction >= 1.f)
                    position = tracer.mEndPos;
                else if (!holdsUp(tracer, mFoot) || meetsWall(mActor, mWorld, tracer, velocity, mFoot)
                    || !stepper.step(tracer, position, velocity, time, true, true))
                    break;
            }
            return position - osg::Vec3f(0, 0, mFoot.mMiddle);
        }
    };

    TEST_F(OpenFalloutEdgeTest, a_person_walks_up_a_footlocker)
    {
        mShape = std::make_unique<btBoxShape>(btVector3(100, 100, 11.5));
        mObstacle.getWorldTransform().setOrigin(btVector3(100, 0, 11.5));
        addObstacle();
        const osg::Vec3f feet = walk();
        EXPECT_GT(feet.x(), 20);
        EXPECT_NEAR(feet.z(), 23, 1);
    }

    TEST_F(OpenFalloutEdgeTest, a_person_walks_up_a_low_box_of_triangles)
    {
        addTop(23);
        addFace(23);
        addMesh();
        const osg::Vec3f feet = walk();
        EXPECT_GT(feet.x(), 20);
        EXPECT_NEAR(feet.z(), 23, 1);
    }

    TEST_F(OpenFalloutEdgeTest, a_box_higher_than_the_foot_stops_a_person)
    {
        mShape = std::make_unique<btBoxShape>(btVector3(100, 100, 17.5));
        mObstacle.getWorldTransform().setOrigin(btVector3(100, 0, 17.5));
        addObstacle();
        const osg::Vec3f feet = walk();
        EXPECT_LT(feet.x(), 0);
        EXPECT_LT(feet.z(), 1);
    }

    TEST_F(OpenFalloutEdgeTest, a_box_of_triangles_higher_than_the_foot_stops_a_person)
    {
        addTop(35);
        addFace(35);
        addMesh();
        const osg::Vec3f feet = walk();
        EXPECT_LT(feet.x(), 0);
        EXPECT_LT(feet.z(), 1);
    }

    TEST_F(OpenFalloutEdgeTest, the_drawers_of_a_desk_are_no_ladder)
    {
        addTop(65);
        for (int i = 0; i < 13; ++i)
        {
            const btScalar low = i * 5;
            quad({ 0, -100, low }, { 0, -100, low + 5 }, { 0, 100, low + 5 }, { 0, 100, low });
        }
        addMesh();
        const osg::Vec3f feet = walk();
        EXPECT_LT(feet.x(), 0);
        EXPECT_LT(feet.z(), 1);
    }

    TEST_F(OpenFalloutEdgeTest, a_plank_with_nothing_under_it_is_an_edge_up_to_a_third_over_the_foot)
    {
        addTop(38);
        addMesh();
        EXPECT_NEAR(walk().z(), 38, 1);
    }

    TEST_F(OpenFalloutEdgeTest, a_steep_slope_is_no_edge)
    {
        quad({ 0, -100, 0 }, { 100, -100, 173 }, { 100, 100, 173 }, { 0, 100, 0 });
        addMesh();
        EXPECT_LT(walk().z(), 1);
    }
}

#include <components/sceneutil/nifbound.hpp>
#include <components/sceneutil/riggeometry.hpp>
#include <components/sceneutil/skeleton.hpp>

#include <osg/Geometry>
#include <osg/Group>
#include <osg/MatrixTransform>

#include <gtest/gtest.h>

namespace
{
    using namespace SceneUtil;

    void expectSphere(const osg::BoundingSpheref& sphere, const osg::Vec3f& center, float radius)
    {
        EXPECT_NEAR(sphere.center().x(), center.x(), 1e-4f);
        EXPECT_NEAR(sphere.center().y(), center.y(), 1e-4f);
        EXPECT_NEAR(sphere.center().z(), center.z(), 1e-4f);
        EXPECT_NEAR(sphere.radius(), radius, 1e-4f);
    }

    osg::ref_ptr<osg::Geometry> shape(const osg::BoundingSpheref& sphere)
    {
        osg::ref_ptr<osg::Geometry> geometry(new osg::Geometry);
        setNifBound(*geometry, sphere);
        return geometry;
    }

    TEST(SceneUtilNifBound, merge_keeps_a_sphere_that_holds_the_other)
    {
        const osg::BoundingSpheref big(osg::Vec3f(0, 0, 0), 10.f);
        const osg::BoundingSpheref small(osg::Vec3f(2, 0, 0), 1.f);
        expectSphere(mergeNifBound(big, small), big.center(), 10.f);
        expectSphere(mergeNifBound(small, big), big.center(), 10.f);
    }

    TEST(SceneUtilNifBound, merge_spans_the_far_sides_of_both)
    {
        const osg::BoundingSpheref a(osg::Vec3f(0, 0, 0), 1.f);
        const osg::BoundingSpheref b(osg::Vec3f(10, 0, 0), 3.f);
        // From -1 to 13: middle 6, radius 7
        expectSphere(mergeNifBound(a, b), osg::Vec3f(6, 0, 0), 7.f);
    }

    TEST(SceneUtilNifBound, transform_turns_scales_and_moves)
    {
        const osg::Matrix transform = osg::Matrix::scale(2, 2, 2) * osg::Matrix::rotate(osg::PI_2, osg::Vec3(0, 0, 1))
            * osg::Matrix::translate(100, 0, 0);
        expectSphere(
            transformNifBound(osg::BoundingSpheref(osg::Vec3f(1, 0, 0), 3.f), transform), osg::Vec3f(100, 2, 0), 6.f);
    }

    TEST(SceneUtilNifBound, a_copied_shape_keeps_the_sphere_of_the_original)
    {
        osg::ref_ptr<osg::Geometry> original = shape(osg::BoundingSpheref(osg::Vec3f(1, 2, 3), 4.f));
        osg::ref_ptr<osg::Geometry> copy(new osg::Geometry(*original, osg::CopyOp::SHALLOW_COPY));
        setNifBound(*copy, osg::BoundingSpheref(osg::Vec3f(), 9.f));
        expectSphere(*getNifBound(*original), osg::Vec3f(1, 2, 3), 4.f);
        expectSphere(*getNifBound(*copy), osg::Vec3f(), 9.f);
    }

    TEST(SceneUtilNifBound, a_group_copies_its_first_child_with_a_radius_and_merges_the_rest_in_order)
    {
        osg::ref_ptr<osg::Group> root(new osg::Group);
        root->addChild(shape(osg::BoundingSpheref(osg::Vec3f(50, 50, 50), 0.f)));
        osg::ref_ptr<osg::MatrixTransform> moved(new osg::MatrixTransform(osg::Matrix::translate(100, 0, 0)));
        moved->addChild(shape(osg::BoundingSpheref(osg::Vec3f(0, 0, 0), 1.f)));
        root->addChild(moved);
        root->addChild(shape(osg::BoundingSpheref(osg::Vec3f(0, 0, 10), 1.f)));
        root->addChild(new osg::Geometry);

        const osg::BoundingSpheref expected = mergeNifBound(
            osg::BoundingSpheref(osg::Vec3f(100, 0, 0), 1.f), osg::BoundingSpheref(osg::Vec3f(0, 0, 10), 1.f));
        expectSphere(nifWorldBound(*root), expected.center(), expected.radius());
    }

    TEST(SceneUtilNifBound, nothing_with_a_radius_gives_the_zero_sphere)
    {
        osg::ref_ptr<osg::Group> root(new osg::Group);
        root->addChild(new osg::Geometry);
        expectSphere(nifWorldBound(*root), osg::Vec3f(), 0.f);
    }

    TEST(SceneUtilNifBound, a_skin_merges_its_bone_spheres_and_moves_unscaled_later_bones_without_their_turn)
    {
        osg::ref_ptr<Skeleton> skeleton(new Skeleton);
        osg::ref_ptr<osg::MatrixTransform> first(new osg::MatrixTransform(osg::Matrix::translate(0, 0, 50)));
        first->setName("first");
        osg::ref_ptr<osg::MatrixTransform> second(new osg::MatrixTransform(
            osg::Matrix::rotate(osg::PI_2, osg::Vec3(1, 0, 0)) * osg::Matrix::translate(0, 0, 10)));
        second->setName("second");
        first->addChild(second);
        skeleton->addChild(first);

        osg::ref_ptr<RigGeometry> rig(new RigGeometry);
        std::vector<RigGeometry::BoneInfo> bones(2);
        bones[0].mName = "first";
        bones[0].mBoundSphere = osg::BoundingSpheref(osg::Vec3f(0, 1, 0), 1.f);
        bones[1].mName = "second";
        bones[1].mBoundSphere = osg::BoundingSpheref(osg::Vec3f(0, 1, 0), 1.f);
        rig->setBoneInfo(std::move(bones));
        skeleton->addChild(rig);

        // The first bone goes through its whole transform, the second (scale 1) only moves to (0, 0, 60): its sphere
        // stays at +y rather than turning to +z
        const osg::BoundingSpheref expected = mergeNifBound(
            osg::BoundingSpheref(osg::Vec3f(0, 1, 50), 1.f), osg::BoundingSpheref(osg::Vec3f(0, 1, 60), 1.f));
        expectSphere(nifWorldBound(*skeleton), expected.center(), expected.radius());
    }
}

#include <components/sceneutil/nifbound.hpp>
#include <components/sceneutil/optimizer.hpp>
#include <components/sceneutil/riggeometry.hpp>
#include <components/sceneutil/skeleton.hpp>

#include <osg/Geometry>
#include <osg/Group>
#include <osg/MatrixTransform>
#include <osg/NodeVisitor>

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

    /// A shape with a triangle, which the optimizer can flatten and merge with others
    osg::ref_ptr<osg::Geometry> mesh(const osg::BoundingSpheref& sphere)
    {
        osg::ref_ptr<osg::Geometry> geometry = shape(sphere);
        osg::ref_ptr<osg::Vec3Array> vertices(new osg::Vec3Array);
        vertices->push_back(osg::Vec3f(0, 0, 0));
        vertices->push_back(osg::Vec3f(1, 0, 0));
        vertices->push_back(osg::Vec3f(0, 1, 0));
        geometry->setVertexArray(vertices);
        geometry->addPrimitiveSet(new osg::DrawArrays(GL_TRIANGLES, 0, 3));
        return geometry;
    }

    osg::ref_ptr<osg::MatrixTransform> moved(const osg::Matrix& matrix, osg::Node* child)
    {
        osg::ref_ptr<osg::MatrixTransform> transform(new osg::MatrixTransform(matrix));
        transform->addChild(child);
        return transform;
    }

    /// Shapes between nodes, where the merge order of the exe gives another sphere than merging the shapes first
    osg::ref_ptr<osg::Group> modelWithShapesApart()
    {
        osg::ref_ptr<osg::Group> root(new osg::Group);
        root->addChild(moved(osg::Matrix::translate(100, 0, 0), mesh(osg::BoundingSpheref(osg::Vec3f(), 1.f))));
        root->addChild(moved(osg::Matrix::translate(0, 40, 0),
            moved(osg::Matrix::scale(2, 2, 2), mesh(osg::BoundingSpheref(osg::Vec3f(0, 0, 3), 5.f)))));
        root->addChild(mesh(osg::BoundingSpheref(osg::Vec3f(0, 0, 50), 2.f)));
        root->addChild(moved(osg::Matrix::translate(-30, 0, 0), mesh(osg::BoundingSpheref(osg::Vec3f(), 3.f))));
        return root;
    }

    unsigned int countShapes(osg::Node& node)
    {
        struct Counter : osg::NodeVisitor
        {
            Counter()
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
            {
            }
            void apply(osg::Drawable&) override { ++mCount; }
            unsigned int mCount = 0;
        } counter;
        node.accept(counter);
        return counter.mCount;
    }

    TEST(SceneUtilNifBound, the_recorded_tree_gives_the_bound_of_the_file_after_the_optimizer_merged_its_shapes)
    {
        const osg::BoundingSpheref expected = nifWorldBound(*modelWithShapesApart());

        osg::ref_ptr<osg::Group> optimized = modelWithShapesApart();
        NifBoundRecording recording(*optimized);
        SceneUtil::Optimizer optimizer;
        optimizer.optimize(optimized,
            SceneUtil::Optimizer::FLATTEN_STATIC_TRANSFORMS | SceneUtil::Optimizer::REMOVE_REDUNDANT_NODES
                | SceneUtil::Optimizer::MERGE_GEOMETRY);
        ASSERT_LT(countShapes(*optimized), 4u);
        // Without the record the walk merges the optimizer's shapes, which is another sphere
        EXPECT_NE(nifWorldBound(*optimized).center(), expected.center());
        recording.store(*optimized);

        expectSphere(nifWorldBound(*optimized), expected.center(), expected.radius());

        // A copy of the model (an instance) has the same, and a shape attached to it later merges after the file's
        osg::ref_ptr<osg::Group> instance = static_cast<osg::Group*>(
            optimized->clone(osg::CopyOp::DEEP_COPY_NODES | osg::CopyOp::DEEP_COPY_DRAWABLES));
        expectSphere(nifWorldBound(*instance), expected.center(), expected.radius());
        instance->addChild(moved(osg::Matrix::translate(0, 0, -500), shape(osg::BoundingSpheref(osg::Vec3f(), 4.f))));
        const osg::BoundingSpheref attached
            = mergeNifBound(expected, osg::BoundingSpheref(osg::Vec3f(0, 0, -500), 4.f));
        expectSphere(nifWorldBound(*instance), attached.center(), attached.radius());
    }

    TEST(SceneUtilNifBound, a_branch_taken_off_an_instance_does_not_count)
    {
        const osg::BoundingSpheref expected = nifWorldBound(*modelWithShapesApart());
        osg::ref_ptr<osg::Group> model = modelWithShapesApart();
        osg::ref_ptr<osg::Group> hat = new osg::Group;
        hat->addChild(shape(osg::BoundingSpheref(osg::Vec3f(0, 0, 900), 6.f)));
        model->addChild(hat);
        NifBoundRecording recording(*model);
        recording.store(*model);
        EXPECT_GT(nifWorldBound(*model).radius(), expected.radius());
        model->removeChild(hat);
        expectSphere(nifWorldBound(*model), expected.center(), expected.radius());
    }

    TEST(SceneUtilNifBound, a_node_the_optimizer_keeps_is_read_live)
    {
        osg::ref_ptr<osg::Group> model = modelWithShapesApart();
        osg::ref_ptr<osg::MatrixTransform> bone
            = moved(osg::Matrix::translate(0, 0, 200), mesh(osg::BoundingSpheref(osg::Vec3f(), 6.f)));
        bone->setDataVariance(osg::Object::DYNAMIC);
        model->addChild(bone);
        NifBoundRecording recording(*model);
        // As the scene manager's callback, the optimizer leaves dynamic (animated) nodes alone
        struct KeepDynamic : SceneUtil::Optimizer::IsOperationPermissibleForObjectCallback
        {
            bool isOperationPermissibleForObjectImplementation(
                const SceneUtil::Optimizer* optimizer, const osg::Node* node, unsigned int option) const override
            {
                return node->getDataVariance() != osg::Object::DYNAMIC
                    && optimizer->isOperationPermissibleForObjectImplementation(node, option);
            }
        };
        SceneUtil::Optimizer optimizer;
        optimizer.setIsOperationPermissibleForObjectCallback(new KeepDynamic);
        optimizer.optimize(model,
            SceneUtil::Optimizer::FLATTEN_STATIC_TRANSFORMS | SceneUtil::Optimizer::REMOVE_REDUNDANT_NODES
                | SceneUtil::Optimizer::MERGE_GEOMETRY);
        recording.store(*model);

        // The bone moves (an animation), and the bound with it
        bone->setMatrix(osg::Matrix::translate(0, 0, -200));
        const osg::BoundingSpheref expected
            = mergeNifBound(nifWorldBound(*modelWithShapesApart()), osg::BoundingSpheref(osg::Vec3f(0, 0, -200), 6.f));
        expectSphere(nifWorldBound(*model), expected.center(), expected.radius());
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

    TEST(SceneUtilNifBound, a_skin_whose_root_is_not_found_stays_where_it_is_drawn)
    {
        // No root name: the renderer cancels the transforms up to the shape, so the shape's z=100 is not added again
        osg::ref_ptr<Skeleton> skeleton(new Skeleton);
        osg::ref_ptr<osg::MatrixTransform> bone(new osg::MatrixTransform(osg::Matrix::translate(0, 0, 50)));
        bone->setName("bone");
        skeleton->addChild(bone);
        osg::ref_ptr<osg::MatrixTransform> shape(new osg::MatrixTransform(osg::Matrix::translate(0, 0, 100)));
        skeleton->addChild(shape);
        osg::ref_ptr<RigGeometry> rig(new RigGeometry);
        std::vector<RigGeometry::BoneInfo> bones(1);
        bones[0].mName = "bone";
        bones[0].mBoundSphere = osg::BoundingSpheref(osg::Vec3f(0, 0, 0), 2.f);
        rig->setBoneInfo(std::move(bones));
        shape->addChild(rig);

        expectSphere(nifWorldBound(*skeleton), osg::Vec3f(0, 0, 50), 2.f);
    }
}

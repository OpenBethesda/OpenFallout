#include "../nif/node.hpp"
#include "../nif/sequence.hpp"

#include <components/misc/osguservalues.hpp>
#include <components/nif/extra.hpp>
#include <components/nif/node.hpp>
#include <components/nif/particle.hpp>
#include <components/nif/property.hpp>
#include <components/nif/texture.hpp>
#include <components/nifosg/nifloader.hpp>
#include <components/resource/bgsmfilemanager.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/sceneutil/gldialect.hpp>
#include <components/sceneutil/keyframe.hpp>
#include <components/sceneutil/nifbound.hpp>
#include <components/sceneutil/serialize.hpp>
#include <components/sceneutil/userdata.hpp>
#include <components/vfs/manager.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <osg/AlphaFunc>
#include <osg/Geometry>
#include <osg/Texture2D>
#include <osgDB/Registry>

#include <array>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace
{
    using namespace testing;
    using namespace NifOsg;
    using namespace Nif::Testing;

    constexpr VFS::Path::NormalizedView testNif("test.nif");

    // The scene as osgt text, compared line by line without the indentation; the braces still give the nesting. OSG
    // indents only when the stream manipulator it gets is its own copy of std::endl. Built as separate libc++
    // libraries (stock OSG 3.6.5 on macOS), every library has a private copy, so that check fails and nothing is
    // indented; OpenMW's OSG build writes line ends explicitly and indents.
    std::string withoutIndentation(std::string_view text)
    {
        std::istringstream stream{ std::string(text) };
        std::string result;
        for (std::string line; std::getline(stream, line);)
        {
            if (line.starts_with('#'))
                continue;
            line.erase(line.find_last_not_of(" \t\n\r\f\v") + 1);
            line.erase(0, line.find_first_not_of(" \t"));
            result += line;
            result += '\n';
        }
        return result;
    }

    struct BaseNifOsgLoaderTest
    {
        VFS::Manager mVfs;
        Resource::ImageManager mImageManager{ &mVfs, 0 };
        Resource::BgsmFileManager mMaterialManager{ &mVfs, 0 };
        const osgDB::ReaderWriter* mReaderWriter = osgDB::Registry::instance()->getReaderWriterForExtension("osgt");
        osg::ref_ptr<osgDB::Options> mOptions = new osgDB::Options;

        BaseNifOsgLoaderTest()
        {
            SceneUtil::registerSerializers();

            if (mReaderWriter == nullptr)
                throw std::runtime_error("osgt reader writer is not found");

            mOptions->setPluginStringData("fileType", "Ascii");
            mOptions->setPluginStringData("WriteImageHint", "UseExternal");
        }

        std::string serialize(const osg::Node& node) const
        {
            std::stringstream stream;
            mReaderWriter->writeNode(node, stream, mOptions);
            return withoutIndentation(stream.str());
        }
    };

    struct NifOsgLoaderTest : Test, BaseNifOsgLoaderTest
    {
    };

    TEST_F(NifOsgLoaderTest, shouldLoadFileWithDefaultNode)
    {
        Nif::NiAVObject node;
        init(node);
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&node);
        auto result = Loader::load(file, &mImageManager, &mMaterialManager);
        EXPECT_EQ(serialize(*result), withoutIndentation(R"(
osg::Group {
  UniqueID 1
  DataVariance STATIC
  UserDataContainer TRUE {
    osg::DefaultUserDataContainer {
      UniqueID 2
      UDC_UserObjects 1 {
        osg::StringValueObject {
          UniqueID 3
          Name "fileHash"
        }
      }
    }
  }
  Children 1 {
    osg::Group {
      UniqueID 4
      DataVariance STATIC
      UserDataContainer TRUE {
        osg::DefaultUserDataContainer {
          UniqueID 5
          UDC_UserObjects 1 {
            osg::UIntValueObject {
              UniqueID 6
              Name "recordIndex"
              Value 4294967295
            }
          }
        }
      }
    }
  }
}
)"));
    }

    // The hair, eyes and hats of the characters of the games are not skinned: the file names the bone they are put on
    TEST_F(NifOsgLoaderTest, keepsTheNameOfTheNodeThatAModelAsksToBeAttachedTo)
    {
        Nif::NiStringExtraData extra;
        init(extra);
        extra.mName = "Prn";
        extra.mData = "Bip01 Head";
        extra.mRecordType = Nif::RC_NiStringExtraData;
        Nif::NiNode node;
        init(node);
        node.mExtra = Nif::ExtraPtr(&extra);
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&node);

        const osg::ref_ptr<osg::Node> result = Loader::load(file, &mImageManager, &mMaterialManager);

        const osg::Group* root = result->asGroup();
        ASSERT_NE(root, nullptr);
        ASSERT_EQ(root->getNumChildren(), 1u);
        std::string attachTo;
        EXPECT_TRUE(root->getChild(0)->getUserValue(Misc::OsgUserValues::sAttachTo, attachTo));
        EXPECT_EQ(attachTo, "Bip01 Head");
    }

    // The turn of that node is folded into the meshes when the model is optimized: a part is put on its bone by it
    TEST_F(NifOsgLoaderTest, keepsTheTurnOfTheNodeThatAModelAsksToBeAttachedTo)
    {
        Nif::NiStringExtraData extra;
        init(extra);
        extra.mName = "Prn";
        extra.mData = "Bip01 Head";
        extra.mRecordType = Nif::RC_NiStringExtraData;
        Nif::NiNode node;
        init(node);
        node.mExtra = Nif::ExtraPtr(&extra);
        // A quarter of a turn about z, as a file writes it (acting on column vectors): x goes to y
        node.mTransform.mRotation.mValues[0][0] = 0.f;
        node.mTransform.mRotation.mValues[0][1] = -1.f;
        node.mTransform.mRotation.mValues[1][0] = 1.f;
        node.mTransform.mRotation.mValues[1][1] = 0.f;
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&node);

        const osg::ref_ptr<osg::Node> result = Loader::load(file, &mImageManager, &mMaterialManager);

        const osg::Group* root = result->asGroup();
        ASSERT_NE(root, nullptr);
        ASSERT_EQ(root->getNumChildren(), 1u);
        osg::Quat turn;
        ASSERT_TRUE(root->getChild(0)->getUserValue(Misc::OsgUserValues::sAttachRotation, turn));
        const osg::Vec3d moved = turn * osg::Vec3d(1.0, 0.0, 0.0);
        EXPECT_NEAR(moved.x(), 0.0, 1e-5);
        EXPECT_NEAR(moved.y(), 1.0, 1e-5);
        EXPECT_NEAR(moved.z(), 0.0, 1e-5);
    }

    // The female hair files turn their root and their shapes by the same half turn: the two cancel, and the part is
    // put on its bone by what is left
    struct AttachedShapeFile
    {
        AttachedShapeFile(float rootTurn, float shapeTurn)
        {
            mData.mRecordType = Nif::RC_NiTriShapeData;
            mData.mVertices = { osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0) };
            mData.mNumTriangles = 1;
            mData.mTriangles = { 0, 1, 2 };
            Nif::Testing::init(mShape);
            mShape.mRecordType = Nif::RC_BSSegmentedTriShape;
            mShape.mData = Nif::NiGeometryDataPtr(&mData);
            mShape.mShaderProperty = Nif::BSShaderPropertyPtr(nullptr);
            mShape.mAlphaProperty = Nif::NiAlphaPropertyPtr(nullptr);
            turnAboutZ(mShape, shapeTurn);
            Nif::Testing::init(mExtra);
            mExtra.mName = "Prn";
            mExtra.mData = "Bip01 Head";
            mExtra.mRecordType = Nif::RC_NiStringExtraData;
            Nif::Testing::init(mRoot);
            mRoot.mExtra = Nif::ExtraPtr(&mExtra);
            mRoot.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mShape) };
            turnAboutZ(mRoot, rootTurn);
        }

        // By a number of quarter turns about z, as a file writes it (acting on column vectors): x goes to y for one
        static void turnAboutZ(Nif::NiAVObject& object, float quarterTurns)
        {
            object.mTransform.mRotation.mValues[0][0] = 0.f;
            object.mTransform.mRotation.mValues[0][1] = -quarterTurns;
            object.mTransform.mRotation.mValues[1][0] = quarterTurns;
            object.mTransform.mRotation.mValues[1][1] = 0.f;
        }

        Nif::NiTriShapeData mData;
        Nif::BSSegmentedTriShape mShape;
        Nif::NiStringExtraData mExtra;
        Nif::NiNode mRoot;
    };

    TEST_F(NifOsgLoaderTest, keepsTheTurnOfTheShapeUnderTheNodeThatAModelAsksToBeAttachedToAsWell)
    {
        // A quarter turn of the root and the same one of the shape: a half turn, x goes to -x
        AttachedShapeFile same(1.f, 1.f);
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&same.mRoot);

        const osg::ref_ptr<osg::Node> result = Loader::load(file, &mImageManager, &mMaterialManager);

        const osg::Group* root = result->asGroup();
        ASSERT_NE(root, nullptr);
        ASSERT_EQ(root->getNumChildren(), 1u);
        osg::Quat turn;
        ASSERT_TRUE(root->getChild(0)->getUserValue(Misc::OsgUserValues::sAttachRotation, turn));
        const osg::Vec3d moved = turn * osg::Vec3d(1.0, 0.0, 0.0);
        EXPECT_NEAR(moved.x(), -1.0, 1e-5);
        EXPECT_NEAR(moved.y(), 0.0, 1e-5);
        EXPECT_NEAR(moved.z(), 0.0, 1e-5);
    }

    TEST_F(NifOsgLoaderTest, keepsNoTurnWhenTheRootAndTheShapeOfAModelTurnOppositeWays)
    {
        // The two cancel: the vertices are used as they are stored
        AttachedShapeFile opposite(1.f, -1.f);
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&opposite.mRoot);

        const osg::ref_ptr<osg::Node> result = Loader::load(file, &mImageManager, &mMaterialManager);

        const osg::Group* root = result->asGroup();
        ASSERT_NE(root, nullptr);
        ASSERT_EQ(root->getNumChildren(), 1u);
        osg::Quat turn;
        ASSERT_TRUE(root->getChild(0)->getUserValue(Misc::OsgUserValues::sAttachRotation, turn));
        const osg::Vec3d moved = turn * osg::Vec3d(1.0, 0.0, 0.0);
        EXPECT_NEAR(moved.x(), 1.0, 1e-5);
        EXPECT_NEAR(moved.y(), 0.0, 1e-5);
        EXPECT_NEAR(moved.z(), 0.0, 1e-5);
    }

    TEST_F(NifOsgLoaderTest, doesNotNameANodeToAttachToForOtherExtraData)
    {
        Nif::NiStringExtraData extra;
        init(extra);
        extra.mName = "UPB";
        extra.mData = "BSBoneLOD#Bone#0#";
        extra.mRecordType = Nif::RC_NiStringExtraData;
        Nif::NiNode node;
        init(node);
        node.mExtra = Nif::ExtraPtr(&extra);
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&node);

        const osg::ref_ptr<osg::Node> result = Loader::load(file, &mImageManager, &mMaterialManager);

        const osg::Group* root = result->asGroup();
        ASSERT_NE(root, nullptr);
        ASSERT_EQ(root->getNumChildren(), 1u);
        std::string attachTo;
        EXPECT_FALSE(root->getChild(0)->getUserValue(Misc::OsgUserValues::sAttachTo, attachTo));
    }

    // A particle system adds the sphere of its data to the model's bound (0xC1AF60), unless a bound-update modifier
    // makes it the live particles' (0xC2DF20), of which this engine has none: radius 0, skipped
    struct ParticleFile
    {
        explicit ParticleFile(bool boundUpdate)
        {
            mData.mRecordType = Nif::RC_NiPSysData;
            mData.mBoundingSphere = osg::BoundingSpheref(osg::Vec3f(1.f, 2.f, 3.f), 5.f);
            Nif::Testing::init(static_cast<Nif::NiGeometry&>(mSystem));
            mSystem.mRecordType = Nif::RC_NiParticleSystem;
            mSystem.mData = Nif::NiGeometryDataPtr(&mData);
            mSystem.mShaderProperty = Nif::BSShaderPropertyPtr(nullptr);
            mSystem.mAlphaProperty = Nif::NiAlphaPropertyPtr(nullptr);
            mModifier.mRecordType = Nif::RC_NiPSysBoundUpdateModifier;
            if (boundUpdate)
                mSystem.mModifiers = Nif::NiPSysModifierList{ Nif::NiPSysModifierPtr(&mModifier) };
            Nif::Testing::init(mRoot);
            mRoot.mTransform.mTranslation = osg::Vec3f(10.f, 0.f, 0.f);
            mRoot.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mSystem) };
        }

        Nif::NiPSysData mData;
        Nif::NiParticleSystem mSystem;
        Nif::NiPSysBoundUpdateModifier mModifier;
        Nif::NiNode mRoot;
    };

    TEST_F(NifOsgLoaderTest, aParticleSystemAddsTheSphereOfItsDataToTheBound)
    {
        ParticleFile particles(false);
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&particles.mRoot);

        const osg::ref_ptr<osg::Node> result = Loader::load(file, &mImageManager, &mMaterialManager);

        const osg::BoundingSpheref bound = SceneUtil::nifWorldBound(*result);
        ASSERT_TRUE(bound.valid());
        EXPECT_NEAR(bound.center().x(), 11.f, 1e-5f);
        EXPECT_NEAR(bound.center().y(), 2.f, 1e-5f);
        EXPECT_NEAR(bound.center().z(), 3.f, 1e-5f);
        EXPECT_FLOAT_EQ(bound.radius(), 5.f);
    }

    TEST_F(NifOsgLoaderTest, aParticleSystemWithABoundUpdateModifierAddsNothingWithoutParticles)
    {
        ParticleFile particles(true);
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&particles.mRoot);

        const osg::ref_ptr<osg::Node> result = Loader::load(file, &mImageManager, &mMaterialManager);

        EXPECT_EQ(SceneUtil::nifWorldBound(*result).radius(), 0.f);
    }

    // The shape of the blocks of distant objects of the games: a triangle shape with a list of segments
    TEST_F(NifOsgLoaderTest, drawsTheTrianglesOfASegmentedTriShape)
    {
        Nif::NiTriShapeData data;
        data.mRecordType = Nif::RC_NiTriShapeData;
        data.mVertices = { osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0) };
        data.mNumTriangles = 1;
        data.mTriangles = { 0, 1, 2 };
        Nif::BSSegmentedTriShape shape;
        init(shape);
        shape.mRecordType = Nif::RC_BSSegmentedTriShape;
        shape.mData = Nif::NiGeometryDataPtr(&data);
        shape.mShaderProperty = Nif::BSShaderPropertyPtr(nullptr);
        shape.mAlphaProperty = Nif::NiAlphaPropertyPtr(nullptr);

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&shape);
        const osg::ref_ptr<osg::Node> result = Loader::load(file, &mImageManager, &mMaterialManager);

        struct FindGeometry : osg::NodeVisitor
        {
            FindGeometry()
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
            {
            }
            void apply(osg::Geometry& geometry) override { mGeometry = &geometry; }
            const osg::Geometry* mGeometry = nullptr;
        } find;
        result->accept(find);
        ASSERT_NE(find.mGeometry, nullptr);
        ASSERT_EQ(find.mGeometry->getNumPrimitiveSets(), 1u);
        EXPECT_EQ(find.mGeometry->getPrimitiveSet(0)->getNumIndices(), 3u);
    }

    // The trees of a block of distant objects are pictures with see-through parts in the atlas, and the file asks for
    // no alpha test: the flag of the shader says what the games test
    struct LodShape
    {
        Nif::NiTriShapeData mData;
        Nif::BSSegmentedTriShape mShape;
        Nif::BSShaderPPLightingProperty mProperty;

        explicit LodShape(std::uint32_t flags2)
        {
            mData.mRecordType = Nif::RC_NiTriShapeData;
            mData.mVertices = { osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0) };
            mData.mNumTriangles = 1;
            mData.mTriangles = { 0, 1, 2 };
            init(mShape);
            mShape.mRecordType = Nif::RC_BSSegmentedTriShape;
            mShape.mData = Nif::NiGeometryDataPtr(&mData);
            // A file of these games lists the shader property with the properties of the shape
            mShape.mProperties.push_back(Nif::RecordPtrT<Nif::NiProperty>(&mProperty));
            mShape.mShaderProperty = Nif::BSShaderPropertyPtr(nullptr);
            mShape.mAlphaProperty = Nif::NiAlphaPropertyPtr(nullptr);
            mProperty.mRecordType = Nif::RC_BSShaderPPLightingProperty;
            mProperty.mTextureSet = nullptr;
            mProperty.mController = nullptr;
            mProperty.mType = static_cast<std::uint32_t>(Nif::BSShaderType::ShaderType_Default);
            mProperty.mShaderFlags2 = flags2;
        }
    };

    const osg::AlphaFunc* alphaTestOf(const osg::Node& root)
    {
        // Whichever node of the shape holds the state
        struct FindAlphaFunc : osg::NodeVisitor
        {
            FindAlphaFunc()
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
            {
            }
            void apply(osg::Node& node) override
            {
                if (mFound == nullptr && node.getStateSet() != nullptr)
                    mFound = dynamic_cast<const osg::AlphaFunc*>(
                        node.getStateSet()->getAttribute(osg::StateAttribute::ALPHAFUNC));
                traverse(node);
            }
            const osg::AlphaFunc* mFound = nullptr;
        } find;
        const_cast<osg::Node&>(root).accept(find);
        return find.mFound;
    }

    TEST_F(NifOsgLoaderTest, testsTheAlphaOfTheShapeOfABlockOfDistantObjects)
    {
        LodShape lod(Nif::BSSFlag2_LODBuilding | Nif::BSSFlag2_DepthWrite);
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&lod.mShape);

        const osg::ref_ptr<osg::Node> result = Loader::load(file, &mImageManager, &mMaterialManager);

        const osg::AlphaFunc* test = alphaTestOf(*result);
        ASSERT_NE(test, nullptr);
        EXPECT_EQ(test->getFunction(), osg::AlphaFunc::GREATER);
        EXPECT_NEAR(test->getReferenceValue(), 0.5f, 0.01f);
    }

    // A shape of a block that lists an alpha property that tests nothing keeps what the flag of its shader asks
    TEST_F(NifOsgLoaderTest, keepsTheAlphaTestOfABlockOfDistantObjectsWhenAnAlphaPropertyTestsNothing)
    {
        LodShape lod(Nif::BSSFlag2_LODBuilding | Nif::BSSFlag2_DepthWrite);
        Nif::NiAlphaProperty alpha;
        alpha.mRecordType = Nif::RC_NiAlphaProperty;
        alpha.mController = nullptr;
        alpha.mFlags = 0;
        alpha.mThreshold = 0;
        lod.mShape.mProperties.push_back(Nif::RecordPtrT<Nif::NiProperty>(&alpha));
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&lod.mShape);

        const osg::ref_ptr<osg::Node> result = Loader::load(file, &mImageManager, &mMaterialManager);

        const osg::AlphaFunc* test = alphaTestOf(*result);
        ASSERT_NE(test, nullptr);
        EXPECT_EQ(test->getFunction(), osg::AlphaFunc::GREATER);
        EXPECT_NEAR(test->getReferenceValue(), 0.5f, 0.01f);
    }

    TEST_F(NifOsgLoaderTest, testsNoAlphaOfAShapeThatIsNotABlockOfDistantObjects)
    {
        LodShape other(Nif::BSSFlag2_DepthWrite);
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&other.mShape);

        const osg::ref_ptr<osg::Node> result = Loader::load(file, &mImageManager, &mMaterialManager);

        EXPECT_EQ(alphaTestOf(*result), nullptr);
    }

    const osg::Image* firstTextureImageOf(const osg::Node& root)
    {
        struct FindImage : osg::NodeVisitor
        {
            FindImage()
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
            {
            }
            void apply(osg::Node& node) override
            {
                if (mFound == nullptr && node.getStateSet() != nullptr)
                    if (const osg::Texture2D* texture = dynamic_cast<const osg::Texture2D*>(
                            node.getStateSet()->getTextureAttribute(0, osg::StateAttribute::TEXTURE)))
                        mFound = texture->getImage();
                traverse(node);
            }
            const osg::Image* mFound = nullptr;
        } find;
        const_cast<osg::Node&>(root).accept(find);
        return find.mFound;
    }

    // A picture kept inside a model file reaches the graphics card in a layout the build's graphics library takes, as
    // the pictures of the image manager do: OpenGL ES (the Metal build) uploads no BGR pixels, so there they are RGB
    TEST_F(NifOsgLoaderTest, givesThePixelsInsideAModelALayoutTheGraphicsLibraryTakes)
    {
        Nif::NiPixelData pixels;
        pixels.mRecordType = Nif::RC_NiPixelData;
        pixels.mPixelFormat.mFormat = Nif::NiPixelFormat::Format::BGR;
        pixels.mMipmaps = { { 2, 1, 0 } };
        pixels.mData = { 30, 20, 10, 60, 50, 40 };
        Nif::NiSourceTexture source;
        init(source);
        source.mRecordType = Nif::RC_NiSourceTexture;
        source.mExternal = 0;
        source.mData = Nif::NiPixelDataPtr(&pixels);
        Nif::NiTexturingProperty property;
        init(property);
        property.mRecordType = Nif::RC_NiTexturingProperty;
        Nif::NiTexturingProperty::Texture base{};
        base.mEnabled = true;
        base.mSourceTexture = Nif::NiSourceTexturePtr(&source);
        base.mClamp = 3;
        property.mTextures.push_back(base);
        Nif::NiAVObject node;
        init(node);
        node.mProperties.push_back(Nif::RecordPtrT<Nif::NiProperty>(&property));
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&node);

        const osg::ref_ptr<osg::Node> result = Loader::load(file, &mImageManager, &mMaterialManager);

        const osg::Image* image = firstTextureImageOf(*result);
        ASSERT_NE(image, nullptr);
        ASSERT_EQ(image->s(), 2);
        const std::vector<unsigned char> uploaded(image->data(), image->data() + 6);
        if constexpr (SceneUtil::GLDialect::sUploadsBGR)
        {
            EXPECT_EQ(image->getPixelFormat(), static_cast<GLenum>(GL_BGR));
            EXPECT_EQ(uploaded, (std::vector<unsigned char>{ 30, 20, 10, 60, 50, 40 }));
        }
        else
        {
            EXPECT_EQ(image->getPixelFormat(), static_cast<GLenum>(GL_RGB));
            EXPECT_EQ(image->getInternalTextureFormat(), static_cast<GLint>(GL_RGB));
            EXPECT_EQ(uploaded, (std::vector<unsigned char>{ 10, 20, 30, 40, 50, 60 }));
        }
    }

    // A model file's mipmaps are drawn and converted with the sizes that follow from the first level's: a chain whose
    // levels at those sizes do not fit in the file's pixel data is not used, so nothing reads or writes past it
    TEST_F(NifOsgLoaderTest, dropsMipmapsThatDoNotFitThePixelsOfTheModel)
    {
        Nif::NiPixelData pixels;
        pixels.mRecordType = Nif::RC_NiPixelData;
        pixels.mPixelFormat.mFormat = Nif::NiPixelFormat::Format::BGR;
        // The second level says 1x1 at byte 48 and fits; at the 2x2 that follows from 4x4 it would reach byte 60
        pixels.mMipmaps = { { 4, 4, 0 }, { 1, 1, 48 } };
        pixels.mData.assign(51, 7);
        Nif::NiSourceTexture source;
        init(source);
        source.mRecordType = Nif::RC_NiSourceTexture;
        source.mExternal = 0;
        source.mData = Nif::NiPixelDataPtr(&pixels);
        Nif::NiTexturingProperty property;
        init(property);
        property.mRecordType = Nif::RC_NiTexturingProperty;
        Nif::NiTexturingProperty::Texture base{};
        base.mEnabled = true;
        base.mSourceTexture = Nif::NiSourceTexturePtr(&source);
        base.mClamp = 3;
        property.mTextures.push_back(base);
        Nif::NiAVObject node;
        init(node);
        node.mProperties.push_back(Nif::RecordPtrT<Nif::NiProperty>(&property));
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&node);

        const osg::ref_ptr<osg::Node> result = Loader::load(file, &mImageManager, &mMaterialManager);

        const osg::Image* image = firstTextureImageOf(*result);
        ASSERT_NE(image, nullptr);
        EXPECT_EQ(image->s(), 4);
        EXPECT_EQ(image->t(), 4);
        EXPECT_EQ(image->getNumMipmapLevels(), 1u);
    }

    // A chain has no more levels than the first level's size gives: a side of 2^n gives n + 1. A longer one is not
    // used, however small its levels (past the 32nd level a size would be shifted by more than an int has bits).
    TEST_F(NifOsgLoaderTest, dropsAChainOfMoreLevelsThanTheFirstLevelsSizeGives)
    {
        const auto load = [&](std::vector<Nif::NiPixelData::Mipmap> mipmaps, std::size_t dataSize) {
            Nif::NiPixelData pixels;
            pixels.mRecordType = Nif::RC_NiPixelData;
            pixels.mPixelFormat.mFormat = Nif::NiPixelFormat::Format::RGB;
            pixels.mMipmaps = std::move(mipmaps);
            pixels.mData.assign(dataSize, 7);
            Nif::NiSourceTexture source;
            init(source);
            source.mRecordType = Nif::RC_NiSourceTexture;
            source.mExternal = 0;
            source.mData = Nif::NiPixelDataPtr(&pixels);
            Nif::NiTexturingProperty property;
            init(property);
            property.mRecordType = Nif::RC_NiTexturingProperty;
            Nif::NiTexturingProperty::Texture base{};
            base.mEnabled = true;
            base.mSourceTexture = Nif::NiSourceTexturePtr(&source);
            base.mClamp = 3;
            property.mTextures.push_back(base);
            Nif::NiAVObject node;
            init(node);
            node.mProperties.push_back(Nif::RecordPtrT<Nif::NiProperty>(&property));
            Nif::NIFFile file(testNif);
            file.mRoots.push_back(&node);
            const osg::ref_ptr<osg::Node> result = Loader::load(file, &mImageManager, &mMaterialManager);
            return osg::ref_ptr<const osg::Image>(firstTextureImageOf(*result));
        };

        // 1 x 1 pixel of three bytes, 33 levels at offset 0
        const osg::ref_ptr<const osg::Image> tooMany
            = load(std::vector<Nif::NiPixelData::Mipmap>(33, Nif::NiPixelData::Mipmap{ 1, 1, 0 }), 3);
        ASSERT_NE(tooMany, nullptr);
        EXPECT_EQ(tooMany->s(), 1);
        EXPECT_EQ(tooMany->getNumMipmapLevels(), 1u);

        // 4 x 1 pixels: 4, 2 and 1 wide, the whole chain
        const osg::ref_ptr<const osg::Image> whole = load({ { 4, 1, 0 }, { 2, 1, 12 }, { 1, 1, 18 } }, 21);
        ASSERT_NE(whole, nullptr);
        EXPECT_EQ(whole->getNumMipmapLevels(), 3u);
    }

    // A first level whose size does not fit the pixel data is no picture at all. 32768 x 32768 pixels of four bytes are
    // 2^32 bytes, a size that wraps to 0 in 32 bits
    TEST_F(NifOsgLoaderTest, usesNoPictureWhoseFirstLevelDoesNotFitThePixelsOfTheModel)
    {
        Nif::NiPixelData pixels;
        pixels.mRecordType = Nif::RC_NiPixelData;
        pixels.mPixelFormat.mFormat = Nif::NiPixelFormat::Format::BGRA;
        pixels.mMipmaps = { { 32768, 32768, 0 } };
        pixels.mData.assign(16, 7);
        Nif::NiSourceTexture source;
        init(source);
        source.mRecordType = Nif::RC_NiSourceTexture;
        source.mExternal = 0;
        source.mData = Nif::NiPixelDataPtr(&pixels);
        Nif::NiTexturingProperty property;
        init(property);
        property.mRecordType = Nif::RC_NiTexturingProperty;
        Nif::NiTexturingProperty::Texture base{};
        base.mEnabled = true;
        base.mSourceTexture = Nif::NiSourceTexturePtr(&source);
        base.mClamp = 3;
        property.mTextures.push_back(base);
        Nif::NiAVObject node;
        init(node);
        node.mProperties.push_back(Nif::RecordPtrT<Nif::NiProperty>(&property));
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&node);

        const osg::ref_ptr<osg::Node> result = Loader::load(file, &mImageManager, &mMaterialManager);

        EXPECT_EQ(firstTextureImageOf(*result), nullptr);
    }

    std::string formatOsgNodeForBSShaderProperty(std::string_view shaderPrefix)
    {
        std::ostringstream oss;
        oss << R"(
osg::Group {
  UniqueID 1
  DataVariance STATIC
  UserDataContainer TRUE {
    osg::DefaultUserDataContainer {
      UniqueID 2
      UDC_UserObjects 1 {
        osg::StringValueObject {
          UniqueID 3
          Name "fileHash"
        }
      }
    }
  }
  Children 1 {
    osg::Group {
      UniqueID 4
      DataVariance STATIC
      UserDataContainer TRUE {
        osg::DefaultUserDataContainer {
          UniqueID 5
          UDC_UserObjects 2 {
            osg::UIntValueObject {
              UniqueID 6
              Name "recordIndex"
              Value 4294967295
            }
            osg::StringValueObject {
              UniqueID 7
              Name "shaderPrefix"
              Value ")"
            << shaderPrefix << R"("
            }
          }
        }
      }
      StateSet TRUE {
        osg::StateSet {
          UniqueID 8
        }
      }
    }
  }
}
)";
        return oss.str();
    }

    std::string formatOsgNodeForBSLightingShaderProperty(std::string_view shaderPrefix)
    {
        std::ostringstream oss;
        oss << R"(
osg::Group {
  UniqueID 1
  DataVariance STATIC
  UserDataContainer TRUE {
    osg::DefaultUserDataContainer {
      UniqueID 2
      UDC_UserObjects 1 {
        osg::StringValueObject {
          UniqueID 3
          Name "fileHash"
        }
      }
    }
  }
  Children 1 {
    osg::Group {
      UniqueID 4
      DataVariance STATIC
      UserDataContainer TRUE {
        osg::DefaultUserDataContainer {
          UniqueID 5
          UDC_UserObjects 2 {
            osg::UIntValueObject {
              UniqueID 6
              Name "recordIndex"
              Value 4294967295
            }
            osg::StringValueObject {
              UniqueID 7
              Name "shaderPrefix"
              Value ")"
            << shaderPrefix << R"("
            }
          }
        }
      }
      StateSet TRUE {
        osg::StateSet {
          UniqueID 8
          ModeList 1 {
            GL_DEPTH_TEST ON
          }
          AttributeList 1 {
            osg::Depth {
              UniqueID 9
              Function LEQUAL
            }
            Value OFF
          }
        }
      }
    }
  }
}
)";
        return oss.str();
    }

    struct ShaderPrefixParams
    {
        unsigned int mShaderType;
        std::string_view mExpectedShaderPrefix;
    };

    struct NifOsgLoaderBSShaderPrefixTest : TestWithParam<ShaderPrefixParams>, BaseNifOsgLoaderTest
    {
        static constexpr std::array sParams = {
            ShaderPrefixParams{ static_cast<unsigned int>(Nif::BSShaderType::ShaderType_Default), "bs/default" },
            ShaderPrefixParams{ static_cast<unsigned int>(Nif::BSShaderType::ShaderType_NoLighting), "bs/nolighting" },
            ShaderPrefixParams{ static_cast<unsigned int>(Nif::BSShaderType::ShaderType_Tile), "bs/default" },
            ShaderPrefixParams{ std::numeric_limits<unsigned int>::max(), "bs/default" },
        };
    };

    TEST_P(NifOsgLoaderBSShaderPrefixTest, shouldAddShaderPrefix)
    {
        Nif::NiAVObject node;
        init(node);
        Nif::BSShaderPPLightingProperty property;
        property.mRecordType = Nif::RC_BSShaderPPLightingProperty;
        property.mTextureSet = nullptr;
        property.mController = nullptr;
        property.mType = GetParam().mShaderType;
        node.mProperties.push_back(Nif::RecordPtrT<Nif::NiProperty>(&property));
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&node);
        auto result = Loader::load(file, &mImageManager, &mMaterialManager);
        EXPECT_EQ(
            serialize(*result), withoutIndentation(formatOsgNodeForBSShaderProperty(GetParam().mExpectedShaderPrefix)));
    }

    INSTANTIATE_TEST_SUITE_P(Params, NifOsgLoaderBSShaderPrefixTest, ValuesIn(NifOsgLoaderBSShaderPrefixTest::sParams));

    struct NifOsgLoaderBSLightingShaderPrefixTest : TestWithParam<ShaderPrefixParams>, BaseNifOsgLoaderTest
    {
        static constexpr std::array sParams = {
            ShaderPrefixParams{
                static_cast<unsigned int>(Nif::BSLightingShaderType::ShaderType_Default), "bs/default" },
            ShaderPrefixParams{ static_cast<unsigned int>(Nif::BSLightingShaderType::ShaderType_Cloud), "bs/default" },
            ShaderPrefixParams{ std::numeric_limits<unsigned int>::max(), "bs/default" },
        };
    };

    TEST_P(NifOsgLoaderBSLightingShaderPrefixTest, shouldAddShaderPrefix)
    {
        Nif::NiAVObject node;
        init(node);
        Nif::BSLightingShaderProperty property;
        property.mRecordType = Nif::RC_BSLightingShaderProperty;
        property.mTextureSet = nullptr;
        property.mController = nullptr;
        property.mType = GetParam().mShaderType;
        property.mShaderFlags1 |= Nif::BSShaderFlags1::BSSFlag1_DepthTest;
        property.mShaderFlags2 |= Nif::BSShaderFlags2::BSSFlag2_DepthWrite;
        node.mProperties.push_back(Nif::RecordPtrT<Nif::NiProperty>(&property));
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&node);
        auto result = Loader::load(file, &mImageManager, &mMaterialManager);
        EXPECT_EQ(serialize(*result),
            withoutIndentation(formatOsgNodeForBSLightingShaderProperty(GetParam().mExpectedShaderPrefix)));
    }

    INSTANTIATE_TEST_SUITE_P(
        Params, NifOsgLoaderBSLightingShaderPrefixTest, ValuesIn(NifOsgLoaderBSLightingShaderPrefixTest::sParams));
    // A door or a switch holds its animations in the file and a script plays them by name (Open, Close).
    struct NifOsgLoaderEmbeddedSequencesTest : Test, BaseNifOsgLoaderTest
    {
        Nif::NiNode mRoot;
        Nif::NiNode mGear;
        Nif::NiControllerManager mManager;
        Nif::NiKeyframeController mGearController;
        Nif::NIFFile mFile{ testNif };

        NifOsgLoaderEmbeddedSequencesTest()
        {
            init(mRoot);
            mRoot.mRecordType = Nif::RC_NiNode;
            mRoot.mName = "Door";
            init(mGear);
            mGear.mRecordType = Nif::RC_NiNode;
            mGear.mName = "Gear";
            mRoot.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mGear) };
            mGear.mParents.push_back(&mRoot);

            init(mManager);
            mManager.mRecordType = Nif::RC_NiControllerManager;
            mManager.mCumulative = false;
            mManager.mObjectPalette = Nif::NiDefaultAVObjectPalettePtr(nullptr);
            mRoot.mController = Nif::NiTimeControllerPtr(&mManager);

            init(mGearController);
            mGearController.mRecordType = Nif::RC_NiKeyframeController;
            mGearController.mManagerControlled = true;
            mGearController.mData = Nif::NiKeyframeDataPtr(nullptr);
            mGearController.mInterpolator = Nif::NiInterpolatorPtr(nullptr);
            mGear.mController = Nif::NiTimeControllerPtr(&mGearController);

            mFile.mRoots.push_back(&mRoot);
        }

        void addSequenceToManager(const std::string& name, float stop)
        {
            auto& sequence
                = Nif::Testing::addSequence(mFile, name, 0.f, stop, Nif::NiTimeController::ExtrapolationMode::Constant,
                    { { "Gear", { { 0.f, osg::Vec3f(0, 0, 0) }, { stop, osg::Vec3f(0, 0, 10) } } } });
            mManager.mSequences.push_back(Nif::RecordPtrT<Nif::NiControllerSequence>(&sequence));
        }

        const SceneUtil::EmbeddedSequences* sequencesOf(osg::Node& root)
        {
            return SceneUtil::findUserData<SceneUtil::EmbeddedSequences>(root);
        }

        static const osg::Node* find(const osg::Node& node, const std::string& name)
        {
            if (node.getName() == name)
                return &node;
            if (const osg::Group* group = node.asGroup())
                for (unsigned int i = 0; i < group->getNumChildren(); ++i)
                    if (const osg::Node* found = find(*group->getChild(i), name))
                        return found;
            return nullptr;
        }
    };

    TEST_F(NifOsgLoaderEmbeddedSequencesTest, keepsTheSequencesOfTheManagerAsGroupsOfTheirNames)
    {
        addSequenceToManager("Open", 5.f);
        addSequenceToManager("Close", 4.f);

        const osg::ref_ptr<osg::Node> result = Loader::load(mFile, &mImageManager, &mMaterialManager);

        const SceneUtil::EmbeddedSequences* sequences = sequencesOf(*result);
        ASSERT_NE(sequences, nullptr);
        ASSERT_EQ(sequences->size(), 2u);
        EXPECT_THAT((*sequences)[0]->mTextKeys.getGroups(), ElementsAre("open"));
        EXPECT_THAT((*sequences)[1]->mTextKeys.getGroups(), ElementsAre("close"));
        EXPECT_EQ((*sequences)[0]->mTextKeys.begin()->first, 0.f);
        EXPECT_EQ((*sequences)[0]->mTextKeys.rbegin()->first, 5.f);
        EXPECT_EQ((*sequences)[1]->mTextKeys.rbegin()->first, 4.f);
        EXPECT_EQ((*sequences)[0]->mKeyframeControllers.count("Gear"), 1u);
    }

    TEST_F(NifOsgLoaderEmbeddedSequencesTest, keepsOnlyTheFirstOfSequencesOfOneName)
    {
        addSequenceToManager("Open", 5.f);
        addSequenceToManager("open", 9.f);

        const osg::ref_ptr<osg::Node> result = Loader::load(mFile, &mImageManager, &mMaterialManager);

        const SceneUtil::EmbeddedSequences* sequences = sequencesOf(*result);
        ASSERT_NE(sequences, nullptr);
        ASSERT_EQ(sequences->size(), 1u);
        EXPECT_EQ((*sequences)[0]->mTextKeys.rbegin()->first, 5.f);
    }

    TEST_F(NifOsgLoaderEmbeddedSequencesTest, takesTheSequencesOfAManagerThatIsNotActive)
    {
        addSequenceToManager("Open", 5.f);
        mManager.mFlags = 0;

        const osg::ref_ptr<osg::Node> result = Loader::load(mFile, &mImageManager, &mMaterialManager);

        const SceneUtil::EmbeddedSequences* sequences = sequencesOf(*result);
        ASSERT_NE(sequences, nullptr);
        EXPECT_EQ(sequences->size(), 1u);
    }

    TEST_F(NifOsgLoaderEmbeddedSequencesTest, addsNothingForAFileWithoutAManager)
    {
        mRoot.mController = Nif::NiTimeControllerPtr(nullptr);

        const osg::ref_ptr<osg::Node> result = Loader::load(mFile, &mImageManager, &mMaterialManager);

        EXPECT_EQ(sequencesOf(*result), nullptr);
    }

    // The nodes that a sequence moves must stay nodes of their own and not be merged into their parent.
    TEST_F(NifOsgLoaderEmbeddedSequencesTest, keepsTheNodeThatTheManagerMoves)
    {
        addSequenceToManager("Open", 5.f);

        const osg::ref_ptr<osg::Node> result = Loader::load(mFile, &mImageManager, &mMaterialManager);

        const osg::Node* gear = find(*result, "Gear");
        ASSERT_NE(gear, nullptr);
        EXPECT_EQ(gear->getDataVariance(), osg::Object::DYNAMIC);
    }

    // The lock of the lockpicking screen: the node carries no controller of its own (a NiMultiTargetTransformController
    // on the root lists it, and the engine does not run that one), only the sequence names it.
    TEST_F(NifOsgLoaderEmbeddedSequencesTest, keepsTheNodeThatOnlyTheSequenceNames)
    {
        addSequenceToManager("Open", 5.f);
        mGear.mController = Nif::NiTimeControllerPtr(nullptr);

        const osg::ref_ptr<osg::Node> result = Loader::load(mFile, &mImageManager, &mMaterialManager);

        const osg::Node* gear = find(*result, "Gear");
        ASSERT_NE(gear, nullptr);
        EXPECT_EQ(gear->getDataVariance(), osg::Object::DYNAMIC);
    }

    TEST_F(NifOsgLoaderEmbeddedSequencesTest, leavesANodeThatNoSequenceNamesToTheOptimizer)
    {
        addSequenceToManager("Open", 5.f);
        mGear.mController = Nif::NiTimeControllerPtr(nullptr);
        mGear.mName = "Other";

        const osg::ref_ptr<osg::Node> result = Loader::load(mFile, &mImageManager, &mMaterialManager);

        const osg::Node* other = find(*result, "Other");
        ASSERT_NE(other, nullptr);
        EXPECT_NE(other->getDataVariance(), osg::Object::DYNAMIC);
    }
}

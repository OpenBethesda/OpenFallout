#include "falloutface.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <map>
#include <mutex>
#include <string>
#include <string_view>

#include <osg/Geometry>
#include <osg/StateSet>
#include <osg/Texture2D>
#include <osg/Uniform>
#include <osg/observer_ptr>

#ifndef GL_BGR
#define GL_BGR 0x80E0
#endif
#ifndef GL_BGRA
#define GL_BGRA 0x80E1
#endif

#include <components/debug/debuglog.hpp>
#include <components/misc/osguservalues.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/sceneutil/material.hpp>
#include <components/sceneutil/riggeometry.hpp>
#include <components/sceneutil/util.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/pathutil.hpp>
#include <components/vfs/recursivedirectoryiterator.hpp>

namespace OFRender
{
    namespace
    {
        // A mesh of a part: a plain geometry, or the source of a skinned one
        struct Mesh
        {
            osg::Geometry* mGeometry = nullptr; // null for a skinned mesh
            osg::Group* mParent = nullptr; // the node of the part that has the plain geometry
            SceneUtil::RigGeometry* mRig = nullptr;
            std::size_t mVertices = 0;
        };

        class CollectMeshes : public osg::NodeVisitor
        {
        public:
            CollectMeshes()
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
            {
            }

            void apply(osg::Drawable& drawable) override
            {
                if (SceneUtil::RigGeometry* rig = dynamic_cast<SceneUtil::RigGeometry*>(&drawable))
                {
                    const osg::ref_ptr<osg::Geometry> source = rig->getSourceGeometry();
                    if (source != nullptr && dynamic_cast<const osg::Vec3Array*>(source->getVertexArray()) != nullptr)
                        mMeshes.push_back({ nullptr, nullptr, rig, source->getVertexArray()->getNumElements() });
                    return;
                }
                osg::Geometry* geometry = drawable.asGeometry();
                const osg::NodePath& path = getNodePath();
                if (geometry != nullptr && dynamic_cast<const osg::Vec3Array*>(geometry->getVertexArray()) != nullptr
                    && path.size() >= 2 && path[path.size() - 2]->asGroup() != nullptr)
                    mMeshes.push_back({ geometry, path[path.size() - 2]->asGroup(), nullptr,
                        geometry->getVertexArray()->getNumElements() });
            }

            std::vector<Mesh> mMeshes;
        };

        // A mesh that has its own arrays, so that the vertices can change without changing those of other characters
        osg::ref_ptr<osg::Geometry> copyGeometry(const osg::Geometry& geometry)
        {
            return new osg::Geometry(geometry, osg::CopyOp::DEEP_COPY_ARRAYS | osg::CopyOp::DEEP_COPY_PRIMITIVES);
        }

        class ReplaceDiffuseMap : public osg::NodeVisitor
        {
        public:
            /// With a name, only the nodes of that name (in any case) are changed
            explicit ReplaceDiffuseMap(const DiffuseChooser& choose, std::string_view shape = {})
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
                , mChoose(choose)
                , mShape(shape)
            {
            }

            void apply(osg::Node& node) override
            {
                if (named(node))
                    replace(node);
                traverse(node);
            }

            void apply(osg::Drawable& drawable) override
            {
                if (named(drawable))
                    replace(drawable);
                traverse(drawable);
            }

            std::size_t mChanged = 0;

        private:
            bool named(const osg::Node& node) const
            {
                return mShape.empty() || Misc::StringUtils::ciEqual(node.getName(), mShape);
            }

            void replace(osg::Node& node)
            {
                osg::StateSet* stateset = node.getStateSet();
                if (stateset == nullptr)
                    return;
                const unsigned int units = static_cast<unsigned int>(stateset->getTextureAttributeList().size());
                for (unsigned int unit = 0; unit < units; ++unit)
                {
                    const osg::Texture2D* texture = dynamic_cast<const osg::Texture2D*>(
                        stateset->getTextureAttribute(unit, osg::StateAttribute::TEXTURE));
                    if (texture == nullptr)
                        continue;
                    // As the shader visitor does, take the first texture to be the diffuse map when it has no name
                    const std::string& type = SceneUtil::getTextureType(*stateset, *texture, unit);
                    if (type != "diffuseMap" && !(type.empty() && unit == 0))
                        continue;

                    const osg::ref_ptr<osg::Image> image = mChoose(texture->getImage());
                    if (image == nullptr)
                        return;

                    // The state set and the texture are those of every character with the same part
                    osg::ref_ptr<osg::StateSet> own = new osg::StateSet(*stateset, osg::CopyOp::SHALLOW_COPY);
                    osg::ref_ptr<osg::Texture2D> replacement = new osg::Texture2D(*texture, osg::CopyOp::SHALLOW_COPY);
                    replacement->setImage(image);
                    replacement->setTextureSize(image->s(), image->t());
                    // The format of the new picture is its own (the old one may have been compressed)
                    replacement->setInternalFormatMode(osg::Texture::USE_IMAGE_DATA_FORMAT);
                    own->setTextureAttribute(unit, replacement, osg::StateAttribute::ON);
                    node.setStateSet(own);
                    ++mChanged;
                    return;
                }
            }

            DiffuseChooser mChoose;
            std::string mShape;
        };

        std::mutex sCacheMutex;
        std::map<std::string, osg::observer_ptr<osg::Image>> sTintedSkins;
        std::map<std::string, std::shared_ptr<const ESM4::FaceMorphs>> sMorphCache;
        std::map<std::string, std::shared_ptr<const ESM4::FaceTextureMorphs>> sToneMorphCache;

        std::unique_ptr<ESM4::FaceTextureIndex> sTextures;
    }

    std::size_t morphFaceMeshes(osg::Node& part, const ESM4::FaceMorphs& morphs, const std::vector<float>& symmetric,
        const std::vector<float>& asymmetric, bool firstOfLongerFile)
    {
        CollectMeshes collect;
        part.accept(collect);

        // Where the vertices of each mesh start in the file: all start at the first when a mesh has as many vertices
        // as the file, or one after the other when together they have
        std::vector<std::pair<Mesh*, std::size_t>> moves;
        for (Mesh& mesh : collect.mMeshes)
            if (mesh.mVertices == morphs.mVertexCount)
                moves.emplace_back(&mesh, 0);
        if (moves.empty())
        {
            std::size_t total = 0;
            for (const Mesh& mesh : collect.mMeshes)
                total += mesh.mVertices;
            if (firstOfLongerFile && collect.mMeshes.size() == 1 && total < morphs.mVertexCount)
                moves.emplace_back(&collect.mMeshes.front(), 0);
            else if (total != morphs.mVertexCount)
                return 0;
            else
            {
                std::size_t first = 0;
                for (Mesh& mesh : collect.mMeshes)
                {
                    moves.emplace_back(&mesh, first);
                    first += mesh.mVertices;
                }
            }
        }

        std::size_t moved = 0;
        for (const auto& [mesh, first] : moves)
        {
            const osg::Geometry& original = mesh->mRig != nullptr ? *mesh->mRig->getSourceGeometry() : *mesh->mGeometry;
            osg::ref_ptr<osg::Geometry> copy = copyGeometry(original);
            osg::Vec3Array* positions = static_cast<osg::Vec3Array*>(copy->getVertexArray());
            ESM4::applyFaceMorphs(morphs, symmetric, asymmetric, &positions->front().x(), mesh->mVertices, first);
            positions->dirty();
            // The copy has the bounds of the mesh it was made from, which are where the vertices were
            copy->dirtyBound();

            if (mesh->mRig != nullptr)
            {
                // The bounds of a skinned mesh are those of the vertices that each bone moves, from the shared data of
                // the mesh before the face: a vertex that moved out of them would not be drawn at the edge of the view
                const osg::Vec3Array& before = static_cast<const osg::Vec3Array&>(*original.getVertexArray());
                float farthest = 0.f;
                for (std::size_t i = 0; i < mesh->mVertices; ++i)
                    farthest = std::max(farthest, ((*positions)[i] - before[i]).length());
                mesh->mRig->expandBounds(farthest);
                mesh->mRig->setSourceGeometry(copy);
            }
            else
                mesh->mParent->replaceChild(mesh->mGeometry, copy);
            ++moved;
        }
        return moved;
    }

    namespace
    {
        class FindAttachment : public osg::NodeVisitor
        {
        public:
            FindAttachment()
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
            {
            }

            void apply(osg::Node& node) override
            {
                if (!mName.empty())
                    return;
                std::string name;
                if (node.getUserValue(Misc::OsgUserValues::sAttachTo, name) && !name.empty())
                {
                    mName = std::move(name);
                    node.getUserValue(Misc::OsgUserValues::sAttachRotation, mRotation);
                    return;
                }
                traverse(node);
            }

            std::string mName;
            osg::Quat mRotation;
        };
    }

    std::string attachmentName(osg::Node& part)
    {
        FindAttachment find;
        part.accept(find);
        return std::move(find.mName);
    }

    osg::Quat attachmentRotation(osg::Node& part)
    {
        FindAttachment find;
        part.accept(find);
        return find.mRotation;
    }

    osg::Quat attachmentFrame(const osg::Quat& boneRest, const osg::Quat& partRoot)
    {
        // (osg::Quat multiplies the way that matrices of OSG do, the left one first: this puts the turn of the file
        // right first, and the turn of the bone right after it. The two do not commute for the female hair, whose
        // turn is a half turn about a slanted axis, and a quarter turn of the bone about another.)
        return partRoot.inverse() * boneRest.inverse();
    }

    std::size_t replaceDiffuseMap(osg::Node& part, osg::Image* image)
    {
        if (image == nullptr)
            return 0;
        const osg::ref_ptr<osg::Image> keep(image);
        return replaceDiffuseMap(part, [keep](const osg::Image*) { return keep; });
    }

    std::size_t replaceDiffuseMap(osg::Node& part, const DiffuseChooser& choose)
    {
        if (!choose)
            return 0;
        ReplaceDiffuseMap replace(choose);
        part.accept(replace);
        return replace.mChanged;
    }

    std::size_t replaceDiffuseMapOfShape(osg::Node& model, std::string_view shape, osg::Image* image)
    {
        if (image == nullptr || shape.empty())
            return 0;
        const osg::ref_ptr<osg::Image> keep(image);
        ReplaceDiffuseMap replace([keep](const osg::Image*) { return keep; }, shape);
        model.accept(replace);
        return replace.mChanged;
    }

    namespace
    {
        bool decodeImage(const osg::Image& image, ESM4::SkinImage& skin)
        {
            ESM4::SkinPixelFormat format;
            switch (image.getPixelFormat())
            {
                case GL_COMPRESSED_RGB_S3TC_DXT1_EXT:
                case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT:
                    format = ESM4::SkinPixelFormat::Dxt1;
                    break;
                case GL_COMPRESSED_RGBA_S3TC_DXT3_EXT:
                    format = ESM4::SkinPixelFormat::Dxt3;
                    break;
                case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
                    format = ESM4::SkinPixelFormat::Dxt5;
                    break;
                case GL_RGB:
                    format = ESM4::SkinPixelFormat::Rgb;
                    break;
                case GL_RGBA:
                    format = ESM4::SkinPixelFormat::Rgba;
                    break;
                case GL_BGR:
                    format = ESM4::SkinPixelFormat::Bgr;
                    break;
                case GL_BGRA:
                    format = ESM4::SkinPixelFormat::Bgra;
                    break;
                default:
                    return false;
            }
            if (!image.isCompressed())
            {
                // Bytes for each channel, and the rows packed as close as the pixels are
                const unsigned int bytes
                    = (format == ESM4::SkinPixelFormat::Rgb || format == ESM4::SkinPixelFormat::Bgr) ? 3 : 4;
                if (image.getDataType() != GL_UNSIGNED_BYTE
                    || image.getRowSizeInBytes() != static_cast<unsigned int>(image.s()) * bytes)
                    return false;
            }
            if (image.data() == nullptr || image.r() != 1)
                return false;
            return ESM4::decodeSkinImage(format, image.data(), image.getTotalSizeInBytes(), image.s(), image.t(), skin);
        }

        osg::ref_ptr<osg::Image> makeImage(const ESM4::SkinImage& skin, const std::string& name)
        {
            if (skin.mWidth <= 0 || skin.mHeight <= 0)
                return nullptr;
            osg::ref_ptr<osg::Image> image = new osg::Image;
            image->allocateImage(skin.mWidth, skin.mHeight, 1, GL_RGB, GL_UNSIGNED_BYTE);
            image->setInternalTextureFormat(GL_RGB8);
            image->setOrigin(osg::Image::TOP_LEFT);
            image->setFileName(name);
            std::copy(skin.mPixels.begin(), skin.mPixels.end(), image->data());
            return image;
        }

        // The skin shaders of the games add twice what the base mod (the facemods or bodymods file of a character) has
        // above a half grey to the skin, and multiply the sum by four times the detail mod, which is
        // (62, 65, 62) of 255 for a character that has no file of it (the default of the game: nearly one)
        constexpr float sModScale = 2.f;
        constexpr std::array<float, 3> sDetailGain{ 4.f * 62.f / 255.f, 4.f * 65.f / 255.f, 4.f * 62.f / 255.f };

        // The colour of the hair, the beards and the eyebrows is twice the colour of the character
        constexpr float sTintScale = 2.f;

        osg::ref_ptr<osg::Image> tintedSkin(const osg::Image& skin, const osg::Image& tint, bool average)
        {
            const std::string name = skin.getFileName() + (average ? " + average of " : " + ") + tint.getFileName();
            const bool named = !skin.getFileName().empty() && !tint.getFileName().empty();
            if (named)
            {
                const std::lock_guard lock(sCacheMutex);
                const auto found = sTintedSkins.find(name);
                if (found != sTintedSkins.end())
                {
                    osg::ref_ptr<osg::Image> shared;
                    if (found->second.lock(shared))
                        return shared;
                }
            }

            ESM4::SkinImage skinPixels;
            ESM4::SkinImage tintPixels;
            if (!decodeImage(skin, skinPixels) || !decodeImage(tint, tintPixels))
                return nullptr;
            const ESM4::SkinImage tinted = average
                ? ESM4::addSkinMod(skinPixels, ESM4::averageColour(tintPixels), sModScale, sDetailGain)
                : ESM4::addSkinMod(skinPixels, tintPixels, sModScale, sDetailGain);
            osg::ref_ptr<osg::Image> result = makeImage(tinted, name);
            if (result != nullptr && named)
            {
                const std::lock_guard lock(sCacheMutex);
                sTintedSkins[name] = result;
            }
            return result;
        }
    }

    osg::ref_ptr<osg::Image> tintSkinImage(const osg::Image& skin, const osg::Image& tint)
    {
        return tintedSkin(skin, tint, false);
    }

    osg::ref_ptr<osg::Image> tintSkinImageByAverage(const osg::Image& skin, const osg::Image& tint)
    {
        return tintedSkin(skin, tint, true);
    }

    namespace
    {
        class TintHair : public osg::NodeVisitor
        {
        public:
            explicit TintHair(const osg::Vec3f& colour)
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
                , mColour(colour)
            {
            }

            void apply(osg::Node& node) override
            {
                tint(node);
                traverse(node);
            }

            void apply(osg::Group& group) override
            {
                tint(group);
                traverse(group);
            }

            std::size_t mChanged = 0;

        private:
            void tint(osg::Node& node)
            {
                osg::StateSet* stateset = node.getStateSet();
                // The node of a shape is the one with the picture; a mesh itself is that of every character
                if (stateset == nullptr || stateset->getTextureAttributeList().empty() || node.asDrawable() != nullptr)
                    return;
                const SceneUtil::Material* material
                    = dynamic_cast<const SceneUtil::Material*>(stateset->getAttribute(osg::StateAttribute::MATERIAL));
                osg::ref_ptr<SceneUtil::Material> own = material != nullptr
                    ? new SceneUtil::Material(*material, osg::CopyOp::SHALLOW_COPY)
                    : new SceneUtil::Material;
                own->setVertexColorMode(SceneUtil::VertexColorModes::None);
                own->setDiffuse(osg::Vec4f(mColour, own->getDiffuse().a()));
                own->setAmbient(osg::Vec4f(mColour, own->getAmbient().a()));

                // The state set is that of every character with the same hair
                osg::ref_ptr<osg::StateSet> copy = new osg::StateSet(*stateset, osg::CopyOp::SHALLOW_COPY);
                const osg::StateSet::RefAttributePair* pair = stateset->getAttributePair(osg::StateAttribute::MATERIAL);
                const osg::StateAttribute::OverrideValue value
                    = pair != nullptr ? pair->second : osg::StateAttribute::OverrideValue(osg::StateAttribute::ON);
                copy->setAttributeAndModes(own, value);

                // The shaders read the material from uniforms (the attribute itself draws nothing), which the setup of
                // the model put in the state set, and the copy shares them with every character of this hair. Give
                // this one uniforms of its own, of the new material.
                osg::ref_ptr<osg::StateSet> uniforms = new osg::StateSet;
                own->setStateSet(uniforms, value);
                for (const auto& entry : uniforms->getUniformList())
                    copy->addUniform(entry.second.first, value);
                node.setStateSet(copy);
                ++mChanged;
            }

            osg::Vec3f mColour;
        };

        class CollectHairShapes : public osg::NodeVisitor
        {
        public:
            CollectHairShapes()
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
            {
            }

            void apply(osg::Group& group) override
            {
                if (Misc::StringUtils::ciEqual(group.getName(), "hat"))
                    mHat.push_back(&group);
                else if (Misc::StringUtils::ciEqual(group.getName(), "nohat"))
                    mNoHat.push_back(&group);
                traverse(group);
            }

            // Held, as taking a shape out of its last parent would free it
            std::vector<osg::ref_ptr<osg::Group>> mHat;
            std::vector<osg::ref_ptr<osg::Group>> mNoHat;
        };
    }

    std::size_t tintHair(osg::Node& part, const osg::Vec3f& colour)
    {
        TintHair tint(colour * sTintScale);
        part.accept(tint);
        return tint.mChanged;
    }

    std::size_t chooseHairShape(osg::Node& part, bool hat, bool covered)
    {
        CollectHairShapes collect;
        part.accept(collect);
        if (covered && collect.mHat.empty())
        {
            part.setNodeMask(0);
            return 1;
        }
        if (collect.mHat.empty() || collect.mNoHat.empty())
            return 0;
        std::size_t removed = 0;
        for (const osg::ref_ptr<osg::Group>& shape : hat ? collect.mNoHat : collect.mHat)
            while (shape->getNumParents() > 0)
            {
                shape->getParent(0)->removeChild(shape);
                ++removed;
            }
        return removed;
    }

    std::shared_ptr<const ESM4::FaceMorphs> getFaceMorphs(
        const VFS::Manager& vfs, std::string_view model, std::string_view variant)
    {
        const VFS::Path::Normalized mesh = Misc::ResourceHelpers::correctMeshPath(VFS::Path::Normalized(model));
        std::string morphPath = ESM4::faceMorphPath(mesh.value());
        if (morphPath.empty())
            return nullptr;
        constexpr std::size_t extensionSize = 4; // ".egm"
        if (!variant.empty() && morphPath.size() >= extensionSize)
            morphPath.insert(morphPath.size() - extensionSize, variant);

        const std::lock_guard lock(sCacheMutex);
        const auto cached = sMorphCache.find(morphPath);
        if (cached != sMorphCache.end())
            return cached->second;

        std::shared_ptr<const ESM4::FaceMorphs> result;
        const VFS::Path::Normalized path(morphPath);
        if (vfs.exists(path))
        {
            Files::IStreamPtr stream = vfs.get(path);
            const std::string bytes((std::istreambuf_iterator<char>(*stream)), std::istreambuf_iterator<char>());
            ESM4::FaceMorphs morphs;
            std::string error;
            if (ESM4::readFaceMorphs(bytes, morphs, error))
                result = std::make_shared<const ESM4::FaceMorphs>(std::move(morphs));
            else
                Log(Debug::Warning) << "FaceGen: cannot use " << morphPath << ": " << error;
        }
        sMorphCache.emplace(morphPath, result);
        return result;
    }

    std::shared_ptr<const ESM4::FaceTextureMorphs> getFaceTextureMorphs(const VFS::Manager& vfs, std::string_view model)
    {
        const VFS::Path::Normalized mesh = Misc::ResourceHelpers::correctMeshPath(VFS::Path::Normalized(model));
        const std::string texturePath = ESM4::faceTexturePath(mesh.value());
        if (texturePath.empty())
            return nullptr;

        const std::lock_guard lock(sCacheMutex);
        const auto cached = sToneMorphCache.find(texturePath);
        if (cached != sToneMorphCache.end())
            return cached->second;

        std::shared_ptr<const ESM4::FaceTextureMorphs> result;
        const VFS::Path::Normalized path(texturePath);
        if (vfs.exists(path))
        {
            Files::IStreamPtr stream = vfs.get(path);
            const std::string bytes((std::istreambuf_iterator<char>(*stream)), std::istreambuf_iterator<char>());
            ESM4::FaceTextureMorphs morphs;
            std::string error;
            if (ESM4::readFaceTextureMorphs(bytes, morphs, error))
                result = std::make_shared<const ESM4::FaceTextureMorphs>(std::move(morphs));
            else
                Log(Debug::Warning) << "FaceGen: cannot use " << texturePath << ": " << error;
        }
        sToneMorphCache.emplace(texturePath, result);
        return result;
    }

    namespace
    {
        // Whether the pictures of a .egt file are turned over for the image that goes to the skin. They are: the
        // executable does not reorder the rows (Mac round 12BF B3: the rows of the file go to the rows of its
        // texture as they are, top row first as Direct3D has them), and an image of OSG starts at its bottom row. Found
        // in a running game with reportFaceToneCheck, which for six characters made the picture of the editor's
        // coefficients 1.3 to 1.8 steps from the editor's own texture with the rows turned over and 3.7 to 5.5 with the
        // rows as they are (7 to 40 with no coefficients); the head showed a smear across the jaw and the nose with the
        // rows as they are, and none turned over
        constexpr bool sToneRowsFlipped = true;
    }

    osg::ref_ptr<osg::Image> makeFaceToneImage(
        const VFS::Manager& vfs, std::string_view model, const std::vector<float>& coefficients)
    {
        const std::shared_ptr<const ESM4::FaceTextureMorphs> morphs = getFaceTextureMorphs(vfs, model);
        if (morphs == nullptr)
            return nullptr;
        return makeImage(ESM4::makeFaceToneImage(*morphs, coefficients, sToneRowsFlipped), std::string());
    }

    osg::ref_ptr<osg::Image> makeBodyToneImage(
        const VFS::Manager& vfs, std::string_view bodyModel, bool female, const std::vector<float>& coefficients)
    {
        if (osg::ref_ptr<osg::Image> image = makeFaceToneImage(vfs, bodyModel, coefficients))
            return image;
        // The model of the body has no .egt file: the executable names the human body's of the sex (both are in the
        // folder of the men's models). The models are named as the records name them, without the folder of the
        // meshes, which makeFaceToneImage puts in front: a name that had it would be looked for in meshes/meshes
        return makeFaceToneImage(vfs,
            female ? "characters/_male/upperbodyhumanfemale.nif" : "characters/_male/upperbodyhumanmale.nif",
            coefficients);
    }

    void reportFaceToneCheck(const VFS::Manager& vfs, std::string_view model, const std::vector<float>& coefficients,
        const osg::Image& written, std::uint32_t formId)
    {
        static std::atomic<int> sReported{ 0 };
        constexpr int most = 6;
        if (sReported.load() >= most)
            return;
        const std::shared_ptr<const ESM4::FaceTextureMorphs> morphs = getFaceTextureMorphs(vfs, model);
        ESM4::SkinImage baked;
        if (morphs == nullptr || !decodeImage(written, baked) || sReported.fetch_add(1) >= most)
            return;
        const ESM4::SkinImage straight = ESM4::makeFaceToneImage(*morphs, coefficients, false);
        const ESM4::SkinImage flipped = ESM4::makeFaceToneImage(*morphs, coefficients, true);
        const ESM4::SkinImage none = ESM4::makeFaceToneImage(*morphs, {}, false);
        const auto difference = [&](const ESM4::SkinImage& computed) -> double {
            if (computed.mPixels.empty() || computed.mWidth != baked.mWidth || computed.mHeight != baked.mHeight)
                return -1.0;
            double sum = 0.0;
            for (std::size_t i = 0; i < computed.mPixels.size(); ++i)
                sum += std::abs(static_cast<int>(computed.mPixels[i]) - static_cast<int>(baked.mPixels[i]));
            return sum / static_cast<double>(computed.mPixels.size());
        };
        Log(Debug::Info) << "FaceGen tone check: character " << std::hex << formId << std::dec << " " << model
                         << ": the editor's " << baked.mWidth << "x" << baked.mHeight << " texture, ours "
                         << straight.mWidth << "x" << straight.mHeight
                         << "; mean difference, rows as the file has them " << difference(straight) << ", turned over "
                         << difference(flipped) << ", no coefficients " << difference(none)
                         << " (-1 when the sizes differ)";
    }

    const ESM4::FaceTextureIndex& getFaceTextures(const VFS::Manager& vfs)
    {
        const std::lock_guard lock(sCacheMutex);
        if (sTextures == nullptr)
        {
            sTextures = std::make_unique<ESM4::FaceTextureIndex>();
            for (const std::string_view folder : { "textures/characters/facemods", "textures/characters/bodymods" })
                for (const VFS::Path::Normalized& name : vfs.getRecursiveDirectoryIterator(folder))
                    sTextures->add(name.value());
            Log(Debug::Verbose) << "FaceGen: " << sTextures->size() << " textures of single characters";
        }
        return *sTextures;
    }
}

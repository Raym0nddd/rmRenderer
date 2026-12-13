#define TINYGLTF_IMPLEMENTATION

// #ifndef STB_IMAGE_IMPLEMENTATION
// #define STB_IMAGE_IMPLEMENTATION
// #endif
// #ifndef STB_IMAGE_WRITE_IMPLEMENTATION
// #define STB_IMAGE_WRITE_IMPLEMENTATION
// #endif

#include "loader/gltf_loader.hpp"
#include "macro.hpp"

#include <tiny_gltf.h>
#include <cmath>
#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <utility>

namespace rmRenderer::GltfLoader
{
    template <typename T>
    static bool tryLoadPrimitiveAttribute(
        const tinygltf::Model &model,
        const tinygltf::Primitive &primitive,
        const std::string &attributeName,
        T *&outData,
        size_t &outCount)
    {
        auto it = primitive.attributes.find(attributeName);
        if (it == primitive.attributes.end())
        {
            LOG_MESH_TRACE("GLTF primitive is missing attribute '{}'.", attributeName);
            return false;
        }

        const tinygltf::Accessor &accessor = model.accessors[it->second];
        const tinygltf::BufferView &bufferView = model.bufferViews[accessor.bufferView];
        const tinygltf::Buffer &buffer = model.buffers[bufferView.buffer];

        outData = (T *)(buffer.data.data() + bufferView.byteOffset + accessor.byteOffset);
        outCount = accessor.count;
        return true;
    }

    static bool loadGltfPrimitiveVertices(
        const tinygltf::Model &model,
        const tinygltf::Primitive &primitive,
        std::vector<rmRenderer::Vertex> &outVertices)
    {
        float *positionData = nullptr;
        float *normalData = nullptr;
        float *texcoordData = nullptr;
        float *tangentData = nullptr;

        size_t positionCount = 0;
        size_t normalCount = 0;
        size_t texcoordCount = 0;
        size_t tangentCount = 0;

        if (!tryLoadPrimitiveAttribute(model, primitive, "POSITION", positionData, positionCount))
        {
            LOG_ERROR("Failed to load POSITION attribute");
            return false; // POSITION is essential, fail if missing
        }

        if (!tryLoadPrimitiveAttribute(model, primitive, "NORMAL", normalData, normalCount))
        {
            LOG_ERROR("GLTF primitive is missing the required NORMAL attribute.");
            return false;
        }

        if (!tryLoadPrimitiveAttribute(model, primitive, "TEXCOORD_0", texcoordData, texcoordCount))
        {
            LOG_ERROR("GLTF primitive is missing the required TEXCOORD_0 attribute.");
            return false;
        }

        // maybe there is TEXCOORD_1...
        tryLoadPrimitiveAttribute(model, primitive, "TANGENT", tangentData, tangentCount);

        for (size_t i = 0; i < positionCount; ++i)
        {
            rmRenderer::Vertex vertex;
            vertex.position = glm::vec3(positionData[i * 3 + 0], positionData[i * 3 + 1], positionData[i * 3 + 2]);
            vertex.normal = normalData ? glm::vec3(normalData[i * 3 + 0], normalData[i * 3 + 1], normalData[i * 3 + 2]) : glm::vec3(0.0f, 1.0f, 0.0f);
            vertex.texCoord = texcoordData ? glm::vec2(texcoordData[i * 2 + 0], texcoordData[i * 2 + 1]) : glm::vec2(0.0f, 0.0f);

            if (tangentData)
            {
                vertex.tangent = glm::vec4(tangentData[i * 4 + 0], tangentData[i * 4 + 1], tangentData[i * 4 + 2], tangentData[i * 4 + 3]);
            }
            else
            {
                vertex.tangent = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f); // Default tangent with w=1 for right-handedness
            }

            outVertices.push_back(vertex);
        }

        return true;
    }

    static bool loadGltfPrimitiveIndices(
        const tinygltf::Model &model,
        const tinygltf::Primitive &primitive,
        std::vector<uint32_t> &outIndices)
    {
        if (primitive.indices < 0)
        {
            LOG_MESH_TRACE("GLTF primitive has no indices; sequential indices will be generated.");
            return false; // No indices, caller should handle non-indexed case
        }

        const tinygltf::Accessor &accessor = model.accessors[primitive.indices];
        const tinygltf::BufferView &bufferView = model.bufferViews[accessor.bufferView];
        const tinygltf::Buffer &buffer = model.buffers[bufferView.buffer];
        const void *indexData = buffer.data.data() + bufferView.byteOffset + accessor.byteOffset;

        for (size_t i = 0; i < accessor.count; ++i)
        {
            uint32_t index = 0;
            switch (accessor.componentType)
            {
            case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
                index = static_cast<const uint8_t *>(indexData)[i];
                break;
            case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT:
                index = static_cast<const uint16_t *>(indexData)[i];
                break;
            case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT:
                index = static_cast<const uint32_t *>(indexData)[i];
                break;
            default:
                LOG_ERROR("Unsupported index component type: {}", accessor.componentType);
                return false;
            }
            outIndices.push_back(index);
        }

        return true;
    }

    static Image::Format selectGltfImageFormat(
        int componentCount,
        int bitsPerComponent)
    {
        if (bitsPerComponent == 8)
        {
            switch (componentCount)
            {
            case 1:
                return rmRenderer::Image::Format::R8;
            case 2:
                return rmRenderer::Image::Format::RG8;
            case 3:
                return rmRenderer::Image::Format::RGB8;
            case 4:
                return rmRenderer::Image::Format::RGBA8;
            default:
                break;
            }
        }

        if (bitsPerComponent == 16)
        {
            switch (componentCount)
            {
            case 1:
                return rmRenderer::Image::Format::R16;
            case 2:
                return rmRenderer::Image::Format::RG16;
            case 3:
                return rmRenderer::Image::Format::RGB16;
            case 4:
                return rmRenderer::Image::Format::RGBA16;
            default:
                break;
            }
        }

        LOG_WARN("Unsupported GLTF image CPU format: components {}, bits per component {}", componentCount, bitsPerComponent);
        return rmRenderer::Image::Format::Unknown;
    }

    static bool cacheGltfImagesAndSamplers(
        const tinygltf::Model &model,
        std::vector<rmRenderer::Image> &outImages,
        std::vector<rmRenderer::Sampler> &outSamplers)
    {
        auto switchFilterEnum = [](int filter, rmRenderer::Sampler::Filter defaultFilter) -> rmRenderer::Sampler::Filter
        {
            switch (filter)
            {
            case -1:
                return defaultFilter;
            case TINYGLTF_TEXTURE_FILTER_NEAREST:
            case TINYGLTF_TEXTURE_FILTER_NEAREST_MIPMAP_NEAREST:
            case TINYGLTF_TEXTURE_FILTER_NEAREST_MIPMAP_LINEAR:
                return rmRenderer::Sampler::Filter::Nearest;
            case TINYGLTF_TEXTURE_FILTER_LINEAR:
            case TINYGLTF_TEXTURE_FILTER_LINEAR_MIPMAP_NEAREST:
            case TINYGLTF_TEXTURE_FILTER_LINEAR_MIPMAP_LINEAR:
                return rmRenderer::Sampler::Filter::Linear;
            default:
                LOG_WARN("Unsupported texture filter: {}, defaulting to Linear", filter);
                return defaultFilter;
            }
        };

        auto switchMipmapModeEnum = [](int filter) -> rmRenderer::Sampler::MipmapMode
        {
            switch (filter)
            {
            case -1:
                return rmRenderer::Sampler::MipmapMode::Linear;
            case TINYGLTF_TEXTURE_FILTER_NEAREST:
            case TINYGLTF_TEXTURE_FILTER_LINEAR:
                return rmRenderer::Sampler::MipmapMode::None;
            case TINYGLTF_TEXTURE_FILTER_NEAREST_MIPMAP_NEAREST:
            case TINYGLTF_TEXTURE_FILTER_LINEAR_MIPMAP_NEAREST:
                return rmRenderer::Sampler::MipmapMode::Nearest;
            case TINYGLTF_TEXTURE_FILTER_NEAREST_MIPMAP_LINEAR:
            case TINYGLTF_TEXTURE_FILTER_LINEAR_MIPMAP_LINEAR:
                return rmRenderer::Sampler::MipmapMode::Linear;
            default:
                LOG_WARN("Unsupported texture filter for mipmap mode: {}, defaulting to Linear mipmap", filter);
                return rmRenderer::Sampler::MipmapMode::Linear;
            }
        };

        auto switchWrapEnum = [](int wrap, rmRenderer::Sampler::WrapMode defaultWrap) -> rmRenderer::Sampler::WrapMode
        {
            switch (wrap)
            {
            case TINYGLTF_TEXTURE_WRAP_REPEAT:
                return rmRenderer::Sampler::WrapMode::Repeat;
            case TINYGLTF_TEXTURE_WRAP_MIRRORED_REPEAT:
                return rmRenderer::Sampler::WrapMode::MirroredRepeat;
            case TINYGLTF_TEXTURE_WRAP_CLAMP_TO_EDGE:
                return rmRenderer::Sampler::WrapMode::ClampToEdge;
            default:
                LOG_WARN("Unsupported texture wrap mode: {}, using default wrap mode", wrap);
                return defaultWrap;
            }
        };

        for (const auto &image : model.images)
        {
            rmRenderer::Image img;
            img.name = image.name == "" ? image.uri : image.name; // Use name if available, otherwise use URI
            img.uri = image.uri;
            img.width = image.width;
            img.height = image.height;
            img.componentCount = image.component;
            img.bitsPerComponent = image.bits;
            img.isSRGB = false;
            img.isHDR = image.bits > 8;
            img.format = selectGltfImageFormat(image.component, image.bits);
            img.data = image.image; // tinygltf provides decoded pixel data
            outImages.push_back(std::move(img));
        }

        for (const auto &sampler : model.samplers)
        {
            LOG_IMAGE_TRACE(
                "Caching GLTF sampler '{}': min filter {}, mag filter {}, wrap ({}, {}).",
                sampler.name,
                sampler.minFilter,
                sampler.magFilter,
                sampler.wrapS,
                sampler.wrapT);

            rmRenderer::Sampler s;
            s.mipmapMode = switchMipmapModeEnum(sampler.minFilter);
            s.minFilter = switchFilterEnum(sampler.minFilter, rmRenderer::Sampler::Filter::Linear);
            s.magFilter = switchFilterEnum(sampler.magFilter, rmRenderer::Sampler::Filter::Linear);
            s.wrapS = switchWrapEnum(sampler.wrapS, rmRenderer::Sampler::WrapMode::Repeat);
            s.wrapT = switchWrapEnum(sampler.wrapT, rmRenderer::Sampler::WrapMode::Repeat);
            s.wrapR = rmRenderer::Sampler::WrapMode::Repeat;
            s.minLod = 0.0f;
            s.maxLod = s.mipmapMode == rmRenderer::Sampler::MipmapMode::None
                            ? 0.0f
                            : rmRenderer::SamplerLodClampNone;
            outSamplers.push_back(std::move(s));
        }

        return true;
    }

    enum class GltfTextureColorSpace
    {
        Unknown,
        Linear,
        SRGB,
    };

    // Mark the color space of a GLTF texture based on its usage in the material
    static void markGltfTextureColorSpace(
        const tinygltf::Model &model,
        int textureIndex,
        GltfTextureColorSpace requestedColorSpace,
        const char *usageName,
        std::vector<rmRenderer::Image> &images,
        std::vector<GltfTextureColorSpace> &imageColorSpaces)
    {
        // no texture assigned, nothing to do
        if (textureIndex < 0)
        {
            return;
        }

        if (textureIndex >= static_cast<int>(model.textures.size()))
        {
            LOG_WARN("GLTF texture index {} for {} is out of range", textureIndex, usageName);
            return;
        }

        const int sourceIndex = model.textures[textureIndex].source;
        if (sourceIndex < 0 || sourceIndex >= static_cast<int>(images.size()))
        {
            LOG_WARN("GLTF image source index {} for {} is out of range", sourceIndex, usageName);
            return;
        }

        GltfTextureColorSpace &currentColorSpace = imageColorSpaces[sourceIndex];
        if (currentColorSpace != GltfTextureColorSpace::Unknown && currentColorSpace != requestedColorSpace)
        {
            LOG_WARN("GLTF image {} is used by both sRGB and linear material slots; keeping first color-space assignment", sourceIndex);
            return;
        }

        currentColorSpace = requestedColorSpace;
        images[sourceIndex].isSRGB = requestedColorSpace == GltfTextureColorSpace::SRGB;
    }

    static void markGltfMaterialTextureColorSpaces(
        const tinygltf::Model &model,
        std::vector<rmRenderer::Image> &images)
    {
        std::vector<GltfTextureColorSpace> imageColorSpaces(
            images.size(),
            GltfTextureColorSpace::Unknown);
        for (const tinygltf::Material &material : model.materials)
        {
            markGltfTextureColorSpace(
                model,
                material.pbrMetallicRoughness.baseColorTexture.index,
                GltfTextureColorSpace::SRGB,
                "baseColorTexture",
                images,
                imageColorSpaces);
            markGltfTextureColorSpace(
                model,
                material.pbrMetallicRoughness.metallicRoughnessTexture.index,
                GltfTextureColorSpace::Linear,
                "metallicRoughnessTexture",
                images,
                imageColorSpaces);
            markGltfTextureColorSpace(
                model,
                material.normalTexture.index,
                GltfTextureColorSpace::Linear,
                "normalTexture",
                images,
                imageColorSpaces);
            markGltfTextureColorSpace(
                model,
                material.emissiveTexture.index,
                GltfTextureColorSpace::SRGB,
                "emissiveTexture",
                images,
                imageColorSpaces);
            markGltfTextureColorSpace(
                model,
                material.occlusionTexture.index,
                GltfTextureColorSpace::Linear,
                "occlusionTexture",
                images,
                imageColorSpaces);
        }
    }

    static void extractSceneInfo(
        const tinygltf::Model &model,
        const tinygltf::Node &node,
        const glm::mat4 &world,
        SceneInfo &scene)
    {
        const auto direction = [&](int axis)
        {
            const glm::vec3 vector(world[axis]);
            const float length = glm::length(vector);
            if (!(length > 0.0f) || !std::isfinite(length))
            {
                throw std::runtime_error("Invalid glTF camera or light transform: " + node.name);
            }
            return vector / length;
        };

        if (node.camera >= 0 && !scene.camera)
        {
            const auto &camera = model.cameras.at(node.camera);
            if (camera.type == "perspective")
            {
                const auto &projection = camera.perspective;
                CameraView view;
                view.eye = glm::vec3(world[3]);
                view.target = view.eye - direction(2);
                view.up = direction(1);
                view.verticalFov = static_cast<float>(projection.yfov);
                view.nearPlane = static_cast<float>(projection.znear);
                if (projection.zfar > 0.0)
                {
                    view.farPlane = static_cast<float>(projection.zfar);
                }
                else
                {
                    // The renderer uses a finite projection. Fit the far plane to scene bounds after upload.
                    view.farPlane = 0.0f;
                }
                if (!(view.nearPlane > 0.0f) || (projection.zfar != 0.0 && !(view.farPlane > view.nearPlane)) ||
                    !(view.verticalFov > 0.0f && view.verticalFov < glm::radians(180.0f)) ||
                    !(glm::length(glm::cross(view.target - view.eye, view.up)) > 0.0f))
                {
                    throw std::runtime_error("Invalid glTF perspective camera: " + node.name);
                }
                scene.camera = view;
            }
        }

        if (node.light < 0)
        {
            return;
        }
        const auto &source = model.lights.at(node.light);
        PunctualLight light{};
        if (source.type == "directional")
        {
            light.type = LightType::Directional;
        }
        else if (source.type == "point")
        {
            light.type = LightType::Point;
        }
        else if (source.type == "spot")
        {
            light.type = LightType::Spot;
            light.innerConeAngle = static_cast<float>(source.spot.innerConeAngle);
            light.outerConeAngle = static_cast<float>(source.spot.outerConeAngle);
        }
        else
        {
            throw std::runtime_error("Unsupported glTF light type: " + source.type);
        }

        light.position = glm::vec3(world[3]);
        if (light.type != LightType::Point)
        {
            light.direction = -direction(2);
        }
        if (source.color.size() == 3)
        {
            light.color = glm::vec3(source.color[0], source.color[1], source.color[2]);
        }
        light.intensity = static_cast<float>(source.intensity);
        if (source.range > 0.0)
        {
            light.range = static_cast<float>(source.range);
        }
        scene.lights.push_back(light);
    }

    static void processGltfNode(
        const tinygltf::Model &model,
        int nodeIndex,
        const glm::mat4 &parentTransform,
        std::vector<rmRenderer::RenderableData> &outRenderables,
        SceneInfo *outSceneInfo)
    {
        const tinygltf::Node &node = model.nodes.at(nodeIndex);

        // Compute local transform
        glm::mat4 localTransform(1.0f);
        if (node.matrix.size() == 16)
        {
            localTransform = glm::make_mat4(node.matrix.data());
        }
        else
        {
            if (node.translation.size() == 3)
            {
                localTransform = glm::translate(localTransform, glm::vec3(node.translation[0], node.translation[1], node.translation[2]));
            }
            if (node.rotation.size() == 4)
            {
                glm::quat rotation(node.rotation[3], node.rotation[0], node.rotation[1], node.rotation[2]); // w, x, y, z
                localTransform *= glm::toMat4(rotation);
            }
            if (node.scale.size() == 3)
            {
                localTransform = glm::scale(localTransform, glm::vec3(node.scale[0], node.scale[1], node.scale[2]));
            }
        }

        // CAREFUL: right multiply!
        glm::mat4 globalTransform = parentTransform * localTransform;

        // If this node has a mesh, create a renderable for it
        if (node.mesh >= 0)
        {
            rmRenderer::RenderableData renderable{};
            renderable.meshIndex = node.mesh;
            renderable.worldTransform = globalTransform;
            outRenderables.push_back(renderable);
        }

        if (outSceneInfo)
        {
            extractSceneInfo(model, node, globalTransform, *outSceneInfo);
        }

        // Recursively process child nodes
        for (int childIndex : node.children)
        {
            processGltfNode(model, childIndex, globalTransform, outRenderables, outSceneInfo);
        }
    }

    template <typename TextureInfo>
    static bool loadGltfTextureBinding(const tinygltf::Model &model,
        const TextureInfo &info, Texture &texture)
    {
        texture = {};
        if (info.index < 0)
        {
            return true;
        }
        if (static_cast<size_t>(info.index) >= model.textures.size())
        {
            LOG_ERROR("glTF texture index {} is out of range.", info.index);
            return false;
        }
        int texCoord = info.texCoord;
        const auto extension = info.extensions.find("KHR_texture_transform");
        if (extension != info.extensions.end())
        {
            const tinygltf::Value &transform = extension->second;
            if (!transform.IsObject())
            {
                LOG_ERROR("KHR_texture_transform must be an object.");
                return false;
            }
            const auto readVec2 = [&](const char *name, glm::vec2 &value)
            {
                if (!transform.Has(name))
                {
                    return true;
                }

                const auto &field = transform.Get(name);
                if (!field.IsArray() || field.ArrayLen() != 2 ||
                    !field.Get(0).IsNumber() || !field.Get(1).IsNumber())
                {
                    return false;
                }

                value = glm::vec2(field.Get(0).GetNumberAsDouble(), field.Get(1).GetNumberAsDouble());
                return std::isfinite(value.x) && std::isfinite(value.y);
            };

            if (!readVec2("offset", texture.offset) || !readVec2("scale", texture.scale))
            {
                LOG_ERROR("KHR_texture_transform offset/scale must contain two finite numbers.");
                return false;
            }
            if (transform.Has("rotation"))
            {
                const auto &field = transform.Get("rotation");
                if (!field.IsNumber())
                {
                    LOG_ERROR("KHR_texture_transform rotation must be numeric.");
                    return false;
                }
                texture.rotation = static_cast<float>(field.GetNumberAsDouble());
                if (!std::isfinite(texture.rotation))
                {
                    LOG_ERROR("KHR_texture_transform rotation must be finite.");
                    return false;
                }
            }
            if (transform.Has("texCoord"))
            {
                const auto &field = transform.Get("texCoord");
                if (!field.IsInt())
                {
                    LOG_ERROR("KHR_texture_transform texCoord must be an integer.");
                    return false;
                }
                texCoord = field.GetNumberAsInt();
            }
        }
        if (texCoord != 0)  // TODO support TEXCOORD_1, TEXCOORD_2, etc. if needed
        {
            LOG_ERROR("glTF texture {} requests TEXCOORD_{}; this renderer currently supports TEXCOORD_0.",
                info.index, texCoord);
            return false;
        }
        
        texture.imageIndex = model.textures[info.index].source;
        texture.samplerIndex = model.textures[info.index].sampler;
        return true;
    }

    static bool loadGltfPbrMaterial(
        const tinygltf::Model &model,
        const tinygltf::Material &gltfMaterial,
        rmRenderer::PBRMaterial &outMaterial)
    {
        outMaterial.baseColorTexture.imageIndex = -1;
        outMaterial.baseColorTexture.samplerIndex = -1;
        outMaterial.metallicRoughnessTexture.imageIndex = -1;
        outMaterial.metallicRoughnessTexture.samplerIndex = -1;
        outMaterial.normalTexture.imageIndex = -1;
        outMaterial.normalTexture.samplerIndex = -1;
        outMaterial.emissiveTexture.imageIndex = -1;
        outMaterial.emissiveTexture.samplerIndex = -1;
        outMaterial.occlusionTexture.imageIndex = -1;
        outMaterial.occlusionTexture.samplerIndex = -1;

        outMaterial.baseColorFactor = glm::vec4(gltfMaterial.pbrMetallicRoughness.baseColorFactor[0],
                                                gltfMaterial.pbrMetallicRoughness.baseColorFactor[1],
                                                gltfMaterial.pbrMetallicRoughness.baseColorFactor[2],
                                                gltfMaterial.pbrMetallicRoughness.baseColorFactor[3]);
        outMaterial.metallicFactor = gltfMaterial.pbrMetallicRoughness.metallicFactor;
        outMaterial.roughnessFactor = gltfMaterial.pbrMetallicRoughness.roughnessFactor;
        outMaterial.occlusionStrength = static_cast<float>(gltfMaterial.occlusionTexture.strength);
        outMaterial.alphaCutoff = static_cast<float>(gltfMaterial.alphaCutoff);
        outMaterial.doubleSided = gltfMaterial.doubleSided;
        if (gltfMaterial.alphaMode == "MASK")
        {
            outMaterial.alphaMode = rmRenderer::MaterialAlphaMode::Mask;
        }
        else if (gltfMaterial.alphaMode == "BLEND")
        {
            outMaterial.alphaMode = rmRenderer::MaterialAlphaMode::Blend;
        }
        else
        {
            if (gltfMaterial.alphaMode != "OPAQUE")
            {
                LOG_WARN(
                    "GLTF material '{}' has unknown alpha mode '{}'; using OPAQUE.",
                    gltfMaterial.name,
                    gltfMaterial.alphaMode);
            }
            outMaterial.alphaMode = rmRenderer::MaterialAlphaMode::Opaque;
        }

        if (!loadGltfTextureBinding(model, gltfMaterial.pbrMetallicRoughness.baseColorTexture, outMaterial.baseColorTexture) ||
            !loadGltfTextureBinding(model, gltfMaterial.pbrMetallicRoughness.metallicRoughnessTexture, outMaterial.metallicRoughnessTexture) ||
            !loadGltfTextureBinding(model, gltfMaterial.normalTexture, outMaterial.normalTexture) ||
            !loadGltfTextureBinding(model, gltfMaterial.emissiveTexture, outMaterial.emissiveTexture) ||
            !loadGltfTextureBinding(model, gltfMaterial.occlusionTexture, outMaterial.occlusionTexture))
        {
            LOG_ERROR("Failed to load texture bindings for glTF material '{}'.", gltfMaterial.name);
            return false;
        }

        LOG_MATERIAL_TRACE(
            "Loaded GLTF material '{}': metallic {}, roughness {}, alpha mode {}, cutoff {}, double-sided {}, image indices [{}, {}, {}, {}, {}].",
            gltfMaterial.name,
            outMaterial.metallicFactor,
            outMaterial.roughnessFactor,
            static_cast<uint32_t>(outMaterial.alphaMode),
            outMaterial.alphaCutoff,
            outMaterial.doubleSided,
            outMaterial.baseColorTexture.imageIndex,
            outMaterial.metallicRoughnessTexture.imageIndex,
            outMaterial.normalTexture.imageIndex,
            outMaterial.emissiveTexture.imageIndex,
            outMaterial.occlusionTexture.imageIndex);

        return true;
    }

    bool loadGltfModel(
        const std::filesystem::path &filepath,
        RenderAssetData &outAssetData,
        SceneInfo *outSceneInfo)
    {
        tinygltf::Model model;
        tinygltf::TinyGLTF loader;
        std::string err;
        std::string warn;

        // load according to file type
        auto extension = filepath.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const bool isBin = extension == ".glb";
        bool ret = isBin ? loader.LoadBinaryFromFile(&model, &err, &warn, filepath.string())
                         : loader.LoadASCIIFromFile(&model, &err, &warn, filepath.string());

        if (!warn.empty())
        {
            LOG_WARN("GLTF Warning: {}", warn.c_str());
        }
        if (!err.empty())
        {
            LOG_ERROR("GLTF Error: {}", err.c_str());
        }
        if (!ret)
        {
            LOG_ERROR("Failed to load GLTF model: {}", filepath.string().c_str());
            return false;
        }
        if (model.scenes.empty())
        {
            LOG_ERROR("GLTF model has no scenes");
            return false;
        }

        outAssetData = {};
        if (outSceneInfo)
        {
            *outSceneInfo = {};
        }

        // 0. Process scene graph to extract renderables
        const tinygltf::Scene &scene = model.scenes.at(model.defaultScene >= 0 ? model.defaultScene : 0);
        for (int nodeIndex : scene.nodes)
        {
            LOG_MESH_TRACE("Processing GLTF node {} from scene '{}'.", nodeIndex, scene.name);
            processGltfNode(model, nodeIndex, glm::mat4(1.0f), outAssetData.renderables, outSceneInfo);
        }

        // 1. Process Materials
        cacheGltfImagesAndSamplers(model, outAssetData.images, outAssetData.samplers);
        markGltfMaterialTextureColorSpaces(model, outAssetData.images);
        for (uint32_t imageIndex = 0; imageIndex < outAssetData.images.size(); ++imageIndex)
        {
            const rmRenderer::Image &image = outAssetData.images[imageIndex];
            LOG_IMAGE_TRACE(
                "Cached GLTF image[{}] '{}': uri '{}', {}x{}, {} channels, {} bits per channel, color space {}, HDR {}, {} bytes.",
                imageIndex,
                image.name,
                image.uri,
                image.width,
                image.height,
                image.componentCount,
                image.bitsPerComponent,
                image.isSRGB ? "sRGB" : "Linear",
                image.isHDR,
                image.data.size());
        }
        for (const auto &gltfMaterial : model.materials)
        {
            rmRenderer::PBRMaterial material;
            if (!loadGltfPbrMaterial(model, gltfMaterial, material))
            {
                return false;
            }
            outAssetData.materials.push_back(material);
        }

        // 2. Process Meshes
        for (const auto &gltfMesh : model.meshes)
        {
            LOG_MESH_TRACE(
                "Processing GLTF mesh '{}': {} primitives.",
                gltfMesh.name,
                gltfMesh.primitives.size());
            rmRenderer::MeshData mesh{};
            rmRenderer::MeshLodData lod{};  // only one LOD for now, glTF doesn't have LODs

            for (const auto &primitive : gltfMesh.primitives)
            {
                if (primitive.mode != TINYGLTF_MODE_TRIANGLES)
                {
                    LOG_ERROR("Only triangle-list glTF primitives are supported.");
                    return false;
                }

                std::vector<rmRenderer::Vertex> primitiveVertices;
                std::vector<uint32_t> primitiveIndices;
                if (!loadGltfPrimitiveVertices(model, primitive, primitiveVertices))
                {
                    return false;
                }

                if (!loadGltfPrimitiveIndices(model, primitive, primitiveIndices) && primitive.indices >= 0)
                {
                    return false;
                }

                if (primitiveIndices.empty())
                {
                    primitiveIndices.resize(primitiveVertices.size());
                    for (uint32_t index = 0; index < primitiveIndices.size(); ++index)
                    {
                        primitiveIndices[index] = index;
                    }
                }

                // Create a submesh for this primitive
                rmRenderer::SubmeshData submesh{};
                submesh.firstIndex = static_cast<uint32_t>(lod.indices.size());
                submesh.indexCount = static_cast<uint32_t>(primitiveIndices.size());
                submesh.vertexOffset = static_cast<int32_t>(lod.vertices.size());
                submesh.vertexCount = static_cast<uint32_t>(primitiveVertices.size());
                submesh.materialIndex = primitive.material;
                for (const rmRenderer::Vertex &vertex : primitiveVertices)
                {
                    // update aabb for this submesh
                    submesh.localBounds.expand(vertex.position);
                }

                // Append vertices and indices to the LOD
                lod.vertices.insert(lod.vertices.end(), primitiveVertices.begin(), primitiveVertices.end());
                lod.indices.insert(lod.indices.end(), primitiveIndices.begin(), primitiveIndices.end());
                lod.localBounds.expand(submesh.localBounds);
                lod.submeshes.push_back(submesh);
            }

            // Finalize the mesh and add it to the asset data
            mesh.localBounds = lod.localBounds;
            mesh.lods.push_back(std::move(lod));
            outAssetData.meshes.push_back(std::move(mesh));
        }

        LOG_MESH_TRACE(
            "Loaded GLTF '{}': {} meshes and {} renderables.",
            filepath.string(),
            outAssetData.meshes.size(),
            outAssetData.renderables.size());
        LOG_IMAGE_TRACE(
            "Loaded GLTF '{}': {} images and {} samplers.",
            filepath.string(),
            outAssetData.images.size(),
            outAssetData.samplers.size());
        LOG_MATERIAL_TRACE(
            "Loaded GLTF '{}': {} materials.",
            filepath.string(),
            outAssetData.materials.size());

        return true;
    }
}

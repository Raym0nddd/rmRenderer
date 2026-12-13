#include "app.hpp"
#include "upload_manager.hpp"
#include "vulkan_manager.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace rmRenderer
{
    bool App::setupGltfScene(const std::filesystem::path &path, float aspectRatio)
    {
        RenderAssetData asset;
        GltfLoader::SceneInfo scene;
        if (!GltfLoader::loadGltfModel(path, asset, &scene) || asset.renderables.empty())
        {
            LOG_ERROR("Could not load a renderable scene from {}", path.string());
            return false;
        }

        auto &manager = VulkanManager::getInstance();
        renderScene.init(manager.getDevice(), manager.getAllocator(), UploadManager::getInstance());
        isRenderSceneInitialized = true;
        if (!renderScene.addRenderAsset(std::move(asset)) || !renderScene.uploadPendingResources())
        {
            return false;
        }

        const auto input = renderScene.getRenderInput();
        if (scene.camera)
        {
            initialCamera = *scene.camera;
            if (initialCamera.farPlane == 0.0f)
            {
                float distance = initialCamera.nearPlane;
                for (const auto &object : input.renderables)
                {
                    const auto &bounds = object.worldBounds;
                    const auto extent = glm::max(glm::abs(bounds.min - initialCamera.eye),
                        glm::abs(bounds.max - initialCamera.eye));
                    distance = std::max(distance, glm::length(extent));
                }
                initialCamera.farPlane = distance * 1.1f;
            }
        }
        else
        {
            initialCamera = calculatePreviewCamera(input, aspectRatio);
        }
        initialReflectionSettings = {};
        return setupSceneLights(scene.lights);
    }

    CameraView App::calculatePreviewCamera(const RenderSceneInput &scene, float aspectRatio)
    {
        AABB bounds;
        for (const auto &object : scene.renderables)
        {
            bounds.expand(object.worldBounds);
        }
        if (!bounds.isValid())
        {
            throw std::runtime_error("Cannot frame a scene without valid bounds.");
        }

        CameraView view;
        view.target = (bounds.min + bounds.max) * 0.5f;
        const float radius = std::max(glm::length(bounds.max - bounds.min) * 0.5f, 0.001f);
        const float halfFov = std::atan(std::tan(view.verticalFov * 0.5f) * std::min(aspectRatio, 1.0f));
        const float distance = 1.1f * radius / std::sin(halfFov);
        view.eye = view.target + glm::vec3(0.0f, 0.0f, distance);
        view.nearPlane = (distance - radius) * 0.5f;
        view.farPlane = (distance + radius) * 2.0f;
        return view;
    }

    bool App::setupSceneLights(const std::vector<GltfLoader::PunctualLight> &lights)
    {
        const auto count = [&](LightType type)
        {
            return std::count_if(lights.begin(), lights.end(), [type](const auto &light) { return light.type == type; });
        };
        if (count(LightType::Directional) > MaxDirectionalLights ||
            count(LightType::Point) > MaxPointLights || count(LightType::Spot) > MaxSpotLights)
        {
            LOG_ERROR("Scene exceeds light limits (directional {}, point {}, spot {}).",
                MaxDirectionalLights, MaxPointLights, MaxSpotLights);
            return false;
        }

        lightResources.clearAllLights();
        for (const auto &source : lights)
        {
            // Keep glTF intensities unchanged. Imported lights use the default disabled shadows.
            switch (source.type)
            {
            case LightType::Directional:
                lightResources.addDirectionalLight({
                    .direction = source.direction,
                    .intensity = source.intensity,
                    .color = source.color,
                });
                break;
            case LightType::Point:
                lightResources.addPointLight({
                    .position = source.position,
                    .intensity = source.intensity,
                    .color = source.color,
                    .range = source.range.value_or(0.0f),
                });
                break;
            case LightType::Spot:
                lightResources.addSpotLight({
                    .position = source.position,
                    .intensity = source.intensity,
                    .direction = source.direction,
                    .innerConeAngle = source.innerConeAngle,
                    .color = source.color,
                    .outerConeAngle = source.outerConeAngle,
                    .range = source.range.value_or(0.0f),
                });
                break;
            }
        }
        shadowResources.rebuildShadowData(lightResources.getMutableDirectionalLights(),
            lightResources.getMutablePointLights(), lightResources.getMutableSpotLights());
        lightResources.rebuildGPUData();
        lightResources.uploadGPUData();
        return true;
    }
}

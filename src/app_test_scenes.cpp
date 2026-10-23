#include "app.hpp"

#include "geometry_factory.hpp"
#include "loader/gltf_loader.hpp"
#include "upload_manager.hpp"
#include "vulkan_manager.hpp"

#include <array>
#include <utility>

namespace rmRenderer
{
    namespace
    {
        void setupTransparencyTestLighting(
            LightingResources &lightResources,
            ShadowResources &shadowResources)
        {
            lightResources.clearAllLights();

            DirectionalLight sunLight{};
            sunLight.direction = glm::normalize(glm::vec3(-0.45f, -1.0f, -0.3f));
            sunLight.intensity = 3.0f;
            sunLight.color = glm::vec3(1.0f, 0.97f, 0.92f);
            sunLight.shadow.enabled = true;
            sunLight.shadow.type = ShadowType::CSM;
            sunLight.shadow.resolution = 2048;
            sunLight.shadow.cascadeCount = MaxShadowCascades;
            sunLight.shadow.depthBias = 0.0015f;
            sunLight.shadow.normalBias = 0.01f;
            lightResources.addDirectionalLight(sunLight);

            PointLight fillLight{};
            fillLight.position = glm::vec3(0.0f, 7.0f, 6.0f);
            fillLight.intensity = 220.0f;
            fillLight.color = glm::vec3(0.78f, 0.88f, 1.0f);
            fillLight.range = 20.0f;
            fillLight.shadow.enabled = false;
            lightResources.addPointLight(fillLight);

            shadowResources.rebuildShadowData(
                lightResources.getMutableDirectionalLights(),
                lightResources.getMutablePointLights(),
                lightResources.getMutableSpotLights());
            lightResources.rebuildGPUData();
            lightResources.uploadGPUData();
        }
    }

    bool App::setupTestSceneAntiAliasing()
    {
        VulkanManager &vulkanManager = VulkanManager::getInstance();
        renderScene.init(
            vulkanManager.getDevice(),
            vulkanManager.getAllocator(),
            UploadManager::getInstance());
        isRenderSceneInitialized = true;

        constexpr int32_t groundMaterialIndex = 0;
        constexpr int32_t backdropMaterialIndex = 1;
        constexpr int32_t whiteMaterialIndex = 2;
        constexpr int32_t blackMaterialIndex = 3;
        constexpr int32_t redMaterialIndex = 4;
        constexpr int32_t mirrorMaterialIndex = 5;
        constexpr int32_t smoothMetalMaterialIndex = 6;
        constexpr int32_t roughMetalMaterialIndex = 7;

        constexpr uint32_t groundMeshIndex = 0;
        constexpr uint32_t backdropMeshIndex = 1;
        constexpr uint32_t whiteBoxMeshIndex = 2;
        constexpr uint32_t blackBoxMeshIndex = 3;
        constexpr uint32_t redBoxMeshIndex = 4;
        constexpr uint32_t mirrorSphereMeshIndex = 5;
        constexpr uint32_t smoothMetalSphereMeshIndex = 6;
        constexpr uint32_t roughMetalSphereMeshIndex = 7;

        RenderAssetData assetData{};

        PBRMaterial groundMaterial{};
        groundMaterial.baseColorFactor = glm::vec4(0.12f, 0.14f, 0.17f, 1.0f);
        groundMaterial.metallicFactor = 0.0f;
        groundMaterial.roughnessFactor = 0.9f;
        assetData.materials.push_back(groundMaterial);

        PBRMaterial backdropMaterial{};
        backdropMaterial.baseColorFactor = glm::vec4(0.018f, 0.022f, 0.03f, 1.0f);
        backdropMaterial.metallicFactor = 0.0f;
        backdropMaterial.roughnessFactor = 0.95f;
        assetData.materials.push_back(backdropMaterial);

        PBRMaterial whiteMaterial{};
        whiteMaterial.baseColorFactor = glm::vec4(0.92f, 0.94f, 0.98f, 1.0f);
        whiteMaterial.metallicFactor = 0.0f;
        whiteMaterial.roughnessFactor = 0.7f;
        assetData.materials.push_back(whiteMaterial);

        PBRMaterial blackMaterial{};
        blackMaterial.baseColorFactor = glm::vec4(0.008f, 0.01f, 0.014f, 1.0f);
        blackMaterial.metallicFactor = 0.0f;
        blackMaterial.roughnessFactor = 0.85f;
        assetData.materials.push_back(blackMaterial);

        PBRMaterial redMaterial{};
        redMaterial.baseColorFactor = glm::vec4(0.75f, 0.025f, 0.015f, 1.0f);
        redMaterial.metallicFactor = 0.0f;
        redMaterial.roughnessFactor = 0.55f;
        assetData.materials.push_back(redMaterial);

        PBRMaterial mirrorMaterial{};
        mirrorMaterial.baseColorFactor = glm::vec4(0.97f, 0.98f, 1.0f, 1.0f);
        mirrorMaterial.metallicFactor = 1.0f;
        mirrorMaterial.roughnessFactor = 0.025f;
        assetData.materials.push_back(mirrorMaterial);

        PBRMaterial smoothMetalMaterial{};
        smoothMetalMaterial.baseColorFactor = glm::vec4(0.95f, 0.56f, 0.12f, 1.0f);
        smoothMetalMaterial.metallicFactor = 1.0f;
        smoothMetalMaterial.roughnessFactor = 0.12f;
        assetData.materials.push_back(smoothMetalMaterial);

        PBRMaterial roughMetalMaterial{};
        roughMetalMaterial.baseColorFactor = glm::vec4(0.32f, 0.58f, 0.95f, 1.0f);
        roughMetalMaterial.metallicFactor = 1.0f;
        roughMetalMaterial.roughnessFactor = 0.42f;
        assetData.materials.push_back(roughMetalMaterial);

        assetData.meshes.push_back(GeometryFactory::createCube(1.0f, groundMaterialIndex));
        assetData.meshes.push_back(GeometryFactory::createCube(1.0f, backdropMaterialIndex));
        assetData.meshes.push_back(GeometryFactory::createCube(1.0f, whiteMaterialIndex));
        assetData.meshes.push_back(GeometryFactory::createCube(1.0f, blackMaterialIndex));
        assetData.meshes.push_back(GeometryFactory::createCube(1.0f, redMaterialIndex));
        assetData.meshes.push_back(GeometryFactory::createUVSphere(
            1.0f,
            64,
            32,
            mirrorMaterialIndex));
        assetData.meshes.push_back(GeometryFactory::createUVSphere(
            1.0f,
            64,
            32,
            smoothMetalMaterialIndex));
        assetData.meshes.push_back(GeometryFactory::createUVSphere(
            1.0f,
            64,
            32,
            roughMetalMaterialIndex));

        auto addBox = [&assetData](
                          uint32_t meshIndex,
                          const glm::vec3 &position,
                          const glm::vec3 &size,
                          float rotationDegrees,
                          bool castsShadow)
        {
            RenderableData renderable{};
            renderable.meshIndex = meshIndex;
            renderable.worldTransform =
                glm::translate(glm::mat4(1.0f), position) *
                glm::rotate(
                    glm::mat4(1.0f),
                    glm::radians(rotationDegrees),
                    glm::vec3(0.0f, 0.0f, 1.0f)) *
                glm::scale(glm::mat4(1.0f), size);
            renderable.castsShadow = castsShadow;
            assetData.renderables.push_back(renderable);
        };

        auto addSphere = [&assetData](
                             uint32_t meshIndex,
                             const glm::vec3 &position,
                             float radius)
        {
            RenderableData renderable{};
            renderable.meshIndex = meshIndex;
            renderable.worldTransform =
                glm::translate(glm::mat4(1.0f), position) *
                glm::scale(glm::mat4(1.0f), glm::vec3(radius));
            renderable.castsShadow = true;
            assetData.renderables.push_back(renderable);
        };

        // Neutral surroundings keep high-contrast targets readable after tone mapping.
        addBox(
            groundMeshIndex,
            glm::vec3(0.0f, -0.15f, -1.0f),
            glm::vec3(28.0f, 0.3f, 30.0f),
            0.0f,
            true);
        addBox(
            backdropMeshIndex,
            glm::vec3(0.0f, 5.0f, -8.0f),
            glm::vec3(28.0f, 10.0f, 0.35f),
            0.0f,
            false);

        // These angles exercise spatial edge orientation and temporal jitter convergence.
        constexpr std::array<float, 6> diagonalAngles = {
            5.0f,
            15.0f,
            30.0f,
            45.0f,
            60.0f,
            75.0f,
        };
        for (uint32_t index = 0; index < diagonalAngles.size(); ++index)
        {
            addBox(
                whiteBoxMeshIndex,
                glm::vec3(-10.5f + static_cast<float>(index) * 1.15f, 5.15f, -7.72f),
                glm::vec3(0.11f, 4.3f, 0.12f),
                diagonalAngles[index],
                false);
        }

        // The radial target exposes many directions and sub-pixel line widths at once.
        constexpr glm::vec3 radialCenter(7.2f, 5.0f, -7.72f);
        constexpr uint32_t radialBarCount = 12;
        for (uint32_t index = 0; index < radialBarCount; ++index)
        {
            const float angle =
                static_cast<float>(index) * 180.0f /
                static_cast<float>(radialBarCount);
            addBox(
                whiteBoxMeshIndex,
                radialCenter,
                glm::vec3(0.075f, 4.2f, 0.1f),
                angle,
                false);
        }
        addBox(
            blackBoxMeshIndex,
            radialCenter + glm::vec3(0.0f, 0.0f, 0.08f),
            glm::vec3(0.55f, 0.55f, 0.16f),
            45.0f,
            false);

        // Receding rails transition from multi-pixel to sub-pixel projected widths.
        constexpr uint32_t fencePostCount = 23;
        constexpr float fenceStartZ = 6.0f;
        constexpr float fencePostSpacing = 0.55f;
        for (uint32_t index = 0; index < fencePostCount; ++index)
        {
            const float z =
                fenceStartZ - static_cast<float>(index) * fencePostSpacing;
            addBox(
                whiteBoxMeshIndex,
                glm::vec3(3.65f, 2.15f, z),
                glm::vec3(0.075f, 4.3f, 0.075f),
                0.0f,
                true);
        }
        addBox(
            whiteBoxMeshIndex,
            glm::vec3(3.65f, 1.0f, 0.0f),
            glm::vec3(0.09f, 0.09f, 12.3f),
            0.0f,
            true);
        addBox(
            whiteBoxMeshIndex,
            glm::vec3(3.65f, 3.3f, 0.0f),
            glm::vec3(0.09f, 0.09f, 12.3f),
            0.0f,
            true);

        // This foreground discontinuity reveals stale history during a lateral pan.
        addBox(
            redBoxMeshIndex,
            glm::vec3(0.25f, 2.5f, 5.0f),
            glm::vec3(0.72f, 5.0f, 0.72f),
            0.0f,
            true);

        // The roughness progression exposes unstable sub-pixel HDR highlights.
        addSphere(
            mirrorSphereMeshIndex,
            glm::vec3(-4.2f, 1.05f, -1.2f),
            1.05f);
        addSphere(
            smoothMetalSphereMeshIndex,
            glm::vec3(-1.65f, 1.05f, -1.2f),
            1.05f);
        addSphere(
            roughMetalSphereMeshIndex,
            glm::vec3(0.9f, 1.05f, -1.2f),
            1.05f);

        if (!renderScene.addRenderAsset(std::move(assetData)) ||
            !renderScene.uploadPendingResources())
        {
            return false;
        }

        lightResources.clearAllLights();

        DirectionalLight sunLight{};
        sunLight.direction = glm::normalize(glm::vec3(-0.45f, -1.0f, -0.3f));
        sunLight.intensity = 3.2f;
        sunLight.color = glm::vec3(1.0f, 0.97f, 0.92f);
        sunLight.shadow.enabled = true;
        sunLight.shadow.type = ShadowType::CSM;
        sunLight.shadow.resolution = 2048;
        sunLight.shadow.cascadeCount = MaxShadowCascades;
        sunLight.shadow.depthBias = 0.0015f;
        sunLight.shadow.normalBias = 0.01f;
        lightResources.addDirectionalLight(sunLight);

        PointLight highlightLight{};
        highlightLight.position = glm::vec3(-1.5f, 6.5f, 4.0f);
        highlightLight.intensity = 280.0f;
        highlightLight.color = glm::vec3(1.0f, 0.88f, 0.72f);
        highlightLight.range = 18.0f;
        highlightLight.shadow.enabled = false;
        lightResources.addPointLight(highlightLight);

        shadowResources.rebuildShadowData(
            lightResources.getMutableDirectionalLights(),
            lightResources.getMutablePointLights(),
            lightResources.getMutableSpotLights());
        lightResources.rebuildGPUData();
        lightResources.uploadGPUData();
        return true;
    }

    bool App::setupTestSceneAlphaBlendMode()
    {
        VulkanManager &vulkanManager = VulkanManager::getInstance();
        renderScene.init(
            vulkanManager.getDevice(),
            vulkanManager.getAllocator(),
            UploadManager::getInstance());
        isRenderSceneInitialized = true;

        RenderAssetData assetData{};
        if (!GltfLoader::loadGltfModel(
                "assets/AlphaBlendModeTest/AlphaBlendModeTest.glb",
                assetData))
        {
            return false;
        }

        // The upstream model spans roughly y = [-0.1, 2.3]. Center it on the
        // renderer's current y = 4 camera target without changing its scale.
        const glm::mat4 sceneTransform = glm::translate(
            glm::mat4(1.0f),
            glm::vec3(0.0f, 2.8f, 0.0f));
        for (RenderableData &renderable : assetData.renderables)
        {
            renderable.worldTransform = sceneTransform * renderable.worldTransform;
        }

        if (!renderScene.addRenderAsset(std::move(assetData)) ||
            !renderScene.uploadPendingResources())
        {
            return false;
        }

        setupTransparencyTestLighting(lightResources, shadowResources);
        return true;
    }

    bool App::setupTestSceneTransparencyShowcase()
    {
        VulkanManager &vulkanManager = VulkanManager::getInstance();
        renderScene.init(
            vulkanManager.getDevice(),
            vulkanManager.getAllocator(),
            UploadManager::getInstance());
        isRenderSceneInitialized = true;

        RenderAssetData assetData{};

        auto addMaterial = [&assetData](
                               const glm::vec4 &baseColor,
                               MaterialAlphaMode alphaMode,
                               float alphaCutoff,
                               bool doubleSided) -> int32_t
        {
            const int32_t materialIndex = static_cast<int32_t>(assetData.materials.size());
            PBRMaterial material{};
            material.baseColorFactor = baseColor;
            material.metallicFactor = 0.0f;
            material.roughnessFactor = 0.58f;
            material.alphaMode = alphaMode;
            material.alphaCutoff = alphaCutoff;
            material.doubleSided = doubleSided;
            assetData.materials.push_back(material);
            return materialIndex;
        };

        const int32_t groundMaterialIndex = addMaterial(
            glm::vec4(0.10f, 0.12f, 0.15f, 1.0f),
            MaterialAlphaMode::Opaque,
            0.5f,
            false);
        const int32_t backdropMaterialIndex = addMaterial(
            glm::vec4(0.018f, 0.024f, 0.035f, 1.0f),
            MaterialAlphaMode::Opaque,
            0.5f,
            false);
        const int32_t occluderMaterialIndex = addMaterial(
            glm::vec4(0.82f, 0.86f, 0.92f, 1.0f),
            MaterialAlphaMode::Opaque,
            0.5f,
            false);

        const int32_t redBlendMaterialIndex = addMaterial(
            glm::vec4(0.95f, 0.08f, 0.06f, 0.42f),
            MaterialAlphaMode::Blend,
            0.5f,
            true);
        const int32_t greenBlendMaterialIndex = addMaterial(
            glm::vec4(0.08f, 0.92f, 0.20f, 0.42f),
            MaterialAlphaMode::Blend,
            0.5f,
            true);
        const int32_t blueBlendMaterialIndex = addMaterial(
            glm::vec4(0.06f, 0.22f, 0.98f, 0.42f),
            MaterialAlphaMode::Blend,
            0.5f,
            true);
        const int32_t cyanBlendMaterialIndex = addMaterial(
            glm::vec4(0.05f, 0.90f, 0.92f, 0.30f),
            MaterialAlphaMode::Blend,
            0.5f,
            true);
        const int32_t magentaBlendMaterialIndex = addMaterial(
            glm::vec4(0.92f, 0.08f, 0.82f, 0.52f),
            MaterialAlphaMode::Blend,
            0.5f,
            true);
        const int32_t yellowBlendMaterialIndex = addMaterial(
            glm::vec4(0.95f, 0.78f, 0.06f, 0.68f),
            MaterialAlphaMode::Blend,
            0.5f,
            true);

        // Constant-alpha cards make the expected alpha-mode result independent
        // of texture sampling: visible, discarded, visible, half-transparent.
        const int32_t opaqueAlphaZeroMaterialIndex = addMaterial(
            glm::vec4(0.05f, 0.85f, 0.95f, 0.0f),
            MaterialAlphaMode::Opaque,
            0.5f,
            false);
        const int32_t maskBelowCutoffMaterialIndex = addMaterial(
            glm::vec4(0.95f, 0.08f, 0.08f, 0.49f),
            MaterialAlphaMode::Mask,
            0.5f,
            false);
        const int32_t maskAboveCutoffMaterialIndex = addMaterial(
            glm::vec4(0.08f, 0.95f, 0.12f, 0.51f),
            MaterialAlphaMode::Mask,
            0.5f,
            false);
        const int32_t blendHalfMaterialIndex = addMaterial(
            glm::vec4(0.95f, 0.72f, 0.08f, 0.5f),
            MaterialAlphaMode::Blend,
            0.5f,
            false);

        auto addMesh = [&assetData](MeshData &&mesh) -> uint32_t
        {
            const uint32_t meshIndex = static_cast<uint32_t>(assetData.meshes.size());
            assetData.meshes.push_back(std::move(mesh));
            return meshIndex;
        };

        const uint32_t groundMeshIndex = addMesh(GeometryFactory::createPlane(
            glm::vec2(18.0f, 14.0f),
            GeometryFactory::PlaneOrientation::XZ,
            groundMaterialIndex));
        const uint32_t backdropMeshIndex = addMesh(GeometryFactory::createBox(
            glm::vec3(18.0f, 9.0f, 0.2f),
            backdropMaterialIndex));
        const uint32_t occluderMeshIndex = addMesh(GeometryFactory::createBox(
            glm::vec3(0.75f, 5.2f, 0.7f),
            occluderMaterialIndex));
        const uint32_t redPanelMeshIndex = addMesh(GeometryFactory::createPlane(
            glm::vec2(4.6f),
            GeometryFactory::PlaneOrientation::XY,
            redBlendMaterialIndex));
        const uint32_t greenPanelMeshIndex = addMesh(GeometryFactory::createPlane(
            glm::vec2(4.6f),
            GeometryFactory::PlaneOrientation::XY,
            greenBlendMaterialIndex));
        const uint32_t bluePanelMeshIndex = addMesh(GeometryFactory::createPlane(
            glm::vec2(4.6f),
            GeometryFactory::PlaneOrientation::XY,
            blueBlendMaterialIndex));

        const std::array<int32_t, 6> sphereMaterialIndices = {
            redBlendMaterialIndex,
            greenBlendMaterialIndex,
            blueBlendMaterialIndex,
            cyanBlendMaterialIndex,
            magentaBlendMaterialIndex,
            yellowBlendMaterialIndex,
        };
        std::array<uint32_t, 6> sphereMeshIndices{};
        for (uint32_t index = 0; index < sphereMaterialIndices.size(); ++index)
        {
            sphereMeshIndices[index] = addMesh(GeometryFactory::createUVSphere(
                0.58f,
                32,
                16,
                sphereMaterialIndices[index]));
        }
        const uint32_t opaqueSphereMeshIndex = addMesh(GeometryFactory::createUVSphere(
            0.58f,
            32,
            16,
            occluderMaterialIndex));

        const std::array<int32_t, 4> cardMaterialIndices = {
            opaqueAlphaZeroMaterialIndex,
            maskBelowCutoffMaterialIndex,
            maskAboveCutoffMaterialIndex,
            blendHalfMaterialIndex,
        };
        std::array<uint32_t, 4> cardMeshIndices{};
        for (uint32_t index = 0; index < cardMaterialIndices.size(); ++index)
        {
            cardMeshIndices[index] = addMesh(GeometryFactory::createBox(
                glm::vec3(1.05f, 1.05f, 0.22f),
                cardMaterialIndices[index]));
        }

        auto addRenderable = [&assetData](
                                 uint32_t meshIndex,
                                 const glm::vec3 &position,
                                 const glm::vec3 &scale,
                                 bool castsShadow)
        {
            RenderableData renderable{};
            renderable.meshIndex = meshIndex;
            renderable.worldTransform =
                glm::translate(glm::mat4(1.0f), position) *
                glm::scale(glm::mat4(1.0f), scale);
            renderable.castsShadow = castsShadow;
            assetData.renderables.push_back(renderable);
        };

        addRenderable(
            groundMeshIndex,
            glm::vec3(0.0f, 0.0f, 0.0f),
            glm::vec3(1.0f),
            true);
        addRenderable(
            backdropMeshIndex,
            glm::vec3(0.0f, 4.5f, -4.0f),
            glm::vec3(1.0f),
            false);

        // Camera-facing layers are ordered red -> green -> blue from far to near.
        // The opaque bar sits between green and blue and must occlude only layers
        // behind its depth while the front blue layer continues to blend over it.
        addRenderable(
            redPanelMeshIndex,
            glm::vec3(-4.1f, 4.2f, -1.25f),
            glm::vec3(1.0f),
            false);
        addRenderable(
            greenPanelMeshIndex,
            glm::vec3(-4.1f, 4.2f, 0.0f),
            glm::vec3(1.0f),
            false);
        addRenderable(
            occluderMeshIndex,
            glm::vec3(-4.1f, 4.2f, 0.62f),
            glm::vec3(1.0f),
            true);
        addRenderable(
            bluePanelMeshIndex,
            glm::vec3(-4.1f, 4.2f, 1.25f),
            glm::vec3(1.0f),
            false);

        // Left-to-right expected card states:
        // OPAQUE alpha=0 visible, MASK 0.49 discarded, MASK 0.51 visible,
        // BLEND alpha=0.5 translucent.
        for (uint32_t index = 0; index < cardMeshIndices.size(); ++index)
        {
            addRenderable(
                cardMeshIndices[index],
                glm::vec3(-6.0f + static_cast<float>(index) * 1.28f, 1.0f, 2.4f),
                glm::vec3(1.0f),
                true);
        }

        // Analytic OIT patch: use U (Uniform) and B (base-color validation).
        // Full overlap: accum.a=1, revealage=.25; HDR=(.375,0,.375)+.25*opaque.
        // Sample opaque separately with O; a black PBR material can still reflect light.
        const int32_t analyticBlack = addMaterial(glm::vec4(0, 0, 0, 1),
            MaterialAlphaMode::Opaque, 0.5f, true);
        assetData.materials[analyticBlack].metallicFactor = 1.0f;
        const int32_t analyticRed = addMaterial(glm::vec4(1, 0, 0, 0.5f),
            MaterialAlphaMode::Blend, 0.5f, true);
        const int32_t analyticBlue = addMaterial(glm::vec4(0, 0, 1, 0.5f),
            MaterialAlphaMode::Blend, 0.5f, true);
        const int32_t analyticZero = addMaterial(glm::vec4(0, 1, 0, 0),
            MaterialAlphaMode::Blend, 0.5f, true);
        const int32_t analyticOne = addMaterial(glm::vec4(0, 1, 0, 1),
            MaterialAlphaMode::Blend, 0.5f, true);
        const auto addAnalyticPlane = [&](int32_t material, const glm::vec2 &size,
            const glm::vec3 &position)
        {
            const uint32_t mesh = addMesh(GeometryFactory::createPlane(
                size, GeometryFactory::PlaneOrientation::XY, material));
            addRenderable(mesh, position, glm::vec3(1.0f), false);
        };
        addAnalyticPlane(analyticBlack, glm::vec2(4.0f, 1.4f), glm::vec3(1.2f, 1.0f, 1.7f));
        addAnalyticPlane(analyticRed, glm::vec2(1.0f), glm::vec3(0.0f, 1.0f, 2.0f));
        addAnalyticPlane(analyticBlue, glm::vec2(1.0f), glm::vec3(0.0f, 1.0f, 2.1f));
        addAnalyticPlane(analyticZero, glm::vec2(0.8f), glm::vec3(1.3f, 1.0f, 2.1f));
        addAnalyticPlane(analyticOne, glm::vec2(0.8f), glm::vec3(2.6f, 1.0f, 2.1f));

        const auto addPpllLayerLimitPatch = [&addMaterial, &addAnalyticPlane]()
        {
            constexpr uint32_t LayerCount = 32;
            constexpr float LayerAlpha = 0.08f;
            constexpr float LayerSpacing = 0.01f;
            const glm::vec3 patchOrigin(4.4f, 1.0f, 2.0f);
            const glm::vec2 planeSize(0.8f);

            // Reuse three materials so layer count changes do not consume material-table slots.
            const std::array<int32_t, 3> layerMaterials = {
                addMaterial(glm::vec4(1, 0, 0, LayerAlpha), MaterialAlphaMode::Blend, 0.5f, true),
                addMaterial(glm::vec4(0, 1, 0, LayerAlpha), MaterialAlphaMode::Blend, 0.5f, true),
                addMaterial(glm::vec4(0, 0, 1, LayerAlpha), MaterialAlphaMode::Blend, 0.5f, true),
            };
            // The overlap has 32 layers: default 64 preserves it; K=16 must flag sort overflow.
            for (uint32_t layer = 0; layer < LayerCount; ++layer)
            {
                addAnalyticPlane(layerMaterials[layer % layerMaterials.size()], planeSize,
                    patchOrigin + glm::vec3(0.0f, 0.0f, float(layer) * LayerSpacing));
            }
        };
        const auto addPpllCoverageMaskPatch = [&addMaterial, &addAnalyticPlane, analyticOne]()
        {
            const glm::vec3 backgroundPosition(6.0f, 1.0f, 2.0f);
            const glm::vec3 transparentPosition(6.0f, 1.0f, 2.1f);
            const glm::vec3 occluderPosition(5.7f, 1.0f, 2.2f);
            const glm::vec2 backgroundSize(1.4f, 1.2f);
            const glm::vec2 transparentSize(1.2f, 1.0f);
            const glm::vec2 occluderSize(0.6f, 1.0f);
            const int32_t opaqueRed = addMaterial(glm::vec4(1, 0, 0, 1), MaterialAlphaMode::Opaque, 0.5f, true);
            const int32_t opaqueBlue = addMaterial(glm::vec4(0, 0, 1, 1), MaterialAlphaMode::Opaque, 0.5f, true);

            // From the default camera: red opaque foreground, alpha=1 green BLEND, blue opaque background.
            // At the half-width silhouette, green must affect only samples surviving opaque depth.
            addAnalyticPlane(opaqueBlue, backgroundSize, backgroundPosition);
            addAnalyticPlane(analyticOne, transparentSize, transparentPosition);
            addAnalyticPlane(opaqueRed, occluderSize, occluderPosition);
        };
        addPpllLayerLimitPatch();
        addPpllCoverageMaskPatch();

        // Consolidated NVIDIA/Khronos-style OIT stress workload. A fixed 4x4x4
        // lattice gives 64 intersecting shells with deterministic color/opacity;
        // occasional opaque spheres verify depth rejection inside the cluster.
        constexpr uint32_t sphereAxisCount = 4;
        uint32_t sphereIndex = 0;
        for (uint32_t z = 0; z < sphereAxisCount; ++z)
        {
            for (uint32_t y = 0; y < sphereAxisCount; ++y)
            {
                for (uint32_t x = 0; x < sphereAxisCount; ++x)
                {
                    const glm::vec3 position(
                        4.2f + (static_cast<float>(x) - 1.5f) * 0.68f,
                        4.0f + (static_cast<float>(y) - 1.5f) * 0.68f,
                        -1.05f + static_cast<float>(z) * 0.68f);
                    const bool opaque = sphereIndex % 11 == 0;
                    const uint32_t meshIndex = opaque
                        ? opaqueSphereMeshIndex
                        : sphereMeshIndices[sphereIndex % sphereMeshIndices.size()];
                    addRenderable(
                        meshIndex,
                        position,
                        glm::vec3(1.0f),
                        opaque);
                    ++sphereIndex;
                }
            }
        }

        if (!renderScene.addRenderAsset(std::move(assetData)) ||
            !renderScene.uploadPendingResources())
        {
            return false;
        }

        setupTransparencyTestLighting(lightResources, shadowResources);
        return true;
    }

    bool App::setupTestSceneSponzaAtrium()
    {
        VulkanManager &vulkanManager = VulkanManager::getInstance();
        renderScene.init(
            vulkanManager.getDevice(),
            vulkanManager.getAllocator(),
            UploadManager::getInstance());
        isRenderSceneInitialized = true;

        RenderAssetData assetData{};
        if (!GltfLoader::loadGltfModel(
                "assets/sponza-atrium-3/source/Sponza.gltf",
                assetData))
        {
            return false;
        }

        if (!renderScene.addRenderAsset(std::move(assetData)) ||
            !renderScene.uploadPendingResources())
        {
            return false;
        }

        lightResources.clearAllLights();

        DirectionalLight sunLight{};
        sunLight.direction = glm::vec3(-0.35f, -1.0f, -0.25f);
        sunLight.intensity = 4.0f;
        sunLight.color = glm::vec3(1.0f, 0.96f, 0.88f);
        sunLight.shadow.enabled = true;
        sunLight.shadow.type = ShadowType::CSM;
        sunLight.shadow.resolution = 2048;
        sunLight.shadow.cascadeCount = MaxShadowCascades;
        sunLight.shadow.depthBias = 0.0015f;
        sunLight.shadow.normalBias = 0.01f;
        lightResources.addDirectionalLight(sunLight);

        PointLight pointLight{};
        pointLight.position = glm::vec3(0.0f, 4.5f, 0.0f);
        pointLight.intensity = 450.0f;
        pointLight.color = glm::vec3(1.0f, 0.82f, 0.62f);
        pointLight.range = 16.0f;
        pointLight.shadow.enabled = true;
        pointLight.shadow.type = ShadowType::ShadowCubemap;
        pointLight.shadow.resolution = 1024;
        pointLight.shadow.nearPlane = 0.1f;
        pointLight.shadow.farPlane = pointLight.range;
        pointLight.shadow.depthBias = 0.003f;
        pointLight.shadow.normalBias = 0.02f;
        lightResources.addPointLight(pointLight);

        SpotLight spotLight{};
        spotLight.position = glm::vec3(-4.5f, 8.5f, 3.0f);
        spotLight.direction = glm::normalize(glm::vec3(0.45f, -1.0f, -0.25f));
        spotLight.intensity = 650.0f;
        spotLight.color = glm::vec3(0.78f, 0.88f, 1.0f);
        spotLight.innerConeAngle = glm::radians(18.0f);
        spotLight.outerConeAngle = glm::radians(30.0f);
        spotLight.range = 24.0f;
        spotLight.shadow.enabled = true;
        spotLight.shadow.type = ShadowType::ShadowMap2D;
        spotLight.shadow.resolution = 1024;
        spotLight.shadow.nearPlane = 0.1f;
        spotLight.shadow.farPlane = spotLight.range;
        spotLight.shadow.depthBias = 0.002f;
        spotLight.shadow.normalBias = 0.015f;
        lightResources.addSpotLight(spotLight);

        shadowResources.rebuildShadowData(
            lightResources.getMutableDirectionalLights(),
            lightResources.getMutablePointLights(),
            lightResources.getMutableSpotLights());
        lightResources.rebuildGPUData();
        lightResources.uploadGPUData();
        return true;
    }

    bool App::setupTestSceneSponzaHighDetail()
    {
        VulkanManager &vulkanManager = VulkanManager::getInstance();
        renderScene.init(
            vulkanManager.getDevice(),
            vulkanManager.getAllocator(),
            UploadManager::getInstance());
        isRenderSceneInitialized = true;

        LOG_INFO("Loading Intel Sponza 2022 revision 003 with its original 4K textures.");
        RenderAssetData assetData{};
        if (!GltfLoader::loadGltfModel(
                "assets/main_sponza/NewSponza_Main_glTF_003.gltf",
                assetData))
        {
            return false;
        }

        // Keep the authored transforms, PBR textures, and BLEND dirt decals.
        LOG_INFO(
            "High-detail Sponza: {} meshes, {} renderables, {} materials, {} images.",
            assetData.meshes.size(),
            assetData.renderables.size(),
            assetData.materials.size(),
            assetData.images.size());
        if (!renderScene.addRenderAsset(std::move(assetData)) ||
            !renderScene.uploadPendingResources())
        {
            return false;
        }

        // PhysCamera001 and its target are inside the ground-floor courtyard.
        initialCameraPosition = glm::vec3(-8.80743f, 1.59221947f, -0.85825783f);
        initialCameraTarget = glm::vec3(-3.00422025f, 2.762083f, 0.237373278f);

        // The loader does not import KHR_lights_punctual; supply scene lighting here.
        lightResources.clearAllLights();

        DirectionalLight sunLight{};
        sunLight.direction = glm::normalize(glm::vec3(0.55f, -1.0f, 0.15f));
        sunLight.intensity = 4.0f;
        sunLight.color = glm::vec3(1.0f, 0.96f, 0.88f);
        sunLight.shadow.enabled = true;
        sunLight.shadow.type = ShadowType::CSM;
        sunLight.shadow.resolution = 2048;
        sunLight.shadow.cascadeCount = MaxShadowCascades;
        sunLight.shadow.depthBias = 0.0015f;
        sunLight.shadow.normalBias = 0.01f;
        lightResources.addDirectionalLight(sunLight);

        // Keep local fills unshadowed so this dense scene only renders the CSM casters.
        PointLight nearFillLight{};
        nearFillLight.position = glm::vec3(-8.0f, 3.5f, 0.0f);
        nearFillLight.intensity = 100.0f;
        nearFillLight.color = glm::vec3(1.0f, 0.88f, 0.72f);
        nearFillLight.range = 14.0f;
        nearFillLight.shadow.enabled = false;
        lightResources.addPointLight(nearFillLight);

        PointLight farFillLight{};
        farFillLight.position = glm::vec3(8.0f, 3.5f, 0.0f);
        farFillLight.intensity = 100.0f;
        farFillLight.color = glm::vec3(0.78f, 0.88f, 1.0f);
        farFillLight.range = 14.0f;
        farFillLight.shadow.enabled = false;
        lightResources.addPointLight(farFillLight);

        shadowResources.rebuildShadowData(
            lightResources.getMutableDirectionalLights(),
            lightResources.getMutablePointLights(),
            lightResources.getMutableSpotLights());
        lightResources.rebuildGPUData();
        lightResources.uploadGPUData();
        return true;
    }

    bool App::setupTestSceneSimpleHelmet()
    {
        VulkanManager &vulkanManager = VulkanManager::getInstance();
        renderScene.init(
            vulkanManager.getDevice(),
            vulkanManager.getAllocator(),
            UploadManager::getInstance());
        isRenderSceneInitialized = true;

        constexpr int32_t groundMaterialIndex = 0;
        constexpr int32_t roughSphereMaterialIndex = 1;
        constexpr int32_t mirrorCubeMaterialIndex = 2;
        constexpr int32_t metalSphereMaterialIndex = 3;

        RenderAssetData assetData{};

        // materials
        PBRMaterial groundMaterial{};
        groundMaterial.baseColorFactor = glm::vec4(0.18f, 0.20f, 0.22f, 1.0f);
        groundMaterial.metallicFactor = 0.0f;
        groundMaterial.roughnessFactor = 0.92f;
        assetData.materials.push_back(groundMaterial);

        PBRMaterial roughSphereMaterial{};
        roughSphereMaterial.baseColorFactor = glm::vec4(0.65f, 0.10f, 0.06f, 1.0f);
        roughSphereMaterial.metallicFactor = 0.0f;
        roughSphereMaterial.roughnessFactor = 0.72f;
        assetData.materials.push_back(roughSphereMaterial);

        PBRMaterial mirrorCubeMaterial{};
        mirrorCubeMaterial.baseColorFactor = glm::vec4(0.92f, 0.92f, 0.95f, 1.0f);
        mirrorCubeMaterial.metallicFactor = 1.0f;
        mirrorCubeMaterial.roughnessFactor = 0.08f;
        assetData.materials.push_back(mirrorCubeMaterial);

        PBRMaterial metalSphereMaterial{};
        metalSphereMaterial.baseColorFactor = glm::vec4(0.83f, 0.36f, 0.08f, 1.0f);
        metalSphereMaterial.metallicFactor = 0.9f;
        metalSphereMaterial.roughnessFactor = 0.28f;
        assetData.materials.push_back(metalSphereMaterial);

        // meshes
        assetData.meshes.push_back(GeometryFactory::createPlane(
            glm::vec2(24.0f, 16.0f),
            GeometryFactory::PlaneOrientation::XZ,
            groundMaterialIndex));
        assetData.meshes.push_back(GeometryFactory::createUVSphere(
            1.25f,
            48,
            24,
            roughSphereMaterialIndex));
        assetData.meshes.push_back(GeometryFactory::createCube(
            2.5f,
            mirrorCubeMaterialIndex));
        assetData.meshes.push_back(GeometryFactory::createUVSphere(
            1.25f,
            48,
            24,
            metalSphereMaterialIndex));

        // renderables
        RenderableData groundRenderable{};
        groundRenderable.meshIndex = 0;
        groundRenderable.castsShadow = true;
        assetData.renderables.push_back(groundRenderable);

        RenderableData leftSphereRenderable{};
        leftSphereRenderable.meshIndex = 1;
        leftSphereRenderable.worldTransform = glm::translate(
            glm::mat4(1.0f),
            glm::vec3(-3.5f, 2.4f, 0.0f));
        leftSphereRenderable.castsShadow = true;
        assetData.renderables.push_back(leftSphereRenderable);

        RenderableData centerCubeRenderable{};
        centerCubeRenderable.meshIndex = 2;
        centerCubeRenderable.worldTransform = glm::translate(
            glm::mat4(1.0f),
            glm::vec3(0.0f, 2.4f, 0.0f));
        centerCubeRenderable.castsShadow = true;
        assetData.renderables.push_back(centerCubeRenderable);

        RenderableData rightSphereRenderable{};
        rightSphereRenderable.meshIndex = 3;
        rightSphereRenderable.worldTransform = glm::translate(
            glm::mat4(1.0f),
            glm::vec3(3.5f, 2.4f, 0.0f));
        rightSphereRenderable.castsShadow = true;
        assetData.renderables.push_back(rightSphereRenderable);

        RenderAssetData helmetAssetData{};
        if (!GltfLoader::loadGltfModel(
                "assets/damaged_helmet_source_glb/scene.gltf",
                helmetAssetData))
        {
            return false;
        }

        const glm::mat4 helmetSceneTransform =
            glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.3f, 4.5f)) *
            glm::scale(glm::mat4(1.0f), glm::vec3(1.4f));
        for (RenderableData &helmetRenderable : helmetAssetData.renderables)
        {
            helmetRenderable.worldTransform =
                helmetSceneTransform * helmetRenderable.worldTransform;
            helmetRenderable.castsShadow = true;
        }

        if (!renderScene.addRenderAsset(std::move(assetData)) ||
            !renderScene.addRenderAsset(std::move(helmetAssetData)) ||
            !renderScene.uploadPendingResources())
        {
            return false;
        }

        // lighting
        lightResources.clearAllLights();

        DirectionalLight sunLight{};
        sunLight.direction = glm::normalize(glm::vec3(-0.45f, -1.0f, -0.35f));
        sunLight.intensity = 3.5f;
        sunLight.color = glm::vec3(1.0f);
        sunLight.shadow.enabled = true;
        sunLight.shadow.type = ShadowType::CSM;
        sunLight.shadow.resolution = 2048;
        sunLight.shadow.cascadeCount = MaxShadowCascades;
        sunLight.shadow.depthBias = 0.0015f;
        sunLight.shadow.normalBias = 0.01f;
        lightResources.addDirectionalLight(sunLight);

        PointLight leftPointLight{};
        leftPointLight.position = glm::vec3(-4.5f, 5.0f, 3.0f);
        leftPointLight.intensity = 140.0f;
        leftPointLight.color = glm::vec3(1.0f, 0.12f, 0.05f);
        leftPointLight.range = 9.0f;
        leftPointLight.shadow.enabled = true;
        leftPointLight.shadow.type = ShadowType::ShadowCubemap;
        leftPointLight.shadow.resolution = 512;
        leftPointLight.shadow.nearPlane = 0.1f;
        leftPointLight.shadow.farPlane = leftPointLight.range;
        leftPointLight.shadow.depthBias = 0.003f;
        leftPointLight.shadow.normalBias = 0.02f;
        lightResources.addPointLight(leftPointLight);

        PointLight rightPointLight{};
        rightPointLight.position = glm::vec3(4.5f, 4.5f, 2.5f);
        rightPointLight.intensity = 140.0f;
        rightPointLight.color = glm::vec3(0.08f, 0.22f, 1.0f);
        rightPointLight.range = 9.0f;
        rightPointLight.shadow.enabled = true;
        rightPointLight.shadow.type = ShadowType::ShadowCubemap;
        rightPointLight.shadow.resolution = 512;
        rightPointLight.shadow.nearPlane = 0.1f;
        rightPointLight.shadow.farPlane = rightPointLight.range;
        rightPointLight.shadow.depthBias = 0.003f;
        rightPointLight.shadow.normalBias = 0.02f;
        lightResources.addPointLight(rightPointLight);

        const glm::vec3 leftSpherePosition(-3.5f, 2.4f, 0.0f);
        const glm::vec3 centerCubePosition(0.0f, 2.4f, 0.0f);
        const glm::vec3 rightSpherePosition(3.5f, 2.4f, 0.0f);

        SpotLight leftSpotLight{};
        leftSpotLight.position = glm::vec3(-5.5f, 7.5f, 4.5f);
        leftSpotLight.direction = glm::normalize(leftSpherePosition - leftSpotLight.position);
        leftSpotLight.intensity = 260.0f;
        leftSpotLight.color = glm::vec3(1.0f, 0.55f, 0.12f);
        leftSpotLight.innerConeAngle = glm::radians(14.0f);
        leftSpotLight.outerConeAngle = glm::radians(25.0f);
        leftSpotLight.range = 12.0f;
        leftSpotLight.shadow.enabled = true;
        leftSpotLight.shadow.type = ShadowType::ShadowMap2D;
        leftSpotLight.shadow.resolution = 1024;
        leftSpotLight.shadow.nearPlane = 0.1f;
        leftSpotLight.shadow.farPlane = leftSpotLight.range;
        leftSpotLight.shadow.depthBias = 0.002f;
        leftSpotLight.shadow.normalBias = 0.015f;
        lightResources.addSpotLight(leftSpotLight);

        SpotLight centerSpotLight{};
        centerSpotLight.position = glm::vec3(0.0f, 8.0f, 4.5f);
        centerSpotLight.direction = glm::normalize(centerCubePosition - centerSpotLight.position);
        centerSpotLight.intensity = 260.0f;
        centerSpotLight.color = glm::vec3(0.18f, 1.0f, 0.32f);
        centerSpotLight.innerConeAngle = glm::radians(14.0f);
        centerSpotLight.outerConeAngle = glm::radians(25.0f);
        centerSpotLight.range = 12.0f;
        centerSpotLight.shadow.enabled = true;
        centerSpotLight.shadow.type = ShadowType::ShadowMap2D;
        centerSpotLight.shadow.resolution = 1024;
        centerSpotLight.shadow.nearPlane = 0.1f;
        centerSpotLight.shadow.farPlane = centerSpotLight.range;
        centerSpotLight.shadow.depthBias = 0.002f;
        centerSpotLight.shadow.normalBias = 0.015f;
        lightResources.addSpotLight(centerSpotLight);

        SpotLight rightSpotLight{};
        rightSpotLight.position = glm::vec3(5.5f, 7.5f, 4.5f);
        rightSpotLight.direction = glm::normalize(rightSpherePosition - rightSpotLight.position);
        rightSpotLight.intensity = 260.0f;
        rightSpotLight.color = glm::vec3(0.45f, 0.16f, 1.0f);
        rightSpotLight.innerConeAngle = glm::radians(14.0f);
        rightSpotLight.outerConeAngle = glm::radians(25.0f);
        rightSpotLight.range = 12.0f;
        rightSpotLight.shadow.enabled = true;
        rightSpotLight.shadow.type = ShadowType::ShadowMap2D;
        rightSpotLight.shadow.resolution = 1024;
        rightSpotLight.shadow.nearPlane = 0.1f;
        rightSpotLight.shadow.farPlane = rightSpotLight.range;
        rightSpotLight.shadow.depthBias = 0.002f;
        rightSpotLight.shadow.normalBias = 0.015f;
        lightResources.addSpotLight(rightSpotLight);

        shadowResources.rebuildShadowData(
            lightResources.getMutableDirectionalLights(),
            lightResources.getMutablePointLights(),
            lightResources.getMutableSpotLights());
        lightResources.rebuildGPUData();
        lightResources.uploadGPUData();
        return true;
    }

} // namespace rmRenderer

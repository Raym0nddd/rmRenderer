#pragma once
#include <filesystem>
#include <optional>
#include <vector>
#include "render_resource.hpp"

namespace rmRenderer
{
    struct EnvironmentSettings
    {
        std::optional<std::filesystem::path> iblPath;
        glm::vec3 backgroundSrgb{0.0f};
        bool showSkybox = false;
    };

    struct IBLResource
    {
        GPUImage environmentCubemap{}; // cubemap, HDR, sampled
        GPUImage irradianceMap{};      // cubemap, low resolution
        GPUImage prefilteredMap{};     // cubemap, mip-chain
        GPUImage brdfLUT{};            // 2D texture

        vk::Sampler cubeSampler = nullptr;
        vk::Sampler brdfLUTSampler = nullptr;

        uint32_t prefilteredMapMipLevels;
    };

    class IBL
    {
    public:
        IBL() = default;
        ~IBL() = default;

        void init(std::filesystem::path equirectangularImagePath);
        void initBlack();
        bool getIBLResource(IBLResource &resource) const;
        void cleanup();

    private:
        static constexpr uint32_t environmentCubemapSize = 512;
        static constexpr uint32_t irradianceMapSize = 32;
        static constexpr uint32_t prefilteredMapSize = 128;
        static constexpr uint32_t brdfLUTSize = 512;
        static constexpr vk::Format hdrFormat = vk::Format::eR16G16B16A16Sfloat;
        static constexpr vk::Format brdfLUTFormat = vk::Format::eR16G16Sfloat;

        bool isProcessed = false;
        Image equirectangularImage;
        GPUImage equirectangularGPUImage{};
        vk::Sampler equirectangularSampler = nullptr;
        IBLResource iblResource;

        struct PushConstantsCubemap
        {
            uint32_t size;
        };

        struct PushConstantsEnvMap
        {
            uint32_t size;
            float roughness;
            uint32_t sampleCount;
        };

        struct PushConstantsBRDFLUT
        {
            uint32_t width;
            uint32_t height;
            uint32_t sampleCount;
        };

        enum class IBLMapType
        {
            EnvironmentCubemap = 0,
            IrradianceMap,
            PrefilteredMap,
            BRDFLUT,
            COUNT
        };

        static constexpr uint32_t toIndex(IBLMapType type) { return static_cast<uint32_t>(type); }
        static constexpr uint32_t IBLMapTypeCount = static_cast<uint32_t>(IBLMapType::COUNT);

        vk::Device device = nullptr;
        VmaAllocator allocator = nullptr;
        vk::DescriptorSetLayout descriptorSetLayout[IBLMapTypeCount]{}; // one for each map type
        vk::DescriptorPool descriptorPool = nullptr;
        vk::DescriptorSet descriptorSet[IBLMapTypeCount]{};
        
        vk::DescriptorPool prefilteredMapDescriptorPool = nullptr;
        std::vector<vk::DescriptorSet> prefilteredMapDescriptorSets;
        std::vector<vk::ImageView> prefilteredMapMipViews;
        vk::PipelineLayout pipelineLayout[IBLMapTypeCount]{};
        vk::Pipeline pipeline[IBLMapTypeCount]{};

        bool initIBLResources();
        bool createIBLTexture();
        bool createSamplersAndBrdfLutTexture();
        bool createDescriptorSetLayout();
        bool createDescriptorSet();
        bool createPipelineLayout();
        bool createPipelines();

        bool loadEquirectangularImage(const std::filesystem::path &imagePath, Image &image);
        bool createCubemapFromEquirectangular();
        bool createIrradianceMap();
        bool createPrefilteredMap();
        bool createBRDFLUT();
    };
}; // namespace rmRenderer

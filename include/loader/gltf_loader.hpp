#pragma once
#include "render_resource.hpp"

#include <filesystem>

namespace rmRenderer::GltfLoader
{
    bool loadGltfModel(
        const std::filesystem::path &filepath,
        RenderAssetData &outAssetData);
}

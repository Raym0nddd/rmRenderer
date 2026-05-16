#pragma once
#include "render_resource.hpp"

#include <filesystem>
#include <tiny_gltf.h>

namespace GLTFLoader
{
    // Function to load a GLTF file and convert it to our internal representation
    bool LoadGLTFModel(
        const std::filesystem::path& filepath,
        std::vector<rmRenderer::Renderable>& renderables,
        std::vector<rmRenderer::Mesh>& meshes, 
        std::vector<rmRenderer::PBRMaterial>& materials,
        std::vector<rmRenderer::Image>& images,
        std::vector<rmRenderer::Sampler>& samplers);
}
#pragma once
#include "macro.hpp"

#include <cstring>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <shaderc/shaderc.hpp>
#include <span>
#include <string>

#ifdef NDEBUG
#pragma comment(lib, "shaderc_combined.lib")
#else
#pragma comment(lib, "shaderc_shared.lib")
#endif

namespace rmRenderer
{
    class GlslCompiler
    {
        struct Includer : public shaderc::CompileOptions::IncluderInterface
        {
            shaderc_include_result *GetInclude(
                const char *requested_source,
                shaderc_include_type,
                const char *requesting_source,
                size_t) override
            {
                std::filesystem::path requestingPath(requesting_source);
                std::filesystem::path includePath = requestingPath.parent_path() / requested_source;

                std::string content;
                loadShaderFile(includePath.string().c_str(), content);

                shaderc_include_result *result = new shaderc_include_result;
                // Preserve the real parent directory for nested includes:
                // shaders/pbr_forward.frag -> common/forward_surface.glsl -> forward_scene.glsl.
                // shaderc borrows this name until ReleaseInclude(), so the result owns its copy.
                std::string sourceName = std::filesystem::absolute(includePath).lexically_normal().string();
                char *sourceNameBuffer = new char[sourceName.size() + 1];
                std::memcpy(sourceNameBuffer, sourceName.c_str(), sourceName.size() + 1);
                result->source_name = sourceNameBuffer;
                result->source_name_length = sourceName.size();

                // Source contents have the same callback lifetime as the resolved source name.
                char *contentBuffer = new char[content.size() + 1];
                std::memcpy(contentBuffer, content.c_str(), content.size() + 1);
                result->content = contentBuffer;
                result->content_length = content.size();

                return result;
            }

            void ReleaseInclude(shaderc_include_result *data) override
            {
                delete[] data->source_name;
                delete[] data->content;
                delete data;
            }
        };

        shaderc::Compiler compiler;
        shaderc::CompileOptions options;
        shaderc::SpvCompilationResult result;

        static void loadShaderFile(const char *filePath, std::string &outShaderCode)
        {
            std::ifstream shaderFile(filePath, std::ios::ate | std::ios::binary);
            if (!shaderFile.is_open())
            {
                LOG_ERROR("Failed to open shader file: {}", filePath);
                return;
            }

            size_t fileSize = static_cast<size_t>(shaderFile.tellg());
            outShaderCode.resize(fileSize);
            shaderFile.seekg(0);
            shaderFile.read(outShaderCode.data(), fileSize);
            shaderFile.close();
        }

    public:
        GlslCompiler()
        {
            options.SetOptimizationLevel(shaderc_optimization_level_performance);
            options.SetIncluder(std::make_unique<Includer>());
        }

        std::span<const uint32_t> operator()(
            std::span<const char> code,
            const char *filepath,
            const char *entry = "main")
        {
            result = compiler.CompileGlslToSpv(
                code.data(), code.size(),
                shaderc_glsl_infer_from_source,
                filepath, entry, options);

            if (result.GetCompilationStatus() != shaderc_compilation_status_success)
            {
                LOG_ERROR("Shader compilation failed for {}: {}", filepath, result.GetErrorMessage());
                return {};
            }

            return std::span<const uint32_t>(result.cbegin(), result.cend());
        }

        std::span<const uint32_t> operator()(
            const char *filepath,
            const char *entry = "main")
        {
            std::string shaderCode;
            loadShaderFile(filepath, shaderCode);
            if (shaderCode.empty())
            {
                LOG_ERROR("Shader file is empty: {}", filepath);
                return {};
            }

            return operator()(shaderCode, filepath, entry);
        }
    };
} // namespace rmRenderer

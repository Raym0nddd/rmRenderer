#pragma once

#include "my_vulkan.hpp"
#include <cassert>
#include <spdlog/spdlog.h>

#if defined(NDEBUG)
#define RMRENDERER_ENABLE_ASSERTS 0
#else
#define RMRENDERER_ENABLE_ASSERTS 1
#endif
#define RMRENDERER_ENABLE_VULKAN_DEBUG_UTILS 1

#define RMRENDERER_ENABLE_MESH_TRACE 0
#define RMRENDERER_ENABLE_IMAGE_TRACE 0
#define RMRENDERER_ENABLE_GPU_SELECTION_TRACE 0
#define RMRENDERER_ENABLE_MATERIAL_TRACE 0
#define RMRENDERER_ENABLE_IBL_TRACE 0
#define RMRENDERER_ENABLE_QUERY_TRACE 0
#define RMRENDERER_ENABLE_VERBOSE_VALIDATION_TRACE 0    // for Vulkan validation layers

#ifndef RMRENDERER_ENABLE_RDC_DEBUG
#define RMRENDERER_ENABLE_RDC_DEBUG 0
#endif

#ifndef RM_FUNCTION_NAME
#define RM_FUNCTION_NAME SPDLOG_FUNCTION
#endif

#define LOG_TRACE(...) spdlog::trace(__VA_ARGS__)
#define LOG_INFO(...) spdlog::info(__VA_ARGS__)
#define LOG_WARN(...) spdlog::warn(__VA_ARGS__)
#define LOG_ERROR(...) spdlog::error(__VA_ARGS__)

#if RMRENDERER_ENABLE_MESH_TRACE
#define LOG_MESH_TRACE(...) LOG_TRACE(__VA_ARGS__)
#else
#define LOG_MESH_TRACE(...) ((void)0)
#endif

#if RMRENDERER_ENABLE_IMAGE_TRACE
#define LOG_IMAGE_TRACE(...) LOG_TRACE(__VA_ARGS__)
#else
#define LOG_IMAGE_TRACE(...) ((void)0)
#endif

#if RMRENDERER_ENABLE_GPU_SELECTION_TRACE
#define LOG_GPU_SELECTION_TRACE(...) LOG_TRACE(__VA_ARGS__)
#else
#define LOG_GPU_SELECTION_TRACE(...) ((void)0)
#endif

#if RMRENDERER_ENABLE_MATERIAL_TRACE
#define LOG_MATERIAL_TRACE(...) LOG_TRACE(__VA_ARGS__)
#else
#define LOG_MATERIAL_TRACE(...) ((void)0)
#endif

#if RMRENDERER_ENABLE_IBL_TRACE
#define LOG_IBL_TRACE(...) LOG_TRACE(__VA_ARGS__)
#else
#define LOG_IBL_TRACE(...) ((void)0)
#endif

#if RMRENDERER_ENABLE_QUERY_TRACE
#define LOG_QUERY_TRACE(...) LOG_TRACE(__VA_ARGS__)
#else
#define LOG_QUERY_TRACE(...) ((void)0)
#endif

#if RMRENDERER_ENABLE_ASSERTS
#define RM_ASSERT(condition, ...)        \
    do                                   \
    {                                    \
        if (!(condition))                \
        {                                \
            LOG_ERROR(__VA_ARGS__);      \
            assert(false && #condition); \
        }                                \
    } while (false)
#define RM_DEBUG_BREAK(message) assert(false && message)
#else
#define RM_ASSERT(condition, ...) ((void)0)
#define RM_DEBUG_BREAK(message) ((void)0)
#endif

#define VK_CHECK(result)                                             \
    do                                                               \
    {                                                                \
        const vk::Result rmResult = static_cast<vk::Result>(result); \
        if (rmResult != vk::Result::eSuccess)                        \
        {                                                            \
            LOG_ERROR("Vulkan error: {}", vk::to_string(rmResult)); \
            RM_DEBUG_BREAK("VK_CHECK failed");                      \
        }                                                            \
    } while (false)

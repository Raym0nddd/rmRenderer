#pragma once

#include <cassert>
#include <vulkan/vulkan.hpp>
#include <spdlog/spdlog.h>

#if defined(NDEBUG)
#define RMRENDERER_ENABLE_ASSERTS 0
#else
#define RMRENDERER_ENABLE_ASSERTS 1
#endif

#ifndef RM_FUNCTION_NAME
#define RM_FUNCTION_NAME SPDLOG_FUNCTION
#endif

#define LOG_TRACE(...) spdlog::trace(__VA_ARGS__)
#define LOG_INFO(...) spdlog::info(__VA_ARGS__)
#define LOG_WARN(...) spdlog::warn(__VA_ARGS__)

#if RMRENDERER_ENABLE_ASSERTS
#define LOG_ERROR(...)                                                                  \
    do                                                                                  \
    {                                                                                   \
        spdlog::error("[{}:{} {}] " __VA_ARGS__, __FILE__, __LINE__, RM_FUNCTION_NAME); \
        assert(false && "LOG_ERROR triggered");                                         \
    } while (false)
#else
#define LOG_ERROR(...)                                                                  \
    do                                                                                  \
    {                                                                                   \
        spdlog::error("[{}:{} {}] " __VA_ARGS__, __FILE__, __LINE__, RM_FUNCTION_NAME); \
    } while (false)
#endif

#if RMRENDERER_ENABLE_ASSERTS
#define RM_ASSERT(condition, ...)   \
    do                              \
    {                               \
        if (!(condition))           \
        {                           \
            LOG_ERROR(__VA_ARGS__); \
        }                           \
    } while (false)
#else
#define RM_ASSERT(condition, ...) ((void)0)
#endif

#define VK_CHECK(result)                                                                   \
    do                                                                                     \
    {                                                                                      \
        if (result != vk::Result::eSuccess)                                                \
        {                                                                                  \
            LOG_ERROR("Vulkan error: {}", vk::to_string(static_cast<vk::Result>(result))); \
        }                                                                                  \
    } while (false)
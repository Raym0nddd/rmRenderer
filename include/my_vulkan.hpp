#pragma once

// use RM_ASSERT and LOG_ERROR instead of that of vulkan.hpp
#ifndef MY_VULKAN_HPP
#define MY_VULKAN_HPP
#define VULKAN_HPP_NO_EXCEPTIONS
#define VULKAN_HPP_ASSERT_ON_RESULT(...) ((void)0)
#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#endif // MY_VULKAN_HPP

#include <vulkan/vulkan.hpp>
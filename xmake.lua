add_rules("mode.debug", "mode.release")
add_defines("VK_RESULT_THROW")
add_defines("VMA_STATIC_VULKAN_FUNCTIONS=0", "VMA_DYNAMIC_VULKAN_FUNCTIONS=1")

set_languages("c++20")

-- basic
add_requires("glfw")
add_requires("imgui")
add_requires("imguizmo")

-- model loader
add_requires("tinyobjloader")
add_requires("tinygltf")

-- local third party
-- includes("thirdparty")

target("rmRenderer")
    set_kind("binary")
    set_default(true)

    add_includedirs("include")
    add_files("src/**.cpp")
    
    add_packages("glfw", "imgui", "imguizmo", "tinyobjloader", "tinygltf")
    
    -- add_deps("rm_thirdparty")
    
    -- Vulkan SDK
    add_includedirs("$(env VULKAN_SDK)/include", {public = true})
    -- add_linkdirs("$(env VULKAN_SDK)/Lib", {public = true})
    -- add_links("vulkan-1", {public = true})

    if is_mode("debug") then
        set_rundir("$(projectdir)")
    end

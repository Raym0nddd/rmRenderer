add_rules("mode.debug", "mode.release")

set_languages("c++20")

option("rdc_debug")
    set_default(false)
    set_showmenu(true)
    set_description("Enable in-application RenderDoc capture control")
option_end()

-- basic
add_requires("glfw")
add_requires("imgui v1.92.7", {configs = {glfw = true, vulkan_no_proto = true}})
add_requires("imguizmo")
add_requireconfs("imguizmo.imgui", {
    override = true,
    version = "v1.92.7",
    configs = {glfw = true, vulkan_no_proto = true}
})
add_requires("spdlog")
add_requires("stb")
add_requires("tinyexr")

-- model loader
add_requires("tinyobjloader")
add_requires("tinygltf")
add_requires("nlohmann_json")

-- local third party
-- includes("thirdparty")

target("rmRenderer")
    set_kind("binary")
    set_default(true)

    add_includedirs("include")
    add_files("src/**.cpp")

    if has_config("rdc_debug") then
        local renderdoc_dir = os.getenv("RENDERDOC_DIR") or "C:/Program Files/RenderDoc"
        local renderdoc_header = path.join(renderdoc_dir, "renderdoc_app.h")
        if not os.isfile(renderdoc_header) then
            os.raise(
                "rdc_debug requires renderdoc_app.h; set RENDERDOC_DIR to the RenderDoc install directory")
        end
        add_defines("RMRENDERER_ENABLE_RDC_DEBUG=1")
        add_includedirs(renderdoc_dir)
    end
    
    add_packages(
        "glfw", 
        "imgui", 
        "imguizmo", 
        "tinyobjloader", 
        "tinygltf",
        "nlohmann_json",
        "spdlog",
        "stb",
        "tinyexr"
    ) 
    
    -- add_deps("rm_thirdparty")
    
    -- Vulkan SDK
    add_includedirs("$(env VULKAN_SDK)/include", {public = true})
    add_linkdirs("$(env VULKAN_SDK)/Lib", {public = true})
    -- add_links("vulkan-1", {public = true})

    if is_mode("debug") then
        set_rundir("$(projectdir)")
    end

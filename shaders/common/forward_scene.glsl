#ifndef RM_FORWARD_SCENE_GLSL
#define RM_FORWARD_SCENE_GLSL

layout(constant_id = 0) const uint MAX_DIRECTIONAL_LIGHTS = 4;
layout(constant_id = 1) const uint MAX_POINT_LIGHTS = 16;
layout(constant_id = 2) const uint MAX_SPOT_LIGHTS = 16;
layout(constant_id = 3) const uint MAX_MATERIALS = 64;
layout(constant_id = 4) const uint MAX_TEXTURES = 128;
layout(constant_id = 5) const uint MAX_SAMPLERS = 32;
layout(constant_id = 6) const uint RENDER_DOMAIN = 0;
layout(constant_id = 7) const bool REFLECTIONS_ENABLED = false;
layout(constant_id = 8) const bool USE_SURFACE_CACHE = false;

const uint RENDER_DOMAIN_OPAQUE = 0u;
const uint RENDER_DOMAIN_MASK = 1u;
const uint RENDER_DOMAIN_BLEND = 2u;
const uint RENDER_DOMAIN_WEIGHTED_BLEND = 3u;
const uint RENDER_DOMAIN_PPLL_GATHER = 4u;

const uint INVALID_SHADOW_INDEX = 0xffffffffu;

#include "material.glsl"
#include "light.glsl"

// Interpolated geometry inputs shared by Forward and PPLL Gather.
layout(location = 0) centroid in vec3 inPos;
layout(location = 1) centroid in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) centroid in vec3 inTangent;
layout(location = 4) centroid in vec3 inBitangent;
layout(location = 5) in vec4 inCurrentClip;
layout(location = 6) in vec4 inPreviousClip;

// Match ForwardLightingPass::PushConstants; offsets are shared by all Forward pipelines.
layout(push_constant) uniform PushConstants
{
    mat4 model;
    uint matIndex;
    layout(offset = 68) uint weightMode;
    layout(offset = 72) uint debugFlags;
    layout(offset = 76) float depthScale;
    layout(offset = 80) float alphaScale;
    layout(offset = 84) float weightScale;
    layout(offset = 88) float minWeight;
    layout(offset = 92) float maxWeight;
    layout(offset = 96) uint stableDrawKey;
    layout(offset = 100) uint nodeCapacity;
    layout(offset = 104) uint reserved0;
    layout(offset = 108) uint reserved1;
};

// Camera
layout(std140, set = 0, binding = 0) uniform UniformBufferObject
{
    vec3 cameraPos;
    mat4 view;
    mat4 proj;
    mat4 currentViewProjection;
    mat4 previousViewProjection;
    uint iblPrefilterMipLevels;
};

// Material table, bindless textures, and samplers are borrowed from the scene.
layout(set = 1, binding = 0) readonly buffer GlobalMaterialTable
{
    globalMaterialTableEntry materials[MAX_MATERIALS];
};
layout(set = 1, binding = 1) uniform texture2D Textures[MAX_TEXTURES];
layout(set = 1, binding = 2) uniform sampler Samplers[MAX_SAMPLERS];

#include "material_alpha.glsl"

// IBL
layout(set = 2, binding = 0) uniform samplerCube irradianceMap;
layout(set = 2, binding = 1) uniform samplerCube prefilterMap;
layout(set = 2, binding = 2) uniform sampler2D BRDFLUT;

// Light data
layout(std430, set = 3, binding = 0) readonly buffer LightDataBuffer
{
    uvec4 lightCounts;
    DirectionalLight directionalLights[MAX_DIRECTIONAL_LIGHTS];
    PointLight pointLights[MAX_POINT_LIGHTS];
    SpotLight spotLights[MAX_SPOT_LIGHTS];
};

// Shadow data and shadow maps
layout(std430, set = 4, binding = 0) readonly buffer ShadowDataBuffer
{
    uvec4 shadowCounts;
    CSMShadowData directionalShadows[MAX_DIRECTIONAL_LIGHTS];
    PointShadowData pointShadows[MAX_POINT_LIGHTS];
    SpotShadowData spotShadows[MAX_SPOT_LIGHTS];
};
layout(set = 4, binding = 1) uniform sampler2DArray directionalShadowMaps[MAX_DIRECTIONAL_LIGHTS];
layout(set = 4, binding = 2) uniform samplerCube pointShadowMaps[MAX_POINT_LIGHTS];
layout(set = 4, binding = 3) uniform sampler2D spotShadowMaps[MAX_SPOT_LIGHTS];

// Screen-space effects
layout(set = 5, binding = 0) uniform sampler2D screenAmbientOcclusion;
layout(set = 5, binding = 1) uniform sampler2D screenNormalRoughness;

#endif

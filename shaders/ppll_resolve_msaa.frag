#version 460
#pragma shader_stage(fragment)
#extension GL_GOOGLE_include_directive : require
#define RM_PPLL_RESOLVE_MSAA 1
#include "common/ppll_resolve.glsl"

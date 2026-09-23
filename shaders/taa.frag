#version 460
#pragma shader_stage(fragment)

layout(set = 0, binding = 0) uniform sampler2D currentColorTexture;
layout(set = 0, binding = 1) uniform sampler2D motionTexture;
layout(set = 0, binding = 2) uniform sampler2D depthTexture;
layout(set = 0, binding = 3) uniform sampler2D historyTexture;
layout(set = 0, binding = 4) uniform sampler2D previousDepthTexture;
layout(set = 0, binding = 5) uniform sampler2D reactiveMaskTexture;

layout(push_constant) uniform PushConstants
{
    vec2 inverseResolution;
    float historyWeight;
    float reactiveStrength;
    uint historyValid;
};

layout(location = 0) out vec4 outColor;

void main()
{
    ivec2 textureExtent = textureSize(currentColorTexture, 0);
    ivec2 centerPixel = clamp(
        ivec2(gl_FragCoord.xy),
        ivec2(0),
        textureExtent - ivec2(1));
    vec2 currentUv = gl_FragCoord.xy * inverseResolution;

    vec3 currentColor = texelFetch(
        currentColorTexture,
        centerPixel,
        0).rgb;
    float centerDepth = texelFetch(
        depthTexture,
        centerPixel,
        0).r;
    bool currentIsBackground = centerDepth >= 1.0;

    float closestDepth = 1.0;
    ivec2 closestPixel = centerPixel;
    vec3 neighborhoodMin = currentColor;
    vec3 neighborhoodMax = currentColor;
    bool neighborhoodHasForeground = false;
    bool neighborhoodHasBackground = false;
    float reactive = 0.0;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            ivec2 samplePixel = clamp(
                centerPixel + ivec2(x, y),
                ivec2(0),
                textureExtent - ivec2(1));
            float sampleDepth = texelFetch(
                depthTexture,
                samplePixel,
                0).r;
            bool sampleIsBackground = sampleDepth >= 1.0;
            neighborhoodHasBackground =
                neighborhoodHasBackground || sampleIsBackground;
            neighborhoodHasForeground =
                neighborhoodHasForeground || !sampleIsBackground;
            if (sampleDepth < closestDepth)
            {
                closestDepth = sampleDepth;
                closestPixel = samplePixel;
            }

            vec3 sampleColor = texelFetch(
                currentColorTexture,
                samplePixel,
                0).rgb;
            neighborhoodMin = min(neighborhoodMin, sampleColor);
            neighborhoodMax = max(neighborhoodMax, sampleColor);
            reactive = max(
                reactive,
                texelFetch(
                    reactiveMaskTexture,
                    samplePixel,
                    0).r);
        }
    }

    ivec2 motionPixel =
        currentIsBackground
            ? centerPixel
            : closestPixel;
    vec2 motion = texelFetch(
        motionTexture,
        motionPixel,
        0).rg;
    vec2 historyUv = currentUv + motion;
    bool historyUvValid =
        all(greaterThanEqual(historyUv, vec2(0.0))) &&
        all(lessThanEqual(historyUv, vec2(1.0)));
    float previousDepth = texture(
        previousDepthTexture,
        historyUv).r;
    bool previousIsBackground = previousDepth >= 1.0;
    bool surfaceClassMatches =
        currentIsBackground == previousIsBackground;
    bool isSilhouetteNeighborhood =
        neighborhoodHasForeground &&
        neighborhoodHasBackground;
    bool depthAcceptsHistory =
        surfaceClassMatches ||
        isSilhouetteNeighborhood;
    bool canUseHistory =
        historyValid != 0u &&
        historyUvValid &&
        depthAcceptsHistory;

    vec3 resolvedColor = currentColor;
    if (canUseHistory)
    {
        vec3 historyColor = texture(
            historyTexture,
            historyUv).rgb;
        historyColor = clamp(
            historyColor,
            neighborhoodMin,
            neighborhoodMax);
        resolvedColor = mix(
            currentColor,
            historyColor,
            historyWeight *
                (1.0 - clamp(
                    reactive * reactiveStrength,
                    0.0,
                    1.0)));
    }

    outColor = vec4(resolvedColor, 1.0);
}

#version 460
#pragma shader_stage(fragment)

#include "common/color_space.glsl"

layout(set = 0, binding = 0) uniform sampler2D ldrColor;

layout(push_constant) uniform PushConstants
{
    vec2 inverseResolution;
    float edgeThreshold;
    float edgeThresholdMin;
    float subpixelQuality;
    uint encodeOutputSrgb;
};

layout(location = 0) in vec2 inNdc;
layout(location = 0) out vec4 outColor;

const int SearchStepCount = 10;
const float SearchSteps[SearchStepCount] = float[]
(
    1.0,
    1.0,
    1.0,
    1.0,
    1.5,
    2.0,
    2.0,
    4.0,
    8.0,
    8.0
);

float Luma(vec3 linearColor)
{
    return sqrt(max(
        dot(linearColor, vec3(0.2126, 0.7152, 0.0722)),
        0.0));
}

void main()
{
    vec2 uv = inNdc * 0.5 + 0.5;
    vec2 texel = inverseResolution;

    vec3 colorCenter = texture(ldrColor, uv).rgb;
    float lumaCenter = Luma(colorCenter);
    float lumaNorth = Luma(texture(
        ldrColor,
        uv + vec2(0.0, texel.y)).rgb);
    float lumaSouth = Luma(texture(
        ldrColor,
        uv - vec2(0.0, texel.y)).rgb);
    float lumaEast = Luma(texture(
        ldrColor,
        uv + vec2(texel.x, 0.0)).rgb);
    float lumaWest = Luma(texture(
        ldrColor,
        uv - vec2(texel.x, 0.0)).rgb);

    float lumaMin = min(
        lumaCenter,
        min(min(lumaNorth, lumaSouth), min(lumaEast, lumaWest)));
    float lumaMax = max(
        lumaCenter,
        max(max(lumaNorth, lumaSouth), max(lumaEast, lumaWest)));
    float lumaRange = lumaMax - lumaMin;
    float contrastThreshold = max(
        edgeThresholdMin,
        lumaMax * edgeThreshold);

    // 1. not on an edge, just return the center color
    if (lumaRange < contrastThreshold)
    {
        vec3 outputColor = colorCenter;
        if (encodeOutputSrgb != 0u)
        {
            outputColor = LinearToSrgb(outputColor);
        }
        outColor = vec4(outputColor, 1.0);
        return;
    }

    float lumaNorthEast = Luma(texture(
        ldrColor,
        uv + vec2(texel.x, texel.y)).rgb);
    float lumaNorthWest = Luma(texture(
        ldrColor,
        uv + vec2(-texel.x, texel.y)).rgb);
    float lumaSouthEast = Luma(texture(
        ldrColor,
        uv + vec2(texel.x, -texel.y)).rgb);
    float lumaSouthWest = Luma(texture(
        ldrColor,
        uv - texel).rgb);

    // 2. Determine the edge direction and the nearest edge pixel
    float horizontalEdge =
        abs(lumaNorth + lumaSouth - 2.0 * lumaCenter) * 2.0 +
        abs(lumaNorthEast + lumaSouthEast - 2.0 * lumaEast) +
        abs(lumaNorthWest + lumaSouthWest - 2.0 * lumaWest);
    float verticalEdge =
        abs(lumaEast + lumaWest - 2.0 * lumaCenter) * 2.0 +
        abs(lumaNorthEast + lumaNorthWest - 2.0 * lumaNorth) +
        abs(lumaSouthEast + lumaSouthWest - 2.0 * lumaSouth);
    bool isHorizontal = horizontalEdge >= verticalEdge;

    float lumaNegative =
        isHorizontal ? lumaSouth : lumaWest;
    float lumaPositive =
        isHorizontal ? lumaNorth : lumaEast;
    float gradientNegative =
        abs(lumaNegative - lumaCenter);
    float gradientPositive =
        abs(lumaPositive - lumaCenter);
    bool useNegative = gradientNegative >= gradientPositive;

    float selectedLuma =
        useNegative ? lumaNegative : lumaPositive;
    float gradient =
        max(gradientNegative, gradientPositive);
    float edgeLuma =
        0.5 * (lumaCenter + selectedLuma);
    float gradientThreshold = gradient * 0.25;

    // 3. Search for the nearest edge pixel in both directions
    vec2 normalStep =
        isHorizontal
            ? vec2(0.0, texel.y)
            : vec2(texel.x, 0.0);
    if (useNegative)
    {
        normalStep = -normalStep;
    }

    vec2 edgeUv = uv + normalStep * 0.5;
    vec2 edgeStep =
        isHorizontal
            ? vec2(texel.x, 0.0)
            : vec2(0.0, texel.y);
    vec2 negativeUv = edgeUv - edgeStep;
    vec2 positiveUv = edgeUv + edgeStep;
    float negativeDelta =
        Luma(texture(ldrColor, negativeUv).rgb) - edgeLuma;
    float positiveDelta =
        Luma(texture(ldrColor, positiveUv).rgb) - edgeLuma;
    bool negativeDone =
        abs(negativeDelta) >= gradientThreshold;
    bool positiveDone =
        abs(positiveDelta) >= gradientThreshold;

    for (int stepIndex = 0;
         stepIndex < SearchStepCount &&
             (!negativeDone || !positiveDone);
         ++stepIndex)
    {
        float stepLength = SearchSteps[stepIndex];
        if (!negativeDone)
        {
            negativeUv -= edgeStep * stepLength;
            negativeDelta =
                Luma(texture(ldrColor, negativeUv).rgb) -
                edgeLuma;
            negativeDone =
                abs(negativeDelta) >= gradientThreshold;
        }
        if (!positiveDone)
        {
            positiveUv += edgeStep * stepLength;
            positiveDelta =
                Luma(texture(ldrColor, positiveUv).rgb) -
                edgeLuma;
            positiveDone =
                abs(positiveDelta) >= gradientThreshold;
        }
    }

    // 4. Compute the final blend factor based on the nearest edge pixel
    float negativeDistance =
        isHorizontal
            ? uv.x - negativeUv.x
            : uv.y - negativeUv.y;
    float positiveDistance =
        isHorizontal
            ? positiveUv.x - uv.x
            : positiveUv.y - uv.y;
    bool useNegativeEnd =
        negativeDistance <= positiveDistance;
    float nearestDistance =
        min(negativeDistance, positiveDistance);
    float edgeLength =
        max(negativeDistance + positiveDistance, 1e-5);
    float nearestDelta =
        useNegativeEnd ? negativeDelta : positiveDelta;
    bool correctVariation = // true if the nearest edge pixel is on the opposite side of the edge
        (nearestDelta < 0.0) !=
        ((lumaCenter - edgeLuma) < 0.0);
    float edgeBlend =
        correctVariation
            ? 0.5 - nearestDistance / edgeLength
            : 0.0;

    // 5. Compute the subpixel blend factor based on the neighborhood luma
    float neighborhoodLuma =
        2.0 * (lumaNorth + lumaSouth + lumaEast + lumaWest) +
        lumaNorthEast + lumaNorthWest +
        lumaSouthEast + lumaSouthWest;
    neighborhoodLuma /= 12.0;
    float subpixelBlend =
        clamp(
            abs(neighborhoodLuma - lumaCenter) /
                max(lumaRange, 1e-5),
            0.0,
            1.0);
    subpixelBlend =
        subpixelBlend * subpixelBlend *
        (3.0 - 2.0 * subpixelBlend);
    subpixelBlend =
        subpixelBlend * subpixelBlend *
        subpixelQuality;

    // 6. Combine the edge and subpixel blends
    float finalBlend = max(edgeBlend, subpixelBlend);
    vec3 outputColor = texture(
        ldrColor,
        uv + normalStep * finalBlend).rgb;
    if (encodeOutputSrgb != 0u)
    {
        outputColor = LinearToSrgb(outputColor);
    }
    outColor = vec4(outputColor, 1.0);
}

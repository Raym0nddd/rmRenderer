#ifndef RM_OIT_WEIGHT_GLSL
#define RM_OIT_WEIGHT_GLSL

float ComputeOitWeight(float alpha, float linearDepth, uint mode,
    float depthScale, float alphaScale, float weightScale, float minWeight, float maxWeight)
{
    if (mode == 0u)
    {
        return 1.0;
    }
    float u = linearDepth / depthScale;
    float wa = pow(clamp(alpha * alphaScale + 0.01, 0.01, 1.0), 3.0);
    float u2 = u * u;
    float wz = 1.0 / (1.0 + u2 * u2);
    return clamp(weightScale * wa * wz, minWeight, maxWeight);
}

#endif

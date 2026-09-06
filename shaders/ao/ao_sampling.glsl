#ifndef AO_SAMPLING_GLSL
#define AO_SAMPLING_GLSL

const float AO_GOLDEN_RATIO_CONJUGATE = 0.61803398875;
const uint AO_BLUE_NOISE_TILE_WIDTH = 8u;
const uint AO_HILBERT_WIDTH = 64u;

// Deterministic 8x8 toroidal void-and-cluster rank tile. The normalized rank
// supplies spatial blue noise; a golden-ratio offset scrambles it across frames.
const uint AO_BLUE_NOISE_RANKS[64] = uint[64](
    30u, 59u, 18u, 57u, 38u, 8u, 46u, 54u,
    37u, 3u, 26u, 49u, 21u, 52u, 28u, 13u,
    22u, 53u, 34u, 5u, 14u, 33u, 1u, 61u,
    47u, 11u, 44u, 63u, 40u, 56u, 43u, 16u,
    39u, 25u, 7u, 29u, 19u, 23u, 9u, 31u,
    2u, 60u, 15u, 55u, 48u, 4u, 51u, 58u,
    20u, 50u, 36u, 32u, 12u, 42u, 35u, 27u,
    41u, 10u, 45u, 0u, 24u, 62u, 17u, 6u);

float aoSpatioTemporalBlueNoise(uvec2 pixel, uint noiseIndex)
{
    uvec2 tilePixel = pixel & uvec2(AO_BLUE_NOISE_TILE_WIDTH - 1u);
    uint rankIndex = tilePixel.x + tilePixel.y * AO_BLUE_NOISE_TILE_WIDTH;
    float spatialNoise =
        (float(AO_BLUE_NOISE_RANKS[rankIndex]) + 0.5) /
        float(AO_BLUE_NOISE_TILE_WIDTH * AO_BLUE_NOISE_TILE_WIDTH);
    return fract(
        spatialNoise +
        float(noiseIndex % 64u) * AO_GOLDEN_RATIO_CONJUGATE);
}

// TODO: Evaluate the XeGTAO LUT path to avoid this runtime calculation.
uint aoHilbertIndex(uvec2 pixel)
{
    uvec2 position = pixel & uvec2(AO_HILBERT_WIDTH - 1u);
    uint index = 0u;
    for (uint level = AO_HILBERT_WIDTH / 2u; level > 0u; level /= 2u)
    {
        uint regionX = (position.x & level) != 0u ? 1u : 0u;
        uint regionY = (position.y & level) != 0u ? 1u : 0u;
        index += level * level * ((3u * regionX) ^ regionY);
        if (regionY == 0u)
        {
            if (regionX == 1u)
            {
                position = uvec2(AO_HILBERT_WIDTH - 1u) - position;
            }
            uint temporary = position.x;
            position.x = position.y;
            position.y = temporary;
        }
    }
    return index;
}

vec2 aoSpatioTemporalR2Noise(uvec2 pixel, uint noiseIndex)
{
    uint index = aoHilbertIndex(pixel) + 288u * (noiseIndex % 64u);
    return fract(0.5 + float(index) * vec2(
        0.7548776662466927,
        0.5698402909980532));
}

#endif // AO_SAMPLING_GLSL

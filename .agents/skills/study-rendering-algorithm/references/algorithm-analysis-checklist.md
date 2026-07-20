# Algorithm Analysis Checklist

## Theory

- What quantity is estimated, filtered, reconstructed, or approximated?
- What assumptions make the formulation valid?
- Which variables are in world, view, tangent, clip, NDC, UV, pixel, or light space?
- Which values are linear radiance, encoded color, probability, visibility, distance, or normalized depth?
- Is the estimator biased or unbiased? Where do noise, banding, ghosting, light leaking, or aliasing arise?

## Sampling and Filtering

- What distribution generates samples?
- How are sample count, radius, mip, roughness, or kernel size selected?
- Are samples spatial, temporal, stochastic, stratified, or importance sampled?
- What reconstruction, blur, clamp, rejection, or denoising is applied?
- Which discontinuities must be preserved using depth, normal, material, or motion?

## Temporal Algorithms

- What maps current samples to previous history?
- What is the motion-vector direction and unit?
- How are jitter and previous matrices represented?
- What invalidates history: resize, camera cut, scene change, settings, resource recreation?
- How are disocclusion, out-of-bounds, reactive content, and transparency handled?

## Industrial Comparison

- What is the minimum educational baseline?
- Which quality extensions are content- or platform-specific?
- What are the dominant ALU, texture, bandwidth, memory, and latency costs?
- Which debug views and counters does the industrial implementation expose?
- Which surrounding engine systems should not be copied into rmRenderer?

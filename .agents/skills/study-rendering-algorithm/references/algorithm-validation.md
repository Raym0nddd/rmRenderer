# Algorithm Validation Experiments

Validate in layers:

1. **Analytic case**: use a plane, sphere, wall corner, single light, constant texture, or known vector where the expected trend is obvious.
2. **Intermediate values**: display positions, normals, depth, motion, visibility, weights, history validity, sample count, or cluster ID.
3. **Parameter extremes**: test zero, one, minimum/maximum radius, roughness, intensity, bias, sample count, and resolution.
4. **Discontinuities**: test silhouettes, thin geometry, depth breaks, normal breaks, material changes, and screen edges.
5. **Motion and lifecycle**: test camera motion/cut, object motion, resize, minimize/restore, toggles, and scene reload.
6. **Reference comparison**: compare against a simpler baseline, offline/reference result, upstream sample, or disabled algorithm.
7. **Performance**: measure pass GPU time, dispatch/draw count, resolution, sample count, bandwidth-sensitive resources, and memory.

Record which checks were actually executed. Do not infer visual or performance success from compilation alone.

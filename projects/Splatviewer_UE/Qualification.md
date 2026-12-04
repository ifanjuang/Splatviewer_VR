# Qualification gates

All statuses initially NOT RUN. Do not infer UE 5.9 compatibility from earlier engine releases.

- Build: Development Editor, Development Game, Shipping.
- Runtime: load external PLY from Unicode paths, cancel, unload, reload 20 times.
- Stereo: OpenXR with instanced stereo off/on; inspect both eyes at rest and during motion.
- Fidelity: SH0 and SH3, quaternion and covariance conversion, opacity, metric scale, exposure and tonemapping.
- Hybrid: opaque mesh depth and transparent UI.
- Performance: identical scenes, camera paths, render resolution and refresh rate; record CPU/GPU P50/P95/P99, dropped frames, reprojection, RAM and VRAM.
- Baseline: current Unity viewer, same machine and headset.
- 4D: separate gate after static renderer qualification; distinguish PLY sequences from native 4D representations.
- Licensing: pin commits and review notices before copying code. No unlicensed or proprietary binaries in public repository.

Initial target: 90 Hz (11.11 ms frame budget), subject to headset capabilities. No benchmark results yet.

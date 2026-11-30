# Human Asset Baker (transitional folder name: Sapiens Physics Baker)

The accepted architecture is now **Appearance-first**. A visible Surface/Appearance asset is generated and inspected first; Human Physics is a completely optional second stage for accepted still-image assets.

The baker remains separate from SHARP and from the Unity/UE render backends. The current folder/package name is retained temporarily to avoid breaking the active development branch.

Architecture decision:
- `docs/ADR-001-appearance-first-physics-optional-video.md`
- `docs/WINDOWS_BATCH_UI.md`
- `ARCHITECTURE_DECISION.md`

Stage A will support still images, folder/batch input and video/frame sequences. Stage B Physics is still-image only initially.

## Architectural rules

1. The orchestrator imports no Torch/CUDA/ML packages.
2. Every heavy model runs in a disposable child process.
3. Process exit, not torch.cuda.empty_cache(), is the primary VRAM cleanup mechanism.
4. Results are cached per source-image SHA256 + task/model/settings signature.
5. Dense maps stay at native/unpadded inference resolution. They are fused through source-normalized UV metadata instead of being blindly inflated to 4K.
6. Sapiens2 is the core observation provider.
7. SAM 3D Body is an optional/recommended MHR initializer, not ground truth.
8. MHR is the structural rig representation. Its lightweight TorchScript model is refined after the SAM 3D Body process has exited.
9. Marigold V2 depth, normal and albedo are three independent optional tasks.
10. Render detail normals and appearance maps remain separate from the macro normal used by physics.

## Current milestone

Implemented:
- job schema and CLI;
- deterministic cache;
- JSONL progress/log protocol suitable for UE pipe capture;
- isolated subprocess runner;
- Sapiens dense workers for segmentation, matting, pointmap and normals;
- segmentation probabilities + entropy, not just argmax labels;
- full Pointmap XYZ storage, not only depth;
- native/unpadded raster storage with source-UV metadata;
- Sapiens Pose 308 worker using the already-computed Sapiens foreground bbox instead of loading DETR;
- direct MHR70 prompt export: official Goliath-308 keypoints 0..69 are the MHR70 block used by SAM 3D Body;
- SAM 3D Body worker using the Sapiens foreground mask/bbox, so a second SAM2 segmentation pass is not required;
- conservative MHR TorchScript refiner;
- surface fusion worker producing a triangulated Pointmap mesh with source UVs, macro physical normals, semantic probabilities and per-vertex geometry confidence;
- explicit Pointmap camera calibration from predicted XYZ↔source-pixel geometry;
- robust MHR→Sapiens camera-space Sim(3) alignment using confidence-weighted MHR70/Pointmap correspondences, with semantic downweighting for clothing and IRLS outlier rejection;
- aligned MHR body envelope and joints exported in Sapiens camera space with alignment quality flags;
- full-body low-LOD MHR physics proxy using official MHR joint hierarchy and skin weights;
- helper/twist/facial micro-joint collapse to structural ancestors for the mechanical core field;
- virtual Surface / Soft / Core layers generated from body-region formulas along the MHR skinning-derived core direction;
- mass fractions based on local surface area x core radius rather than vertex density;
- sparse observed Sapiens controllers sampled near curvature/semantic boundaries/joints and bound back to the complete MHR body;
- clothing/hair/shoes retained as shell controllers rather than converted into body tissue;
- semantic topology cuts to avoid welding incompatible high-confidence bodyparts at self-contact (for example hand-to-torso);
- clothing/accessories intentionally kept as separate surface shells from body skin;
- native Marigold V2 adapters for independently optional Depth, Normal and Albedo;
- aspect-preserving Marigold inference sizing (default max side 1024) rather than forced square stretching;
- stable Marigold cache outputs and explicit modality conventions (affine-invariant depth, camera normals, sRGB albedo);
- dry-run mode.

Next:
- split the current monolithic task graph into Appearance and optional Physics graphs;
- create the dedicated Appearance runtime package;
- refactor dense workers for multi-input/model-resident batch execution;
- add deterministic FFmpeg video/frame ingestion plus temporal stabilization;
- add the standalone Windows batch UI;
- keep the current .sphys pipeline available as a transitional physics test path.

## Running

Install only the light orchestrator in its own environment, edit the example job paths, then run:

    cd tools/sapiens_physics_baker
    python -m pip install -e .
    sphysics-bake my_job.json --dry-run
    sphysics-bake my_job.json

Each provider may use a different Python environment. The main process remains ML-free.

## Dense-map coordinate rule

Sapiens segmentation and matting use direct resize to 1024x768. Pointmap and normals preserve aspect ratio and pad. Dense outputs are therefore not fused by raw tensor index.

The surface-fusion worker resamples all observations in source-normalized UV space onto the Pointmap raster. RGB can remain at source 4K resolution for rendering while geometry and semantic observations stay at their informative inference resolution.

## Surface topology rule

The Pointmap raster is triangulated only across edges that pass geometry, normal and semantic tests. High-confidence incompatible semantic contacts are cut. In particular, a hand lying against the torso must collide with the torso later, not become topologically welded to it.

Clothing, shoes, socks, hair and accessories are treated as separate shells by default. The future physics layer can attach them to MHR/body controllers without misclassifying their thickness as body tissue.

## Physics direction

Target hierarchy:

    refined MHR articulated rigid skeleton
        -> core influence field
        -> sparse Core / Soft / Surface proxy
        -> XPBD residual deformation
        -> high-resolution render mesh

The skeleton carries global articulated motion and prevents noodle-like limbs. Soft physics is a residual around that structure.

For contact, the macro deformed surface normal determines inward/outward. Propagation into tissue follows the fitted core/skeleton influence field rather than blindly extruding along -normal.


## MHR / Pointmap alignment

The baker never assumes that SAM 3D Body/MHR and Sapiens Pointmap use exactly the same camera calibration.

The alignment stage first fits a pinhole camera directly from the Pointmap relation:

    u = fx * X/Z + cx
    v = fy * Y/Z + cy

It then samples Pointmap XYZ at confidence-weighted Sapiens MHR70 landmarks and robustly fits a proper 3D similarity transform from the refined MHR camera-space keypoints to Sapiens camera space.

Skin/body semantic matches receive full weight. Clothing, socks and shoes are deliberately weak constraints, while semantically unrelated self-occlusion samples are nearly ignored. IRLS further suppresses remaining outliers.

The output includes transformed MHR vertices/joints, camera intrinsics, residuals and quality flags. This alignment is structural; it does not inflate the body envelope to match outer clothing.


## Complete body physics proxy

The mechanical body is generated from a configurable low MHR LOD, not from the visible Sapiens pointmap alone. The MHR envelope supplies occluded/backside body regions and the body under clothing.

The worker uses MHR converted assets (rig.npz plus lodN.npz) to retain joint hierarchy, mesh topology, skin indices and normalized skin weights. Helper/twist and facial micro-joints are collapsed to structural ancestors only for the mechanical core field.

For every MHR body surface vertex, a skeletal core anchor is computed from its remapped skin weights. Surface, Soft and Core nodes are placed as body-region-dependent fractions of that local surface-to-core radius. These fractions are simulation priors, not anatomical measurements.

Per-node mass weights use local mesh area multiplied by the core radius and are normalized. Total mass is assigned later by the runtime/user profile, so tessellation density does not change physical mass.

To use this stage, install current MHR and download converted assets for the chosen LOD, for example:

    pip install mhr
    mhr-download-assets --lod 4

Set physics_proxy.mhr_assets_dir to the resulting assets folder.


## Optional Marigold V2 providers

Depth, Normal and Albedo are independent tasks. They are disabled by default.

The native adapter stages one image, invokes the official Marigold V2 scripts/infer.py inside the configured Marigold environment, then normalizes the output path into the baker cache.

By default the longest image side is limited to 1024 pixels and the other dimension is scaled proportionally and rounded to a multiple of 16. Set max_side to 0 only when intentionally using the official native-resolution mode.

Conventions:
- Depth: affine-invariant log depth. Unknown scale and shift; never replace Sapiens Pointmap directly.
- Normal: unit camera-space normals; optional detail/confidence expert.
- Albedo: official inference path outputs sRGB, suitable for an Unreal BaseColor texture flagged sRGB.

Each modality runs as its own disposable process and is cached separately.


## Native runtime package

After the physics proxy is complete, runtime.pack converts selected cached NPZ arrays into one native `.sphys` container.

The container is little-endian, uncompressed and 64-byte aligned. A JSON manifest at the end records every chunk's dtype, shape and byte offset. Unreal therefore does not need NumPy or a ZIP/NPZ parser.

The top-level baker manifest exposes the resulting path as `runtime_asset`. The source high-resolution image is referenced by absolute path + SHA256 for now; render textures will be finalized separately from the mechanics.

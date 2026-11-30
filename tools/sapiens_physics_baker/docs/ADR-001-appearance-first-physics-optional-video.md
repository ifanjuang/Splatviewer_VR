# ADR-001 — Appearance first, optional Physics, batch and video

Status: Accepted  
Date: 2026-11-30  
Branch: dev/sapiens-physics-baker

## Context

The first implementation path chained human reconstruction and physics into one bake. This made a failed or mediocre visible reconstruction expensive: SAM 3D Body, MHR fitting, alignment and the physical proxy could be computed even though the Pointmap, matte, normals or visible surface should first have been inspected and adjusted.

The product also needs to support non-physical uses:
- a high-quality reconstructed human surface for UE rendering;
- relighting / PBR appearance;
- batch conversion of many still images;
- video input when no anatomical physics is requested.

## Decision

The baker is split into two independently useful stages.

### Stage A — Surface & Appearance

Stage A is the default product and must be valid without Physics.

Required Sapiens2 observations:
- Pointmap XYZ;
- Human Matting;
- Surface Normal;
- Body-part Segmentation.

Optional Marigold V2 providers:
- Depth;
- Normal;
- Albedo.

Stage A produces a visible, inspectable asset containing at minimum:
- organized visible geometry / mesh;
- source-image UV;
- alpha / matte;
- macro physical/geometric normal;
- optional detail normal;
- segmentation and confidence;
- original RGB reference and/or optional Marigold albedo;
- provenance and cache signatures.

The user must be able to preview this result before any anatomy/physics computation.

Stage A supports:
- still image;
- image batch;
- folder batch;
- video / frame sequence.

### Stage B — Human Physics

Stage B is optional.

It is allowed only after a compatible Stage-A asset exists.

Stage B adds:
- Sapiens2 Pose 308;
- SAM 3D Body as MHR initializer;
- MHR refinement;
- MHR-to-Sapiens alignment;
- complete body envelope;
- articulated skeleton;
- Surface / Soft / Core proxy;
- observed controller bindings;
- physical constraints and later XPBD runtime data.

Stage B initially supports still-image assets only.

A Physics asset must record the exact Appearance asset hash it was built from. If geometry-affecting Appearance settings change, the old Physics asset is stale and must not silently attach to the new surface.

## Asset split

The runtime format will be split conceptually into:

    <name>.sapp     Surface / Appearance package
    <name>.sphys    Optional Physics package

Physics references the Appearance package by schema + SHA256.

The current monolithic .sphys implementation is transitional and will be refactored rather than extended as the final public contract.

For video, the preferred resumable layout is directory-based:

    <clip>.appearance/
      manifest.json
      frames/
        000000.sapp
        000001.sapp
        ...
      previews/
        appearance_preview.mp4

A later streaming container may be added, but per-frame packages are preferable during development because they support resume, selective rebuild and diagnostics.

## Validation checkpoint

Normal workflow:

    Input
      -> Stage A inference
      -> Stage A fusion
      -> Appearance package
      -> Preview / diagnostics
      -> optional user fine-tuning
      -> Appearance accepted
      -> optional Stage B Physics

The UI must never imply that Physics is required for a valid result.

## Advanced configuration

Default UI exposes only stable high-level choices:
- quality preset;
- Sapiens model/preset;
- Marigold Depth on/off;
- Marigold Normal on/off;
- Marigold Albedo on/off;
- Physics on/off for still images.

Advanced settings expose task-specific parameters:
- Pointmap and mesh discontinuity thresholds;
- matte/foreground thresholds;
- normal fusion and filtering;
- semantic topology cuts;
- confidence weights;
- Marigold resolution, seed and contribution;
- mesh simplification / hole policy;
- Stage-B fitting and proxy parameters.

Settings are dependency-aware. Changing a post-fusion threshold must not rerun a neural network. Changing only Marigold Albedo must not rerun Sapiens Pointmap.

## Video semantics

Video input is Stage-A only in the first implementation.

A video is demuxed to a deterministic frame sequence. Models are loaded once per task and process all selected frames before that worker exits.

Important: "video support" does not mean that the public Sapiens2 or Marigold V2 checkpoints are temporally recurrent.

The public Sapiens2 inference tooling operates on images / image directories. It can therefore process extracted video frames efficiently, but the dense heads are still evaluated frame by frame.

The public Marigold V2 inference tooling also operates on image folders and outputs one depth/normal/albedo prediction per image. It has no published temporal state in this inference path.

Therefore Stage-A video requires an explicit temporal-consistency layer owned by this project.

## Temporal consistency requirements

Raw per-frame predictions are preserved in cache. Temporal stabilization is a separate derived stage so it can be tuned without rerunning the large models.

At minimum the temporal stage should handle:

### Matte / segmentation
- flow-guided propagation;
- confidence-weighted temporal blending;
- disocclusion reset;
- edge preservation.

### Pointmap
- per-frame camera/scale consistency checks;
- robust alignment to neighboring/reference frames;
- flow-guided correspondence where valid;
- no blending across occlusion or semantic boundaries.

### Normals
- warp previous normal into the current frame;
- confidence-weighted blend;
- renormalize;
- preserve strong geometric discontinuities.

### Marigold Depth
Marigold V2 depth is affine-invariant independently per image. Temporal smoothing of raw values is invalid.

For frame t:

    D_aligned_t = a_t * D_marigold_t + b_t

a_t and b_t must first be estimated against Sapiens Pointmap / temporally trusted geometry before any temporal detail filtering.

### Marigold Normal
May be used as an optional detail expert after motion compensation and consistency checks.

### Marigold Albedo
Requires temporal color/exposure stabilization before use as a video BaseColor sequence.

A fixed Marigold seed improves reproducibility for the same frame but is not a temporal-consistency mechanism.

## Topology caveat for video

Stage-A video does not initially guarantee one persistent deforming mesh topology across the whole clip.

Each frame can contain:
- silhouette changes;
- occlusions/disocclusions;
- semantic topology cuts;
- different visible Pointmap samples.

The first video target is therefore a temporally stabilized appearance/geometry sequence.

Persistent vertex correspondence / 4D topology is a separate future stage and must not be implied by simple frame processing.

## Batch scheduling

For multiple still images or video frames, do not launch one heavyweight model process per input.

Preferred scheduler:

    load Sapiens Seg once
      -> process all pending inputs
      -> exit
    load Sapiens Matting once
      -> process all pending inputs
      -> exit
    load Sapiens Pointmap once
      -> process all pending inputs
      -> exit
    load Sapiens Normal once
      -> process all pending inputs
      -> exit
    optional Marigold modality once
      -> process all pending inputs
      -> exit

This keeps the strict model unload boundary while avoiding repeated multi-GB checkpoint loads.

Post-processing remains per asset and may be parallelized on CPU where safe.

## Consequences

Positive:
- visible reconstruction can be validated before expensive structural work;
- Appearance-only becomes a first-class product;
- Physics is truly optional;
- video fits naturally into Stage A;
- batch execution becomes much more efficient;
- Advanced tuning can reuse raw inference cache;
- UE can consume Appearance without any MHR/physics dependency.

Costs:
- asset schema split is required;
- current runtime.pack and .sphys loader need refactoring;
- video requires temporal stabilization owned by this project;
- batch workers need multi-input execution rather than current one-image workers;
- Physics cache invalidation must track the Appearance asset hash.

## Non-goals

Stage-A video does not initially provide:
- biomechanical physics;
- SAM 3D Body/MHR per-frame anatomy;
- a guaranteed persistent mesh topology;
- automatic 4D Gaussian Splat reconstruction.

Those can be layered later without changing the Stage-A raw inference contract.

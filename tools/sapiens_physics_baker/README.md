# Sapiens Physics Baker

Standalone image-only preprocessing/baking layer for the Splatviewer UE human-physics work.

The baker is intentionally separate from SHARP and from the Unity/UE render backends. Its contract is an intermediate asset manifest plus cached analysis outputs.

## Architectural rules

1. The orchestrator imports no Torch/CUDA/ML packages.
2. Every heavy model runs in a disposable child process.
3. Process exit, not torch.cuda.empty_cache(), is the primary VRAM cleanup mechanism.
4. Results are cached per source-image SHA256 + task/model/settings signature.
5. Dense maps stay at native/unpadded inference resolution. They are fused through source-normalized UV metadata instead of being blindly inflated to 4K.
6. Sapiens2 is the core observation provider.
7. SAM 3D Body is an optional/recommended MHR initializer, not ground truth.
8. MHR is the intended structural rig representation; a later MHR refiner reconciles it against Sapiens observations.
9. Marigold V2 depth, normal and albedo are three independent optional tasks.
10. Render detail normals and appearance maps must remain separate from the macro normal used by physics.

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
- generic external-task slots for Pose, SAM 3D Body, MHR refinement and each Marigold modality;
- dry-run mode.

Next:
- Sapiens Pose 308 worker and Sapiens308 -> MHR prompting map;
- SAM 3D Body/MHR initializer adapter;
- differentiable MHR refinement against pointmap/skin-visible regions/silhouette;
- cross-head geometry confidence;
- mesh generation and skeleton/core influence field;
- UE process bridge and asset loader.

## Running

Install only the light orchestrator in its own environment:

    cd tools/sapiens_physics_baker
    python -m pip install -e .

Validate a job without loading any model:

    sphysics-bake config.example.json --dry-run

Run:

    sphysics-bake my_job.json

The configured Sapiens Python environment is used only for the Sapiens worker subprocesses.

## UE protocol

Every progress line is prefixed with:

    SPHYSICS_EVENT=

The rest of the line is compact JSON. UE can capture stdout from the baker process and parse only these lines while retaining all other output as logs.

Typical events:
- job_start
- task_plan
- task_cached
- worker_start
- phase
- vram
- log
- worker_exit
- task_complete
- job_failed
- job_complete

## Output layout

    <output>/
      manifest.json
      cache/
        sapiens.segmentation/<cache-key>/
        sapiens.matting/<cache-key>/
        sapiens.pointmap/<cache-key>/
        sapiens.normal/<cache-key>/

The manifest records exactly which model/task produced each cached result.

## Dense-map coordinate rule

Do not fuse raw tensors by matching their pixel indices.

Sapiens tasks use different preprocessing. Each worker therefore removes padding where relevant and stores a metadata file describing a raster that spans source-normalized UV [0,1] x [0,1]. Fusion samples all modalities in that common image space.

This also keeps a 4K source image as a 4K render texture without unnecessarily expanding 1K semantic probabilities or pointmaps to 4K.

## GPU environments

A dedicated environment per provider is expected.

Sapiens2 can use its own Python environment. Marigold V2 may be launched through a separate Linux/WSL environment via its configured external command. SAM 3D Body can use another environment. None of those dependencies are imported by the UE process or by the baker orchestrator.

## Physics direction

Target hierarchy:

    MHR articulated rigid skeleton
        -> core influence field
        -> sparse Core / Soft / Surface proxy
        -> XPBD residual deformation
        -> high-resolution render mesh

The skeleton carries global articulated motion and prevents noodle-like limbs. Soft physics is a residual around that structure.

For contact, the macro deformed surface normal determines inward/outward. Propagation into the tissue follows the fitted core/skeleton influence field rather than blindly extruding along -normal.

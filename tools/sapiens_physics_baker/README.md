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
- Sapiens Pose 308 worker using the already-computed Sapiens foreground bbox instead of loading DETR;
- direct MHR70 prompt export: official Goliath-308 keypoints 0..69 are the MHR70 block used by SAM 3D Body;
- SAM 3D Body worker using the Sapiens foreground mask/bbox, so a second SAM2 segmentation pass is not required;
- SAM 3D Body output stored as MHR initialization, with predicted global rotations marked advisory until MHR refinement recomputes final transforms;
- generic external-task slots for MHR refinement and each Marigold modality;
- dry-run mode.

Next:
- differentiable MHR refinement against Sapiens pointmap, pose, silhouette and skin-visible semantic regions;
- cross-head pointmap/normal geometry confidence;
- mesh generation and skeleton/core influence field;
- Marigold V2 native adapters;
- UE process bridge and asset loader.

## Running

Install only the light orchestrator in its own environment:

    cd tools/sapiens_physics_baker
    python -m pip install -e .

Validate a job without loading any model:

    sphysics-bake config.example.json --dry-run

Run:

    sphysics-bake my_job.json

Each provider may use a different Python environment. The main process remains ML-free.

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
        sapiens.pose/<cache-key>/
        sam3d_body.initial_mhr/<cache-key>/

The manifest records exactly which model/task produced each cached result.

## Dense-map coordinate rule

Do not fuse raw tensors by matching their pixel indices.

Sapiens tasks use different preprocessing. Each dense worker therefore removes padding where relevant and stores metadata for a raster spanning source-normalized UV [0,1] x [0,1]. Fusion samples all modalities in that common image space.

This also keeps a 4K source image as a 4K render texture without unnecessarily expanding 1K semantic probabilities or pointmaps to 4K.

## Pose/MHR rule

The official Sapiens2 keypoint308 metadata uses the Goliath ordering. Its first 70 keypoints are the same MHR70 semantic block used by SAM 3D Body. The baker therefore writes both:
- pose308.json: all Sapiens keypoints;
- pose_mhr70.json: keypoints 0..69 and their scores.

SAM 3D Body remains an initializer. The final rig must be produced from refined MHR parameters and final joint transforms must be recomputed after refinement.

## GPU environments

A dedicated environment per provider is expected.

Sapiens2 can use its own Python environment. SAM 3D Body can use its own Python environment. Marigold V2 may be launched through a separate Linux/WSL environment. None of those dependencies are imported by the UE process or by the baker orchestrator.

## Physics direction

Target hierarchy:

    MHR articulated rigid skeleton
        -> core influence field
        -> sparse Core / Soft / Surface proxy
        -> XPBD residual deformation
        -> high-resolution render mesh

The skeleton carries global articulated motion and prevents noodle-like limbs. Soft physics is a residual around that structure.

For contact, the macro deformed surface normal determines inward/outward. Propagation into tissue follows the fitted core/skeleton influence field rather than blindly extruding along -normal.

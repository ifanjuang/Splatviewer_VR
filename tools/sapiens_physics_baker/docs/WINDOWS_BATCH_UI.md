# Windows Batch UI — Human Asset Baker

## Purpose

Provide a standalone Windows front-end for Surface/Appearance generation and optional still-image Physics preparation.

The UI must not import Torch, CUDA, Sapiens2, SAM 3D Body, MHR or Marigold. It only:
- creates jobs;
- manages a queue;
- launches isolated baker workers;
- parses SPHYSICS_EVENT progress;
- presents previews/logs;
- manages cache-aware rebuilds.

Recommended implementation: PySide6 in a dedicated lightweight UI environment, packaged as a Windows executable. The ML providers remain in their own environments.

## Inputs

The queue accepts:
- individual images;
- multiple selected images;
- folders;
- recursive folders;
- videos;
- extracted frame directories.

Initial image extensions:
- jpg / jpeg;
- png;
- tif / tiff;
- webp.

Initial video extensions:
- mp4;
- mov;
- mkv;
- avi;
- webm.

Video is Appearance-only in the initial implementation.

## Main window

Suggested layout:

    +-------------------------------------------------------------+
    | Human Asset Baker                                           |
    +-------------------------------------------------------------+
    | [Add Files] [Add Folder] [Add Video] [Remove] [Clear]       |
    |                                                             |
    | Queue                                                       |
    | Input | Type | Mode | Preset | Status | Progress | Output   |
    |                                                             |
    |-------------------------------------------------------------|
    | Surface & Appearance                                        |
    | Quality: [Fast | Standard | HQ]                             |
    | Sapiens: [1B | HQ Geometry]                                 |
    | [ ] Marigold Depth  [ ] Normal  [ ] Albedo                  |
    | [Advanced...]                                               |
    |                                                             |
    | Physics                                                     |
    | [ ] Add Human Physics     (disabled for video)              |
    |                                                             |
    | [Start Queue] [Pause after current] [Cancel] [Retry Failed] |
    +-------------------------------------------------------------+
    | Current task / VRAM / full log                              |
    +-------------------------------------------------------------+

## Queue behavior

Each queue item has:
- stable input ID/hash;
- input type;
- selected stage(s);
- output root;
- global preset snapshot;
- optional per-item overrides;
- cache status;
- error status;
- preview status.

Folder addition can preserve relative source hierarchy in the output.

Duplicate input hashes should be detected before execution.

## Execution strategy

Default: one GPU-heavy provider resident at a time.

For a batch, scheduling is provider-major rather than item-major when possible.

Example for ten images:

    Seg model
      image 1 ... image 10
    unload

    Matting model
      image 1 ... image 10
    unload

    Pointmap model
      image 1 ... image 10
    unload

    Normal model
      image 1 ... image 10
    unload

    optional Marigold
      all pending inputs
    unload

    CPU fusion / pack per item

This is substantially faster than loading the same checkpoint ten times.

The scheduler may still prioritize one item end-to-end when Interactive Preview mode is selected.

## Batch modes

### Throughput
Provider-major scheduling. Best for folders and large batches.

### Preview-first
Finish Stage A for one asset as quickly as possible, show it, then continue. Better while tuning Advanced settings.

### Resume
Skip every cache-valid task and compute only missing/stale dependencies.

## Video flow

    video file
      -> FFmpeg probe
      -> deterministic frame extraction
      -> frame manifest
      -> Stage-A providers over frame directory
      -> raw frame cache
      -> temporal stabilization
      -> per-frame Appearance packages
      -> optional preview video

Preserve:
- original FPS rational;
- time base;
- source frame count;
- rotation metadata;
- color metadata where available;
- audio reference if a preview/remux is generated.

Frame extraction settings must be part of the cache key.

## Video model execution

Sapiens2:
- one model load per dense task for all frames;
- do not spawn a new model for every frame.

Marigold V2:
- use its image-folder inference path for all extracted frames of a modality;
- Depth, Normal and Albedo remain independent checkboxes/workers.

Physics:
- disabled for video initially.

## Advanced configuration

Advanced settings have three levels:

### Global defaults
Applied to newly added queue items.

### Per-item overrides
Useful for one difficult photograph without changing the rest of the batch.

### Dependency-aware rebuild
The UI shows what a changed setting invalidates before execution.

Examples:

    Change alpha threshold
      -> Surface Fusion
      -> Appearance Pack

    Enable Marigold Albedo
      -> Marigold Albedo
      -> Appearance Pack

    Change Sapiens Pointmap 1B -> 5B
      -> Pointmap
      -> Surface Fusion
      -> Appearance Pack
      -> Physics becomes stale if it exists

## Preview

Before optional Physics, each Appearance item should expose:
- RGB / albedo;
- matte;
- segmentation;
- Pointmap depth;
- mesh;
- macro normal;
- detail normal when available;
- confidence;
- geometry warnings.

Video preview additionally exposes:
- raw versus stabilized playback;
- temporal confidence/flicker diagnostics;
- frame navigation.

## Logs and diagnostics

Required:
- current provider/model;
- current item/frame;
- phase;
- progress;
- GPU free/total VRAM;
- elapsed time;
- cache hits;
- copy full log;
- open output folder;
- retry failed task only.

## Packaging

The Windows UI executable is separate from provider environments.

Conceptual install:

    HumanAssetBaker/
      HumanAssetBaker.exe
      config/
      baker/
        lightweight orchestrator
      providers/
        sapiens2.env
        sam3d_body.env
        marigold.env
        mhr.env

Provider paths are user-configurable. The UI should include a Diagnostics page that verifies executable/repo/checkpoint paths without loading all models.

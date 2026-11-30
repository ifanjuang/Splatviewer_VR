# Human Asset Baker core

This folder currently retains the historical `sapiens_physics_baker` name, but the accepted architecture is no longer Physics-first.

The baker has two stages:

1. **Surface & Appearance** — first-class output, valid on its own.
2. **Human Physics** — optional extension for accepted still-image Appearance assets.

See:
- `docs/ADR-001-appearance-first-physics-optional-video.md`
- `docs/WINDOWS_BATCH_UI.md`

## Stage A — Surface & Appearance

Required Sapiens2 observations:
- Pointmap;
- Matting;
- Normal;
- Segmentation.

Optional Marigold V2:
- Depth;
- Normal;
- Albedo.

Stage A supports still images, batches/folders and, after the video worker refactor, video/frame sequences.

The user must be able to inspect Stage A before any Physics work.

## Stage B — Optional Human Physics

Still-image only initially:
- Sapiens Pose;
- SAM 3D Body;
- MHR refinement;
- 3D alignment;
- skeleton;
- Surface / Soft / Core proxy;
- controllers and later XPBD constraints.

Physics references an exact Appearance asset hash.

## Important video rule

The current public Sapiens2 and Marigold V2 inference paths are image/frame based, not temporally recurrent. Video support therefore means:
- deterministic video-to-frame decoding;
- efficient provider execution across the whole frame sequence;
- a separate temporal stabilization stage;
- no claim of persistent topology in the first video implementation.

## Transitional state

Current code still includes a monolithic Physics-oriented task graph and `.sphys` runtime package. That implementation remains useful for current testing but is now considered transitional.

The next refactor is:
- split Appearance and Physics job graphs;
- create a dedicated Appearance runtime package;
- make Pose/SAM3D/MHR/Physics absent from an Appearance-only run;
- make video an Appearance-only input type;
- make batch workers multi-input/model-resident;
- keep Marigold Depth/Normal/Albedo independently optional;
- add the standalone Windows batch UI described in the design document.

The lightweight-orchestrator and disposable-provider-process principles remain unchanged.


## Automatic scale

Metric scale is resolved independently from the geometry provider. See `docs/ADR-002-automatic-scale-resolution.md`.

Depth Pro 2 or ml-sharp can provide the strongest automatic metric anchors. Sapiens Pointmap contributes its learned metric scalar; SAM 3D Body/MHR and Sapiens Pose provide human-size priors/validation. Pose alone is never presented as certain real-world centimeters.

Physics inherits the accepted Appearance scale and never re-estimates scale independently.

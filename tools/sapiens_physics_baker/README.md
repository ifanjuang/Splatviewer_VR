# Human Asset Baker

The folder still uses the historical `sapiens_physics_baker` name while the architecture is being refactored.

The canonical design is no longer Physics-first and no longer assumes Sapiens Pointmap is the only geometry source.

Read first:
- `ARCHITECTURE_DECISION.md`
- `docs/ADR-001-appearance-first-physics-optional-video.md`
- `docs/ADR-002-automatic-scale-resolution.md`
- `docs/ADR-003-observed-visual-structural-body.md`
- `docs/PROVIDER_COMPATIBILITY.md`
- `docs/WINDOWS_BATCH_UI.md`

## Current architecture

Primary visual geometry:

    Sapiens Pointmap
          OR
    ml-sharp Gaussian Splats

Optional shared metric/depth expert:

    Depth Pro 2

Human observations:

    Sapiens Matte
    Sapiens Segmentation
    Sapiens Normal
    Sapiens Pose on demand

Structural completion:

    SAM 3D Body -> MHR

Optional Physics:

    MHR correspondence
      -> Skeleton / Core / Soft / Surface proxy

## Non-negotiable rules

1. Observed visual geometry remains the source-fidelity representation.
2. MHR is structural support and must not overwrite clearly observed geometry.
3. No application-level person crop is required.
4. Partial-body images are valid.
5. Scale is locked before Physics.
6. User-entered body height is authoritative when provided.
7. Unlit/source appearance is the default render truth.
8. Albedo/PBR maps are alternate precomputed render layers.
9. Ngeom, Nsapiens, Nphys and Ndetail remain distinct.
10. Physics does not depend on Albedo/Ndetail/PBR data.
11. Full structural-body completion and unseen visual completion are separate features.
12. Video is Appearance-only initially.

## Current implementation state

Implemented:
- ML-free orchestrator and isolated process runner;
- deterministic cache;
- Sapiens segmentation/matting/pointmap/normal workers;
- Sapiens Pose 308 worker;
- SAM 3D Body initialization;
- conservative MHR refinement;
- Sapiens surface fusion;
- MHR/Sapiens alignment;
- MHR low-LOD physics proxy;
- optional Marigold Depth/Normal/Albedo workers;
- Appearance-first task gating;
- native `.sapp` Appearance package;
- Physics `.sphys` package referencing Appearance;
- provider-major Sapiens batch scheduler;
- scale-resolution core and provenance model;
- GitHub CI smoke tests for Appearance-only graph and `.sapp`/`.sphys` containers.

Still to refactor/implement:
- geometry-provider abstraction for Sapiens vs ml-sharp;
- Depth Pro 2 provider/refiner;
- canonical observed-surface adapter for ml-sharp when structural work is required;
- scale application in the task graph before final Appearance acceptance;
- Pose-on-demand scale path;
- SAM3D/MHR-assisted scale for partial bodies;
- dense MHR correspondence raster;
- render-layer manifest split for source appearance / Albedo / normals/material maps;
- video ingestion + Depth Pro 2 video path + temporal stabilization;
- Windows batch UI;
- UE Appearance loader/preview path matching the final `.sapp` contract.

## Process rules

- orchestrator imports no Torch/CUDA/ML packages;
- heavy providers run in disposable child processes;
- process exit is the primary VRAM cleanup mechanism;
- batch execution is provider-major where possible;
- cache keys include source hash + provider/model/settings;
- changing post-processing must not rerun expensive inference unless its dependency changes.

## Coordinate rule

All provider outputs must be mapped back to source-image coordinates.

Internal resize/padding is allowed only as provider preprocessing.

Do not fuse raw tensor indices from different providers unless their source-space mapping is explicitly known.

## Rendering

### Unlit / Photo
Use source appearance or native ml-sharp appearance.

### Relight / PBR
Use precomputed optional layers such as:
- Albedo;
- Ndetail;
- Roughness;
- Specular/F0;
- SSS;
- Thickness;
- AO.

Switching renderer does not rebake the asset.

## Physics

Physics is generated only from an accepted, scale-locked Appearance/structural state.

The visual representation is not the mass-carrying mechanical mesh.

Mechanical direction:

    MHR skeleton
      -> core influence
      -> Core / Soft / Surface proxy
      -> observed visual controllers/correspondence

Scale changes invalidate Physics because lengths, volumes, mass and inertia are scale dependent.

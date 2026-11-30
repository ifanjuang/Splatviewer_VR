# Windows Batch UI — Human Asset Baker

## Purpose

Standalone Windows front-end for:
- still-image Appearance generation;
- folder/batch generation;
- video Appearance generation;
- optional structural completion;
- optional still-image Physics.

The UI remains ML-free. It creates jobs, manages queue/cache, launches isolated provider processes, parses progress/logs, and previews results.

Recommended frontend: PySide6 packaged as a Windows executable.

## Inputs

Accepted:
- image;
- multiple images;
- folder;
- recursive folder;
- video;
- extracted frame directory.

Video is Appearance-only initially.

## Main workflow

    +----------------------------------------------------------------+
    | Human Asset Baker                                              |
    +----------------------------------------------------------------+
    | [Add Files] [Add Folder] [Add Video] [Remove] [Clear]          |
    |                                                                |
    | Queue                                                          |
    | Input | Type | Geometry | DP2 | Status | Progress | Output      |
    |                                                                |
    |----------------------------------------------------------------|
    | Geometry                                                       |
    | [ Sapiens | ml-sharp ]                                         |
    | [ ] Depth Pro 2                                                 |
    | Quality [Fast | Standard | HQ]                                  |
    |                                                                |
    | Human Analysis                                                 |
    | [x] Matte   [x] Segmentation   [x] Normal                       |
    | Pose: Auto                                                      |
    |                                                                |
    | Scale                                                          |
    | [ Auto ]   Known height [       ] cm                            |
    |                                                                |
    | Render Data                                                    |
    | [x] Photo / Unlit                                               |
    | [ ] Relight / PBR maps                                          |
    |                                                                |
    | Full Body                                                      |
    | [ ] Complete body for Physics                                   |
    | [ ] Complete unseen appearance                                  |
    |                                                                |
    | Physics                                                        |
    | [ ] Enable Physics                     (still image only)        |
    |                                                                |
    | [Advanced...]                                                   |
    | [Start Queue] [Pause after current] [Cancel] [Retry Failed]     |
    +----------------------------------------------------------------+
    | Current provider / item / VRAM / cache / log                   |
    +----------------------------------------------------------------+

## Geometry semantics

Primary choices:
- Sapiens Pointmap;
- ml-sharp.

Depth Pro 2 is a checkbox/refiner, not a separate primary geometry choice.

The UI must not imply that ml-sharp is converted permanently to mesh. Native GS remains the render representation when selected.

## Pose semantics

Pose defaults to `Auto`.

Run Pose only when required by:
- scale measurement;
- partial-body interpretation;
- structural/MHR fitting;
- Physics.

If already cached for scale, reuse it for Physics.

## Scale UX

Normal:

    Scale: Auto

Optional:

    Known person height: 178.0 cm

If provided, show:
- target height;
- measured/fitted height;
- scale factor;
- measurement method;
- confidence.

For partial-body sources, display clearly when MHR-assisted scaling was used.

Physics cannot start until scale is resolved/locked.

## Rendering UX

Default:
- Photo / Unlit.

Optional:
- Relight / PBR maps.

The UI should distinguish:
- source appearance;
- Albedo;
- Ngeom;
- Nsapiens;
- Nphys;
- Ndetail.

Precomputing PBR maps is optional.

Switching renderer later in UE does not rerun inference.

## Full-body UX

Two separate controls:

    Complete body for Physics
    Complete unseen appearance

Do not couple them.

A user can have:
- partial visible bust;
- complete inferred MHR skeleton/body;
- no rendered legs.

## Batch scheduling

Default: provider-major.

Example:

    Sapiens Seg -> all compatible items -> unload
    Sapiens Matte -> all compatible items -> unload
    selected Sapiens Pointmap -> all Sapiens-geometry items -> unload
    ml-sharp -> all ml-sharp items -> unload
    Depth Pro 2 -> all enabled items -> unload
    Sapiens Normal -> all compatible items -> unload
    optional Marigold maps -> all enabled items -> unload

Then perform cache-aware per-item fusion/pack.

## Batch modes

### Throughput
Provider-major scheduling.

### Preview-first
Finish one item end-to-end to inspect quality before continuing.

### Resume
Compute only missing/stale dependencies.

## Video

Recommended HQ video:

    Depth Pro 2 video
    + Sapiens Matte
    + Sapiens Segmentation
    + Sapiens Normal
    + optional Sapiens Pointmap

ml-sharp video remains experimental until temporal GS consistency exists.

Video UI:
- Physics disabled;
- scale locked at clip level;
- raw/stabilized preview;
- temporal confidence/flicker diagnostics;
- frame navigation.

## Preview

Appearance preview should expose:
- native visual result;
- source RGB/native GS appearance;
- optional canonical observed surface;
- matte;
- segmentation;
- Pointmap/depth where available;
- Ngeom;
- Nsapiens;
- Nphys;
- Ndetail;
- Albedo when generated;
- confidence;
- observed/inferred state;
- scale status.

If structural body exists:
- MHR overlay;
- skeleton;
- observed-to-MHR correspondence;
- inferred/out-of-frame body mask.

## Dependency-aware rebuild examples

Change alpha threshold:
    -> surface fusion
    -> Appearance metadata/package

Enable Albedo:
    -> Albedo provider
    -> Appearance render-layer manifest

Change render mode in UE:
    -> no bake

Change known height:
    -> scale
    -> scaled visual/structural transforms
    -> Physics becomes stale

Change MHR fit:
    -> correspondence
    -> Physics becomes stale

Change Ndetail only:
    -> render layer
    -> Physics remains valid

## Logs and diagnostics

Required:
- current provider/model;
- item/frame;
- phase;
- progress;
- GPU free/total VRAM;
- elapsed time;
- cache hits;
- copy full log;
- open output folder;
- retry failed task only;
- provider path/checkpoint diagnostics.

## Packaging

Conceptual:

    HumanAssetBaker/
      HumanAssetBaker.exe
      config/
      baker/
      providers/
        sapiens2.env
        depthpro2.env
        ml-sharp.env
        marigold.env
        sam3d_body.env
        mhr.env

Provider environments remain isolated.

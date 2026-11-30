# Human Asset runtime containers in Unreal

The scientific NPZ caches stay outside Unreal runtime. UE reads two related native containers through the same validated parser.

## Appearance — `.sapp`

Magic:

    SAPP0001

Schema:

    humanasset.appearance.v1

May contain:
- `surface.vertices`
- `surface.faces`
- `surface.uv_source_top_left`
- macro/detail/semantic/confidence chunks
- references to native ml-sharp PLY geometry
- Scale Lock provenance
- optional Marigold render layers

For ml-sharp, the native PLY remains the preferred visual representation. The manifest records its path/hash and the uniform global scale that must be applied to Gaussian positions and spatial scales.

## Physics — `.sphys`

Magic:

    SPHYS001

Schema:

    sphysics.runtime.v1

Contains:
- MHR body/core/soft proxy data
- structural joints
- observed controller bindings
- barycentric MHR triangle bindings
- scale-locked observed surface
- alignment metadata

The Physics manifest references the exact Appearance asset SHA256 and Scale Lock.

## Shared binary layout

Both formats use:
- 64-byte fixed header;
- little-endian data;
- uncompressed C-order chunks;
- 64-byte chunk alignment;
- UTF-8 JSON manifest at the end of the file.

The existing `FSapiensPhysicsRuntimeAsset` class now acts as the shared validated container reader for source compatibility. `FSapiensAppearanceRuntimeAsset` is a semantic alias to the same parser.

The parser validates:
- magic/type;
- version;
- endian marker;
- file size;
- manifest bounds/schema;
- supported dtypes;
- duplicate names;
- chunk alignment/bounds;
- shape overflow;
- dtype x shape byte-size.

It exposes:
- container kind;
- schema;
- source path/hash;
- geometry engine;
- native geometry path;
- Scale Lock status/hash/factor;
- chunks;
- Physics joint names where present.

## Coordinate boundary

Baker camera convention:
- X right;
- Y down;
- Z forward;
- meters after Scale Lock.

Unreal convention:
- X forward;
- Y right;
- Z up;
- centimeters.

Current conversion:

    (X,Y,Z)_camera_m -> (Z, X, -Y)_UE_cm

Scale Lock is already consumed by the container data/manifest. UE must not independently invent a second body scale.

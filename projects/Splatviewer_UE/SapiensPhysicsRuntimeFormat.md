# Sapiens Physics runtime container

The baker's NPZ files are scientific/debug caches. Unreal runtime does not parse NPZ.

The final runtime task writes one `asset.sphys` file with:
- 64-byte fixed header;
- uncompressed little-endian C-order data chunks;
- every chunk starting at a 64-byte file offset;
- UTF-8 JSON manifest stored at the end of the file.

The header points to the manifest. The manifest describes each chunk by name, dtype, shape, offset and byte size.

Current dtypes:
- `f16`
- `f32`
- `i32`
- `u8`

`FSapiensPhysicsRuntimeAsset` validates the complete container before exposing any chunk. It rejects:
- wrong magic/version/endian marker;
- file-size mismatch;
- manifest outside file bounds;
- unsupported dtypes;
- duplicate names;
- non-aligned chunks;
- shape multiplication overflow;
- chunks outside the data region;
- dtype x shape byte-size mismatches.

Useful current chunk groups:

```text
physics.body_*
physics.joint_*
physics.observed_*

surface.vertices
surface.faces
surface.uv_source_top_left
surface.normal_phys
surface.geometry_confidence
surface.semantic_label
surface.alpha

alignment.pointmap_intrinsics
alignment.source_size_hw
alignment.scale
alignment.rotation
alignment.translation
```

The loader owns the full file buffer so chunk pointers remain valid.

The source high-resolution RGB image is currently referenced by path + SHA256 in the manifest, not embedded. Appearance textures will remain sidecars until the PBR/detail-normal stage is finalized.

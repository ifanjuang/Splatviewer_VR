# Splatviewer UE — qualification lab

Target: Unreal Engine 5.9 Preview, Windows x64, DX12 SM6, OpenXR.
This is the sole active viewer target; the historical Unity project is retained unchanged. No third-party code or binaries are redistributed here.

## Qualification order
1. guwinston/UEGaussianSplatting: current reference renderer and direct external PLY path.
2. Epic Gaussian Splat Asset: audit the actual installed UE5.9 plugin; editor import alone is not runtime loading.
3. YuanBaoSMadLab/OpenSplat4D: hierarchical LOD and 4D; compare against NanoGS.
4. External MLSLabs and XGRIDS only if compatible binaries and usage terms are available.
5. UEPointForge: no code reuse until license is established.

Run the environment audit from PowerShell:
```powershell
& ./tools/unreal/Audit.ps1 -EngineRoot 'C:\Program Files\Epic Games\UE_5.9'
```
Record exact engine changelist, compiler, driver and candidate commit before compiling. This lab has experimental viewer and XR code, but no packaged UE5.9 or headset qualification. See Qualification.md for the local native renderer inventory command.

Acceptance: packaged external PLY loading, both eyes, deterministic idle rendering, SH0/SH3 fidelity, metric scale, unload/reload, frame-time and memory comparison with Unity. No renderer selected until measured.


## Folder asset V1

One asset = one directory. Its immediate PLY files are frames, sorted by
ASCII natural numeric filename order (case-fold ASCII; original UTF-16
filename breaks ties). No recursion: library directories, LODs, alternate
takes and caches must not contribute PLY files to the same asset directory.
A single PLY is static; multiple PLYs are independent animation frames.
Example:

    MyAsset/
      frame_0001.ply
      frame_0002.ply
      preview.jpg       (optional)
      appearance.sapp   (optional candidate)
      physics.sphys     (optional candidate)
      asset.json        (optional)

Optional UTF-8 JSON (at most 64 KiB):
    {"schema_version":1,"fps":30,"source_scale":1.0}

FPS range 1..240, omitted means unspecified; source_scale range 1e-6..1e6,
default 1, applied once after the backend's native units conversion. No
manifest paths, source digests, temporal correspondence or topology inferred.
A malformed manifest is rejected; no original files are changed. All direct
PLY files belong to the sequence; place other PLYs outside it. Maximum
100000 frames. Sidecar names are conventional and their presence is not
compatibility. Never activate physics or materials without frame-specific
provenance and binding checks.

Launch an existing Guwinston lab with -Asset="Q:\Assets\MyAsset" -desktop
or -vr. Existing -Splat and -Appearance remain supported separately.
USplatFolderAssetLibrary::InspectAsset and ASplatLabGameMode::OpenAssetFolder /
SelectAssetFrame are the Blueprint-facing shared UI entrypoints. Opens first
frame; manual frame selection preserves current placement, using synchronous
import. Submitted is not GPU-ready. No realtime playback, prefetch, auto-facing or LOD activation yet.
See the experimental common UMG library panel below. Native automation test:
Splatviewer.Library.FolderAsset (UE Editor required). No UE compile here.

## Fixed skeleton policy

If a qualified skeleton exists, capture its initial **posed** transforms
(not T/bind pose) in asset-local metric space when physics starts.
All bones are kinematic: no gravity, no contact-driven movement and no
ragdoll by default. Gravity acts on free soft tissue, clothing and other
deformable nodes. True rigid attachment nodes stay fixed to the captured
bone frames; compliant attachments retain their own stiffness/damping.
Do not freeze all vertices with bone weights. Camera navigation never changes
asset placement, skeleton, or local gravity. Explicit asset transforms, if
added to the UI later, must move the entire asset consistently.
Reset/restart captures the chosen initial pose explicitly. Playback remains
separate; interactive animation with moving bone targets is a future opt-in,
not implicit. Without qualified bone/attachment data, do not invent anchors.
The fixed_skeleton.py CPU reference supplies frozen attachment targets;
the gravity regression uses XPBD. Not yet connected to a live UE rig or solver.


## Experimental common Desktop / VR library panel

Enable the native UMG panel with `-LibraryUI -Library="Q:/Assets" -desktop`
or `-LibraryUI -Library="Q:/Assets" -vr`. The library option sets its first
directory; without it, use the loaded asset's parent, last saved directory
or project Saved directory. Existing launch modes remain unchanged without
-LibraryUI. Tab toggles the desktop panel; right stick click toggles VR.
Same UMG widget, model and import API in both modes. Favorites and last
directory use a local SaveGame slot; no source files written. Direct child
folders only; select then open, or navigate parent. A selected folder with
invalid asset metadata is rejected rather than silently loaded.

VR: A opens, B parent, X adds/removes favorite, Y toggles favorites,
left stick click opens current directory. With the menu open, hold left
trigger to route left stick Y to list selection and right stick X to frame
selection. Other axes remain available, and right grip/trigger navigation
always works. Return the two shared axes to neutral before they resume
locomotion after releasing the modifier. No blanket locomotion block.
The panel is placed 1.5m in front of initial head yaw and attached to
the navigation rig (not locked to the head). No new hand contact dispatch.
Desktop offers mouse buttons and typed directory address. Keep legacy input bindings consistent with
current XR pawn; migrate to Enhanced Input as a coordinated later change.

Native tests: Splatviewer.Library.FolderAsset and
Splatviewer.Library.NavigationAndFavorites (no real user save changes).
CI CPU regression is not a native compile or Quest test. Actual panel
layout, controller action delivery and input isolation require UE5.9
editor and packaged headset validation. Current version displays metadata
and candidate sidecars, not preview textures. Manual frame selection uses
synchronous import, not smooth playback. No automatic recentering,
quality presets, hand-pointer or physics activation here.


## VR camera navigation

Reference: historical Unity WorldGrabManipulator (right controller).
Unlike the historical implementation, move the XR pawn/tracking rig instead
of the Gaussian world transform. Right grip translates XYZ without rotation;
right trigger rotates XYZ around the right controller's tracked position,
compensating translation so the grabbed world point stays fixed. Grip wins
if both are pressed. Stick locomotion is retained, except during an active
right-hand gesture to avoid double movement; opening the menu does not
disable it. Left trigger is a deliberate menu-axis modifier, not camera
rotation. No default inertial continuation after release.

Use tracking-rig-relative hand poses to avoid feedback from moving the rig.
For start rig rotation R0, translation t0, initial local controller p0,q0
and current p,q, fixed world pivot P=t0+R0*p0:
- grip: R=R0, t=P-R*p
- trigger: R=R0*q0*inverse(q), t=P-R*p

Quaternion rotation filtering is optional (on by default); pivot uses the
actual tracked position. Tracking loss, discontinuity, gesture changes and
invalid transforms rebase without jumps. Scene pose, skeleton, gravity,
and asset scale stay unchanged. Legacy SpatialInteraction remains a
separate experimental asset-manipulation reference, not the default input.

Native tests: Splatviewer.XR.CameraNavigation.Pivot and
Splatviewer.XR.CameraNavigation.Transitions. CPU CI does not compile these.
Qualify all axes, grip/trigger switching, menu open/close during motion,
tracking recovery, HMD late update and comfort on the Quest headset.

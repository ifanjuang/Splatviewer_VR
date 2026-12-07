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
import. Submitted is not GPU-ready. No realtime playback, prefetch, UMG
widget, auto-facing or LOD activation yet. Native automation test:
Splatviewer.Library.FolderAsset (UE Editor required). No UE compile here.

## Fixed skeleton policy

If a qualified skeleton exists, capture its initial **posed** transforms
(not T/bind pose) in asset-local metric space when physics starts.
All bones are kinematic: no gravity, no contact-driven movement and no
ragdoll by default. Gravity acts on free soft tissue, clothing and other
deformable nodes. True rigid attachment nodes stay fixed to the captured
bone frames; compliant attachments retain their own stiffness/damping.
Do not freeze all vertices with bone weights. Global viewer grab/rotate/scale
changes placement of the entire asset, not the local skeletal pose.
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

VR: left stick Y selects, A opens, B parent, X adds/removes favorite,
Y toggles favorites, left stick click opens current directory, right stick
X selects a frame of the currently loaded asset. Neutral required before
axis actions repeat. Panel placed 1.5m in front of initial head yaw;
camera navigation and anatomical input suspended until menu closes and inputs return
to neutral. No new hand contact dispatch. Desktop offers mouse buttons
and typed directory address. Keep legacy input bindings consistent with
current XR pawn; migrate to Enhanced Input as a coordinated later change.

Native tests: Splatviewer.Library.FolderAsset and
Splatviewer.Library.NavigationAndFavorites (no real user save changes).
CI CPU regression is not a native compile or Quest test. Actual panel
layout, controller action delivery and input isolation require UE5.9
editor and packaged headset validation. Current version displays metadata
and candidate sidecars, not preview textures. Manual frame selection uses
synchronous import, not smooth playback. No automatic recentering,
quality presets, hand-pointer or physics activation here.


## Scene navigation versus anatomical input (Quest Touch)

Outside the library menu, hold right A and physically move the right
controller to translate the camera rig in XYZ, inverse to controller
motion (the scene appears to follow the hand). Hold right B and rotate
the controller to orbit the camera rig in all three axes, about the
controller tracking position captured at press. B uses full quaternions
and a fixed pivot; controller translation during B does not move that
pivot. Neither gesture moves the Gaussian asset, skeleton, or simulation
reference. HMD tracking remains relative to the rig.

Release before changing gestures. A+B together, tracking loss, a large
tracking discontinuity or menu opening suspends the clutch; a fresh
press after neutral is required. No inertia or scaling is implied by
these gestures. Legacy thumbstick locomotion is opt-in via
bEnableStickLocomotion; disabled by default. Stick click and contextual
menu bindings remain available as before.

Both controllers' grips and triggers are reserved for anatomical tools.
They no longer manipulate global scene placement. ASplatXRPawn exposes
CanInteractWithAnatomy, GetAnatomyGrip and GetAnatomyTrigger. Every future
contact/deformation consumer must respect that gate, valid tracking,
and qualified asset bindings. Navigation/menu input suspends anatomy
and anatomical hand capture; release grips/triggers before resuming.
Capture epoch separates virtual navigation from contact samples.
The existing FSpatialInteraction/SpatialGrabSolver remain experimental
reference code, not the active grip binding. Fixed skeletal pose policy
is unchanged.

Native automation: Splatviewer.XR.CameraClutch verifies inverse XYZ
translation, fixed pivot and quaternion rotation, feedback prevention,
tracking loss, simultaneous buttons and release-to-rearm. Must still
compile and test on UE5.9/Quest 3; validate actual OculusTouch key delivery,
HMD late update and comfort with pitch/roll. No native anatomical solver
connected by this change.

# XR hands — phase 1

This adds tracked hand snapshots and diagnostic visuals, not a finished
skinned hand asset or an enabled physical contact solver. Existing controller
grabbing and desktop behavior remain separate. No solver or splat motion is
driven by pinch in this phase.

## Shared contract

OpenXR XR_EXT_hand_tracking ordering: 26 joints per hand, with palm, wrist,
finger chains and fingertip spheres. 32 capsule segments plus five tip
spheres per fully valid hand (maximum 74 primitives for both hands).
Stable IDs 0..36 left, 100..136 right. No contact proxy is produced without
current valid position and radius. Missing joints suppress their own
primitives. Radius=max endpoint radius is conservative, not measured skin
shape. No per-finger radii are fabricated. Pinch uses 4 mm surface gap to
enter and 12 mm to exit; release on tracking loss.

Python reference uses right-handed Y-up meters. Unreal stores world-space
positions/radii in world units (typically cm); Unity stores world positions
in its native metric left-handed space. Explicit basis and placement
transforms must be supplied at the future solver boundary. Never send
engine coordinates directly to the mechanical solver. Python signed
distances and capsule IDs are the common offline reference.

## Unreal

Enable OpenXRHandTracking (project descriptor updated). The existing XR pawn
queries GetHandTrackingState for both hands in world coordinates after
locomotion. Tracked status is required, not just bValid. The new
GetTrackedHand accessor exposes current data for a future physics bridge.
Debug capsule/sphere visuals can be toggled with bShowHandProxies. They are
diagnostic draw calls, not production hand meshes; shipping builds may
disable debug drawing. The API exposes whole-hand tracking status, not
per-joint OpenXR validity flags, so native provider validation is still
needed. No UE 5.9 build has been executed.

## Unity Windows

XR Hands 1.7.3 is the released version for our existing Unity 6000.3 editor
(6000.3.11f1 in ProjectVersion.txt); avoid a simultaneous editor or XR
provider upgrade. See https://docs.unity.com/en-us/engine/6000.3/manual/packages-list/packages-all/pack-safe/com-unity-xr-hands.
Package manifest and lock entry updated from XR Hands package metadata;
Unity must resolve and verify the resulting lock. In the editor use
Tools/Splatviewer/Enable Windows Hand Tracking or enable the OpenXR
Hand Tracking Subsystem feature in Standalone project settings. VRRig
automatically adds the snapshot component. Dynamic updates require the
joint success flags and per-joint pose/radius; stale data clears after
100 ms. Visual capsule meshes are approximate (nonuniform scaling) and
have their colliders disabled. The Android project remains unchanged.
No Unity build, feature serialization or HMD test has been executed.

## Next qualification

- Quest 3 PCVR: verify both hands are actually exposed by the active
  OpenXR runtime (Link/Air Link or another provider). Some runtimes
  expose controllers but not hand joints. Tracking-loss, re-acquisition,
  world origin, handedness, scale and movement must be tested.
- Add a proper visual hand mesh (rigged OpenXR hand, optional model
  supplied by runtime) independently of the physics capsules. Controller
  fallback may use animated hand poses but must be marked estimated;
  never invent optical joint data.
- Feed both hands to a common contact case with fixed-step interpolated
  kinematic capsule trajectories, swept bounds, capped speed,
  tracking-loss reset, and force-limited grasp. Compare NeDO, Newton
  and XPBD. Keep global manipulation and local deformation exclusive.
- Test local pressure, sliding, pinch, dual-hand interaction and release
  before enabling physics on real assets. Haptics only when a controller
  supports them. No claim of contact, pose, or render qualification yet.

CPU geometry reference:
    python -m unittest discover -s tools/unreal/physics -p test_xr_hand_proxy.py -v

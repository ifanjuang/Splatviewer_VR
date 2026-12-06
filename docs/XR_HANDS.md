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

## Phase 2 — offline pressure bridge

xr_hand_contact.py requires an explicit orthogonal basis (including reflection
for handedness), meters-per-unit scale and origin in mechanical meters. A
nonuniform scale is rejected. The caller must change the tracking epoch on
recenter, teleport or asset/placement discontinuity. A lost proxy disappears
immediately; newly acquired proxies need two consecutive valid samples.
Default engineering limits: 3 m/s combined endpoint/radius travel, 2 mm
maximum sampled travel and at most 32 substeps. Reject rather than teleport
an invalid primitive. This is bounded sampling, not continuous collision.

The first contact model is an explicit unilateral nodal penalty on rest
boundary tributary area. It selects the deepest proxy per hand per node to
avoid overlapping-capsule overcount; the two hands remain independent.
Pressure gradient 2e6 Pa/m, pressure cap 20 kPa, net nodal force cap 2 N
are synthetic diagnostic settings, not measured tissue safety limits.
Pinned or interior nodes receive no penalty. Undefined centerline normals
are flagged. No friction, adhesion, grasp, triangle-interior contact or CCD.

Run the synthetic press/release trajectory:

    python tools/unreal/physics/xr_press_fixture.py --out xr-press
    python -m unittest discover -s tools/unreal/physics -p test_xr_hand_contact.py -v

The fixture presses a sphere representing one fingertip into a 60 mm cube
with a fixed bottom, then withdraws it. Default 120 frames at 300 Hz; 4x4x4
cells, 384 tets. Reports contain sampled nodal penetration, displacement,
minimum J and mean absolute local volume drift. Completion is not runtime
qualification. A nodal penalty can miss contact between surface nodes and
cannot guarantee nonpenetration. This phase is an offline CPU reference,
not wired to live Unity/Unreal poses or the NeDO/Newton contact adapters.
Next: tracked frame capture/replay, analytic or triangle-based contact and
CCD, then force-limited local pinch and two-hand contact with common solver
qualification. Keep global manipulation separate from local physical contact.

## Phase 3 — capture and replay

`gs.xr_hand_capture.v1` is newline-delimited JSON: one header followed by
consecutive timestamped dual-hand frames. Every frame includes a monotonic
nanosecond timestamp, sequence, discontinuity epoch, and left/right records.
Each hand carries its source and 26 ordered joint slots; a joint may be null,
with independently nullable radius and orientation. Quaternion order xyzw.
All coordinates are right-handed Y-up meters. No radius or pose is fabricated.
Source values: optical, controller_estimated, runtime_unclassified, synthetic.
A source switch does not blend data. A gap above 100 ms or epoch change
produces no substep samples; consumers must reset contact history and must not
advance physics across that interval. A missing hand immediately disappears.
Capture-world trajectories require explicit placement conversion before replay;
asset-local captures reject double transforms. Moving asset placement requires
synchronized transform recording, not implemented in this version.

Unity Windows: in play mode enable capture explicitly using
XRTrackedHandProxies.StartCapture(), its component context menu, or opt-in
captureOnStart. StopCapture() closes the local JSONL file in
Application.persistentDataPath. Nothing is uploaded; recording is off by default.
The current XR runtime does not necessarily reveal the tracking source, so
records are labelled runtime_unclassified. Unity world pose conversion uses
(x,y,-z) and (-qx,-qy,qz,qw). Timeout records a null-hand discontinuity.
Call MarkCaptureDiscontinuity() on teleports/recentering or placement changes;
large origin jumps also increment the epoch. The synchronous diagnostic file
writer is not a qualified low-latency production capture path. Unreal native
capture remains pending; both engines can use the offline format.

    python -m unittest discover -s tools/unreal/physics -p test_xr_hand_capture.py -v

The Python read_capture/write_capture functions validate the schema and reject
missing records, duplicate JSON keys, nonfinite values, invalid poses and
nonmonotonic sequence/time. replay_intervals produces bounded capsule samples
with explicit reset and discarded-ID diagnostics, not fixed-frequency physics
or CCD. Synthetic tests do not establish native HMD recording correctness.

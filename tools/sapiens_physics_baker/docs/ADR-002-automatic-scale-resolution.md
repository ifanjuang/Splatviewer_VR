# ADR-002 — Automatic metric scale resolution

Status: Accepted  
Date: 2026-11-30

## Decision

Scale is resolved by a dedicated provider-independent `ScaleResolver`.

Geometry, Appearance and Physics must not silently assume that one geometry unit equals one meter.

Every generated asset records:

- `meters_per_unit`;
- `status`: `metric`, `estimated` or `user_calibrated`;
- primary source;
- contributing sources;
- confidence;
- relative disagreement;
- warnings.

## Source hierarchy

Preferred scale evidence, from strongest to weakest:

1. explicit known reference / user-entered body height;
2. Depth Pro 2 metric geometry;
3. ml-sharp metric geometry;
4. Sapiens2 Pointmap metric scale prediction;
5. SAM 3D Body / MHR body-size prior;
6. Sapiens Pose anthropometric prior.

Lower-priority priors validate stronger metric sources rather than averaging them away.

## Important distinction: pose is not an absolute ruler

Sapiens Pose 308 is a 2D pose estimator. Pose by itself cannot recover real centimeters from one unconstrained monocular photograph.

It is nevertheless useful for:

- measuring a reliable body extent in image/geometry space;
- rejecting foreshortened or occluded height estimates;
- identifying head / shoulder / hip / ankle / heel landmarks;
- stabilizing scale across frames;
- converting a known/user-entered body height into a geometry scale;
- validating the scale inferred by Depth Pro 2, ml-sharp or Sapiens Pointmap.

Therefore `sapiens_pose_prior` is an estimated fallback, not an authoritative metric source.

## SAM 3D Body / MHR

SAM 3D Body predicts an MHR body including body scale parameters and a 3D body prior.

Its estimated body stature can provide a stronger anthropometric scale prior than 2D pose alone, especially when Physics is enabled.

However it is still inferred from one image. It is not treated as ground-truth metric calibration.

Recommended use:

    observed geometry body height in provider units
                  +
    MHR predicted body stature in meters
                  ↓
        candidate meters_per_unit

This candidate validates/backs up the main geometry scale.

## Sapiens2 Pointmap

Sapiens2 Pointmap predicts canonical per-pixel XYZ plus a scalar used to scale the pointmap toward metric geometry.

The Sapiens2 maintainers explicitly note that monocular metric scale is ill-posed and that the predicted scalar can vary significantly between nearly identical video frames.

Consequences:

- still image: Sapiens Pointmap scale can be used automatically, with medium confidence;
- video: do not allow per-frame Sapiens scale to make the subject grow/shrink;
- use a clip-level locked subject scale, preferably anchored by Depth Pro 2 when enabled.

## Depth Pro 2

When enabled, Depth Pro 2 is the preferred automatic metric anchor.

It provides depth in meters and camera focal information. For video it is especially valuable because its published pipeline is designed for temporally consistent metric depth.

Sapiens Pose/Pointmap remain useful as human-specific validation/correction signals.

## ml-sharp

ml-sharp declares its Gaussian representation metric with absolute scale.

When ml-sharp is the geometry engine, its scale can therefore be the primary metric source. Depth Pro 2, when enabled, becomes an independent metric cross-check and optional geometry refiner.

## Automatic resolution by geometry mode

### Sapiens only

    Sapiens Pointmap metric scalar
          ↓
    Sapiens Pose body-proportion check
          ↓
    ScaleResolver

Result status:
- usually `metric` from Pointmap, but confidence reflects monocular ambiguity;
- if Pointmap scale is inconsistent, fallback may become `estimated`.

### Sapiens + Depth Pro 2

    Depth Pro 2 metric scale  ← primary
    Sapiens Pointmap scale    ← cross-check
    Sapiens Pose              ← human proportion check

This is the preferred HQ Human mode.

### ml-sharp only

    ml-sharp metric scale     ← primary
    Sapiens Pose/seg          ← optional human validation

### ml-sharp + Depth Pro 2

    ml-sharp metric scale
          ↕ metric consistency
    Depth Pro 2 metric scale

If the two disagree beyond threshold, the asset is flagged for review rather than silently averaged.

## User height override

Advanced UI exposes:

    Scale
    [ Auto ]

    Known subject height
    [       ] cm

When a valid subject height is entered, it becomes authoritative:

    scale = target_height_m / measured_geometry_height

Pose/segmentation are used to measure geometry height robustly.

The user value overrides learned metric estimates but provenance remains recorded.

## Video

For video, subject scale is locked at clip level.

Do not apply a different body scale independently to every frame.

Preferred strategy:

1. collect valid metric observations over reliable frames;
2. reject occluded/extreme-pose frames;
3. compute a robust clip-level scale;
4. apply that scale consistently;
5. use per-frame depth only for shape/depth variation, not body growth.

When Depth Pro 2 is active, it supplies the preferred absolute metric anchor.

Without an authoritative metric source, Sapiens Pose/MHR may stabilize scale but the manifest remains `estimated`.

## UI

Normal UI:

    Scale
    Auto  ✓

    Status:
    Metric — Depth Pro 2
    Confidence 94 %

or:

    Estimated — Sapiens/MHR prior
    Confidence 63 %
    ⚠ No absolute reference

Advanced:

    Scale source priority
    [ Auto ]

    [ ] Lock scale to entered height
    Height [178.0] cm

    Metric disagreement warning
    [5.0] %

    Video
    [x] Lock subject scale across clip

## Physics

Physics always consumes the resolved scale.

Scale is applied consistently to:

- visible geometry;
- MHR body/skeleton;
- bone lengths;
- collision radii;
- Surface / Soft / Core distances;
- controller rest positions;
- gravity-compatible spatial units;
- mass/inertia derivation.

Physics must never infer its own independent scale after the Appearance asset has been accepted.

The Physics package references the Appearance scale provenance and hash.

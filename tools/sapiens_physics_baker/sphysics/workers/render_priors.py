from __future__ import annotations

import argparse
import json
import time
from pathlib import Path

EVENT_PREFIX = "SPHYSICS_EVENT="

# Sapiens2 29-class labels.
BG = 0
FACE_NECK = 3
L_FOOT = 5
L_HAND = 6
L_LOWER_ARM = 7
L_LOWER_LEG = 8
L_UPPER_ARM = 11
L_UPPER_LEG = 12
R_FOOT = 14
R_HAND = 15
R_LOWER_ARM = 16
R_LOWER_LEG = 17
R_UPPER_ARM = 20
R_UPPER_LEG = 21
TORSO = 22
LOWER_LIP = 24
UPPER_LIP = 25

SKIN_CLASSES = (
    FACE_NECK,
    L_FOOT,
    L_HAND,
    L_LOWER_ARM,
    L_LOWER_LEG,
    L_UPPER_ARM,
    L_UPPER_LEG,
    R_FOOT,
    R_HAND,
    R_LOWER_ARM,
    R_LOWER_LEG,
    R_UPPER_ARM,
    R_UPPER_LEG,
    TORSO,
    LOWER_LIP,
    UPPER_LIP,
)


def emit(event: str, **payload) -> None:
    print(
        EVENT_PREFIX
        + json.dumps(
            {"event": event, "time": time.time(), **payload},
            separators=(",", ":"),
        ),
        flush=True,
    )


def parse_args() -> argparse.Namespace:
    p = argparse.ArgumentParser()
    p.add_argument("--segmentation", required=True)
    p.add_argument("--segmentation-meta", required=True)
    p.add_argument("--output-dir", required=True)
    p.add_argument("--skin-specular-ue", type=float, default=0.35)
    p.add_argument("--dielectric-specular-ue", type=float, default=0.50)
    return p.parse_args()


def main() -> int:
    args = parse_args()
    import numpy as np

    if not (0.0 <= args.skin_specular_ue <= 1.0):
        raise ValueError("--skin-specular-ue must be in [0,1]")
    if not (0.0 <= args.dielectric_specular_ue <= 1.0):
        raise ValueError("--dielectric-specular-ue must be in [0,1]")

    seg_path = Path(args.segmentation)
    meta_path = Path(args.segmentation_meta)
    seg = np.load(seg_path)
    meta = json.loads(meta_path.read_text(encoding="utf-8"))

    probs = np.asarray(seg["probabilities"], dtype=np.float32)
    if probs.ndim != 3 or probs.shape[0] < 29:
        raise RuntimeError(
            f"Expected Sapiens segmentation probabilities [C,H,W] with >=29 classes, got {probs.shape}"
        )

    probs = np.clip(probs, 0.0, 1.0)
    denom = np.clip(probs.sum(axis=0, keepdims=True), 1e-8, None)
    probs = probs / denom

    p_fg = np.clip(1.0 - probs[BG], 0.0, 1.0)
    skin_probability = np.clip(
        probs[np.asarray(SKIN_CLASSES, dtype=np.int64)].sum(axis=0),
        0.0,
        1.0,
    )

    # SSS is a rendering eligibility/weight mask, not a measured thickness or
    # mean-free-path. Soft probabilities preserve transitions at skin/clothing
    # and silhouette boundaries.
    sss_mask = skin_probability.astype(np.float32)

    # Unreal's Specular input is an IOR/F0 control, not highlight sharpness.
    # UE documents 0.5 as the common dielectric default (~4% reflectivity) and
    # ~0.35 as a measured skin value. Roughness remains an independent layer.
    conditional_skin = np.divide(
        skin_probability,
        np.clip(p_fg, 1e-6, None),
        out=np.zeros_like(skin_probability),
        where=p_fg > 1e-6,
    )
    conditional_skin = np.clip(conditional_skin, 0.0, 1.0)
    specular_ue = (
        float(args.dielectric_specular_ue)
        + (
            float(args.skin_specular_ue)
            - float(args.dielectric_specular_ue)
        )
        * conditional_skin
    )
    specular_ue = np.where(p_fg > 0.02, specular_ue, 0.0)
    specular_ue = np.clip(specular_ue, 0.0, 1.0).astype(np.float32)

    out = Path(args.output_dir)
    out.mkdir(parents=True, exist_ok=True)
    np.savez_compressed(
        out / "render_priors.npz",
        sss_mask=sss_mask.astype(np.float16),
        specular_ue=specular_ue.astype(np.float16),
        skin_probability=skin_probability.astype(np.float16),
        foreground_probability=p_fg.astype(np.float16),
    )

    raster_h = int(meta.get("raster_size_hw", [probs.shape[1], probs.shape[2]])[0])
    raster_w = int(meta.get("raster_size_hw", [probs.shape[1], probs.shape[2]])[1])
    source_h = int(meta.get("source_size_hw", [raster_h, raster_w])[0])
    source_w = int(meta.get("source_size_hw", [raster_h, raster_w])[1])

    output_meta = {
        "schema": "humanasset.render_priors.v1",
        "source": "Sapiens2 segmentation probabilities",
        "source_size_hw": [source_h, source_w],
        "raster_size_hw": [raster_h, raster_w],
        "uv_mapping": (
            "full-source normalized UV, top-left origin; Sapiens segmentation "
            "uses direct full-frame resize without padding"
        ),
        "layers": {
            "sss_mask": {
                "range": [0.0, 1.0],
                "meaning": (
                    "skin subsurface-rendering eligibility/weight prior; "
                    "not physical thickness or measured mean free path"
                ),
                "color_space": "linear scalar",
                "unlit_usage": "ignored",
            },
            "specular_ue": {
                "range": [0.0, 1.0],
                "meaning": "Unreal Engine Specular material-input prior",
                "skin_value": float(args.skin_specular_ue),
                "default_dielectric_value": float(args.dielectric_specular_ue),
                "color_space": "linear scalar",
                "unlit_usage": "ignored",
                "note": (
                    "Specular controls dielectric F0/IOR strength. Roughness "
                    "controls highlight width and remains an independent layer."
                ),
            },
            "skin_probability": {
                "range": [0.0, 1.0],
                "meaning": "sum of Sapiens exposed-skin/body probabilities",
                "color_space": "linear scalar",
            },
        },
        "skin_classes": list(SKIN_CLASSES),
        "physics_usage": "none",
        "created_unix": time.time(),
    }
    (out / "render_priors_meta.json").write_text(
        json.dumps(output_meta, indent=2, ensure_ascii=False),
        encoding="utf-8",
    )

    emit(
        "render_priors_complete",
        raster_size_hw=[raster_h, raster_w],
        mean_sss=float(sss_mask.mean()),
        mean_specular_foreground=(
            float(specular_ue[p_fg > 0.5].mean())
            if np.any(p_fg > 0.5)
            else 0.0
        ),
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

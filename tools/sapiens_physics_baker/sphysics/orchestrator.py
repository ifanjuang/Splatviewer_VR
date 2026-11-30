from __future__ import annotations

import json
import os
import shlex
import sys
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Any

from . import ASSET_SCHEMA, __version__
from .cache import cache_key, lightweight_path_fingerprint, marker_valid, sha256_file
from .events import emit
from .job import Job
from .process_runner import run_isolated


@dataclass
class Task:
    name: str
    argv: list[str]
    cwd: str | None
    env: dict[str, str]
    outputs: list[str]
    signature: dict[str, Any]


_DENSE_OUTPUTS: dict[str, list[str]] = {
    "segmentation": ["segmentation.npz", "segmentation_labels.npy", "segmentation_meta.json"],
    "matting": ["matting.npz", "matting_meta.json"],
    "pointmap": ["pointmap.npz", "pointmap_meta.json"],
    "normal": ["normal.npz", "normal_meta.json"],
}


class Baker:
    def __init__(self, job: Job, *, dry_run: bool = False) -> None:
        self.job = job
        self.dry_run = dry_run
        self.source_sha = sha256_file(job.image.resolve())
        self.root = job.output_dir.resolve()
        self.cache_root = self.root / "cache"

        workers = Path(__file__).with_name("workers")
        self.dense_worker_script = workers / "sapiens_dense.py"
        self.pose_worker_script = workers / "sapiens_pose.py"
        self.sam3d_worker_script = workers / "sam3d_body.py"
        self.mhr_refine_worker_script = workers / "mhr_refine.py"
        self.surface_fusion_worker_script = workers / "surface_fusion.py"
        self.geometry_alignment_worker_script = workers / "geometry_alignment.py"
        self.physics_proxy_worker_script = workers / "physics_proxy.py"
        self.marigold_worker_script = workers / "marigold_v2.py"
        self.appearance_pack_worker_script = workers / "appearance_pack.py"
        self.runtime_pack_worker_script = workers / "runtime_pack.py"

        self.manifest: dict[str, Any] = {
            "schema": ASSET_SCHEMA,
            "baker_version": __version__,
            "created_unix": time.time(),
            "source": {
                "path": str(job.image.resolve()),
                "sha256": self.source_sha,
            },
            "analysis_space": {
                "convention": (
                    "Dense tasks retain their informative raster. Fusion is performed through "
                    "source-normalized UV; raw network tensor indices are never assumed aligned."
                ),
            },
            "tasks": {},
        }

    def build_tasks(self) -> list[Task]:
        dense = self._build_sapiens_dense_tasks()
        by_name = {task.name: task for task in dense}
        seg = by_name.get("sapiens.segmentation")
        matting = by_name.get("sapiens.matting")
        pointmap = by_name.get("sapiens.pointmap")
        normal = by_name.get("sapiens.normal")

        fusion_tasks = self._build_surface_fusion_task(seg, matting, pointmap, normal)
        fusion = fusion_tasks[0] if fusion_tasks else None

        marigold_tasks: list[Task] = []
        marigold_by_name: dict[str, Task] = {}
        for modality in ("depth", "normal", "albedo"):
            built = self._build_marigold_task(modality)
            marigold_tasks.extend(built)
            for task in built:
                marigold_by_name[task.name] = task

        appearance_tasks = self._build_appearance_pack_task(
            fusion,
            marigold_by_name.get("marigold.depth"),
            marigold_by_name.get("marigold.normal"),
            marigold_by_name.get("marigold.albedo"),
        )
        appearance = appearance_tasks[0] if appearance_tasks else None

        tasks: list[Task] = []
        tasks.extend(dense)
        tasks.extend(fusion_tasks)
        tasks.extend(marigold_tasks)
        tasks.extend(appearance_tasks)

        if not self.job.physics_enabled:
            return tasks

        pose_tasks = self._build_sapiens_pose_task(seg)
        pose = pose_tasks[0] if pose_tasks else None

        sam_tasks = self._build_sam3d_task(seg)
        sam = sam_tasks[0] if sam_tasks else None

        refine_tasks = self._build_mhr_refine_task(pose, sam)
        refine = refine_tasks[0] if refine_tasks else None

        alignment_tasks = self._build_geometry_alignment_task(pose, fusion, refine)
        alignment = alignment_tasks[0] if alignment_tasks else None

        physics_tasks = self._build_physics_proxy_task(fusion, refine, alignment)
        physics = physics_tasks[0] if physics_tasks else None

        runtime_tasks = self._build_runtime_pack_task(
            fusion,
            alignment,
            physics,
            appearance,
        )

        tasks.extend(pose_tasks)
        tasks.extend(sam_tasks)
        tasks.extend(refine_tasks)
        tasks.extend(alignment_tasks)
        tasks.extend(physics_tasks)
        tasks.extend(runtime_tasks)
        return tasks

    def _build_sapiens_dense_tasks(self) -> list[Task]:
        cfg = self.job.sapiens
        if not cfg or cfg.get("enabled", True) is False:
            return []

        runtime = cfg.get("runtime") or {}
        python = str(runtime.get("python") or sys.executable)
        cwd = runtime.get("cwd")
        repo = cfg.get("repo")
        tasks_cfg = cfg.get("tasks") or {}

        result: list[Task] = []
        for name in ("segmentation", "matting", "pointmap", "normal"):
            spec = tasks_cfg.get(name) or {}
            if not spec or spec.get("enabled", True) is False:
                continue

            config = spec.get("config")
            checkpoint = spec.get("checkpoint")
            if not config or not checkpoint:
                raise ValueError(f"sapiens.tasks.{name} requires config and checkpoint")

            argv = [
                python,
                str(self.dense_worker_script),
                "--task", name,
                "--config", str(config),
                "--checkpoint", str(checkpoint),
                "--input", str(self.job.image.resolve()),
                "--output-dir", "__TASK_OUTPUT__",
                "--device", self.job.device,
            ]
            if repo:
                argv += ["--sapiens-repo", str(repo)]

            result.append(Task(
                name=f"sapiens.{name}",
                argv=argv,
                cwd=str(cwd) if cwd else None,
                env={str(k): str(v) for k, v in (runtime.get("env") or {}).items()},
                outputs=_DENSE_OUTPUTS[name],
                signature={
                    "provider": "sapiens2",
                    "worker": "sapiens_dense.v1",
                    "task": name,
                    "config": lightweight_path_fingerprint(config),
                    "checkpoint": lightweight_path_fingerprint(checkpoint),
                    "device": self.job.device,
                    "storage": "native_unpadded",
                },
            ))
        return result

    def _build_sapiens_pose_task(self, seg: Task | None) -> list[Task]:
        cfg = self.job.sapiens
        spec = cfg.get("pose") or {}
        if not spec or spec.get("enabled", False) is False:
            return []
        if spec.get("command"):
            return self._build_external_task("sapiens.pose", spec)

        config = spec.get("config")
        checkpoint = spec.get("checkpoint")
        if not config or not checkpoint:
            raise ValueError("sapiens.pose requires config and checkpoint")

        runtime = spec.get("runtime") or cfg.get("runtime") or {}
        python = str(runtime.get("python") or sys.executable)
        repo = cfg.get("repo")

        argv = [
            python,
            str(self.pose_worker_script),
            "--config", str(config),
            "--checkpoint", str(checkpoint),
            "--input", str(self.job.image.resolve()),
            "--output-dir", "__TASK_OUTPUT__",
            "--device", self.job.device,
        ]

        seg_key = None
        if seg is not None:
            argv += ["--mask-labels", str(self._task_dir(seg) / "segmentation_labels.npy")]
            seg_key = self._task_key(seg)
        if repo:
            argv += ["--sapiens-repo", str(repo)]

        return [Task(
            name="sapiens.pose",
            argv=argv,
            cwd=str(runtime.get("cwd")) if runtime.get("cwd") else None,
            env={str(k): str(v) for k, v in (runtime.get("env") or {}).items()},
            outputs=["pose308.json", "pose_mhr70.json"],
            signature={
                "provider": "sapiens2",
                "worker": "sapiens_pose.v1",
                "config": lightweight_path_fingerprint(config),
                "checkpoint": lightweight_path_fingerprint(checkpoint),
                "segmentation_cache_key": seg_key,
                "mhr70_rule": "goliath308[:70]",
            },
        )]

    def _build_surface_fusion_task(
        self,
        seg: Task | None,
        matting: Task | None,
        pointmap: Task | None,
        normal: Task | None,
    ) -> list[Task]:
        spec = self.job.raw.get("surface_fusion") or {}
        if spec.get("enabled", True) is False:
            return []
        if pointmap is None or seg is None:
            emit(
                "task_unavailable",
                task="fusion.surface",
                reason="requires sapiens.pointmap and sapiens.segmentation",
            )
            return []

        runtime = spec.get("runtime") or self.job.sapiens.get("runtime") or {}
        python = str(runtime.get("python") or sys.executable)

        argv = [
            python,
            str(self.surface_fusion_worker_script),
            "--pointmap", str(self._task_dir(pointmap) / "pointmap.npz"),
            "--segmentation", str(self._task_dir(seg) / "segmentation.npz"),
            "--labels", str(self._task_dir(seg) / "segmentation_labels.npy"),
            "--output-dir", "__TASK_OUTPUT__",
            "--foreground-prob-threshold", str(float(spec.get("foreground_prob_threshold", 0.20))),
            "--alpha-threshold", str(float(spec.get("alpha_threshold", 0.05))),
            "--semantic-cut-confidence", str(float(spec.get("semantic_cut_confidence", 0.70))),
            "--edge-multiplier", str(float(spec.get("edge_multiplier", 8.0))),
            "--normal-cut-degrees", str(float(spec.get("normal_cut_degrees", 80.0))),
        ]

        dependencies: dict[str, str] = {
            "pointmap": self._task_key(pointmap),
            "segmentation": self._task_key(seg),
        }
        if normal is not None:
            argv += ["--normal", str(self._task_dir(normal) / "normal.npz")]
            dependencies["normal"] = self._task_key(normal)
        if matting is not None:
            argv += ["--matting", str(self._task_dir(matting) / "matting.npz")]
            dependencies["matting"] = self._task_key(matting)

        return [Task(
            name="fusion.surface",
            argv=argv,
            cwd=str(runtime.get("cwd")) if runtime.get("cwd") else None,
            env={str(k): str(v) for k, v in (runtime.get("env") or {}).items()},
            outputs=["surface_mesh.npz", "surface_mesh_meta.json"],
            signature={
                "provider": "sphysics",
                "worker": "surface_fusion.v1",
                "dependencies": dependencies,
                "settings": {
                    "foreground_prob_threshold": float(spec.get("foreground_prob_threshold", 0.20)),
                    "alpha_threshold": float(spec.get("alpha_threshold", 0.05)),
                    "semantic_cut_confidence": float(spec.get("semantic_cut_confidence", 0.70)),
                    "edge_multiplier": float(spec.get("edge_multiplier", 8.0)),
                    "normal_cut_degrees": float(spec.get("normal_cut_degrees", 80.0)),
                },
            },
        )]

    def _build_sam3d_task(self, seg: Task | None) -> list[Task]:
        spec = self.job.sam3d_body
        if not spec or spec.get("enabled", False) is False:
            return []
        if spec.get("command"):
            return self._build_external_task("sam3d_body.initial_mhr", spec)

        repo = spec.get("repo")
        checkpoint = spec.get("checkpoint")
        mhr_path = spec.get("mhr_path")
        runtime = spec.get("runtime") or {}
        python = runtime.get("python")
        if not all([repo, checkpoint, mhr_path, python]):
            raise ValueError(
                "sam3d_body requires repo, checkpoint, mhr_path and runtime.python"
            )

        argv = [
            str(python),
            str(self.sam3d_worker_script),
            "--repo", str(repo),
            "--checkpoint", str(checkpoint),
            "--mhr-path", str(mhr_path),
            "--input", str(self.job.image.resolve()),
            "--output-dir", "__TASK_OUTPUT__",
            "--device", self.job.device,
            "--inference-type", str(spec.get("inference_type", "full")),
        ]

        seg_key = None
        if seg is not None:
            argv += ["--mask-labels", str(self._task_dir(seg) / "segmentation_labels.npy")]
            seg_key = self._task_key(seg)
        if spec.get("fov_name"):
            argv += ["--fov-name", str(spec["fov_name"])]
        if spec.get("fov_path"):
            argv += ["--fov-path", str(spec["fov_path"])]

        return [Task(
            name="sam3d_body.initial_mhr",
            argv=argv,
            cwd=str(runtime.get("cwd") or repo),
            env={str(k): str(v) for k, v in (runtime.get("env") or {}).items()},
            outputs=["mhr_init.npz", "mhr_init.json"],
            signature={
                "provider": "sam3d_body",
                "worker": "sam3d_body.v2",
                "checkpoint": lightweight_path_fingerprint(checkpoint),
                "mhr_path": lightweight_path_fingerprint(mhr_path),
                "segmentation_cache_key": seg_key,
                "inference_type": spec.get("inference_type", "full"),
                "fov_name": spec.get("fov_name"),
                "fov_path": lightweight_path_fingerprint(spec.get("fov_path")),
            },
        )]

    def _build_mhr_refine_task(
        self,
        pose: Task | None,
        sam: Task | None,
    ) -> list[Task]:
        spec = self.job.raw.get("mhr_refine") or {}
        if not spec or spec.get("enabled", False) is False:
            return []
        if spec.get("command"):
            return self._build_external_task("mhr.refine", spec)
        if pose is None or sam is None:
            raise ValueError(
                "Built-in mhr_refine requires sapiens.pose and sam3d_body.initial_mhr"
            )

        runtime = spec.get("runtime") or self.job.sam3d_body.get("runtime") or {}
        python = runtime.get("python")
        mhr_model = spec.get("mhr_model") or self.job.sam3d_body.get("mhr_path")
        if not python or not mhr_model:
            raise ValueError(
                "mhr_refine requires runtime.python and an MHR TorchScript model"
            )

        argv = [
            str(python),
            str(self.mhr_refine_worker_script),
            "--mhr-model", str(mhr_model),
            "--mhr-init", str(self._task_dir(sam) / "mhr_init.npz"),
            "--pose-mhr70", str(self._task_dir(pose) / "pose_mhr70.json"),
            "--output-dir", "__TASK_OUTPUT__",
            "--device", self.job.device,
            "--steps", str(int(spec.get("steps", 80))),
            "--lr", str(float(spec.get("lr", 0.02))),
            "--score-threshold", str(float(spec.get("score_threshold", 0.25))),
        ]
        if spec.get("optimize_identity", False):
            argv.append("--optimize-identity")

        return [Task(
            name="mhr.refine",
            argv=argv,
            cwd=str(runtime.get("cwd")) if runtime.get("cwd") else None,
            env={str(k): str(v) for k, v in (runtime.get("env") or {}).items()},
            outputs=["mhr_final.npz", "mhr_final.json"],
            signature={
                "provider": "mhr",
                "worker": "mhr_refine.v1",
                "mhr_model": lightweight_path_fingerprint(mhr_model),
                "sam3d_cache_key": self._task_key(sam),
                "pose_cache_key": self._task_key(pose),
                "steps": int(spec.get("steps", 80)),
                "lr": float(spec.get("lr", 0.02)),
                "score_threshold": float(spec.get("score_threshold", 0.25)),
                "optimize_identity": bool(spec.get("optimize_identity", False)),
            },
        )]

    def _build_geometry_alignment_task(
        self,
        pose: Task | None,
        fusion: Task | None,
        refine: Task | None,
    ) -> list[Task]:
        spec = self.job.raw.get("geometry_alignment") or {}
        if spec.get("enabled", True) is False:
            return []
        if pose is None or fusion is None or refine is None:
            emit(
                "task_unavailable",
                task="fusion.geometry_alignment",
                reason="requires sapiens.pose, fusion.surface and mhr.refine",
            )
            return []

        runtime = spec.get("runtime") or self.job.sapiens.get("runtime") or {}
        python = str(runtime.get("python") or sys.executable)

        argv = [
            python,
            str(self.geometry_alignment_worker_script),
            "--surface", str(self._task_dir(fusion) / "surface_mesh.npz"),
            "--surface-meta", str(self._task_dir(fusion) / "surface_mesh_meta.json"),
            "--mhr-final", str(self._task_dir(refine) / "mhr_final.npz"),
            "--pose-mhr70", str(self._task_dir(pose) / "pose_mhr70.json"),
            "--output-dir", "__TASK_OUTPUT__",
            "--pose-score-threshold", str(float(spec.get("pose_score_threshold", 0.20))),
            "--sample-radius", str(int(spec.get("sample_radius", 3))),
            "--irls-iters", str(int(spec.get("irls_iters", 8))),
        ]

        return [Task(
            name="fusion.geometry_alignment",
            argv=argv,
            cwd=str(runtime.get("cwd")) if runtime.get("cwd") else None,
            env={str(k): str(v) for k, v in (runtime.get("env") or {}).items()},
            outputs=["geometry_alignment.npz", "geometry_alignment.json"],
            signature={
                "provider": "sphysics",
                "worker": "geometry_alignment.v1",
                "surface_cache_key": self._task_key(fusion),
                "mhr_refine_cache_key": self._task_key(refine),
                "pose_cache_key": self._task_key(pose),
                "settings": {
                    "pose_score_threshold": float(spec.get("pose_score_threshold", 0.20)),
                    "sample_radius": int(spec.get("sample_radius", 3)),
                    "irls_iters": int(spec.get("irls_iters", 8)),
                },
            },
        )]

    def _build_physics_proxy_task(
        self,
        fusion: Task | None,
        refine: Task | None,
        alignment: Task | None,
    ) -> list[Task]:
        spec = self.job.raw.get("physics_proxy") or {}
        if spec.get("enabled", True) is False:
            return []
        if fusion is None or refine is None or alignment is None:
            emit(
                "task_unavailable",
                task="physics.proxy",
                reason="requires fusion.surface, mhr.refine and fusion.geometry_alignment",
            )
            return []

        assets_dir = spec.get("mhr_assets_dir")
        if not assets_dir:
            emit(
                "task_unavailable",
                task="physics.proxy",
                reason="physics_proxy.mhr_assets_dir is not configured",
            )
            return []

        runtime = spec.get("runtime") or self.job.sam3d_body.get("runtime") or {}
        python = str(runtime.get("python") or sys.executable)
        lod = int(spec.get("lod", 4))

        argv = [
            python,
            str(self.physics_proxy_worker_script),
            "--mhr-assets-dir", str(assets_dir),
            "--mhr-final", str(self._task_dir(refine) / "mhr_final.npz"),
            "--alignment", str(self._task_dir(alignment) / "geometry_alignment.npz"),
            "--surface", str(self._task_dir(fusion) / "surface_mesh.npz"),
            "--surface-meta", str(self._task_dir(fusion) / "surface_mesh_meta.json"),
            "--output-dir", "__TASK_OUTPUT__",
            "--lod", str(lod),
            "--device", str(spec.get("device", "cpu")),
            "--controller-cell-px", str(int(spec.get("controller_cell_px", 12))),
            "--max-observed-controllers", str(int(spec.get("max_observed_controllers", 8000))),
            "--uv-cost-weight", str(float(spec.get("uv_cost_weight", 0.25))),
        ]

        return [Task(
            name="physics.proxy",
            argv=argv,
            cwd=str(runtime.get("cwd")) if runtime.get("cwd") else None,
            env={str(k): str(v) for k, v in (runtime.get("env") or {}).items()},
            outputs=["physics_proxy.npz", "physics_proxy.json"],
            signature={
                "provider": "sphysics",
                "worker": "physics_proxy.v1",
                "mhr_assets_dir": lightweight_path_fingerprint(assets_dir),
                "mhr_refine_cache_key": self._task_key(refine),
                "alignment_cache_key": self._task_key(alignment),
                "surface_cache_key": self._task_key(fusion),
                "settings": {
                    "lod": lod,
                    "device": str(spec.get("device", "cpu")),
                    "controller_cell_px": int(spec.get("controller_cell_px", 12)),
                    "max_observed_controllers": int(spec.get("max_observed_controllers", 8000)),
                    "uv_cost_weight": float(spec.get("uv_cost_weight", 0.25)),
                },
            },
        )]

    def _build_marigold_task(self, modality: str) -> list[Task]:
        cfg = self.job.marigold
        spec = cfg.get(modality) or {}
        if not spec or spec.get("enabled", False) is False:
            return []
        if spec.get("command"):
            return self._build_external_task(f"marigold.{modality}", spec)

        repo = spec.get("repo") or cfg.get("repo")
        runtime = spec.get("runtime") or cfg.get("runtime") or {}
        python = runtime.get("python")
        if not repo or not python:
            emit(
                "task_unavailable",
                task=f"marigold.{modality}",
                reason="requires marigold.repo and runtime.python, or an explicit command",
            )
            return []

        max_side = int(spec.get("max_side", cfg.get("max_side", 1024)))
        seed = int(spec.get("seed", cfg.get("seed", 2025)))
        checkpoint = spec.get("checkpoint")
        official_modality = "normals" if modality == "normal" else modality

        argv = [
            str(python),
            str(self.marigold_worker_script),
            "--repo", str(repo),
            "--modality", official_modality,
            "--input", str(self.job.image.resolve()),
            "--output-dir", "__TASK_OUTPUT__",
            "--max-side", str(max_side),
            "--seed", str(seed),
        ]
        if checkpoint:
            argv += ["--checkpoint", str(checkpoint)]

        output_name = {
            "depth": "depth.npy",
            "normal": "normal.npy",
            "albedo": "albedo.npy",
        }[modality]

        return [Task(
            name=f"marigold.{modality}",
            argv=argv,
            cwd=str(runtime.get("cwd") or repo),
            env={str(k): str(v) for k, v in (runtime.get("env") or {}).items()},
            outputs=[output_name, "meta.json"],
            signature={
                "provider": "marigold-v2",
                "worker": "marigold_v2.v1",
                "repo": lightweight_path_fingerprint(repo),
                "checkpoint": (
                    lightweight_path_fingerprint(checkpoint)
                    if checkpoint
                    else "official_default_for_modality"
                ),
                "modality": modality,
                "max_side": max_side,
                "seed": seed,
                "runtime_env": {
                    k: v
                    for k, v in (runtime.get("env") or {}).items()
                    if k in {"DEPTH_ASSETS_DIR", "CUDA_VISIBLE_DEVICES"}
                },
            },
        )]

    def _build_appearance_pack_task(
        self,
        fusion: Task | None,
        marigold_depth: Task | None,
        marigold_normal: Task | None,
        marigold_albedo: Task | None,
    ) -> list[Task]:
        spec = self.job.raw.get("appearance_pack") or {}
        if spec.get("enabled", True) is False:
            return []
        if fusion is None:
            emit(
                "task_unavailable",
                task="appearance.pack",
                reason="requires fusion.surface",
            )
            return []

        runtime = spec.get("runtime") or self.job.sapiens.get("runtime") or {}
        python = str(runtime.get("python") or sys.executable)

        argv = [
            python,
            str(self.appearance_pack_worker_script),
            "--surface", str(self._task_dir(fusion) / "surface_mesh.npz"),
            "--surface-meta", str(self._task_dir(fusion) / "surface_mesh_meta.json"),
            "--source-image", str(self.job.image.resolve()),
            "--source-sha256", self.source_sha,
            "--appearance-asset", str(self._task_dir(appearance) / "asset.sapp"),
            "--output-dir", "__TASK_OUTPUT__",
        ]

        dependencies: dict[str, str] = {
            "surface": self._task_key(fusion),
        }

        if marigold_depth is not None:
            argv += [
                "--marigold-depth",
                str(self._task_dir(marigold_depth) / "depth.npy"),
                "--marigold-depth-meta",
                str(self._task_dir(marigold_depth) / "meta.json"),
            ]
            dependencies["marigold_depth"] = self._task_key(marigold_depth)

        if marigold_normal is not None:
            argv += [
                "--marigold-normal",
                str(self._task_dir(marigold_normal) / "normal.npy"),
                "--marigold-normal-meta",
                str(self._task_dir(marigold_normal) / "meta.json"),
            ]
            dependencies["marigold_normal"] = self._task_key(marigold_normal)

        if marigold_albedo is not None:
            argv += [
                "--marigold-albedo",
                str(self._task_dir(marigold_albedo) / "albedo.npy"),
                "--marigold-albedo-meta",
                str(self._task_dir(marigold_albedo) / "meta.json"),
            ]
            dependencies["marigold_albedo"] = self._task_key(marigold_albedo)

        return [Task(
            name="appearance.pack",
            argv=argv,
            cwd=str(runtime.get("cwd")) if runtime.get("cwd") else None,
            env={str(k): str(v) for k, v in (runtime.get("env") or {}).items()},
            outputs=["asset.sapp", "appearance_manifest.json"],
            signature={
                "provider": "human_asset_baker",
                "worker": "appearance_pack.v1",
                "dependencies": dependencies,
            },
        )]

    def _build_runtime_pack_task(
        self,
        fusion: Task | None,
        alignment: Task | None,
        physics: Task | None,
        appearance: Task | None,
    ) -> list[Task]:
        spec = self.job.raw.get("runtime_pack") or {}
        if spec.get("enabled", True) is False:
            return []
        if fusion is None or alignment is None or physics is None or appearance is None:
            emit(
                "task_unavailable",
                task="runtime.pack",
                reason="requires appearance.pack, fusion.surface, fusion.geometry_alignment and physics.proxy",
            )
            return []

        runtime = spec.get("runtime") or self.job.sapiens.get("runtime") or {}
        python = str(runtime.get("python") or sys.executable)

        argv = [
            python,
            str(self.runtime_pack_worker_script),
            "--physics", str(self._task_dir(physics) / "physics_proxy.npz"),
            "--physics-meta", str(self._task_dir(physics) / "physics_proxy.json"),
            "--surface", str(self._task_dir(fusion) / "surface_mesh.npz"),
            "--surface-meta", str(self._task_dir(fusion) / "surface_mesh_meta.json"),
            "--alignment", str(self._task_dir(alignment) / "geometry_alignment.npz"),
            "--alignment-meta", str(self._task_dir(alignment) / "geometry_alignment.json"),
            "--source-image", str(self.job.image.resolve()),
            "--source-sha256", self.source_sha,
            "--output-dir", "__TASK_OUTPUT__",
        ]
        if spec.get("include_surface_semantics", True) is False:
            argv.append("--no-surface-semantics")

        return [Task(
            name="runtime.pack",
            argv=argv,
            cwd=str(runtime.get("cwd")) if runtime.get("cwd") else None,
            env={str(k): str(v) for k, v in (runtime.get("env") or {}).items()},
            outputs=["asset.sphys", "runtime_manifest.json"],
            signature={
                "provider": "sphysics",
                "worker": "runtime_pack.v1",
                "surface_cache_key": self._task_key(fusion),
                "alignment_cache_key": self._task_key(alignment),
                "physics_cache_key": self._task_key(physics),
                "appearance_cache_key": self._task_key(appearance),
                "include_surface_semantics": bool(spec.get("include_surface_semantics", True)),
            },
        )]

    def _build_external_task(self, name: str, spec: Any) -> list[Task]:
        if not spec or spec.get("enabled", False) is False:
            return []

        command = spec.get("command")
        if not command:
            emit(
                "task_unavailable",
                task=name,
                reason="enabled but no command configured",
            )
            return []

        if isinstance(command, str):
            command = shlex.split(command, posix=os.name != "nt")

        argv = [str(x) for x in command]
        outputs = [str(x) for x in spec.get("outputs", ["result.json"])]
        return [Task(
            name=name,
            argv=argv,
            cwd=str(spec.get("cwd")) if spec.get("cwd") else None,
            env={str(k): str(v) for k, v in (spec.get("env") or {}).items()},
            outputs=outputs,
            signature={
                "provider": name.split(".", 1)[0],
                "command": argv,
                "model": spec.get("model"),
                "version": spec.get("version"),
                "settings": spec.get("settings") or {},
            },
        )]

    def _task_key(self, task: Task) -> str:
        return cache_key(self.source_sha, task.name, task.signature)

    def _task_dir(self, task: Task) -> Path:
        return self.cache_root / _safe_name(task.name) / self._task_key(task)

    def run(self) -> dict[str, Any]:
        self.root.mkdir(parents=True, exist_ok=True)
        self.cache_root.mkdir(parents=True, exist_ok=True)
        tasks = self.build_tasks()

        emit(
            "job_start",
            image=str(self.job.image),
            task_count=len(tasks),
            dry_run=self.dry_run,
            physics_enabled=self.job.physics_enabled,
        )

        appearance_task: Task | None = None
        physics_pack_task: Task | None = None

        for index, task in enumerate(tasks):
            emit("task_plan", task=task.name, index=index, total=len(tasks))
            self._run_task(task)
            if task.name == "appearance.pack":
                appearance_task = task
            elif task.name == "runtime.pack":
                physics_pack_task = task

        if appearance_task is not None:
            appearance_path = self._task_dir(appearance_task) / "asset.sapp"
            if self.dry_run or appearance_path.is_file():
                self.manifest["appearance_asset"] = str(appearance_path)

        if physics_pack_task is not None:
            physics_path = self._task_dir(physics_pack_task) / "asset.sphys"
            if self.dry_run or physics_path.is_file():
                self.manifest["physics_asset"] = str(physics_path)

        # Transitional alias for existing UE bridge code.
        self.manifest["runtime_asset"] = (
            self.manifest.get("physics_asset")
            or self.manifest.get("appearance_asset")
        )

        manifest_path = self.root / "manifest.json"
        manifest_path.write_text(
            json.dumps(self.manifest, indent=2, ensure_ascii=False),
            encoding="utf-8",
        )
        emit(
            "job_complete",
            manifest=str(manifest_path),
            appearance_asset=self.manifest.get("appearance_asset"),
            physics_asset=self.manifest.get("physics_asset"),
            runtime_asset=self.manifest.get("runtime_asset"),
        )
        return self.manifest

    def _run_task(self, task: Task) -> None:
        key = self._task_key(task)
        task_dir = self._task_dir(task)
        marker = task_dir / "task_done.json"

        record: dict[str, Any] = {
            "cache_key": key,
            "signature": task.signature,
            "output_dir": str(task_dir),
            "outputs": task.outputs,
        }
        self.manifest["tasks"][task.name] = record

        if marker_valid(marker, task.outputs):
            record["status"] = "cached"
            emit("task_cached", task=task.name, cache_key=key)
            return

        argv = [
            (
                _expand_token(
                    token,
                    image=self.job.image.resolve(),
                    output=task_dir,
                    device=self.job.device,
                )
                if token != "__TASK_OUTPUT__"
                else str(task_dir)
            )
            for token in task.argv
        ]

        if self.dry_run:
            record["status"] = "dry_run"
            record["argv"] = argv
            emit("task_dry_run", task=task.name, argv=argv)
            return

        task_dir.mkdir(parents=True, exist_ok=True)
        started = time.time()
        result = run_isolated(
            task=task.name,
            argv=argv,
            cwd=task.cwd,
            env=task.env,
        )

        if result.returncode != 0:
            record["status"] = "failed"
            record["returncode"] = result.returncode
            emit("job_failed", task=task.name, returncode=result.returncode)
            raise RuntimeError(
                f"Task {task.name} failed with code {result.returncode}"
            )

        missing = [
            rel
            for rel in task.outputs
            if not (task_dir / rel).is_file()
        ]
        if missing:
            record["status"] = "failed"
            record["missing_outputs"] = missing
            raise RuntimeError(
                f"Task {task.name} completed but outputs are missing: {missing}"
            )

        marker_payload = {
            "status": "complete",
            "task": task.name,
            "cache_key": key,
            "duration_s": time.time() - started,
            "signature": task.signature,
            "outputs": task.outputs,
        }
        marker.write_text(
            json.dumps(marker_payload, indent=2, ensure_ascii=False),
            encoding="utf-8",
        )
        record["status"] = "complete"
        record["duration_s"] = marker_payload["duration_s"]
        emit(
            "task_complete",
            task=task.name,
            cache_key=key,
            duration_s=record["duration_s"],
        )


def _safe_name(name: str) -> str:
    return "".join(
        char if char.isalnum() or char in "._-" else "_"
        for char in name
    )


def _expand_token(
    token: str,
    *,
    image: Path,
    output: Path,
    device: str,
) -> str:
    return (
        token
        .replace("{image}", str(image))
        .replace("{output}", str(output))
        .replace("{device}", device)
    )

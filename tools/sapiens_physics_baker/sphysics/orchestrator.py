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
        self.worker_script = Path(__file__).with_name("workers") / "sapiens_dense.py"
        self.manifest: dict[str, Any] = {
            "schema": ASSET_SCHEMA,
            "baker_version": __version__,
            "created_unix": time.time(),
            "source": {
                "path": str(job.image.resolve()),
                "sha256": self.source_sha,
            },
            "analysis_space": {
                "convention": "Each dense task stores its native/unpadded raster plus source-normalized UV mapping metadata. Do not assume raw tensor pixels are aligned across tasks.",
            },
            "tasks": {},
        }

    def build_tasks(self) -> list[Task]:
        tasks: list[Task] = []
        tasks.extend(self._build_sapiens_dense_tasks())
        tasks.extend(self._build_external_task("sapiens.pose", self.job.sapiens.get("pose")))
        tasks.extend(self._build_external_task("sam3d_body.initial_mhr", self.job.sam3d_body))
        for modality in ("depth", "normal", "albedo"):
            tasks.extend(self._build_external_task(f"marigold.{modality}", self.job.marigold.get(modality)))
        tasks.extend(self._build_external_task("mhr.refine", self.job.raw.get("mhr_refine")))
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
                str(self.worker_script),
                "--task", name,
                "--config", str(config),
                "--checkpoint", str(checkpoint),
                "--input", str(self.job.image.resolve()),
                "--output-dir", "__TASK_OUTPUT__",
                "--device", self.job.device,
            ]
            if repo:
                argv += ["--sapiens-repo", str(repo)]
            signature = {
                "provider": "sapiens2",
                "worker": "sapiens_dense.v1",
                "task": name,
                "config": lightweight_path_fingerprint(config),
                "checkpoint": lightweight_path_fingerprint(checkpoint),
                "device": self.job.device,
                "storage": "native_unpadded",
            }
            result.append(Task(
                name=f"sapiens.{name}",
                argv=argv,
                cwd=str(cwd) if cwd else None,
                env={str(k): str(v) for k, v in (runtime.get("env") or {}).items()},
                outputs=_DENSE_OUTPUTS[name],
                signature=signature,
            ))
        return result

    def _build_external_task(self, name: str, spec: Any) -> list[Task]:
        if not spec or spec.get("enabled", False) is False:
            return []
        command = spec.get("command")
        if not command:
            emit("task_unavailable", task=name, reason="enabled but no command configured")
            return []
        if isinstance(command, str):
            command = shlex.split(command, posix=os.name != "nt")
        argv = [str(x) for x in command]
        outputs = [str(x) for x in spec.get("outputs", ["result.json"])]
        signature = {
            "provider": name.split(".", 1)[0],
            "command": argv,
            "model": spec.get("model"),
            "version": spec.get("version"),
            "settings": spec.get("settings") or {},
        }
        return [Task(
            name=name,
            argv=argv,
            cwd=str(spec.get("cwd")) if spec.get("cwd") else None,
            env={str(k): str(v) for k, v in (spec.get("env") or {}).items()},
            outputs=outputs,
            signature=signature,
        )]

    def run(self) -> dict[str, Any]:
        self.root.mkdir(parents=True, exist_ok=True)
        self.cache_root.mkdir(parents=True, exist_ok=True)
        tasks = self.build_tasks()
        emit("job_start", image=str(self.job.image), task_count=len(tasks), dry_run=self.dry_run)

        for index, task in enumerate(tasks):
            emit("task_plan", task=task.name, index=index, total=len(tasks))
            self._run_task(task)

        manifest_path = self.root / "manifest.json"
        manifest_path.write_text(json.dumps(self.manifest, indent=2, ensure_ascii=False), encoding="utf-8")
        emit("job_complete", manifest=str(manifest_path))
        return self.manifest

    def _run_task(self, task: Task) -> None:
        key = cache_key(self.source_sha, task.name, task.signature)
        task_dir = self.cache_root / _safe_name(task.name) / key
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
            _expand_token(x, image=self.job.image.resolve(), output=task_dir, device=self.job.device)
            if x != "__TASK_OUTPUT__" else str(task_dir)
            for x in task.argv
        ]

        if self.dry_run:
            record["status"] = "dry_run"
            record["argv"] = argv
            emit("task_dry_run", task=task.name, argv=argv)
            return

        task_dir.mkdir(parents=True, exist_ok=True)
        started = time.time()
        result = run_isolated(task=task.name, argv=argv, cwd=task.cwd, env=task.env)
        if result.returncode != 0:
            record["status"] = "failed"
            record["returncode"] = result.returncode
            emit("job_failed", task=task.name, returncode=result.returncode)
            raise RuntimeError(f"Task {task.name} failed with code {result.returncode}")

        missing = [rel for rel in task.outputs if not (task_dir / rel).is_file()]
        if missing:
            record["status"] = "failed"
            record["missing_outputs"] = missing
            raise RuntimeError(f"Task {task.name} completed but outputs are missing: {missing}")

        marker_payload = {
            "status": "complete",
            "task": task.name,
            "cache_key": key,
            "duration_s": time.time() - started,
            "signature": task.signature,
            "outputs": task.outputs,
        }
        marker.write_text(json.dumps(marker_payload, indent=2, ensure_ascii=False), encoding="utf-8")
        record["status"] = "complete"
        record["duration_s"] = marker_payload["duration_s"]
        emit("task_complete", task=task.name, cache_key=key, duration_s=record["duration_s"])


def _safe_name(name: str) -> str:
    return "".join(c if c.isalnum() or c in "._-" else "_" for c in name)


def _expand_token(token: str, *, image: Path, output: Path, device: str) -> str:
    return (
        token
        .replace("{image}", str(image))
        .replace("{output}", str(output))
        .replace("{device}", device)
    )

from __future__ import annotations

import json
import os
import sys
import time
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path
from typing import Any

from .cache import marker_valid
from .events import emit
from .job import Job
from .orchestrator import Baker, Task
from .process_runner import run_isolated


DENSE_TASKS = {
    "sapiens.segmentation": "segmentation",
    "sapiens.matting": "matting",
    "sapiens.pointmap": "pointmap",
    "sapiens.normal": "normal",
}


@dataclass
class PreparedItem:
    item_id: str
    source_kind: str
    job: Job
    baker: Baker
    tasks: list[Task]


class BatchBaker:
    def __init__(self, batch_job, *, dry_run: bool = False) -> None:
        self.batch_job = batch_job
        self.dry_run = dry_run
        self.batch_root = batch_job.output_root / ".humanasset_batch"
        workers = Path(__file__).with_name("workers")
        self.batch_worker = workers / "sapiens_dense_batch.py"
        self.depth_pro2_batch_worker = workers / "depth_pro2_batch.py"
        self.ml_sharp_batch_worker = workers / "ml_sharp_batch.py"

    def _prepare(self) -> list[PreparedItem]:
        prepared: list[PreparedItem] = []
        for item in self.batch_job.items:
            if item.source_kind != "image":
                # Video is expanded by the dedicated video ingestion stage.
                emit(
                    "batch_item_deferred",
                    item_id=item.item_id,
                    source_kind=item.source_kind,
                    input=str(item.input_path),
                    reason="video ingestion not yet expanded to frames",
                )
                continue

            job = Job(
                path=self.batch_job.path,
                raw=item.raw_job,
            )
            baker = Baker(job, dry_run=self.dry_run)
            tasks = baker.build_tasks()
            prepared.append(PreparedItem(
                item_id=item.item_id,
                source_kind=item.source_kind,
                job=job,
                baker=baker,
                tasks=tasks,
            ))
        return prepared

    @staticmethod
    def _task_group_key(task: Task) -> str:
        payload = {
            "name": task.name,
            "signature": task.signature,
            "cwd": task.cwd,
            "env": task.env,
            "python": task.argv[0] if task.argv else None,
        }
        return json.dumps(payload, sort_keys=True, separators=(",", ":"), ensure_ascii=False)

    @staticmethod
    def _arg_value(argv: list[str], flag: str) -> str | None:
        try:
            index = argv.index(flag)
        except ValueError:
            return None
        if index + 1 >= len(argv):
            return None
        return argv[index + 1]

    def _prefill_sapiens_dense(self, items: list[PreparedItem]) -> None:
        grouped: dict[str, list[tuple[PreparedItem, Task]]] = defaultdict(list)

        for item in items:
            for task in item.tasks:
                if task.name in DENSE_TASKS:
                    grouped[self._task_group_key(task)].append((item, task))

        self.batch_root.mkdir(parents=True, exist_ok=True)

        for group_index, group in enumerate(grouped.values()):
            first_item, first_task = group[0]
            pending: list[tuple[PreparedItem, Task]] = []

            for item, task in group:
                task_dir = item.baker._task_dir(task)
                marker = task_dir / "task_done.json"
                if marker_valid(marker, task.outputs):
                    emit(
                        "batch_task_cached",
                        item_id=item.item_id,
                        task=task.name,
                    )
                else:
                    pending.append((item, task))

            if not pending:
                continue

            config = self._arg_value(first_task.argv, "--config")
            checkpoint = self._arg_value(first_task.argv, "--checkpoint")
            device = self._arg_value(first_task.argv, "--device") or first_item.job.device
            repo = self._arg_value(first_task.argv, "--sapiens-repo")
            python = first_task.argv[0]
            dense_task = DENSE_TASKS[first_task.name]

            if not config or not checkpoint:
                raise RuntimeError(f"Could not derive Sapiens batch arguments for {first_task.name}")

            batch_json = self.batch_root / f"dense_{group_index:03d}_{dense_task}.json"
            payload = {
                "schema": "humanasset.sapiens_dense_batch.v1",
                "task": dense_task,
                "items": [
                    {
                        "id": item.item_id,
                        "input": str(item.job.image.resolve()),
                        "output_dir": str(item.baker._task_dir(task)),
                    }
                    for item, task in pending
                ],
            }
            batch_json.write_text(
                json.dumps(payload, indent=2, ensure_ascii=False),
                encoding="utf-8",
            )

            argv = [
                python,
                "-m",
                "sphysics.workers.sapiens_dense_batch",
                "--task", dense_task,
                "--config", config,
                "--checkpoint", checkpoint,
                "--batch-json", str(batch_json),
                "--device", device,
            ]
            if repo:
                argv += ["--sapiens-repo", repo]

            emit(
                "batch_provider_start",
                task=first_task.name,
                items=len(pending),
                dry_run=self.dry_run,
            )

            if self.dry_run:
                emit(
                    "batch_provider_dry_run",
                    task=first_task.name,
                    argv=argv,
                )
                continue

            started = time.time()
            result = run_isolated(
                task=f"batch.{first_task.name}",
                argv=argv,
                cwd=first_task.cwd,
                env=first_task.env,
            )
            if result.returncode != 0:
                raise RuntimeError(
                    f"Batch provider {first_task.name} failed with code {result.returncode}"
                )

            duration = time.time() - started
            for item, task in pending:
                task_dir = item.baker._task_dir(task)
                missing = [
                    rel for rel in task.outputs
                    if not (task_dir / rel).is_file()
                ]
                if missing:
                    raise RuntimeError(
                        f"Batch provider {task.name} did not create {missing} for {item.item_id}"
                    )

                marker = {
                    "status": "complete",
                    "task": task.name,
                    "cache_key": item.baker._task_key(task),
                    "duration_s": duration,
                    "signature": task.signature,
                    "outputs": task.outputs,
                    "batch_prefilled": True,
                }
                (task_dir / "task_done.json").write_text(
                    json.dumps(marker, indent=2, ensure_ascii=False),
                    encoding="utf-8",
                )

            emit(
                "batch_provider_complete",
                task=first_task.name,
                items=len(pending),
                duration_s=duration,
            )

    def _mark_prefilled(
        self,
        pending: list[tuple[PreparedItem, Task]],
        duration: float,
    ) -> None:
        for item, task in pending:
            task_dir = item.baker._task_dir(task)
            missing = [
                rel
                for rel in task.outputs
                if not (task_dir / rel).is_file()
            ]
            if missing:
                raise RuntimeError(
                    f"Batch provider {task.name} did not create {missing} for {item.item_id}"
                )
            marker = {
                "status": "complete",
                "task": task.name,
                "cache_key": item.baker._task_key(task),
                "duration_s": duration,
                "signature": task.signature,
                "outputs": task.outputs,
                "batch_prefilled": True,
            }
            (task_dir / "task_done.json").write_text(
                json.dumps(marker, indent=2, ensure_ascii=False),
                encoding="utf-8",
            )

    def _provider_groups(
        self,
        items: list[PreparedItem],
        task_name: str,
    ) -> list[list[tuple[PreparedItem, Task]]]:
        grouped: dict[str, list[tuple[PreparedItem, Task]]] = defaultdict(list)
        for item in items:
            for task in item.tasks:
                if task.name == task_name:
                    grouped[self._task_group_key(task)].append((item, task))
        return list(grouped.values())

    def _pending_group(
        self,
        group: list[tuple[PreparedItem, Task]],
    ) -> list[tuple[PreparedItem, Task]]:
        pending: list[tuple[PreparedItem, Task]] = []
        for item, task in group:
            task_dir = item.baker._task_dir(task)
            marker = task_dir / "task_done.json"
            if marker_valid(marker, task.outputs):
                emit("batch_task_cached", item_id=item.item_id, task=task.name)
            else:
                pending.append((item, task))
        return pending

    def _prefill_depth_pro2(self, items: list[PreparedItem]) -> None:
        self.batch_root.mkdir(parents=True, exist_ok=True)
        for group_index, group in enumerate(self._provider_groups(items, "geometry.depth_pro2")):
            pending = self._pending_group(group)
            if not pending:
                continue
            first_item, first_task = group[0]
            python = first_task.argv[0]
            model = self._arg_value(first_task.argv, "--model") or "depthpro2-h"
            device = self._arg_value(first_task.argv, "--device") or first_item.job.device
            precision = self._arg_value(first_task.argv, "--precision") or "auto"

            payload = {
                "schema": "humanasset.depth_pro2_batch.v1",
                "items": [
                    {
                        "id": item.item_id,
                        "input": str(item.job.image.resolve()),
                        "output_dir": str(item.baker._task_dir(task)),
                        "focal_length_px": (
                            float(self._arg_value(task.argv, "--focal-length-px"))
                            if self._arg_value(task.argv, "--focal-length-px") is not None
                            else None
                        ),
                    }
                    for item, task in pending
                ],
            }
            batch_json = self.batch_root / f"depthpro2_{group_index:03d}.json"
            batch_json.write_text(
                json.dumps(payload, indent=2, ensure_ascii=False),
                encoding="utf-8",
            )

            argv = [
                python,
                "-m", "sphysics.workers.depth_pro2_batch",
                "--batch-json", str(batch_json),
                "--model", model,
                "--device", device,
                "--precision", precision,
            ]
            emit(
                "batch_provider_start",
                task="geometry.depth_pro2",
                items=len(pending),
                dry_run=self.dry_run,
            )
            if self.dry_run:
                emit("batch_provider_dry_run", task="geometry.depth_pro2", argv=argv)
                continue

            started = time.time()
            result = run_isolated(
                task="batch.geometry.depth_pro2",
                argv=argv,
                cwd=first_task.cwd,
                env=first_task.env,
            )
            if result.returncode != 0:
                raise RuntimeError(
                    f"Batch provider geometry.depth_pro2 failed with code {result.returncode}"
                )
            duration = time.time() - started
            self._mark_prefilled(pending, duration)
            emit(
                "batch_provider_complete",
                task="geometry.depth_pro2",
                items=len(pending),
                duration_s=duration,
            )

    def _prefill_ml_sharp(self, items: list[PreparedItem]) -> None:
        self.batch_root.mkdir(parents=True, exist_ok=True)
        for group_index, group in enumerate(self._provider_groups(items, "geometry.ml_sharp")):
            pending = self._pending_group(group)
            if not pending:
                continue
            first_item, first_task = group[0]
            python = first_task.argv[0]
            device = self._arg_value(first_task.argv, "--device") or first_item.job.device
            checkpoint = self._arg_value(first_task.argv, "--checkpoint")

            payload = {
                "schema": "humanasset.ml_sharp_batch.v1",
                "items": [
                    {
                        "id": item.item_id,
                        "input": str(item.job.image.resolve()),
                        "output_dir": str(item.baker._task_dir(task)),
                    }
                    for item, task in pending
                ],
            }
            batch_json = self.batch_root / f"ml_sharp_{group_index:03d}.json"
            batch_json.write_text(
                json.dumps(payload, indent=2, ensure_ascii=False),
                encoding="utf-8",
            )

            argv = [
                python,
                "-m", "sphysics.workers.ml_sharp_batch",
                "--batch-json", str(batch_json),
                "--device", device,
            ]
            if checkpoint:
                argv += ["--checkpoint", checkpoint]

            emit(
                "batch_provider_start",
                task="geometry.ml_sharp",
                items=len(pending),
                dry_run=self.dry_run,
            )
            if self.dry_run:
                emit("batch_provider_dry_run", task="geometry.ml_sharp", argv=argv)
                continue

            started = time.time()
            result = run_isolated(
                task="batch.geometry.ml_sharp",
                argv=argv,
                cwd=first_task.cwd,
                env=first_task.env,
            )
            if result.returncode != 0:
                raise RuntimeError(
                    f"Batch provider geometry.ml_sharp failed with code {result.returncode}"
                )
            duration = time.time() - started
            self._mark_prefilled(pending, duration)
            emit(
                "batch_provider_complete",
                task="geometry.ml_sharp",
                items=len(pending),
                duration_s=duration,
            )

    def run(self) -> dict[str, Any]:
        prepared = self._prepare()
        emit(
            "batch_start",
            total_sources=len(self.batch_job.items),
            image_items=len(prepared),
            dry_run=self.dry_run,
        )

        self._prefill_sapiens_dense(prepared)
        self._prefill_ml_sharp(prepared)
        self._prefill_depth_pro2(prepared)

        results: list[dict[str, Any]] = []
        failures: list[dict[str, Any]] = []

        for index, item in enumerate(prepared):
            emit(
                "batch_item_pipeline_start",
                item_id=item.item_id,
                index=index,
                total=len(prepared),
                input=str(item.job.image),
            )
            try:
                manifest = item.baker.run()
                results.append({
                    "item_id": item.item_id,
                    "input": str(item.job.image),
                    "output_dir": str(item.job.output_dir),
                    "appearance_asset": manifest.get("appearance_asset"),
                    "physics_asset": manifest.get("physics_asset"),
                    "status": "complete",
                })
            except Exception as exc:
                failures.append({
                    "item_id": item.item_id,
                    "input": str(item.job.image),
                    "error": str(exc),
                })
                emit(
                    "batch_item_failed",
                    item_id=item.item_id,
                    error=str(exc),
                )

        summary = {
            "schema": "humanasset.batch_result.v1",
            "created_unix": time.time(),
            "items": results,
            "failures": failures,
            "total": len(prepared),
            "completed": len(results),
            "failed": len(failures),
        }

        self.batch_job.output_root.mkdir(parents=True, exist_ok=True)
        summary_path = self.batch_job.output_root / "batch_manifest.json"
        summary_path.write_text(
            json.dumps(summary, indent=2, ensure_ascii=False),
            encoding="utf-8",
        )
        emit(
            "batch_complete",
            manifest=str(summary_path),
            completed=len(results),
            failed=len(failures),
        )
        return summary

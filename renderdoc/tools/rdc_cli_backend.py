"""rdc-cli subprocess backend for rmRenderer RenderDoc evidence export."""

from __future__ import annotations

import datetime
import hashlib
import json
import os
import subprocess
import sys
import uuid
from collections.abc import Iterable
from pathlib import Path
from typing import Any

RDOC_VERSION = "v1.45"
RDOC_COMMIT = "2fc0bc04cb95499635f63986a55bc6f67849dd9f"


class RdcCliError(RuntimeError):
    pass


def _repo_root() -> Path:
    return Path(__file__).resolve().parents[2]


def default_rdc_executable() -> Path:
    name = "rdc.exe" if sys.platform == "win32" else "rdc"
    scripts = "Scripts" if sys.platform == "win32" else "bin"
    return _repo_root() / "renderdoc" / ".venv" / scripts / name


def default_runtime_directory() -> Path:
    abi = f"cp{sys.version_info.major}{sys.version_info.minor}"
    bits = 64 if sys.maxsize > 2**32 else 32
    return _repo_root() / "renderdoc" / f"runtime-v1.45-{abi}-x{bits}"


def default_data_directory() -> Path:
    return _repo_root() / "renderdoc" / "rdc-data"


def discover_backend(
    executable: str | None = None,
    runtime_directory: str | None = None,
    data_directory: str | None = None,
) -> dict[str, Any]:
    """Discover the fixed project backend; explicit paths are test seams only."""
    rdc = (
        Path(executable).expanduser().resolve()
        if executable
        else default_rdc_executable()
    )
    runtime = (
        Path(runtime_directory).expanduser().resolve()
        if runtime_directory
        else default_runtime_directory()
    )
    data = (
        Path(data_directory).expanduser().resolve()
        if data_directory
        else default_data_directory()
    )
    manifest_path = runtime / "renderdoc-runtime.json"
    manifest: dict[str, Any] = {}
    manifest_error = None
    if manifest_path.is_file():
        try:
            manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as error:
            manifest_error = str(error)

    expected_python = f"{sys.version_info.major}.{sys.version_info.minor}"
    expected_bits = 64 if sys.maxsize > 2**32 else 32
    manifest_matches = bool(
        manifest
        and manifest.get("renderdocVersion") == RDOC_VERSION
        and manifest.get("renderdocCommit") == RDOC_COMMIT
        and manifest.get("pythonVersion") == expected_python
        and manifest.get("architectureBits") == expected_bits
    )
    return {
        "found": bool(
            rdc.is_file()
            and (runtime / "renderdoc.pyd").is_file()
            and (runtime / "renderdoc.dll").is_file()
            and manifest_matches
        ),
        "rdcExecutable": str(rdc),
        "runtimeDirectory": str(runtime),
        "dataDirectory": str(data),
        "manifestFile": str(manifest_path),
        "manifest": manifest,
        "manifestError": manifest_error,
        "manifestMatches": manifest_matches,
        "executionMode": "rdc-cli-local-replay",
    }


class RdcCliSession:
    def __init__(self, installation: dict[str, Any]) -> None:
        if not installation.get("found"):
            raise RdcCliError(
                "rdc-cli replay backend is not ready; run rdc_tool doctor"
            )
        self.installation = installation
        self.session = "rmrenderer_" + uuid.uuid4().hex[:16]
        self.environment = dict(os.environ)
        self.environment["RENDERDOC_PYTHON_PATH"] = installation["runtimeDirectory"]
        self.environment["RDC_DATA_DIR"] = installation["dataDirectory"]
        Path(installation["dataDirectory"]).mkdir(parents=True, exist_ok=True)
        self.opened = False

    def _run(
        self, arguments: Iterable[str], timeout: int = 120
    ) -> subprocess.CompletedProcess[str]:
        command = [
            self.installation["rdcExecutable"],
            "--session",
            self.session,
            *list(arguments),
        ]
        try:
            completed = subprocess.run(
                command,
                check=False,
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
                timeout=timeout,
                env=self.environment,
            )
        except (OSError, subprocess.SubprocessError) as error:
            raise RdcCliError(f"failed to execute rdc-cli: {error}") from error
        if completed.returncode != 0:
            detail = (completed.stderr or completed.stdout).strip()
            raise RdcCliError(
                "rdc command failed ({}): {}".format(" ".join(command), detail)
            )
        return completed

    def open(self, capture: Path) -> None:
        self.opened = True
        self._run(["open", str(capture)], timeout=180)

    def query(self, arguments: Iterable[str], timeout: int = 120) -> Any:
        completed = self._run([*list(arguments), "--json"], timeout=timeout)
        try:
            return json.loads(completed.stdout)
        except json.JSONDecodeError as error:
            raise RdcCliError(
                f"rdc command returned invalid JSON: {completed.stdout[-2000:]}"
            ) from error

    def optional_query(
        self, name: str, arguments: Iterable[str]
    ) -> tuple[Any, str | None]:
        try:
            return self.query(arguments), None
        except RdcCliError as error:
            return None, f"{name}: {error}"

    def close(self) -> None:
        if not self.opened:
            return
        try:
            try:
                self._run(["close", "--shutdown"], timeout=30)
            except RdcCliError:
                pass
        finally:
            self.opened = False


def _stable_key(event: dict[str, Any]) -> str:
    identity = [
        event.get("marker", ""),
        event.get("type", ""),
        event.get("name", ""),
        event.get("num_indices", 0),
        event.get("num_instances", 0),
        event.get("index_offset", 0),
        event.get("vertex_offset", 0),
        event.get("base_vertex", 0),
        event.get("instance_offset", 0),
    ]
    encoded = json.dumps(identity, ensure_ascii=False, separators=(",", ":")).encode(
        "utf-8"
    )
    return hashlib.sha256(encoded).hexdigest()[:24]


def _normalise_actions(events: Any) -> list[dict[str, Any]]:
    if not isinstance(events, list):
        return []
    actions: list[dict[str, Any]] = []
    for event in events:
        if not isinstance(event, dict):
            continue
        marker_path = [
            str(value)
            for value in (event.get("pass"), event.get("marker"))
            if value not in (None, "", "-")
        ]
        action = {
            "eventId": int(event.get("eid", 0)),
            "parentEventId": None,
            "depth": max(int(event.get("depth", 0)), 0),
            "name": str(event.get("name", "")),
            "markerPath": marker_path,
            "flags": str(event.get("flags", event.get("type", ""))),
            "stableKey": _stable_key(event),
        }
        if str(event.get("type", "")).casefold() in {"draw", "drawindexed"}:
            action["draw"] = {
                "numIndices": int(event.get("num_indices", 0)),
                "numInstances": int(event.get("num_instances", 0)),
                "indexOffset": int(event.get("index_offset", 0)),
                "vertexOffset": int(event.get("vertex_offset", 0)),
                "baseVertex": int(event.get("base_vertex", 0)),
                "instanceOffset": int(event.get("instance_offset", 0)),
            }
        actions.append(action)
    return actions


def inspect_capture(
    installation: dict[str, Any],
    capture: Path,
    event_id: int | None,
    include_resources: bool,
) -> dict[str, Any]:
    stat = capture.stat()
    modified = datetime.datetime.fromtimestamp(
        stat.st_mtime, datetime.timezone.utc
    ).isoformat()
    generated = datetime.datetime.now(datetime.timezone.utc).isoformat()
    session = RdcCliSession(installation)
    try:
        session.open(capture)
        info = session.query(["info"])
        events = session.query(["events"])
        messages = session.query(["log"])
        passes, passes_error = session.optional_query("passes", ["passes"])

        report: dict[str, Any] = {
            "schemaVersion": 1,
            "kind": "renderdoc-capture-summary",
            "generatedAtUtc": generated,
            "provider": {
                "name": "rmRenderer rdc-cli replay backend",
                "rdcExecutable": installation["rdcExecutable"],
                "runtimeManifest": installation["manifest"],
                "sessionMode": "local",
            },
            "capture": {
                "path": str(capture),
                "sizeBytes": stat.st_size,
                "modifiedTimeUtc": modified,
            },
            "apiProperties": {
                "pipelineType": info.get("API") if isinstance(info, dict) else None,
            },
            "frameInfo": info if isinstance(info, dict) else {},
            "actions": _normalise_actions(events),
            "debugMessages": messages if isinstance(messages, list) else [],
            "passes": passes,
        }
        query_errors: list[str] = []
        if passes_error:
            query_errors.append(passes_error)

        if include_resources:
            resources = session.query(["resources"])
            report["resources"] = {
                "rows": resources if isinstance(resources, list) else []
            }

        if event_id is not None:
            selected: dict[str, Any] = {"eventId": event_id}
            queries = {
                "event": ["event", str(event_id)],
                "pipeline": ["pipeline", str(event_id)],
                "bindings": ["bindings", str(event_id)],
                "descriptors": ["descriptors", str(event_id)],
                "shaders": ["shader", str(event_id), "--all"],
            }
            for name, arguments in queries.items():
                value, error = session.optional_query(name, arguments)
                if error:
                    query_errors.append(error)
                else:
                    selected[name] = value
            report["selectedEvent"] = selected

        if query_errors:
            report["queryErrors"] = query_errors
        return report
    finally:
        session.close()


def run_doctor(installation: dict[str, Any]) -> dict[str, Any]:
    report = dict(installation)
    if not installation.get("found"):
        report["status"] = "error"
        report["message"] = (
            "rdc executable, matching runtime binaries, or ABI manifest missing"
        )
        return report

    environment = dict(os.environ)
    environment["RENDERDOC_PYTHON_PATH"] = installation["runtimeDirectory"]
    environment["RDC_DATA_DIR"] = installation["dataDirectory"]
    try:
        completed = subprocess.run(
            [installation["rdcExecutable"], "doctor", "--profile", "replay"],
            check=False,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=60,
            env=environment,
        )
    except (OSError, subprocess.SubprocessError) as error:
        report["status"] = "error"
        report["doctorError"] = str(error)
        return report
    report["status"] = "ok" if completed.returncode == 0 else "error"
    report["doctorOutput"] = completed.stdout
    report["doctorError"] = completed.stderr
    return report


def launch_capture_process(
    installation: dict[str, Any],
    executable: Path,
    arguments: list[str],
    output_template: Path,
    working_directory: Path,
    log_directory: Path,
    timeout: int = 60,
) -> dict[str, Any]:
    """Inject RenderDoc and launch a target without auto-capturing a frame."""
    if not installation.get("found"):
        raise RdcCliError("rdc-cli capture backend is not ready; run rdc_tool doctor")

    environment = dict(os.environ)
    environment["RENDERDOC_PYTHON_PATH"] = installation["runtimeDirectory"]
    environment["RDC_DATA_DIR"] = installation["dataDirectory"]
    log_directory.mkdir(parents=True, exist_ok=True)
    stdout_path = log_directory / "launcher.stdout.log"
    stderr_path = log_directory / "launcher.stderr.log"
    result_path = log_directory / "launcher.result.json"
    command = [
        installation["rdcExecutable"],
        "capture",
        "--trigger",
        "--result-json",
        str(result_path),
        "--output",
        str(output_template),
        "--workdir",
        str(working_directory),
        "--",
        str(executable),
        *arguments,
    ]
    try:
        with (
            stdout_path.open("w", encoding="utf-8", newline="\n") as stdout_stream,
            stderr_path.open("w", encoding="utf-8", newline="\n") as stderr_stream,
        ):
            completed = subprocess.run(
                command,
                check=False,
                stdout=stdout_stream,
                stderr=stderr_stream,
                timeout=timeout,
                env=environment,
                cwd=working_directory,
            )
    except (OSError, subprocess.SubprocessError) as error:
        raise RdcCliError(f"failed to launch capture target: {error}") from error

    stdout = stdout_path.read_text(encoding="utf-8", errors="replace")
    stderr = stderr_path.read_text(encoding="utf-8", errors="replace")
    if completed.returncode != 0:
        detail = (stderr or stdout).strip()
        raise RdcCliError(f"rdc capture --trigger failed: {detail}")
    try:
        result = json.loads(result_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise RdcCliError(
            "rdc capture did not write a valid result file; "
            f"stdout: {stdout[-1000:]}; stderr: {stderr[-1000:]}"
        ) from error
    if not isinstance(result, dict) or not result.get("success"):
        message = result.get("error") if isinstance(result, dict) else result
        raise RdcCliError(f"RenderDoc injection failed: {message}")
    result["stdoutLog"] = str(stdout_path)
    result["stderrLog"] = str(stderr_path)
    result["resultLog"] = str(result_path)
    return result

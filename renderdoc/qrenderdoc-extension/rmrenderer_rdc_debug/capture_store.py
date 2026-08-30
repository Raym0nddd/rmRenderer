"""Atomic case-level registry for archived RenderDoc captures."""

import datetime
import json
import os
from pathlib import Path

from .case_store import CASE_ID_PATTERN, _sha256, _write_json_atomic

SCHEMA_VERSION = 1
REGISTRY_KIND = "rmrenderer-rdc-capture-registry"


class CaptureStoreError(RuntimeError):
    pass


def _read_json(path, label):
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        raise CaptureStoreError(f"cannot read {label}: {error}")
    if not isinstance(value, dict):
        raise CaptureStoreError(f"{label} must contain a JSON object")
    return value


def _same_path(left, right):
    return os.path.normcase(str(left.resolve())) == os.path.normcase(str(right.resolve()))


def _resolve_recorded_path(case_directory, value):
    path = Path(value)
    if not path.is_absolute():
        path = case_directory / path
    return path.resolve()


def validate_case_directory(case_directory):
    case_directory = Path(case_directory).expanduser().resolve()
    session = _read_json(case_directory / "session.json", "case session.json")
    if session.get("schemaVersion") != 1 or session.get("kind") != "rmrenderer-rdc-session":
        raise CaptureStoreError("session.json is not an rmRenderer RDC session")
    case_id = session.get("caseId")
    if (
        not isinstance(case_id, str)
        or not CASE_ID_PATTERN.fullmatch(case_id)
        or case_id != case_directory.name
    ):
        raise CaptureStoreError("session caseId does not match the case directory")
    captures_directory = case_directory / "captures"
    captures_directory.mkdir(parents=True, exist_ok=True)
    return {"caseDirectory": case_directory, "caseId": case_id}


def _load_registry(case_directory, case_id):
    path = case_directory / "captures.json"
    if not path.exists():
        return {
            "schemaVersion": SCHEMA_VERSION,
            "kind": REGISTRY_KIND,
            "caseId": case_id,
            "captures": [],
        }
    registry = _read_json(path, "capture registry")
    if (
        registry.get("schemaVersion") != SCHEMA_VERSION
        or registry.get("kind") != REGISTRY_KIND
        or registry.get("caseId") != case_id
        or not isinstance(registry.get("captures"), list)
    ):
        raise CaptureStoreError("capture registry header does not match this case")
    return registry


def find_native_frame(case_directory, case_id, capture):
    matches = []
    frames_directory = case_directory / "frames"
    if frames_directory.is_dir():
        for frame_path in sorted(frames_directory.glob("capture-*.json")):
            frame = _read_json(frame_path, str(frame_path))
            capture_record = frame.get("capture")
            if (
                frame.get("schemaVersion") != 1
                or frame.get("kind") != "rmrenderer-rdc-frame"
                or frame.get("caseId") != case_id
                or frame.get("status") != "captured"
                or not isinstance(capture_record, dict)
                or not capture_record.get("path")
            ):
                continue
            recorded_path = _resolve_recorded_path(
                case_directory, capture_record["path"]
            )
            if _same_path(recorded_path, capture):
                capture_index = frame.get("captureIndex")
                if isinstance(capture_index, int) and not isinstance(capture_index, bool):
                    matches.append(
                        {
                            "captureIndex": capture_index,
                            "framePath": frame_path.relative_to(case_directory).as_posix(),
                        }
                    )

    if len(matches) > 1:
        manifests = [match["framePath"] for match in matches]
        raise CaptureStoreError(
            f"multiple native frame manifests match this .rdc: {manifests}"
        )
    if not matches:
        return None
    return matches[0]


def next_capture_index(case_directory):
    case = validate_case_directory(case_directory)
    registry = _load_registry(case["caseDirectory"], case["caseId"])
    used = {
        record.get("captureIndex")
        for record in registry["captures"]
        if isinstance(record, dict)
        and isinstance(record.get("captureIndex"), int)
        and not isinstance(record.get("captureIndex"), bool)
    }
    frames_directory = case["caseDirectory"] / "frames"
    if frames_directory.is_dir():
        for frame_path in frames_directory.glob("capture-*.json"):
            frame = _read_json(frame_path, str(frame_path))
            capture_index = frame.get("captureIndex")
            if isinstance(capture_index, int) and not isinstance(capture_index, bool):
                used.add(capture_index)
    candidate = 0
    while candidate in used or (
        case["caseDirectory"] / "captures" / f"capture-{candidate:03d}.rdc"
    ).exists():
        candidate += 1
    return candidate


def register_capture(
    case_directory,
    capture,
    source,
    loaded_event_id,
    temporary_source,
    capture_index=None,
):
    case = validate_case_directory(case_directory)
    case_directory = case["caseDirectory"]
    case_id = case["caseId"]
    capture = Path(capture).expanduser().resolve()
    try:
        relative_capture = capture.relative_to(case_directory)
    except ValueError as error:
        raise CaptureStoreError("capture must remain inside its case directory") from error
    if (
        not capture.is_file()
        or capture.suffix.lower() != ".rdc"
        or len(relative_capture.parts) != 2
        or relative_capture.parts[0] != "captures"
    ):
        raise CaptureStoreError("capture must be a saved .rdc directly under captures/")
    if source not in ("qrenderdoc-ui", "native-producer"):
        raise CaptureStoreError(f"unsupported capture source: {source}")
    if (
        not isinstance(loaded_event_id, int)
        or isinstance(loaded_event_id, bool)
        or loaded_event_id < 0
    ):
        raise CaptureStoreError("loadedEventId must be a non-negative integer")
    if not isinstance(temporary_source, bool):
        raise CaptureStoreError("temporarySource must be a boolean")

    registry = _load_registry(case_directory, case_id)
    capture_hash = _sha256(capture)
    for record in registry["captures"]:
        if not isinstance(record, dict):
            continue
        if record.get("path") == relative_capture.as_posix():
            if record.get("sha256") != capture_hash:
                raise CaptureStoreError("registered capture path now has different contents")
            return {"record": record, "created": False}

    native_frame = find_native_frame(case_directory, case_id, capture)
    if native_frame is not None:
        resolved_index = native_frame["captureIndex"]
        native_metadata = {
            "status": "matched",
            "framePath": native_frame["framePath"],
            "reason": None,
        }
    else:
        resolved_index = (
            next_capture_index(case_directory)
            if capture_index is None
            else capture_index
        )
        native_metadata = {
            "status": "unmatched",
            "framePath": None,
            "reason": "frameToken/native metadata association is not available",
        }

    if (
        not isinstance(resolved_index, int)
        or isinstance(resolved_index, bool)
        or resolved_index < 0
    ):
        raise CaptureStoreError("captureIndex must be a non-negative integer")
    for record in registry["captures"]:
        if isinstance(record, dict) and record.get("captureIndex") == resolved_index:
            raise CaptureStoreError(f"captureIndex {resolved_index} is already registered")

    record = {
        "captureIndex": resolved_index,
        "archivedAtUtc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "path": relative_capture.as_posix(),
        "sha256": capture_hash,
        "source": source,
        "loadedEventId": loaded_event_id,
        "temporarySource": temporary_source,
        "nativeMetadata": native_metadata,
        "exports": {"status": "pending"},
    }
    registry["captures"].append(record)
    registry["captures"].sort(key=lambda item: item["captureIndex"])
    _write_json_atomic(case_directory / "captures.json", registry)
    return {"record": record, "created": True}


def find_registered_capture(case_directory, capture):
    case = validate_case_directory(case_directory)
    capture = Path(capture).expanduser().resolve()
    registry = _load_registry(case["caseDirectory"], case["caseId"])
    capture_hash = _sha256(capture)
    for record in registry["captures"]:
        if not isinstance(record, dict):
            continue
        registered_path = _resolve_recorded_path(
            case["caseDirectory"], record.get("path", "")
        )
        if _same_path(registered_path, capture):
            if record.get("sha256") != capture_hash:
                raise CaptureStoreError("registered capture path now has different contents")
            return record
    return None

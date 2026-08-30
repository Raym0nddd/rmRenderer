"""Atomic storage for capture-bound rmRenderer RenderDoc debug targets.

This module intentionally remains compatible with qrenderdoc's bundled Python
3.6 runtime in the official RenderDoc 1.45 Windows build.
"""

import datetime
import hashlib
import json
import os
import re
import tempfile
from pathlib import Path

SCHEMA_VERSION = 1
CASE_ID_PATTERN = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$")
TYPE_CASTS = {
    "Typeless",
    "Float",
    "UNorm",
    "SNorm",
    "UInt",
    "SInt",
    "UScaled",
    "SScaled",
    "Depth",
    "UNormSRGB",
}


class CaseStoreError(RuntimeError):
    pass


def _sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        while True:
            chunk = stream.read(4 * 1024 * 1024)
            if not chunk:
                break
            digest.update(chunk)
    return digest.hexdigest()


def _write_json_atomic(path, payload):
    path.parent.mkdir(parents=True, exist_ok=True)
    descriptor, temporary_name = tempfile.mkstemp(
        prefix=path.name + ".",
        suffix=".tmp",
        dir=str(path.parent),
    )
    temporary_path = Path(temporary_name)
    try:
        with os.fdopen(descriptor, "w", encoding="utf-8", newline="\n") as stream:
            json.dump(payload, stream, ensure_ascii=False, indent=2)
            stream.write("\n")
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(str(temporary_path), str(path))
    except BaseException:
        try:
            temporary_path.unlink()
        except FileNotFoundError:
            pass
        raise


def _load_registry(path, case_id):
    if not path.exists():
        return {
            "schemaVersion": SCHEMA_VERSION,
            "kind": "rmrenderer-rdc-target-registry",
            "caseId": case_id,
            "targets": [],
        }
    try:
        registry = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        raise CaseStoreError(f"cannot read target registry: {error}")
    if (
        not isinstance(registry, dict)
        or registry.get("schemaVersion") != SCHEMA_VERSION
        or registry.get("kind") != "rmrenderer-rdc-target-registry"
        or registry.get("caseId") != case_id
        or not isinstance(registry.get("targets"), list)
    ):
        raise CaseStoreError("target registry header does not match this case")
    return registry


def _resolve_capture(case_directory, capture):
    case_directory = case_directory.resolve()
    capture = capture.expanduser().resolve()
    try:
        relative = capture.relative_to(case_directory)
    except ValueError as error:
        raise CaseStoreError("capture must remain inside its case directory") from error
    if not capture.is_file() or capture.suffix.lower() != ".rdc":
        raise CaseStoreError(
            f"capture does not exist or is not an .rdc file: {capture}"
        )
    if len(relative.parts) != 2 or relative.parts[0] != "captures":
        raise CaseStoreError("capture must be directly inside the case captures/ directory")
    return capture, relative.as_posix()


def _is_non_negative_integer(value):
    return isinstance(value, int) and not isinstance(value, bool) and value >= 0


def _validate_selection(selection):
    if not isinstance(selection, dict):
        raise CaseStoreError("selection must be an object")
    for key in ("eventId", "resourceId", "resourceName", "subresource"):
        if key not in selection:
            raise CaseStoreError(f"selection is missing {key}")
    if not _is_non_negative_integer(selection["eventId"]):
        raise CaseStoreError("eventId must be a non-negative integer")
    resource_id = str(selection["resourceId"])
    if not resource_id.isdigit() or int(resource_id) == 0:
        raise CaseStoreError("resourceId must be a non-zero decimal resource id")
    selection["resourceId"] = resource_id
    if not isinstance(selection["resourceName"], str):
        raise CaseStoreError("resourceName must be a string")

    subresource = selection["subresource"]
    if not isinstance(subresource, dict):
        raise CaseStoreError("subresource must be an object")
    for key in ("mip", "slice", "sample"):
        if not _is_non_negative_integer(subresource.get(key)):
            raise CaseStoreError(
                f"subresource.{key} must be a non-negative integer"
            )

    has_pixel = "pixel" in selection
    has_roi = "roi" in selection
    if has_pixel == has_roi:
        raise CaseStoreError("selection must contain exactly one of pixel or roi")
    kind = "pixel" if has_pixel else "roi"
    region = selection[kind]
    if not isinstance(region, dict):
        raise CaseStoreError(f"selection.{kind} must be an object")
    required = ("x", "y") if kind == "pixel" else ("x", "y", "width", "height")
    for key in required:
        if not _is_non_negative_integer(region.get(key)):
            raise CaseStoreError(
                f"selection.{kind}.{key} must be a non-negative integer"
            )
    if kind == "roi" and (region["width"] == 0 or region["height"] == 0):
        raise CaseStoreError("ROI width and height must be positive")
    if region.get("coordinateSpace") != "renderdoc-texture-pixel":
        raise CaseStoreError(
            "selection coordinateSpace must be renderdoc-texture-pixel"
        )
    return kind


def append_target(
    case_directory,
    case_id,
    capture,
    capture_index,
    selection,
    expectation,
    source,
    type_cast="Typeless",
):
    """Append one immutable capture-bound target and return its stored snapshot."""
    if not CASE_ID_PATTERN.fullmatch(case_id):
        raise CaseStoreError("invalid case id")
    if not _is_non_negative_integer(capture_index):
        raise CaseStoreError("captureIndex must be a non-negative integer")
    if not isinstance(expectation, str) or not expectation.strip():
        raise CaseStoreError("expectation must not be empty")
    if not isinstance(source, str) or not source.strip():
        raise CaseStoreError("source must not be empty")
    if type_cast not in TYPE_CASTS:
        raise CaseStoreError(f"unsupported typeCast: {type_cast}")

    case_directory = case_directory.resolve()
    capture_path, relative_capture_path = _resolve_capture(case_directory, capture)
    stored_selection = json.loads(json.dumps(selection))
    target_kind = _validate_selection(stored_selection)
    registry_path = case_directory / "targets.json"
    registry = _load_registry(registry_path, case_id)

    next_number = 1
    prefix = target_kind + "-"
    for existing in registry["targets"]:
        target_id = existing.get("targetId", "") if isinstance(existing, dict) else ""
        if isinstance(target_id, str) and target_id.startswith(prefix):
            suffix = target_id[len(prefix) :]
            if suffix.isdigit():
                next_number = max(next_number, int(suffix) + 1)

    target = {
        "targetId": f"{prefix}{next_number:03d}",
        "createdAtUtc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "capture": {
            "path": relative_capture_path,
            "sha256": _sha256(capture_path),
            "captureIndex": capture_index,
        },
        "selection": stored_selection,
        "displayInterpretation": {"typeCast": type_cast},
        "expectation": expectation.strip(),
        "source": source.strip(),
    }
    registry["targets"].append(target)
    _write_json_atomic(registry_path, registry)
    return target


def load_targets(case_directory, case_id):
    """Load target snapshots without resolving capture-local IDs."""
    registry = _load_registry(case_directory.resolve() / "targets.json", case_id)
    return list(registry["targets"])

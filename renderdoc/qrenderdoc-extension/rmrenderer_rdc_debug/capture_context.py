"""Resolve qrenderdoc state into capture registry and target snapshots."""

from pathlib import Path

from .capture_store import (
    CaptureStoreError,
    find_native_frame,
    find_registered_capture,
    next_capture_index,
    register_capture,
    validate_case_directory,
)
from .case_store import CaseStoreError, append_target


class CaptureBindingError(RuntimeError):
    pass


def resolve_case_capture(capture):
    """Resolve a saved capture through captures.json or a native frame manifest."""
    capture = Path(capture).expanduser().resolve()
    if not capture.is_file() or capture.suffix.lower() != ".rdc":
        raise CaptureBindingError(f"capture is not a saved local .rdc file: {capture}")
    if capture.parent.name != "captures":
        raise CaptureBindingError(
            "save the capture directly under renderdoc/debug/<case-id>/captures"
        )

    try:
        case = validate_case_directory(capture.parent.parent)
        registered = find_registered_capture(case["caseDirectory"], capture)
        if registered is not None:
            capture_index = registered["captureIndex"]
        else:
            native_frame = find_native_frame(
                case["caseDirectory"], case["caseId"], capture
            )
            if native_frame is None:
                raise CaptureBindingError(
                    "capture is not registered and no native frame manifest matches; "
                    "target binding will not guess a capture index"
                )
            capture_index = native_frame["captureIndex"]
    except CaptureStoreError as error:
        raise CaptureBindingError(str(error))
    return {
        "caseDirectory": case["caseDirectory"],
        "caseId": case["caseId"],
        "capture": capture,
        "captureIndex": capture_index,
    }


def archive_current_capture(ctx, case_directory):
    """Save or register the current local capture in the selected case."""
    if not ctx.IsCaptureLoaded():
        raise CaptureBindingError("no capture is loaded")
    if not ctx.IsCaptureLocal():
        raise CaptureBindingError("remote captures cannot be archived into a local case")
    try:
        case = validate_case_directory(case_directory)
        current_path = Path(str(ctx.GetCaptureFilename())).expanduser().resolve()
        temporary_source = bool(ctx.IsCaptureTemporary())
        capture_index = None

        already_in_case = False
        if current_path.is_file() and current_path.parent.name == "captures":
            try:
                already_in_case = (
                    current_path.parent.parent.resolve() == case["caseDirectory"]
                )
            except OSError:
                already_in_case = False

        if already_in_case:
            archived_path = current_path
        else:
            capture_index = next_capture_index(case["caseDirectory"])
            archived_path = (
                case["caseDirectory"]
                / "captures"
                / f"capture-{capture_index:03d}.rdc"
            )
            if archived_path.exists():
                raise CaptureBindingError(
                    f"archive destination already exists: {archived_path}"
                )
            if not ctx.SaveCaptureTo(str(archived_path)):
                raise CaptureBindingError(
                    f"RenderDoc failed to save capture to {archived_path}"
                )
            if not archived_path.is_file():
                raise CaptureBindingError(
                    "RenderDoc reported success but the archived capture is missing"
                )

        result = register_capture(
            case["caseDirectory"],
            archived_path,
            source="qrenderdoc-ui",
            loaded_event_id=int(ctx.CurEvent()),
            temporary_source=temporary_source,
            capture_index=capture_index,
        )
    except CaptureStoreError as error:
        raise CaptureBindingError(str(error))
    result["caseDirectory"] = case["caseDirectory"]
    result["caseId"] = case["caseId"]
    result["capture"] = archived_path
    return result


def collect_picked_pixel(ctx, archived_capture=None):
    """Snapshot the public RenderDoc 1.45 Texture Viewer selection."""
    if not ctx.IsCaptureLoaded():
        raise CaptureBindingError("no capture is loaded")
    if not ctx.IsCaptureLocal():
        raise CaptureBindingError("remote captures must be saved locally before binding a target")
    if archived_capture is None and ctx.IsCaptureTemporary():
        raise CaptureBindingError(
            "temporary captures must be saved into the case captures/ directory first"
        )

    capture = Path(
        str(archived_capture or ctx.GetCaptureFilename())
    ).expanduser().resolve()
    viewer = ctx.GetTextureViewer()
    resource = viewer.GetCurrentResource()
    resource_id = int(resource)
    if resource_id == 0:
        raise CaptureBindingError("the Texture Viewer has no current resource")

    x, y = viewer.GetPickedLocation()
    x = int(x)
    y = int(y)
    if x < 0 or y < 0:
        raise CaptureBindingError("pick a pixel in the Texture Viewer before binding")

    subresource = viewer.GetSelectedSubresource()
    return {
        "capture": capture,
        "eventId": int(ctx.CurEvent()),
        "resourceId": resource_id,
        "resourceName": str(ctx.GetResourceName(resource)),
        "subresource": {
            "mip": int(subresource.mip),
            "slice": int(subresource.slice),
            "sample": int(subresource.sample),
        },
        "pixel": {
            "x": x,
            "y": y,
            "coordinateSpace": "renderdoc-texture-pixel",
        },
    }


def bind_picked_pixel(snapshot, expectation, type_cast):
    """Append a picked-pixel snapshot after resolving its case capture identity."""
    capture_context = resolve_case_capture(snapshot["capture"])
    selection = {
        "eventId": snapshot["eventId"],
        "resourceId": str(snapshot["resourceId"]),
        "resourceName": snapshot["resourceName"],
        "subresource": dict(snapshot["subresource"]),
        "pixel": dict(snapshot["pixel"]),
    }
    try:
        return append_target(
            capture_context["caseDirectory"],
            case_id=capture_context["caseId"],
            capture=capture_context["capture"],
            capture_index=capture_context["captureIndex"],
            selection=selection,
            expectation=expectation,
            source="qrenderdoc-extension",
            type_cast=type_cast,
        )
    except CaseStoreError as error:
        raise CaptureBindingError(str(error))

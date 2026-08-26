#!/usr/bin/env python3
"""AI-facing rmRenderer CLI for the project rdc-cli replay backend."""

import argparse
import collections
import hashlib
import json
import sys
from pathlib import Path
from typing import Any

import rdc_cli_backend

SCHEMA_VERSION = 1
WORKSPACE_ROOT = Path(__file__).resolve().parents[1]


class ToolError(RuntimeError):
    pass


def _resolve_workspace_path(
    value: str, *, label: str, must_be_file: bool = False
) -> Path:
    try:
        resolved = Path(value).expanduser().resolve()
        resolved.relative_to(WORKSPACE_ROOT)
    except (OSError, ValueError) as error:
        raise ToolError(
            f"{label} must remain inside {WORKSPACE_ROOT}: {value}"
        ) from error
    if must_be_file and not resolved.is_file():
        raise ToolError(f"{label} does not exist: {resolved}")
    return resolved


def _sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        while True:
            chunk = stream.read(4 * 1024 * 1024)
            if not chunk:
                break
            digest.update(chunk)
    return digest.hexdigest()


def _write_json(path: Path, data: dict[str, Any], pretty: bool) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(
        json.dumps(
            data,
            ensure_ascii=False,
            indent=2 if pretty else None,
            separators=None if pretty else (",", ":"),
        )
        + "\n",
        encoding="utf-8",
    )


def _action_brief(action: dict[str, Any]) -> dict[str, Any]:
    return {
        "eventId": action.get("eventId"),
        "name": action.get("name"),
        "stableKey": action.get("stableKey"),
        "flags": action.get("flags"),
    }


def compare_reports(
    baseline: dict[str, Any], candidate: dict[str, Any]
) -> dict[str, Any]:
    if baseline.get("schemaVersion") != SCHEMA_VERSION:
        raise ToolError("unsupported baseline schemaVersion")
    if candidate.get("schemaVersion") != SCHEMA_VERSION:
        raise ToolError("unsupported candidate schemaVersion")

    baseline_actions = baseline.get("actions", [])
    candidate_actions = candidate.get("actions", [])
    baseline_counts = collections.Counter(
        action.get("stableKey")
        for action in baseline_actions
        if action.get("stableKey")
    )
    candidate_counts = collections.Counter(
        action.get("stableKey")
        for action in candidate_actions
        if action.get("stableKey")
    )

    remaining_candidate = candidate_counts.copy()
    baseline_only = []
    for action in baseline_actions:
        key = action.get("stableKey")
        if key and remaining_candidate[key] > 0:
            remaining_candidate[key] -= 1
        else:
            baseline_only.append(_action_brief(action))

    remaining_baseline = baseline_counts.copy()
    candidate_only = []
    for action in candidate_actions:
        key = action.get("stableKey")
        if key and remaining_baseline[key] > 0:
            remaining_baseline[key] -= 1
        else:
            candidate_only.append(_action_brief(action))

    return {
        "schemaVersion": SCHEMA_VERSION,
        "kind": "renderdoc-summary-comparison",
        "baseline": baseline.get("capture", {}),
        "candidate": candidate.get("capture", {}),
        "counts": {
            "baselineActions": len(baseline_actions),
            "candidateActions": len(candidate_actions),
            "matchedActions": len(baseline_actions) - len(baseline_only),
            "baselineOnly": len(baseline_only),
            "candidateOnly": len(candidate_only),
        },
        "baselineOnly": baseline_only,
        "candidateOnly": candidate_only,
        "matchingNote": "stableKey uses marker path, action name, flags, and draw/dispatch shape; capture-local event IDs are not matched directly",
    }


def command_doctor(args: argparse.Namespace) -> int:
    installation = rdc_cli_backend.discover_backend()
    report = rdc_cli_backend.run_doctor(installation)
    ready = report.get("status") == "ok"
    result = {
        "schemaVersion": SCHEMA_VERSION,
        "kind": "renderdoc-wrapper-doctor",
        "backend": "rdc-cli",
        "ready": ready,
        "installation": report,
    }
    if args.json:
        print(json.dumps(result, ensure_ascii=False, indent=2))
    else:
        print("RenderDoc wrapper ready: {}".format("yes" if ready else "no"))
        print("Backend: rdc-cli local replay")
        print("rdc: {}".format(installation["rdcExecutable"]))
        print("runtime: {}".format(installation["runtimeDirectory"]))
        output = report.get("doctorOutput") or report.get("message")
        if output:
            print(str(output).rstrip())
    return 0 if ready else 3


def command_inspect(args: argparse.Namespace) -> int:
    capture = _resolve_workspace_path(args.capture, label="capture", must_be_file=True)
    installation = rdc_cli_backend.discover_backend()
    try:
        report = rdc_cli_backend.inspect_capture(
            installation,
            capture,
            event_id=args.event,
            include_resources=not args.no_resources,
        )
    except rdc_cli_backend.RdcCliError as error:
        raise ToolError(str(error)) from error
    if args.hash:
        report.setdefault("capture", {})["sha256"] = _sha256(capture)
    output = _resolve_workspace_path(args.output, label="output")
    _write_json(output, report, args.pretty)
    print(str(output))
    return 0


def command_compare(args: argparse.Namespace) -> int:
    baseline_path = _resolve_workspace_path(
        args.baseline, label="baseline summary", must_be_file=True
    )
    candidate_path = _resolve_workspace_path(
        args.candidate, label="candidate summary", must_be_file=True
    )
    baseline = json.loads(baseline_path.read_text(encoding="utf-8"))
    candidate = json.loads(candidate_path.read_text(encoding="utf-8"))
    comparison = compare_reports(baseline, candidate)
    output = _resolve_workspace_path(args.output, label="output")
    _write_json(output, comparison, args.pretty)
    print(str(output))
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Read-only rmRenderer wrapper around the project rdc-cli replay backend"
    )
    subparsers = parser.add_subparsers(dest="command")

    doctor = subparsers.add_parser(
        "doctor", help="report Python/RenderDoc compatibility"
    )
    doctor.add_argument("--json", action="store_true")
    doctor.set_defaults(handler=command_doctor)

    inspect = subparsers.add_parser(
        "inspect", help="export structured capture evidence"
    )
    inspect.add_argument("capture")
    inspect.add_argument("--output", required=True)
    inspect.add_argument(
        "--event", type=int, help="also export pipeline state at this event"
    )
    inspect.add_argument("--no-resources", action="store_true")
    inspect.add_argument("--hash", action="store_true")
    inspect.add_argument("--pretty", action="store_true")
    inspect.set_defaults(handler=command_inspect)

    compare = subparsers.add_parser("compare", help="compare two exported summaries")
    compare.add_argument("baseline")
    compare.add_argument("candidate")
    compare.add_argument("--output", required=True)
    compare.add_argument("--pretty", action="store_true")
    compare.set_defaults(handler=command_compare)

    return parser


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    if not hasattr(args, "handler"):
        print("rdc_tool error: a subcommand is required", file=sys.stderr)
        return 2
    try:
        return int(args.handler(args))
    except (ToolError, OSError, ValueError, json.JSONDecodeError) as error:
        print(f"rdc_tool error: {error}", file=sys.stderr)
        return 4


if __name__ == "__main__":
    sys.exit(main())

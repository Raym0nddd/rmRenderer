#!/usr/bin/env python3
"""AI-facing rmRenderer CLI for the project rdc-cli replay backend."""

import argparse
import collections
import datetime
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path
from typing import Any

import rdc_cli_backend

SCHEMA_VERSION = 1
WORKSPACE_ROOT = Path(__file__).resolve().parents[1]
REPOSITORY_ROOT = Path(__file__).resolve().parents[2]
CASE_ID_PATTERN = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$")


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


def _resolve_repository_executable(value: str) -> Path:
    try:
        resolved = Path(value).expanduser().resolve()
        resolved.relative_to(REPOSITORY_ROOT)
    except (OSError, ValueError) as error:
        raise ToolError(
            f"executable must remain inside {REPOSITORY_ROOT}: {value}"
        ) from error
    if not resolved.is_file():
        raise ToolError(f"executable does not exist: {resolved}")
    return resolved


def _validate_case_id(value: str) -> str:
    if not CASE_ID_PATTERN.fullmatch(value):
        raise ToolError(
            "case id must be 1-64 ASCII letters, digits, '.', '_' or '-', "
            "and must start with a letter or digit"
        )
    return value


def _git_state() -> dict[str, Any]:
    def run(*arguments: str) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            ["git", *arguments],
            cwd=REPOSITORY_ROOT,
            check=False,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=15,
        )

    try:
        revision = run("rev-parse", "HEAD")
        dirty = run("status", "--porcelain")
    except (OSError, subprocess.SubprocessError):
        return {"revision": None, "dirty": None}
    return {
        "revision": revision.stdout.strip() if revision.returncode == 0 else None,
        "dirty": bool(dirty.stdout.strip()) if dirty.returncode == 0 else None,
    }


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
        "matchingNote": "stableKey uses the logical marker, action name/type, and structured draw shape/offsets; capture-local event IDs and render-pass load/store labels are not matched directly",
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


def command_capture_run(args: argparse.Namespace) -> int:
    case_id = _validate_case_id(args.case_id)
    if not 1 <= args.max_captures <= 100:
        raise ToolError("--max-captures must be between 1 and 100")
    if not 0 <= args.captures_on_start <= 100:
        raise ToolError("--captures-on-start must be between 0 and 100")
    if args.captures_on_start > args.max_captures:
        raise ToolError("--captures-on-start cannot exceed --max-captures")
    if args.timeout <= 0:
        raise ToolError("--timeout must be positive")

    application = list(args.application)
    if application and application[0] == "--":
        application.pop(0)
    if not application:
        raise ToolError("capture-run requires an executable after '--'")
    executable = _resolve_repository_executable(application[0])
    application_arguments = application[1:]
    if args.workdir:
        working_directory = Path(args.workdir).expanduser()
        if not working_directory.is_absolute():
            working_directory = REPOSITORY_ROOT / working_directory
        working_directory = working_directory.resolve()
    else:
        working_directory = REPOSITORY_ROOT
    if not working_directory.is_dir():
        raise ToolError(
            f"application working directory does not exist: {working_directory}"
        )

    session_directory = (WORKSPACE_ROOT / "debug" / case_id).resolve()
    if session_directory.exists() and any(session_directory.iterdir()):
        raise ToolError(
            f"capture session already exists and is not empty: {session_directory}"
        )
    (session_directory / "captures").mkdir(parents=True, exist_ok=True)
    (session_directory / "frames").mkdir(parents=True, exist_ok=True)
    (session_directory / "logs").mkdir(parents=True, exist_ok=True)

    controller_arguments = [
        "--rdc-debug-session",
        str(session_directory),
        "--rdc-debug-case",
        case_id,
        "--rdc-debug-max-captures",
        str(args.max_captures),
        "--rdc-debug-captures-on-start",
        str(args.captures_on_start),
    ]
    launch_arguments = [*application_arguments, *controller_arguments]
    started_at = datetime.datetime.now(datetime.timezone.utc).isoformat()
    manifest: dict[str, Any] = {
        "schemaVersion": SCHEMA_VERSION,
        "kind": "rmrenderer-rdc-session",
        "caseId": case_id,
        "status": "launching",
        "startedAtUtc": started_at,
        "sessionDirectory": str(session_directory),
        "application": {
            "executable": str(executable),
            "arguments": application_arguments,
            "workingDirectory": str(working_directory),
        },
        "capturePolicy": {
            "trigger": "F11-or-on-start",
            "maxCaptures": args.max_captures,
            "capturesOnStart": args.captures_on_start,
        },
        "source": _git_state(),
    }
    manifest_path = session_directory / "session.json"
    _write_json(manifest_path, manifest, True)

    installation = rdc_cli_backend.discover_backend()
    try:
        launch_result = rdc_cli_backend.launch_capture_process(
            installation,
            executable,
            launch_arguments,
            session_directory / "captures" / "launcher",
            working_directory,
            session_directory / "logs",
            timeout=args.timeout,
        )
    except rdc_cli_backend.RdcCliError as error:
        manifest["status"] = "launch-failed"
        manifest["error"] = str(error)
        _write_json(manifest_path, manifest, True)
        raise ToolError(str(error)) from error

    manifest["status"] = "launched"
    manifest["target"] = {
        "ident": launch_result.get("ident"),
        "pid": launch_result.get("pid"),
    }
    manifest["backend"] = {
        "name": "rdc-cli capture --trigger",
        "rdcExecutable": installation["rdcExecutable"],
        "runtimeManifest": installation.get("manifest", {}),
    }
    manifest["logs"] = {
        "result": "logs/launcher.result.json",
        "stdout": "logs/launcher.stdout.log",
        "stderr": "logs/launcher.stderr.log",
    }
    _write_json(manifest_path, manifest, True)

    result = {
        "schemaVersion": SCHEMA_VERSION,
        "kind": "rmrenderer-rdc-capture-launch",
        "status": "launched",
        "caseId": case_id,
        "sessionDirectory": str(session_directory),
        "pid": launch_result.get("pid"),
        "ident": launch_result.get("ident"),
        "capturesOnStart": args.captures_on_start,
        "manualTrigger": "F11",
    }
    if args.json:
        print(json.dumps(result, ensure_ascii=False, indent=2))
    else:
        print(f"Capture session launched: {session_directory}")
        print(f"Target PID: {launch_result.get('pid')}")
        if args.captures_on_start == 0:
            print("Press F11 in rmRenderer to capture the next rendered frame.")
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="rmRenderer RenderDoc capture launcher and replay wrapper"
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

    capture_run = subparsers.add_parser(
        "capture-run",
        help="launch macro-enabled rmRenderer under RenderDoc injection",
    )
    capture_run.add_argument("--case", dest="case_id", required=True)
    capture_run.add_argument("--max-captures", type=int, default=1)
    capture_run.add_argument(
        "--captures-on-start", type=int, default=0
    )
    capture_run.add_argument("--timeout", type=int, default=60)
    capture_run.add_argument(
        "--workdir",
        help="target working directory (default: repository root)",
    )
    capture_run.add_argument("--json", action="store_true")
    capture_run.add_argument("application", nargs=argparse.REMAINDER)
    capture_run.set_defaults(handler=command_capture_run)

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

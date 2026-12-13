import argparse
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
from uuid import uuid4

from adapters import filament, rmrenderer
from scene_case import DEFAULT_CAPTURE, load_case, resolve_render_settings


ROOT = Path(__file__).resolve().parent
RENDERERS = {"eevee": "blender", "filament": "filament", "rmrenderer": "rmrenderer"}
OUTPUT_SUFFIXES = {"eevee": (".png",), "filament": (".tif", ".tiff"), "rmrenderer": (".png",)}


def create_output_directory(parent, prefix):
    # A normal mkdir inherits the parent ACL on Windows, including for staged images.
    directory = parent / f"{prefix}{uuid4().hex[:12]}"
    directory.mkdir()
    return directory


def scene_size(value):
    if not re.fullmatch(r"[1-9][0-9]*x[1-9][0-9]*", value):
        raise argparse.ArgumentTypeError("size must be WIDTHxHEIGHT, for example 960x540")
    width, height = value.split("x")
    return int(width), int(height)


def renderer_executable(renderer):
    if renderer == "rmrenderer":
        return rmrenderer.find_executable(), "debug"
    name = RENDERERS[renderer]
    entry = json.loads((ROOT / "renderers.lock.json").read_text(encoding="utf-8"))[name]
    install = ROOT / ".cache" / name / entry["version"]
    checksum = install / "installed.sha256"
    if checksum.is_file() and checksum.read_text(encoding="ascii").strip().lower() == entry["sha256"]:
        payload = install / "payload"
        executable = payload / entry["executable"]
        if executable.is_file():
            return executable, entry["version"]
        candidates = [path for path in payload.glob(f"*/{entry['executable']}") if path.is_file()]
        if len(candidates) == 1:
            return candidates[0], entry["version"]
    raise ValueError(f"{name} {entry['version']} is unavailable. Run .\\verify\\setup.ps1 -Renderer {name.title()}")


def open_eevee(executable, scene, dimensions, case_path, report_path, ibl, output):
    command = [str(executable), "--factory-startup"]
    if output is not None:
        command.append("--background")
    command += [
        "--python-exit-code", "1", "--python", str(ROOT / "adapters" / "blender_eevee.py"),
        "--", "--scene", str(scene), "--width", str(dimensions[0]), "--height", str(dimensions[1]),
    ]
    if case_path is not None:
        command += ["--case", str(case_path), "--render-settings", str(report_path)]
    if ibl is not None:
        command += ["--ibl", str(ibl)]
    if output is not None:
        command += ["--output", str(output)]
    subprocess.run(command, check=True)
    if output is not None:
        validate_png("EEVEE", output, dimensions)


def validate_png(renderer, output, dimensions):
    with output.open("rb") as file:
        header = file.read(24)
    if len(header) != 24 or header[:16] != b"\x89PNG\r\n\x1a\n\x00\x00\x00\x0dIHDR":
        raise ValueError(f"{renderer} did not produce a PNG: {output}")
    actual = struct.unpack(">II", header[16:])
    if actual != dimensions:
        raise ValueError(f"{renderer} output size is {actual[0]}x{actual[1]}, expected {dimensions[0]}x{dimensions[1]}")


def open_scene(args):
    case_path = args.case.resolve() if args.case is not None else None
    case = load_case(case_path) if case_path is not None else None
    ibl = None
    if case is not None:
        profile, render_settings = resolve_render_settings(case, args.renderer)
        scene = (case_path.parent / case["scene"]).resolve()
        dimensions = case["dimensions"]["width"], case["dimensions"]["height"]
        if "ibl" in case["environment"]:
            ibl = (case_path.parent / case["environment"]["ibl"]).resolve()
            if not ibl.is_file():
                raise ValueError(f"environment.ibl file does not exist: {ibl}")
    else:
        scene = args.scene.resolve()
        dimensions = args.size or (960, 540)
    if scene.suffix.lower() not in (".glb", ".gltf") or not scene.is_file():
        raise ValueError(f"expected an existing .glb or .gltf scene: {scene}")

    suffixes = OUTPUT_SUFFIXES[args.renderer]
    output = args.output.resolve() if args.output is not None else None
    if output is not None:
        if output.suffix.lower() not in suffixes:
            raise ValueError(f"{args.renderer} output must use one of {', '.join(suffixes)}")
        if output.exists():
            raise ValueError(f"output already exists: {output}")

    executable, version = renderer_executable(args.renderer)
    prefix = case["id"] if case is not None else "scene"
    runs = ROOT / "runs"
    runs.mkdir(exist_ok=True)
    run_dir = create_output_directory(runs, f"{prefix}-{args.renderer}-")
    settings_path = None
    report_path = None
    effective_path = None
    if case is not None:
        report = {
            "caseId": case["id"], "renderer": args.renderer, "rendererVersion": version,
            "mode": args.mode, "profile": profile, "renderSettings": render_settings,
        }
        report_path = run_dir / "render-settings.json"
        report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        if args.renderer == "eevee":
            settings_path = run_dir / "case.json"
            settings_path.write_text(json.dumps(case, indent=2) + "\n", encoding="utf-8")
        elif args.renderer == "rmrenderer":
            settings_path = run_dir / "render_settings.json"
            rmrenderer.write_settings(settings_path, case, render_settings, ibl)
            if args.mode == "headless":
                effective_path = run_dir / "effective-settings.json"
        else:
            settings_path = run_dir / "filament-settings.json"
            filament.write_settings(settings_path, case, render_settings)

    def launch(staged_image):
        if args.renderer == "eevee":
            open_eevee(executable, scene, dimensions, settings_path, report_path, ibl, staged_image)
        elif args.renderer == "rmrenderer":
            rmrenderer.open_scene(executable, scene, dimensions, settings_path, staged_image, effective_path)
            if staged_image is not None:
                validate_png("rmRenderer", staged_image, dimensions)
        else:
            capture = case["capture"] if case is not None else DEFAULT_CAPTURE
            filament.open_scene(executable, scene, dimensions, capture, settings_path, ibl, staged_image)

    print(f"Opening {scene} in {args.renderer} {version} ({args.mode})", flush=True)
    if args.mode == "interactive":
        launch(None)
        return

    if output is None:
        output = run_dir / f"color{suffixes[0]}"
    output.parent.mkdir(parents=True, exist_ok=True)
    staging = create_output_directory(output.parent, ".verify-")
    try:
        staged_image = staging / f"color{suffixes[0]}"
        launch(staged_image)
        if report_path is not None and args.renderer in ("filament", "rmrenderer"):
            effective = (rmrenderer.read_render_settings(effective_path) if args.renderer == "rmrenderer"
                         else filament.read_render_settings(staged_image))
            for feature, value in effective.items():
                render_settings[feature]["effective"] = value
            report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
            for feature, setting in render_settings.items():
                if setting["effective"] != setting["resolved"]:
                    raise ValueError(f"{args.renderer} {feature} expected {setting['resolved']}, got {setting['effective']}")
        # On Windows rename publishes the validated file without replacing an existing output.
        staged_image.rename(output)
    finally:
        shutil.rmtree(staging)
    print(f"Wrote {dimensions[0]}x{dimensions[1]} final color to {output}")


def main():
    parser = argparse.ArgumentParser(description="Open a glTF scene in a reference renderer")
    commands = parser.add_subparsers(dest="command", required=True)
    open_parser = commands.add_parser("open", help="inspect a scene or render its final color")
    source = open_parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--scene", type=Path, help="path to a .glb or .gltf file")
    source.add_argument("--case", type=Path, help="path to case.json")
    open_parser.add_argument("--renderer", choices=RENDERERS, required=True)
    open_parser.add_argument("--mode", choices=("interactive", "headless"), default="interactive")
    open_parser.add_argument("--size", type=scene_size, help="WIDTHxHEIGHT for --scene")
    open_parser.add_argument("--output", type=Path, help="headless output path (defaults to verify/runs)")
    args = parser.parse_args()
    if args.case is not None and args.size is not None:
        open_parser.error("--case takes its dimensions from case.json")
    if args.output is not None and args.mode != "headless":
        open_parser.error("--output requires --mode headless")
    try:
        open_scene(args)
    except subprocess.CalledProcessError as error:
        parser.exit(1, f"verify: {args.renderer} exited with code {error.returncode}\n")
    except (OSError, ValueError, struct.error) as error:
        parser.exit(1, f"verify: {error}\n")


if __name__ == "__main__":
    main()

import json
from pathlib import Path
import subprocess

from scene_case import DEFAULT_CAPTURE


PROJECT_ROOT = Path(__file__).resolve().parents[2]


def find_executable():
    executable = PROJECT_ROOT / "build/windows/x64/debug/rmRenderer.exe"
    if not executable.is_file():
        raise ValueError(f"rmRenderer executable not found: {executable}")
    return executable


def write_settings(path, case, render_settings, ibl):
    camera = case["camera"]
    projection = camera["projection"]
    environment = case["environment"]
    if environment.get("iblRotationDegrees", 0) != 0:
        raise ValueError("rmRenderer does not support nonzero iblRotationDegrees")

    settings = {
        "dimensions": case["dimensions"],
        "camera": {
            "eye": camera["eye"],
            "target": camera["target"],
            "up": camera["up"],
            "verticalFovDegrees": projection["verticalFovDegrees"],
            "near": projection["near"],
            "far": projection["far"],
        },
        "environment": {
            "backgroundSrgb": environment["backgroundSrgb"],
            "showSkybox": environment.get("showSkybox", False),
        },
        "antiAliasing": {"mode": render_settings["antiAliasing"]["resolved"]},
        "ambientOcclusion": {"mode": "none"},
        "reflections": {"mode": render_settings["reflections"]["resolved"]},
        "capture": case["capture"],
    }
    if ibl is not None:
        settings["environment"]["ibl"] = str(ibl)
    path.write_text(json.dumps(settings, indent=2) + "\n", encoding="utf-8")


def open_scene(executable, scene, dimensions, settings_path, output, effective_path):
    command = [str(executable), "--scene", str(scene)]
    if settings_path is not None:
        command += ["--settings", str(settings_path)]
    else:
        command += ["--size", f"{dimensions[0]}x{dimensions[1]}"]
    if output is not None:
        command += ["--headless", "--output", str(output)]
        if settings_path is None:
            command += ["--frames", str(DEFAULT_CAPTURE["frames"])]
        if effective_path is not None:
            command += ["--export-settings", str(effective_path)]
    subprocess.run(command, cwd=PROJECT_ROOT, check=True)


def read_render_settings(path):
    settings = json.loads(path.read_text(encoding="utf-8"))
    try:
        return {feature: settings[feature]["mode"] for feature in ("antiAliasing", "reflections")}
    except (KeyError, TypeError) as error:
        raise ValueError(f"Invalid rmRenderer settings export: {path}") from error

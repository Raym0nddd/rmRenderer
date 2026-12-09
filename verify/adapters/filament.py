import json
import math
import re
import struct
import subprocess
import sys
from pathlib import Path


def write_settings(path: Path, case, render_settings):
    reflections = render_settings["reflections"]["resolved"]
    if reflections not in ("off", "ssr"):
        raise ValueError(f"Unsupported Filament reflections setting: {reflections}")
    aa = render_settings["antiAliasing"]["resolved"]
    if aa != "none":
        raise ValueError(f"Unsupported Filament anti-aliasing setting: {aa}")

    camera = case["camera"]
    projection = camera["projection"]
    environment = case["environment"]
    half_fov = math.radians(projection["verticalFovDegrees"]) / 2
    aperture, shutter_speed, sensitivity = 4, 125, 100
    lighting = {"iblIntensity": 0, "enableSunlight": False, "enableShadows": False}
    if "ibl" in environment:
        # The HDR texels are scene-linear, so undo the case camera's physical exposure for IBL.
        lighting["iblIntensity"] = 1.2 * aperture ** 2 * shutter_speed * 100 / sensitivity
        # Convert the case's rmRenderer-based rotation to Filament's panorama convention.
        rotation = math.remainder(environment.get("iblRotationDegrees", 0), 360)
        lighting["iblRotation"] = math.radians(90 + rotation)
    settings = {
        "camera": {
            "enabled": True,
            "projection": "PERSPECTIVE",
            "center": camera["eye"],
            "lookAt": camera["target"],
            "up": camera["up"],
            "near": projection["near"],
            "far": projection["far"],
            # The packaged viewer's focalLength=0 path produced blank captures.
            # Use the equivalent focal length for Filament's 24 mm sensor height.
            "focalLength": 12 / math.tan(half_fov),
            "aperture": aperture,
            "shutterSpeed": shutter_speed,
            "sensitivity": sensitivity,
        },
        "view": {
            "antiAliasing": "NONE",
            "msaa": {"enabled": False},
            "taa": {"enabled": False},
            "screenSpaceReflections": {"enabled": reflections == "ssr"},
            "ssao": {"enabled": False},
            "bloom": {"enabled": False},
            "dithering": "NONE",
        },
        "viewer": {
            "autoScaleEnabled": False,
            "groundPlaneEnabled": False,
            "skyboxEnabled": environment.get("showSkybox", False),
            "backgroundColor": environment["backgroundSrgb"],
        },
        "lighting": lighting,
        "animation": {"enabled": False},
    }
    path.write_text(json.dumps(settings, indent=2) + "\n", encoding="utf-8")


def read_render_settings(image: Path):
    # The deterministic viewer serializes its merged settings beside the staged capture.
    path = image.with_suffix(".json")
    if not path.is_file():
        raise ValueError("Filament did not export capture settings")
    # In v1.81.1 unrelated fields such as colorspace contain unquoted values.
    # Decode the individual view settings we verify, whose values are valid JSON.
    capture = path.read_text(encoding="utf-8")
    decoder = json.JSONDecoder()
    view = {}
    for key in ("antiAliasing", "msaa", "taa", "screenSpaceReflections"):
        matches = list(re.finditer(rf'^\s*"{key}":[ \t]*', capture, flags=re.MULTILINE))
        if len(matches) != 1:
            raise ValueError(f"Filament capture settings must report one {key} field")
        view[key], _ = decoder.raw_decode(capture, matches[0].end())
    try:
        ssr = view["screenSpaceReflections"]["enabled"]
        aa = {"postProcess": view["antiAliasing"], "msaa": view["msaa"]["enabled"], "taa": view["taa"]["enabled"]}
    except (KeyError, TypeError) as error:
        raise ValueError("Filament capture settings are missing reflections or anti-aliasing fields") from error
    if any(type(enabled) is not bool for enabled in (ssr, aa["msaa"], aa["taa"])):
        raise ValueError("Filament capture settings must report boolean SSR, MSAA and TAA switches")
    return {
        "reflections": "ssr" if ssr else "off",
        "antiAliasing": "none" if aa == {"postProcess": "NONE", "msaa": False, "taa": False} else aa,
    }


def tiff_dimensions(path: Path):
    with path.open("rb") as file:
        header = file.read(8)
        byte_order = {b"II": "<", b"MM": ">"}.get(header[:2])
        if byte_order is None or len(header) != 8:
            raise ValueError(f"Filament did not write a TIFF: {path}")
        version, directory_offset = struct.unpack(byte_order + "HI", header[2:])
        if version != 42:
            raise ValueError(f"Unsupported TIFF format: {path}")
        file.seek(directory_offset)
        count = struct.unpack(byte_order + "H", file.read(2))[0]
        dimensions = {}
        for _ in range(count):
            tag, field_type, values, field = struct.unpack(byte_order + "HHI4s", file.read(12))
            if tag in (256, 257) and values == 1 and field_type in (3, 4):
                fmt = "H" if field_type == 3 else "I"
                dimensions[tag] = struct.unpack_from(byte_order + fmt, field)[0]
                if len(dimensions) == 2:
                    return dimensions[256], dimensions[257]
    raise ValueError(f"Filament TIFF has no width or height: {path}")


def run_viewer(command, cwd, ibl):
    if ibl is None:
        subprocess.run(command, cwd=cwd, check=True)
        return

    # The viewer tries a KTX directory first, then decodes the environment image in memory.
    probe_message = f"Failed to create IBL ktx {ibl / (ibl.name + '_ibl.ktx')}"
    load_error = f"Could not load the specified IBL: {ibl}"
    with subprocess.Popen(command, cwd=cwd, stderr=subprocess.PIPE, text=True, errors="replace") as viewer:
        for line in viewer.stderr:
            if line.rstrip() == load_error:
                viewer.terminate()
                raise ValueError(f"Filament could not load environment.ibl: {ibl}")
            if line.rstrip() != probe_message:
                sys.stderr.write(line)
                sys.stderr.flush()
        return_code = viewer.wait()
    if return_code != 0:
        raise subprocess.CalledProcessError(return_code, command)


def open_scene(executable, scene, dimensions, capture, settings_path, ibl, output):
    command = [str(executable), "--api", "vulkan"]
    sidebar_width = 440
    if settings_path is not None:
        # The viewer fits the asset during loading, before applying capture settings.
        command += ["--actual-size", "--settings", str(settings_path)]
    if ibl is not None:
        command += ["--ibl", str(ibl)]

    if output is None:
        width = dimensions[0] + sidebar_width if settings_path is not None else dimensions[0]
        size = f"{width}x{dimensions[1]}"
        run_viewer(command + ["--window-size", size, str(scene)], executable.parent, ibl)
        return

    command += [
        "--headless", "--frames", str(capture["frames"]),
        "--fixed-timestep", str(capture["fixedTimestepSeconds"]),
        "--screenshot", str(output),
    ]
    # The viewer reserves a sidebar in headless mode too. Use the default width for the
    # first capture, then correct for the measured viewport if the window was resized.
    window_width, window_height = dimensions[0] + sidebar_width, dimensions[1]
    for _ in range(3):
        args = command + ["--window-size", f"{window_width}x{window_height}", str(scene)]
        run_viewer(args, executable.parent, ibl)
        actual = tiff_dimensions(output)
        if actual == dimensions:
            return
        window_width += dimensions[0] - actual[0]
        window_height += dimensions[1] - actual[1]
        output.unlink()
        output.with_suffix(".json").unlink(missing_ok=True)
        if min(window_width, window_height) <= 0:
            break
    raise ValueError(f"Filament cannot produce viewport {dimensions[0]}x{dimensions[1]}; last output was {actual[0]}x{actual[1]}")

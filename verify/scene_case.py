import json
import math
import re
from pathlib import Path


DEFAULT_ENVIRONMENT = {"backgroundSrgb": [0.0, 0.0, 0.0]}
DEFAULT_CAPTURE = {"frames": 4, "fixedTimestepSeconds": 1 / 60}
DEFAULT_RENDER_PROFILE = {1: "verify-v1"}
RENDER_PROFILES = Path(__file__).resolve().parent / "render-profiles"
RENDER_FEATURES = ("reflections", "antiAliasing")


def fields(value, required, optional, name):
    if not isinstance(value, dict):
        raise ValueError(f"{name} must be an object")
    missing = sorted(required - value.keys())
    extra = sorted(value.keys() - required - optional)
    if missing or extra:
        raise ValueError(f"{name}: missing fields {missing}, unknown fields {extra}")


def finite_number(value):
    try:
        return type(value) in (int, float) and math.isfinite(value)
    except OverflowError:
        return False


def vector3(value, name):
    if not isinstance(value, list) or len(value) != 3 or not all(map(finite_number, value)):
        raise ValueError(f"{name} must contain three finite numbers")


def validate_camera(camera):
    fields(camera, {"eye", "target", "up", "projection"}, set(), "camera")
    for key in ("eye", "target", "up"):
        vector3(camera[key], f"camera.{key}")
    forward = [target - eye for target, eye in zip(camera["target"], camera["eye"])]
    up = camera["up"]
    cross = [forward[i] * up[j] - forward[j] * up[i] for i, j in ((1, 2), (2, 0), (0, 1))]
    if not all(map(finite_number, cross)) or math.hypot(*cross) == 0:
        raise ValueError("camera must have a direction and a non-parallel up vector")

    projection = camera["projection"]
    fields(projection, {"type", "verticalFovDegrees", "near", "far"}, set(), "camera.projection")
    if projection["type"] != "perspective":
        raise ValueError("camera.projection.type must be perspective")
    fov, near, far = (projection[key] for key in ("verticalFovDegrees", "near", "far"))
    if not all(map(finite_number, (fov, near, far))) or not (0 < fov < 180 and 0 < near < far):
        raise ValueError("camera.projection requires 0 < verticalFovDegrees < 180 and 0 < near < far")


def resolve_render_settings(case, renderer):
    overrides = case.get("renderSettings", {})
    profile_name = overrides.get("profile", DEFAULT_RENDER_PROFILE[case["schemaVersion"]])
    profile_path = RENDER_PROFILES / f"{profile_name}.json"
    if not profile_path.is_file():
        raise ValueError(f"unknown renderSettings.profile: {profile_name}")
    profile = json.loads(profile_path.read_text(encoding="utf-8"))
    backend = profile["renderers"][renderer]
    settings = {}
    for feature in RENDER_FEATURES:
        if feature in overrides:
            requested, source = overrides[feature], "case"
        elif feature in backend["defaults"]:
            requested, source = backend["defaults"][feature], "renderer-default"
        else:
            requested, source = profile["defaults"][feature], "profile-default"
        settings[feature] = {"requested": requested, "source": source, "resolved": requested, "effective": None}

    reflections = settings["reflections"]
    if reflections["requested"] == "screen-space":
        reflections["resolved"] = backend["screenSpaceReflectionAlgorithm"]
    if "antiAliasingModes" in backend:
        aa = settings["antiAliasing"]
        aa["resolved"] = backend["antiAliasingModes"][aa["requested"]]
    return profile_name, settings


def load_case(path: Path):
    data = json.loads(path.read_text(encoding="utf-8-sig"))
    fields(data, {"schemaVersion", "id", "scene", "camera", "dimensions"},
           {"environment", "capture", "renderSettings"}, "case")
    if type(data["schemaVersion"]) is not int or data["schemaVersion"] != 1:
        raise ValueError("case.schemaVersion must be 1")
    if not isinstance(data["id"], str) or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]*", data["id"]):
        raise ValueError("case.id must start with an alphanumeric character and use letters, numbers, '.', '_' or '-'")
    if not isinstance(data["scene"], str) or not data["scene"] or Path(data["scene"]).anchor:
        raise ValueError("case.scene must be a non-empty path relative to the case file")
    validate_camera(data["camera"])

    dimensions = data["dimensions"]
    fields(dimensions, {"width", "height"}, set(), "dimensions")
    if not all(type(value) is int and value > 0 for value in dimensions.values()):
        raise ValueError("dimensions.width and dimensions.height must be positive integers")

    environment = data.setdefault("environment", DEFAULT_ENVIRONMENT)
    fields(environment, {"backgroundSrgb"}, {"ibl", "iblRotationDegrees", "showSkybox"}, "environment")
    background = environment["backgroundSrgb"]
    vector3(background, "environment.backgroundSrgb")
    if not all(0 <= channel <= 1 for channel in background):
        raise ValueError("environment.backgroundSrgb values must be between 0 and 1")
    if "ibl" in environment:
        ibl = environment["ibl"]
        if not isinstance(ibl, str) or Path(ibl).anchor or Path(ibl).suffix.lower() not in (".exr", ".hdr"):
            raise ValueError("environment.ibl must be an .exr or .hdr path relative to the case file")
    if "iblRotationDegrees" in environment:
        if not finite_number(environment["iblRotationDegrees"]):
            raise ValueError("environment.iblRotationDegrees must be a finite number")
        if "ibl" not in environment:
            raise ValueError("environment.iblRotationDegrees requires environment.ibl")
    show_skybox = environment.get("showSkybox", False)
    if type(show_skybox) is not bool:
        raise ValueError("environment.showSkybox must be a boolean")
    if show_skybox and "ibl" not in environment:
        raise ValueError("environment.showSkybox requires environment.ibl")

    capture = data.setdefault("capture", DEFAULT_CAPTURE)
    fields(capture, {"frames", "fixedTimestepSeconds"}, set(), "capture")
    if type(capture["frames"]) is not int or capture["frames"] <= 0:
        raise ValueError("capture.frames must be a positive integer")
    timestep = capture["fixedTimestepSeconds"]
    if not finite_number(timestep) or timestep <= 0:
        raise ValueError("capture.fixedTimestepSeconds must be positive and finite")

    if "renderSettings" in data:
        settings = data["renderSettings"]
        fields(settings, set(), {"profile", *RENDER_FEATURES}, "renderSettings")
        if "profile" in settings:
            profile = settings["profile"]
            if not isinstance(profile, str) or not re.fullmatch(r"verify-v[1-9][0-9]*", profile):
                raise ValueError("renderSettings.profile must have the form verify-v<number>")
        if "reflections" in settings and settings["reflections"] not in ("off", "screen-space"):
            raise ValueError("renderSettings.reflections must be off or screen-space")
        if "antiAliasing" in settings and settings["antiAliasing"] != "none":
            raise ValueError("renderSettings.antiAliasing must be none; omit it to use the profile")
    return data

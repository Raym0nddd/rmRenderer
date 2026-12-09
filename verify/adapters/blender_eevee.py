import argparse
import json
import math
from pathlib import Path
import sys

import bpy
from mathutils import Matrix, Vector


def from_gltf(vector):
    x, y, z = vector
    return Vector((x, -z, y))


def make_camera(scene, name, eye, target, up, fov, near, far):
    forward = (target - eye).normalized()
    right = forward.cross(up).normalized()
    vertical = right.cross(forward)

    data = bpy.data.cameras.new(name)
    data.sensor_fit = "VERTICAL"
    data.lens = data.sensor_height / (2 * math.tan(fov / 2))
    data.clip_start = near
    data.clip_end = far
    camera = bpy.data.objects.new(name, data)
    camera.location = eye
    camera.rotation_mode = "QUATERNION"
    camera.rotation_quaternion = Matrix((right, vertical, -forward)).transposed().to_quaternion()
    scene.collection.objects.link(camera)
    return camera


def frame_preview(scene):
    corners = [obj.matrix_world @ Vector(corner) for obj in scene.objects if obj.type == "MESH"
               for corner in obj.bound_box]
    center = Vector((0, 0, 0))
    radius = 1.0
    if corners:
        low = Vector(min(corner[axis] for corner in corners) for axis in range(3))
        high = Vector(max(corner[axis] for corner in corners) for axis in range(3))
        center = (low + high) / 2
        radius = max((high - low).length / 2, 0.001)

    fov = math.radians(45)
    aspect = scene.render.resolution_x / scene.render.resolution_y
    half_angle = min(fov / 2, math.atan(math.tan(fov / 2) * aspect))
    distance = 1.1 * radius / math.sin(half_angle)
    eye = center + Vector((0.35, -1, 0.2)).normalized() * distance
    return make_camera(scene, "Preview Camera", eye, center, Vector((0, 0, 1)),
                       fov, max(0.0001, radius / 100), distance + radius * 2)


def set_case_world(scene, environment, ibl):
    background_linear = [value / 12.92 if value <= 0.04045 else ((value + 0.055) / 1.055) ** 2.4
                         for value in environment["backgroundSrgb"]]
    show_skybox = environment.get("showSkybox", False)
    world = bpy.data.worlds.new("Verify World")
    world.use_nodes = True
    nodes, links = world.node_tree.nodes, world.node_tree.links
    background = nodes.get("Background")
    background.inputs["Color"].default_value = (*background_linear, 1)
    if ibl is None or not show_skybox:
        camera_ray = nodes.new("ShaderNodeLightPath")
    if ibl is None:
        links.new(camera_ray.outputs["Is Camera Ray"], background.inputs["Strength"])
    else:
        image = bpy.data.images.load(str(ibl), check_existing=True)
        width, height = image.size
        if not image.is_float or not height or width != 2 * height:
            raise ValueError(f"environment.ibl must be a 2:1 equirectangular HDR image: {ibl}")
        texture = nodes.new("ShaderNodeTexEnvironment")
        texture.image = image
        rotation = math.remainder(environment.get("iblRotationDegrees", 0), 360)
        # Blender world +Z corresponds to glTF +Y. Texture mapping inverts the rotation
        # when transforming the lookup direction.
        texture.texture_mapping.vector_type = "TEXTURE"
        texture.texture_mapping.rotation[2] = math.radians(rotation)
        if show_skybox:
            links.new(texture.outputs["Color"], background.inputs["Color"])
        else:
            lighting = nodes.new("ShaderNodeBackground")
            links.new(texture.outputs["Color"], lighting.inputs["Color"])
            # Primary rays see the solid color while the probes sample the HDR environment.
            mix = nodes.new("ShaderNodeMixShader")
            links.new(camera_ray.outputs["Is Camera Ray"], mix.inputs[0])
            links.new(lighting.outputs["Background"], mix.inputs[1])
            links.new(background.outputs["Background"], mix.inputs[2])
            links.new(mix.outputs["Shader"], nodes.get("World Output").inputs["Surface"])
        world.sun_threshold = 0.0
        print(f"EEVEE environment lighting: {ibl}", flush=True)
    scene.world = world


def apply_render_settings(scene, report_path):
    report = json.loads(report_path.read_text(encoding="utf-8"))
    settings = report["renderSettings"]
    reflections = settings["reflections"]["resolved"]
    if reflections not in ("off", "screen-trace"):
        raise ValueError(f"Unsupported EEVEE reflections setting: {reflections}")
    aa = settings["antiAliasing"]["resolved"]

    eevee = scene.eevee
    eevee.ray_tracing_method = "SCREEN"
    eevee.use_raytracing = reflections == "screen-trace"
    eevee.taa_render_samples = aa["renderSamples"]
    eevee.taa_samples = aa["viewportSamples"]
    eevee.use_taa_reprojection = aa["viewportReprojection"]

    active_reflections = "off"
    if eevee.use_raytracing:
        active_reflections = {"SCREEN": "screen-trace", "PROBE": "probe"}[eevee.ray_tracing_method]
    active_aa = {
        "renderSamples": eevee.taa_render_samples,
        "viewportSamples": eevee.taa_samples,
        "viewportReprojection": eevee.use_taa_reprojection,
    }
    settings["reflections"]["effective"] = active_reflections
    settings["antiAliasing"]["effective"] = active_aa
    report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    for feature, setting in settings.items():
        if setting["effective"] != setting["resolved"]:
            raise ValueError(f"EEVEE {feature} expected {setting['resolved']}, got {setting['effective']}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--scene", type=Path, required=True)
    parser.add_argument("--width", type=int, required=True)
    parser.add_argument("--height", type=int, required=True)
    parser.add_argument("--case", type=Path)
    parser.add_argument("--render-settings", type=Path)
    parser.add_argument("--ibl", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
    if (args.case is None) != (args.render_settings is None):
        parser.error("--case and --render-settings must be supplied together")

    for obj in list(bpy.context.scene.objects):
        bpy.data.objects.remove(obj, do_unlink=True)
    if bpy.ops.import_scene.gltf(filepath=str(args.scene)) != {"FINISHED"}:
        raise ValueError(f"Unable to import {args.scene}")
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE_NEXT"
    scene.render.resolution_x = args.width
    scene.render.resolution_y = args.height
    scene.render.resolution_percentage = 100
    scene.view_settings.view_transform = "Standard"

    imported_cameras = [obj for obj in scene.objects if obj.type == "CAMERA"]
    imported_lights = [obj for obj in scene.objects if obj.type == "LIGHT"]
    if args.case is not None:
        case = json.loads(args.case.read_text(encoding="utf-8"))
        camera = case["camera"]
        projection = camera["projection"]
        scene.camera = make_camera(
            scene, "Verify Camera", from_gltf(camera["eye"]), from_gltf(camera["target"]),
            from_gltf(camera["up"]), math.radians(projection["verticalFovDegrees"]),
            projection["near"], projection["far"],
        )
        set_case_world(scene, case["environment"], args.ibl)
        for light in imported_lights:
            light.data.use_shadow = False
    else:
        scene.camera = imported_cameras[0] if imported_cameras else frame_preview(scene)
        if not imported_lights:
            data = bpy.data.lights.new("Preview Sun", type="SUN")
            data.energy = 3.0
            light = bpy.data.objects.new("Preview Sun", data)
            bpy.context.view_layer.update()
            light.rotation_euler = scene.camera.matrix_world.to_euler()
            scene.collection.objects.link(light)

    scene.frame_set(1)
    if args.render_settings is not None:
        apply_render_settings(scene, args.render_settings)
    print(f"EEVEE scene {args.scene.name}: {len(imported_cameras)} imported camera(s), "
          f"{len(imported_lights)} imported light(s), active camera {scene.camera.name}", flush=True)
    if args.output is not None:
        scene.render.image_settings.file_format = "PNG"
        scene.render.image_settings.color_mode = "RGB"
        scene.render.filepath = str(args.output)
        bpy.ops.render.render(write_still=True)
    else:
        for screen in bpy.data.screens:
            for area in screen.areas:
                if area.type == "VIEW_3D":
                    view = area.spaces.active
                    view.region_3d.view_perspective = "CAMERA"
                    view.shading.type = "RENDERED"


if __name__ == "__main__":
    main()

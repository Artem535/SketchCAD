#!/usr/bin/env python3
"""Render a SketchCAD house scene JSON through LuxCore (no Blender).

This is the v0 spike of the second photo backend. It reads the neutral
`sketchcad-house-scene-v1` export, writes a LuxCore SDL scene + PLY meshes,
and renders one still with pyluxcore. Environment and C++ embedding are still
out of scope; PBR albedo/normal maps are wired through the neutral scene.
"""

import argparse
import json
import math
import re
import sys
import time
from pathlib import Path

import pyluxcore


def parse_args():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scene", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--width", type=int, default=960)
    parser.add_argument("--height", type=int, default=540)
    parser.add_argument("--seconds", type=float, default=8.0)
    parser.add_argument("--assets-root", default="")
    return parser.parse_args()


def srgb_to_linear(value):
    value = max(0.0, min(1.0, value))
    return value / 12.92 if value <= 0.04045 else ((value + 0.055) / 1.055) ** 2.4


def hex_color_to_linear(value):
    if isinstance(value, int):
        return (srgb_to_linear(((value >> 16) & 255) / 255.0),
                srgb_to_linear(((value >> 8) & 255) / 255.0),
                srgb_to_linear((value & 255) / 255.0))
    text = str(value).lstrip("#")
    return tuple(srgb_to_linear(int(text[index:index + 2], 16) / 255.0)
                 for index in (0, 2, 4))


def safe_name(value):
    return re.sub(r"[^A-Za-z0-9_]", "_", value) or "mat"


def write_ply(path, triangles, with_uv=False):
    path.parent.mkdir(parents=True, exist_ok=True)
    vertices = []
    faces = []
    for triangle in triangles:
        base = len(vertices)
        vertices.extend(triangle)
        faces.append((base, base + 1, base + 2))
    with path.open("w", encoding="ascii") as handle:
        handle.write("ply\nformat ascii 1.0\n")
        handle.write(f"element vertex {len(vertices)}\n")
        handle.write("property float x\nproperty float y\nproperty float z\n")
        if with_uv:
            handle.write("property float s\nproperty float t\n")
        handle.write(f"element face {len(faces)}\n")
        handle.write("property list uchar int vertex_indices\nend_header\n")
        for vertex in vertices:
            line = f"{vertex[0]:.6f} {vertex[1]:.6f} {vertex[2]:.6f}"
            if with_uv:
                line += f" {vertex[3]:.6f} {vertex[4]:.6f}"
            handle.write(line + "\n")
        for face in faces:
            handle.write(f"3 {face[0]} {face[1]} {face[2]}\n")


def triangle_uv(point, normal):
    x, y, z = point
    nx, ny, nz = (abs(normal[0]), abs(normal[1]), abs(normal[2]))
    if nz >= nx and nz >= ny:
        return x, y
    if nx >= ny:
        return y, z
    return x, z


def camera_args(scene_data, width, height):
    bounds = scene_data["bounds"]
    minimum = bounds["min"]
    maximum = bounds["max"]
    cx = (minimum[0] + maximum[0]) / 2.0
    cz = (minimum[2] + maximum[2]) / 2.0
    radius = max(1.0, math.sqrt(
        (maximum[0] - minimum[0]) ** 2 +
        (maximum[1] - minimum[1]) ** 2 +
        (maximum[2] - minimum[2]) ** 2) / 2.0)
    fov = math.radians(35.0)
    photo = scene_data.get("view_preset", "iso_left") == "photo_left"
    azimuth = math.radians(-35.0 if photo else 35.0)
    horizontal = radius / math.sin(fov / 2.0) * (0.78 if photo else 1.0)
    eye_x = cx + math.sin(azimuth) * horizontal
    eye_z = cz + math.cos(azimuth) * horizontal
    ground = scene_data["ground_y"]
    eye_y = ground + 1500.0 if photo else (minimum[1] + maximum[1]) / 2.0
    target_y = ground + 1000.0 if photo else (minimum[1] + maximum[1]) / 2.0
    origin = (eye_x * 0.001, -eye_z * 0.001, eye_y * 0.001)
    target = (cx * 0.001, -cz * 0.001, target_y * 0.001)
    aspect = width / height
    horizontal_fov = 2.0 * math.atan(math.tan(fov / 2.0) * aspect)
    # LuxCore's fieldofview is horizontal; calibrate the v0 framing against the
    # Cycles photo preset.
    return origin, target, math.degrees(horizontal_fov) * 0.87


def main():
    args = parse_args()
    with open(args.scene, "r", encoding="utf-8") as handle:
        scene_data = json.load(handle)
    assets_root = Path(args.assets_root) if args.assets_root else Path(__file__).resolve().parents[2] / "assets"
    output = Path(args.output).resolve()
    work = output.parent / (output.stem + "-luxcore")
    work.mkdir(parents=True, exist_ok=True)
    scene_path = work / "scene.scn"
    output.parent.mkdir(parents=True, exist_ok=True)

    material_by_id = {item["id"]: item for item in scene_data.get("materials", [])}
    kind_materials = scene_data.get("kind_materials", [])
    kind_colors = scene_data.get("kind_colors", [])

    # Group converted triangles by LuxCore material.
    groups = {}
    def material_for_kind(kind):
        assigned = kind_materials[kind] if kind < len(kind_materials) else None
        if assigned:
            definition = material_by_id.get(assigned, {})
            color = hex_color_to_linear(definition.get("base_color", "#808080"))
            name = safe_name(assigned)
        else:
            definition = {}
            raw = kind_colors[kind] if kind < len(kind_colors) else 0x808080
            color = hex_color_to_linear(raw)
            name = f"kind_{kind}"
        return name, color, definition

    definitions = {}
    colors = {}
    for triangle in scene_data.get("triangles", []):
        kind = int(triangle["kind"])
        name, color, definition = material_for_kind(kind)
        definitions[name] = definition
        colors[name] = color
        converted_points = [
            (point[0] * 0.001, -point[2] * 0.001, point[1] * 0.001)
            for point in triangle["v"]]
        a, b, c = converted_points
        ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
        vx, vy, vz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
        normal = (uy * vz - uz * vy, uz * vx - ux * vz,
                  ux * vy - uy * vx)
        converted = tuple(
            (point[0], point[1], point[2], *triangle_uv(point, normal))
            for point in converted_points)
        groups.setdefault(name, []).append(converted)

    origin, target, horizontal_fov = camera_args(scene_data, args.width, args.height)
    lines = []
    lines.append("scene.camera.type = perspective")
    lines.append("scene.camera.lookat.orig = %.6f %.6f %.6f" % origin)
    lines.append("scene.camera.lookat.target = %.6f %.6f %.6f" % target)
    lines.append("scene.camera.fieldofview = %.6f" % horizontal_fov)
    lines.append("")

    for name, triangles in groups.items():
        ply_path = work / f"mesh_{name}.ply"
        write_ply(ply_path, triangles, with_uv=True)
        definition = definitions.get(name, {})
        color = colors.get(name, hex_color_to_linear(definition.get("base_color", "#808080")))
        lines.append(f"scene.shapes.mesh_{name}.type = mesh")
        lines.append(f"scene.shapes.mesh_{name}.ply = {ply_path}")
        lines.append(f"scene.objects.obj_{name}.shape = mesh_{name}")
        lines.append(f"scene.objects.obj_{name}.material = mat_{name}")
        if name == "glass_clear":
            lines.append(f"scene.materials.mat_{name}.type = glass")
            lines.append(f"scene.materials.mat_{name}.kr = 0.04 0.04 0.04")
            lines.append(f"scene.materials.mat_{name}.kt = {color[0]:.6f} {color[1]:.6f} {color[2]:.6f}")
            lines.append(f"scene.materials.mat_{name}.iorinside = 1.5")
            lines.append(f"scene.materials.mat_{name}.ioroutside = 1.0")
            continue
        lines.append(f"scene.materials.mat_{name}.type = matte")
        albedo = definition.get("albedo", "")
        if albedo:
            texture_path = (assets_root / albedo).resolve()
            if texture_path.exists():
                lines.append(f"scene.textures.tex_{name}_albedo.type = imagemap")
                lines.append(f"scene.textures.tex_{name}_albedo.file = {texture_path}")
                lines.append(f"scene.textures.tex_{name}_albedo.gamma = 2.2")
                lines.append(f"scene.textures.tex_{name}_albedo.mapping.uvscale = {definition.get('uv_scale', 0.5)} {definition.get('uv_scale', 0.5)}")
                lines.append(f"scene.materials.mat_{name}.kd = tex_{name}_albedo")
            else:
                lines.append(f"scene.materials.mat_{name}.kd = {color[0]:.6f} {color[1]:.6f} {color[2]:.6f}")
        else:
            lines.append(f"scene.materials.mat_{name}.kd = {color[0]:.6f} {color[1]:.6f} {color[2]:.6f}")
        normal = definition.get("normal", "")
        if normal:
            normal_path = (assets_root / normal).resolve()
            if normal_path.exists():
                lines.append(f"scene.textures.tex_{name}_normal.type = imagemap")
                lines.append(f"scene.textures.tex_{name}_normal.file = {normal_path}")
                lines.append(f"scene.textures.tex_{name}_normal.gamma = 1.0")
                lines.append(f"scene.textures.tex_{name}_normal.mapping.uvscale = {definition.get('uv_scale', 0.5)} {definition.get('uv_scale', 0.5)}")
                lines.append(f"scene.materials.mat_{name}.normaltex = tex_{name}_normal")

    # Ground: one large quad at the same Z-up ground height as the Blender script.
    ground = scene_data["ground_y"] * 0.001
    ground_ply = work / "ground.ply"
    write_ply(ground_ply, [(((-30.0, -30.0, ground), (30.0, -30.0, ground), (30.0, 30.0, ground))),
                           (((-30.0, -30.0, ground), (30.0, 30.0, ground), (-30.0, 30.0, ground)))])
    lines.append("scene.materials.mat_ground.type = matte")
    lines.append("scene.materials.mat_ground.kd = 0.20 0.32 0.10")
    lines.append("scene.shapes.mesh_ground.type = mesh")
    lines.append(f"scene.shapes.mesh_ground.ply = {ground_ply}")
    lines.append("scene.objects.ground.shape = mesh_ground")
    lines.append("scene.objects.ground.material = mat_ground")

    # Sky light from the same CC0 HDRI family as the Cycles backend.
    sky = (scene_data.get("photo") or {}).get("sky", "partly_cloudy")
    hdri_name = "kloofendal_43d_clear_puresky_4k.hdr" if sky == "clear" else "kloofendal_48d_partly_cloudy_puresky_4k.hdr"
    hdri = assets_root / "hdri" / hdri_name
    lines.append("scene.lights.sky.type = infinite")
    lines.append(f"scene.lights.sky.file = {hdri.resolve()}")
    lines.append("scene.lights.sky.gamma = 1.0")
    lines.append("scene.lights.sky.gain = 0.5 0.5 0.5")
    scene_path.write_text("\n".join(lines) + "\n", encoding="utf-8")

    config = f"""
film.width = {args.width}
film.height = {args.height}
scene.file = {scene_path}
renderengine.type = PATHCPU
sampler.type = SOBOL
path.maxdepth = 8
batch.halttime = {args.seconds}
film.outputs.1.type = RGB_IMAGEPIPELINE
film.outputs.1.index = 0
film.outputs.1.filename = {output}
film.imagepipelines.0.0.type = TONEMAP_LINEAR
film.imagepipelines.0.0.scale = 1.0
film.imagepipelines.0.1.type = GAMMA_CORRECTION
film.imagepipelines.0.1.value = 2.2
"""
    props = pyluxcore.Properties()
    props.SetFromString(config)
    pyluxcore.Init()
    start = time.time()
    session = pyluxcore.RenderSession(pyluxcore.RenderConfig(props))
    session.Start()
    while not session.HasDone():
        session.UpdateStats()
        time.sleep(0.5)
    session.Stop()
    session.GetFilm().Save()
    print(f"LuxCore render: {output} ({time.time() - start:.1f}s)")


if __name__ == "__main__":
    main()

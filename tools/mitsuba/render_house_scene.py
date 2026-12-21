#!/usr/bin/env python3
"""Render a SketchCAD house scene JSON through Mitsuba 3 (no Blender).

v0 spike of the third photo backend. House geometry/materials/camera/HDRI and
ground only; environment follows the LuxCore/Blender kits in the next slice.
"""

import argparse
import json
import math
import re
from pathlib import Path

import mitsuba as mi

mi.set_variant("scalar_rgb")


def parse_args():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scene", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--width", type=int, default=960)
    parser.add_argument("--height", type=int, default=540)
    parser.add_argument("--samples", type=int, default=32)
    parser.add_argument("--assets-root", default="")
    return parser.parse_args()


def srgb_to_linear(value):
    value = max(0.0, min(1.0, value))
    return value / 12.92 if value <= 0.04045 else ((value + 0.055) / 1.055) ** 2.4


def color_to_linear(value):
    if isinstance(value, int):
        return [srgb_to_linear(((value >> 16) & 255) / 255.0),
                srgb_to_linear(((value >> 8) & 255) / 255.0),
                srgb_to_linear((value & 255) / 255.0)]
    text = str(value).lstrip("#")
    return [srgb_to_linear(int(text[i:i + 2], 16) / 255.0) for i in (0, 2, 4)]


def safe_name(value):
    return re.sub(r"[^A-Za-z0-9_]", "_", value) or "mat"


def write_ply(path, triangles, with_uv):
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
    nx, ny, nz = abs(normal[0]), abs(normal[1]), abs(normal[2])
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
    origin = [eye_x * 0.001, -eye_z * 0.001, eye_y * 0.001]
    target = [cx * 0.001, -cz * 0.001, target_y * 0.001]
    aspect = width / height
    horizontal_fov = 2.0 * math.atan(math.tan(fov / 2.0) * aspect)
    return origin, target, math.degrees(horizontal_fov) * 0.87


def main():
    args = parse_args()
    with open(args.scene, "r", encoding="utf-8") as handle:
        scene_data = json.load(handle)
    photo = scene_data.get("photo") or {}
    assets_root = Path(args.assets_root) if args.assets_root else Path(__file__).resolve().parents[2] / "assets"
    output = Path(args.output).resolve()
    work = output.parent / (output.stem + "-mitsuba")
    work.mkdir(parents=True, exist_ok=True)
    output.parent.mkdir(parents=True, exist_ok=True)

    material_by_id = {item["id"]: item for item in scene_data.get("materials", [])}
    kind_materials = scene_data.get("kind_materials", [])
    kind_colors = scene_data.get("kind_colors", [])

    def material_for_kind(kind):
        assigned = kind_materials[kind] if kind < len(kind_materials) else None
        if assigned:
            definition = material_by_id.get(assigned, {})
            return safe_name(assigned), color_to_linear(definition.get("base_color", "#808080")), definition
        raw = kind_colors[kind] if kind < len(kind_colors) else 0x808080
        return f"kind_{kind}", color_to_linear(raw), {}

    groups = {}
    definitions = {}
    colors = {}
    for triangle in scene_data.get("triangles", []):
        kind = int(triangle["kind"])
        name, color, definition = material_for_kind(kind)
        definitions[name] = definition
        colors[name] = color
        points = [(p[0] * 0.001, -p[2] * 0.001, p[1] * 0.001)
                  for p in triangle["v"]]
        a, b, c = points
        ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
        vx, vy, vz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
        normal = (uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx)
        groups.setdefault(name, []).append(tuple(
            (p[0], p[1], p[2], *triangle_uv(p, normal)) for p in points))

    origin, target, fov = camera_args(scene_data, args.width, args.height)
    scene_dict = {
        "type": "scene",
        "integrator": {"type": "path", "max_depth": 8},
        "sensor": {
            "type": "perspective",
            "fov": fov,
            "to_world": mi.ScalarTransform4f.look_at(
                origin=origin, target=target, up=[0.0, 0.0, 1.0]),
            "sampler": {"type": "independent", "sample_count": args.samples},
            "film": {"type": "hdrfilm", "width": args.width,
                     "height": args.height, "pixel_format": "rgb"},
        },
    }

    for name, triangles in groups.items():
        ply_path = work / f"mesh_{name}.ply"
        write_ply(ply_path, triangles, with_uv=True)
        definition = definitions.get(name, {})
        if name == "glass_clear":
            bsdf = {"type": "dielectric", "int_ior": 1.5, "ext_ior": 1.0}
        else:
            albedo = definition.get("albedo", "")
            texture = (assets_root / albedo).resolve() if albedo else None
            if texture and texture.exists():
                reflectance = {"type": "bitmap", "filename": str(texture),
                               "wrap_mode": "repeat", "raw": False}
            else:
                reflectance = {"type": "rgb", "value": colors.get(name, [0.5, 0.5, 0.5])}
            bsdf = {"type": "diffuse", "reflectance": reflectance}
        scene_dict["house_" + name] = {
            "type": "ply", "filename": str(ply_path), "bsdf": bsdf}

    # Ground with the same CC0 lawn texture as the other photo backends.
    ground = scene_data["ground_y"] * 0.001
    ground_ply = work / "ground.ply"
    write_ply(ground_ply, [
        ((-30.0, -30.0, ground, -30.0 * 0.18, -30.0 * 0.18),
         (30.0, -30.0, ground, 30.0 * 0.18, -30.0 * 0.18),
         (30.0, 30.0, ground, 30.0 * 0.18, 30.0 * 0.18)),
        ((-30.0, -30.0, ground, -30.0 * 0.18, -30.0 * 0.18),
         (30.0, 30.0, ground, 30.0 * 0.18, 30.0 * 0.18),
         (-30.0, 30.0, ground, -30.0 * 0.18, 30.0 * 0.18))], with_uv=True)
    lawn = assets_root / "environment" / "lawn" / "albedo.jpg"
    scene_dict["ground"] = {
        "type": "ply", "filename": str(ground_ply),
        "bsdf": {"type": "diffuse", "reflectance": {
            "type": "bitmap", "filename": str(lawn.resolve()),
            "wrap_mode": "repeat", "raw": False}}}

    sky = photo.get("sky", "partly_cloudy")
    hdri_name = ("kloofendal_43d_clear_puresky_4k.hdr"
                 if sky == "clear"
                 else "kloofendal_48d_partly_cloudy_puresky_4k.hdr")
    scene_dict["env"] = {
        "type": "envmap", "filename": str((assets_root / "hdri" / hdri_name).resolve()),
        "scale": 1.0}
    scene_dict["sun"] = {
        "type": "directional", "direction": [0.45, 0.60, -0.68],
        "irradiance": {"type": "rgb", "value": [2.5, 2.2, 1.8]}}

    scene = mi.load_dict(scene_dict)
    image = mi.render(scene, spp=args.samples)
    mi.util.write_bitmap(str(output), image)
    print(f"Mitsuba render: {output}")


if __name__ == "__main__":
    main()

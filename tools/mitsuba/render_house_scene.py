#!/usr/bin/env python3
"""Render a SketchCAD house scene JSON through Mitsuba 3 (no Blender).

v0 spike of the third photo backend. House geometry/materials/camera/HDRI and
ground only; environment follows the LuxCore/Blender kits in the next slice.
"""

import argparse
import copy
import json
import math
import random
import re
from pathlib import Path

import mitsuba as mi
import numpy as np
import trimesh
from PIL import Image

mi.set_variant("scalar_rgb")


def parse_args():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scene", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--width", type=int, default=960)
    parser.add_argument("--height", type=int, default=540)
    parser.add_argument("--samples", type=int, default=1024)
    parser.add_argument("--grass-margin", type=float, default=6.0,
                        help="extra grass area around the house, in metres")
    parser.add_argument("--grass-front", type=float, default=14.0,
                        help="grass depth in front of the house, in metres")
    parser.add_argument("--grass-back", type=float, default=4.0,
                        help="grass depth behind the house, in metres")
    parser.add_argument("--grass-spacing", type=float, default=1.2,
                        help="grass patch spacing, in metres")
    parser.add_argument("--assets-root", default="")
    parser.add_argument("--export-xml", default="",
                        help="write the constructed scene as Mitsuba XML instead of rendering")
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
def srgb_to_linear_array(values):
    return np.where(values <= 0.04045, values / 12.92,
                    ((values + 0.055) / 1.055) ** 2.4)


def linear_to_srgb_array(values):
    values = np.clip(values, 0.0, None)
    return np.where(values <= 0.0031308, values * 12.92,
                    1.055 * (values ** (1.0 / 2.4)) - 0.055)


def tinted_texture(texture, tint, work, name):
    if texture is None or not Path(texture).exists():
        return texture
    if all(abs(float(channel) - 1.0) <= 0.01 for channel in tint[:3]):
        return texture
    image = np.asarray(Image.open(texture).convert("RGB"), dtype=np.float64) / 255.0
    linear = srgb_to_linear_array(image) * np.asarray(tint[:3], dtype=np.float64)
    encoded = np.clip(linear_to_srgb_array(linear), 0.0, 1.0)
    output = work / f"tint_{safe_name(name)}.png"
    Image.fromarray((encoded * 255.0 + 0.5).astype(np.uint8), "RGB").save(output)
    return output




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


def append_box_triangles(triangles, center, size):
    cx, cy, cz = center
    hx, hy, hz = size[0] / 2.0, size[1] / 2.0, size[2] / 2.0
    corners = [(cx - hx, cy - hy, cz - hz), (cx + hx, cy - hy, cz - hz),
               (cx + hx, cy + hy, cz - hz), (cx - hx, cy + hy, cz - hz),
               (cx - hx, cy - hy, cz + hz), (cx + hx, cy - hy, cz + hz),
               (cx + hx, cy + hy, cz + hz), (cx - hx, cy + hy, cz + hz)]
    for a, b, c, d in ((0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4),
                       (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)):
        triangles.append((corners[a], corners[b], corners[c]))
        triangles.append((corners[a], corners[c], corners[d]))


def fence_triangles(start, end, ground, along_x):
    triangles = []
    if along_x:
        cx = (start[0] + end[0]) / 2.0
        length = abs(end[0] - start[0])
        for offset in (0.35, 0.78):
            append_box_triangles(triangles, (cx, start[1], ground + offset), (length, 0.035, 0.075))
        count = max(2, int(length / 0.14) + 1)
        for index in range(count):
            x = min(start[0], end[0]) + 0.3 + index * (length - 0.6) / max(1, count - 1)
            append_box_triangles(triangles, (x, start[1], ground + 0.58), (0.07, 0.025, 0.95))
        for index in range(max(2, int(length / 2.0) + 1)):
            x = min(start[0], end[0]) + index * length / max(1, max(2, int(length / 2.0)))
            append_box_triangles(triangles, (x, start[1], ground + 0.62), (0.10, 0.10, 1.18))
    else:
        cy = (start[1] + end[1]) / 2.0
        length = abs(end[1] - start[1])
        for offset in (0.35, 0.78):
            append_box_triangles(triangles, (start[0], cy, ground + offset), (0.035, length, 0.075))
        count = max(2, int(length / 0.14) + 1)
        for index in range(count):
            y = min(start[1], end[1]) + 0.3 + index * (length - 0.6) / max(1, count - 1)
            append_box_triangles(triangles, (start[0], y, ground + 0.58), (0.025, 0.07, 0.95))
        for index in range(max(2, int(length / 2.0) + 1)):
            y = min(start[1], end[1]) + index * length / max(1, max(2, int(length / 2.0)))
            append_box_triangles(triangles, (start[0], y, ground + 0.62), (0.10, 0.10, 1.18))
    return triangles


def glb_triangles(geometry, with_uv):
    vertices = np.asarray(geometry.vertices, dtype=float)
    converted = np.column_stack((vertices[:, 0], -vertices[:, 2], vertices[:, 1]))
    uv = getattr(geometry.visual, "uv", None)
    triangles = []
    for face in np.asarray(geometry.faces):
        if with_uv and uv is not None:
            triangles.append(tuple(
                (converted[index][0], converted[index][1], converted[index][2],
                 float(uv[index][0]), float(uv[index][1])) for index in face))
        else:
            triangles.append(tuple(
                (converted[index][0], converted[index][1], converted[index][2])
                for index in face))
    return triangles


def transform_triangles(triangles, location, rotation, scale):
    c, s = math.cos(rotation), math.sin(rotation)
    result = []
    for triangle in triangles:
        points = []
        for point in triangle:
            x, y, z = point[0], point[1], point[2]
            transformed = (scale * (c * x - s * y) + location[0],
                           scale * (s * x + c * y) + location[1],
                           scale * z + location[2])
            points.append(transformed + ((point[3], point[4]) if len(point) > 3 else ()))
        result.append(tuple(points))
    return result


def environment_texture(asset, material_name, assets_root):
    folder = assets_root / "environment" / asset
    names = {
        "island_tree_02": ("island_tree_02_diff_1k.jpg", "island_tree_02_nor_gl_1k.jpg"),
        "island_tree_02_leaves": ("island_tree_02_leaves_diff_1k.jpg", "island_tree_02_leaves_nor_gl_1k.jpg"),
        "island_tree_02_branches": ("island_tree_02_branches_diff_1k.jpg", "island_tree_02_branches_nor_gl_1k.jpg"),
        "boulder_01": ("boulder_01_diff_1k.jpg", "boulder_01_nor_gl_1k.jpg"),
    }
    if material_name not in names:
        return None, None
    albedo, normal = names[material_name]
    return folder / "textures" / albedo, folder / "textures" / normal


def environment_bsdf(color, texture=None):
    if texture is not None and Path(texture).exists():
        return {"type": "diffuse", "reflectance": {
            "type": "bitmap", "filename": str(Path(texture).resolve()),
            "wrap_mode": "repeat", "raw": False}}
    return {"type": "diffuse", "reflectance": {"type": "rgb", "value": list(color)}}


def glb_material_color(material):
    factor = getattr(material, "baseColorFactor", None)
    if factor is None or len(factor) < 3:
        return [0.5, 0.5, 0.5]
    values = [float(v) for v in factor[:3]]
    return [v / 255.0 if max(values) > 1.0 else v for v in values]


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
            tint = definition.get("tint", [1.0, 1.0, 1.0])
            if texture and texture.exists():
                texture = tinted_texture(texture, tint, work, "house_" + name)
                reflectance = {"type": "bitmap", "filename": str(texture),
                               "wrap_mode": "repeat", "raw": False}
            else:
                fallback = [colors.get(name, [0.5, 0.5, 0.5])[index] *
                            float(tint[index]) for index in range(3)]
                reflectance = {"type": "rgb", "value": fallback}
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

    env_enabled = photo.get("environment", "garden") != "none"
    if env_enabled:
        bounds = scene_data["bounds"]
        x0 = bounds["min"][0] * 0.001
        x1 = bounds["max"][0] * 0.001
        y0 = -bounds["max"][2] * 0.001
        y1 = -bounds["min"][2] * 0.001
        garden_on = bool(photo.get("garden", True))
        bed_x0 = max(x0 + 0.5, 0.2)
        bed_x1 = min(x1 - 0.25, 3.8)
        bed_y0 = y0 - 1.45
        bed_y1 = y0 - 0.15
        bed_ok = garden_on and bed_x1 - bed_x0 > 1.0 and bed_y1 - bed_y0 > 0.5

        grass_choice = photo.get("grass", "mixed")
        variant_letters = {"lush": "a", "olive": "b", "dry": "c", "dark": "d"}
        letters = ((variant_letters[grass_choice],) if grass_choice in variant_letters
                   else ("a", "b", "c", "d"))
        grass_variants = {}
        for letter in letters:
            asset = trimesh.load(str(assets_root / "environment" / "grass_patch" /
                                      f"grass_patch_{letter}.glb"), force="scene")
            entries = []
            for geometry in asset.geometry.values():
                material = geometry.visual.material
                entries.append({
                    "triangles": glb_triangles(geometry, False),
                    "bsdf": environment_bsdf(glb_material_color(material))})
            grass_variants[letter] = entries
        merged = {letter: [[] for _ in entries] for letter, entries in grass_variants.items()}
        rng = random.Random(17)
        patch_index = 0
        regions = [
            (x0 - args.grass_margin, x1 + args.grass_margin,
             y0 - args.grass_front, y0 - 0.35),
            (x0 - args.grass_margin, x0 - 0.3, y0 - 0.35, y1 + 3.0),
            (x1 + 0.3, x1 + args.grass_margin, y0 - 0.35, y1 + 3.0),
            (x0 - args.grass_margin, x1 + args.grass_margin,
             y1 + 0.35, y1 + args.grass_back),
        ]
        for x_start, x_end, y_start, y_end in regions:
            count_x = max(1, int(math.ceil((x_end - x_start) / args.grass_spacing)))
            count_y = max(1, int(math.ceil((y_end - y_start) / args.grass_spacing)))
            for ix in range(count_x):
                for iy in range(count_y):
                    x = x_start + (ix + 0.5) * (x_end - x_start) / count_x
                    y = y_start + (iy + 0.5) * (y_end - y_start) / count_y
                    if bed_ok and bed_x0 - 0.3 < x < bed_x1 + 0.3 and bed_y0 - 0.3 < y < bed_y1 + 0.3:
                        continue
                    if x0 - 0.25 < x < x1 + 0.25 and y0 - 0.25 < y < y1 + 0.25:
                        continue
                    letter = letters[patch_index % len(letters)]
                    scale = 1.5 / args.grass_spacing * rng.uniform(0.94, 1.02)
                    rotation = rng.uniform(0.0, math.tau)
                    for index, entry in enumerate(grass_variants[letter]):
                        merged[letter][index].extend(transform_triangles(
                            entry["triangles"], (x, y, ground), rotation, scale))
                    patch_index += 1
        for letter, entries in grass_variants.items():
            for index, entry in enumerate(entries):
                if not merged[letter][index]:
                    continue
                ply_path = work / f"env_grass_{letter}_{index}.ply"
                write_ply(ply_path, merged[letter][index], with_uv=False)
                scene_dict[f"env_grass_{letter}_{index}"] = {
                    "type": "ply", "filename": str(ply_path), "bsdf": entry["bsdf"]}

        tree_limit = int(photo.get("trees", 3))
        if tree_limit > 0:
            tree_asset = trimesh.load(str(assets_root / "environment" / "island_tree_02" /
                                          "island_tree_02.gltf"), force="scene")
            tree_entries = []
            for index, geometry in enumerate(tree_asset.geometry.values()):
                material = geometry.visual.material
                material_name = getattr(material, "name", "") or "island_tree_02"
                texture, _ = environment_texture("island_tree_02", material_name, assets_root)
                bsdf = environment_bsdf(glb_material_color(material), texture)
                ply_path = work / f"env_tree_{index}.ply"
                write_ply(ply_path, glb_triangles(geometry, True), with_uv=True)
                tree_entries.append((ply_path, bsdf))
            tree_specs = [
                (x0 - 4.5, y1 + 0.6, 2.0, 1.7),
                (x1 + 2.8, y1 + 2.6, 2.35, 0.4),
                (x1 + 0.4, y1 + 5.5, 2.55, 2.6),
                (x0 - 1.0, y1 + 4.0, 2.15, 0.9),
                (x1 + 4.2, y1 + 1.2, 2.0, 2.0)]
            for instance, (x, y, scale, rotation) in enumerate(tree_specs[:tree_limit]):
                for index, (ply_path, bsdf) in enumerate(tree_entries):
                    scene_dict[f"env_tree_{instance}_{index}"] = {
                        "type": "ply", "filename": str(ply_path), "bsdf": bsdf,
                        "to_world": (mi.ScalarTransform4f.translate([x, y, ground]) @
                                     mi.ScalarTransform4f.rotate(axis=[0, 0, 1],
                                                                  angle=math.degrees(rotation)) @
                                     mi.ScalarTransform4f.scale(scale))}

        if garden_on:
            soil = assets_root / "environment" / "brown_mud" / "albedo.jpg"
            bed_ply = work / "env_garden_bed.ply"
            vertices = []
            for x, y in ((bed_x0, bed_y0), (bed_x1, bed_y0), (bed_x1, bed_y1), (bed_x0, bed_y1)):
                vertices.append((x, y, ground + 0.04, x * 0.55, y * 0.55))
            write_ply(bed_ply, [(vertices[0], vertices[1], vertices[2]),
                                (vertices[0], vertices[2], vertices[3])], with_uv=True)
            scene_dict["env_garden_bed"] = {
                "type": "ply", "filename": str(bed_ply),
                "bsdf": environment_bsdf((0.25, 0.18, 0.12), soil)}
            boulder = trimesh.load(str(assets_root / "environment" / "boulder_01" /
                                       "boulder_01.gltf"), force="scene")
            boulder_entries = []
            for index, geometry in enumerate(boulder.geometry.values()):
                texture, _ = environment_texture("boulder_01", "boulder_01", assets_root)
                bsdf = environment_bsdf(glb_material_color(geometry.visual.material), texture)
                ply_path = work / f"env_boulder_{index}.ply"
                write_ply(ply_path, glb_triangles(geometry, True), with_uv=True)
                boulder_entries.append((ply_path, bsdf))
            for instance, (x, y, scale) in enumerate([
                    (bed_x0 + 0.55, bed_y0 + 0.45, 0.30),
                    (bed_x1 - 0.45, bed_y0 + 0.85, 0.24)]):
                for index, (ply_path, bsdf) in enumerate(boulder_entries):
                    scene_dict[f"env_boulder_{instance}_{index}"] = {
                        "type": "ply", "filename": str(ply_path), "bsdf": bsdf,
                        "to_world": (mi.ScalarTransform4f.translate([x, y, ground + 0.05]) @
                                     mi.ScalarTransform4f.scale(scale))}

        if photo.get("fence", True):
            fence_ply = work / "env_fence.ply"
            fence = []
            fence.extend(fence_triangles((x1 + 3.4, y0 - 2.2), (x1 + 3.4, y1 + 1.2), ground, False))
            fence.extend(fence_triangles((x0 - 2.0, y1 + 2.2), (x1 + 3.4, y1 + 2.2), ground, True))
            write_ply(fence_ply, fence, with_uv=False)
            scene_dict["env_fence"] = {
                "type": "ply", "filename": str(fence_ply),
                "bsdf": environment_bsdf((0.95, 0.93, 0.90))}

    sky = photo.get("sky", "partly_cloudy")
    hdri_name = ("kloofendal_43d_clear_puresky_4k.hdr"
                 if sky == "clear"
                 else "kloofendal_48d_partly_cloudy_puresky_4k.hdr")
    scene_dict["env"] = {
        "type": "envmap", "filename": str((assets_root / "hdri" / hdri_name).resolve()),
        "scale": 1.0}
    scene_dict["sun"] = {
        "type": "directional", "direction": [0.45, -0.60, -0.68],
        "irradiance": {"type": "rgb", "value": [2.5, 2.2, 1.8]}}

    if args.export_xml:
        def clone_scene(value):
            if isinstance(value, dict):
                return {key: clone_scene(inner) for key, inner in value.items()}
            if isinstance(value, list):
                return [clone_scene(inner) for inner in value]
            return value

        export_scene = clone_scene(scene_dict)
        object_ids = {}
        next_id = 0

        def assign_object_ids(node, depth=0):
            nonlocal next_id
            if isinstance(node, dict):
                if depth > 0 and "type" in node and node.get("type") not in ("rgb", "spectrum", "srgb"):
                    key = id(node)
                    if key not in object_ids:
                        object_ids[key] = f"node_{next_id}"
                        next_id += 1
                    node.setdefault("id", object_ids[key])
                for child in node.values():
                    assign_object_ids(child, depth + 1)
            elif isinstance(node, (list, tuple)):
                for child in node:
                    assign_object_ids(child, depth + 1)

        for top_level in export_scene.values():
            assign_object_ids(top_level, 1)
        config = mi.parser.ParserConfig("scalar_rgb")
        state = mi.parser.parse_dict(config, export_scene)
        mi.parser.transform_all(config, state)
        mi.parser.write_file(state, args.export_xml)
        print(f"Mitsuba XML: {args.export_xml}")
        return

    scene = mi.load_dict(scene_dict)
    image = mi.render(scene, spp=args.samples)
    mi.util.write_bitmap(str(output), image)
    print(f"Mitsuba render: {output}")


if __name__ == "__main__":
    main()

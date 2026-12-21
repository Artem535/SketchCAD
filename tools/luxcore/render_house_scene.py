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
import random
import re
import sys
import time
from pathlib import Path

import numpy as np
import pyluxcore
import trimesh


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


def append_box_triangles(triangles, center, size):
    cx, cy, cz = center
    hx, hy, hz = size[0] / 2.0, size[1] / 2.0, size[2] / 2.0
    corners = [(cx - hx, cy - hy, cz - hz), (cx + hx, cy - hy, cz - hz),
               (cx + hx, cy + hy, cz - hz), (cx - hx, cy + hy, cz - hz),
               (cx - hx, cy - hy, cz + hz), (cx + hx, cy - hy, cz + hz),
               (cx + hx, cy + hy, cz + hz), (cx - hx, cy + hy, cz + hz)]
    faces = [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4),
             (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]
    for a, b, c, d in faces:
        triangles.append((corners[a], corners[b], corners[c]))
        triangles.append((corners[a], corners[c], corners[d]))


def fence_triangles(start, end, ground, along_x):
    triangles = []
    if along_x:
        cx = (start[0] + end[0]) / 2.0
        length = abs(end[0] - start[0])
        for offset in (0.35, 0.78):
            append_box_triangles(triangles, (cx, start[1], ground + offset),
                                 (length, 0.035, 0.075))
        count = max(2, int(length / 0.14) + 1)
        for index in range(count):
            x = min(start[0], end[0]) + 0.3 + index * (length - 0.6) / max(1, count - 1)
            append_box_triangles(triangles, (x, start[1], ground + 0.58),
                                 (0.07, 0.025, 0.95))
        posts = max(2, int(length / 2.0) + 1)
        for index in range(posts):
            x = min(start[0], end[0]) + index * length / max(1, posts - 1)
            append_box_triangles(triangles, (x, start[1], ground + 0.62),
                                 (0.10, 0.10, 1.18))
    else:
        cy = (start[1] + end[1]) / 2.0
        length = abs(end[1] - start[1])
        for offset in (0.35, 0.78):
            append_box_triangles(triangles, (start[0], cy, ground + offset),
                                 (0.035, length, 0.075))
        count = max(2, int(length / 0.14) + 1)
        for index in range(count):
            y = min(start[1], end[1]) + 0.3 + index * (length - 0.6) / max(1, count - 1)
            append_box_triangles(triangles, (start[0], y, ground + 0.58),
                                 (0.025, 0.07, 0.95))
        posts = max(2, int(length / 2.0) + 1)
        for index in range(posts):
            y = min(start[1], end[1]) + index * length / max(1, posts - 1)
            append_box_triangles(triangles, (start[0], y, ground + 0.62),
                                 (0.10, 0.10, 1.18))
    return triangles


def glb_geometry_ply(geometry, path, with_uv):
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
    write_ply(path, triangles, with_uv=with_uv)


def transform_4x4(scale, rotation_z, location):
    c = math.cos(rotation_z)
    s = math.sin(rotation_z)
    return [scale * c, -scale * s, 0.0, 0.0,
            scale * s, scale * c, 0.0, 0.0,
            0.0, 0.0, scale, 0.0,
            location[0], location[1], location[2], 1.0]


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
    photo = scene_data.get("photo") or {}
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

    # Ground and optional environment. This mirrors the Blender environment
    # kit using the same CC0 GLBs (via trimesh) and simple procedural fence.
    ground = scene_data["ground_y"] * 0.001
    env_enabled = photo.get("environment", "garden") != "none"
    material_lines = []
    added_materials = set()

    def add_env_material(name, color, texture=None, normal=None, uv_scale=1.0):
        if name in added_materials:
            return name
        added_materials.add(name)
        material_lines.append(f"scene.materials.{name}.type = matte")
        if texture is not None and Path(texture).exists():
            material_lines.append(f"scene.textures.tex_{name}.type = imagemap")
            material_lines.append(f"scene.textures.tex_{name}.file = {Path(texture).resolve()}")
            material_lines.append(f"scene.textures.tex_{name}.gamma = 2.2")
            material_lines.append(f"scene.textures.tex_{name}.mapping.uvscale = {uv_scale} {uv_scale}")
            material_lines.append(f"scene.materials.{name}.kd = tex_{name}")
        else:
            material_lines.append(
                f"scene.materials.{name}.kd = {color[0]:.6f} {color[1]:.6f} {color[2]:.6f}")
        if normal is not None and Path(normal).exists():
            material_lines.append(f"scene.textures.tex_{name}_normal.type = imagemap")
            material_lines.append(f"scene.textures.tex_{name}_normal.file = {Path(normal).resolve()}")
            material_lines.append(f"scene.textures.tex_{name}_normal.gamma = 1.0")
            material_lines.append(f"scene.textures.tex_{name}_normal.mapping.uvscale = {uv_scale} {uv_scale}")
            material_lines.append(f"scene.materials.{name}.normaltex = tex_{name}_normal")
        return name

    def add_mesh(name, triangles, material, with_uv=False):
        ply_path = work / f"env_{name}.ply"
        write_ply(ply_path, triangles, with_uv=with_uv)
        lines.append(f"scene.shapes.env_{name}.type = mesh")
        lines.append(f"scene.shapes.env_{name}.ply = {ply_path}")
        lines.append(f"scene.objects.env_{name}.shape = env_{name}")
        lines.append(f"scene.objects.env_{name}.material = {material}")

    def add_instance(name, shape, material, location, rotation=0.0, scale=1.0):
        lines.append(f"scene.objects.env_{name}.shape = {shape}")
        lines.append(f"scene.objects.env_{name}.material = {material}")
        values = transform_4x4(scale, rotation, location)
        lines.append("scene.objects.env_%s.transformation = %s" %
                     (name, " ".join(f"{value:.6f}" for value in values)))

    def glb_entries(asset_name, path, use_texture):
        scene = trimesh.load(str(path), force="scene")
        entries = []
        for index, geometry in enumerate(scene.geometry.values()):
            material = geometry.visual.material
            material_name = getattr(material, "name", "") or f"{asset_name}_{index}"
            factor = getattr(material, "baseColorFactor", None)
            color = (0.5, 0.5, 0.5)
            if factor is not None and len(factor) >= 3:
                values = [float(v) for v in factor[:3]]
                color = tuple(v / 255.0 if max(values) > 1.0 else v for v in values)
            texture, normal = (None, None)
            if use_texture:
                texture, normal = environment_texture(asset_name, material_name, assets_root)
            material_id = "mat_env_" + safe_name(asset_name + "_" + material_name)
            add_env_material(material_id, color, texture, normal, 1.0)
            shape = "shape_env_" + safe_name(asset_name + "_" + str(index))
            ply_path = work / f"{shape}.ply"
            glb_geometry_ply(geometry, ply_path, with_uv=use_texture)
            lines.append(f"scene.shapes.{shape}.type = mesh")
            lines.append(f"scene.shapes.{shape}.ply = {ply_path}")
            entries.append((shape, material_id))
        return entries

    ground_ply = work / "ground.ply"
    if env_enabled:
        lawn = assets_root / "environment" / "lawn"
        ground_material = add_env_material(
            "mat_env_ground", (0.2, 0.32, 0.10), lawn / "albedo.jpg",
            lawn / "normal.jpg", 1.0)
        ground_vertices = [
            ((-30.0, -30.0, ground, -30.0 * 0.18, -30.0 * 0.18),
             (30.0, -30.0, ground, 30.0 * 0.18, -30.0 * 0.18),
             (30.0, 30.0, ground, 30.0 * 0.18, 30.0 * 0.18)),
            ((-30.0, -30.0, ground, -30.0 * 0.18, -30.0 * 0.18),
             (30.0, 30.0, ground, 30.0 * 0.18, 30.0 * 0.18),
             (-30.0, 30.0, ground, -30.0 * 0.18, 30.0 * 0.18))]
        add_mesh("ground", ground_vertices, ground_material, with_uv=True)
    else:
        write_ply(ground_ply, [(((-30.0, -30.0, ground), (30.0, -30.0, ground), (30.0, 30.0, ground))),
                               (((-30.0, -30.0, ground), (30.0, 30.0, ground), (-30.0, 30.0, ground)))])
        lines.append("scene.materials.mat_ground.type = matte")
        lines.append("scene.materials.mat_ground.kd = 0.20 0.32 0.10")
        lines.append("scene.shapes.mesh_ground.type = mesh")
        lines.append(f"scene.shapes.mesh_ground.ply = {ground_ply}")
        lines.append("scene.objects.ground.shape = mesh_ground")
        lines.append("scene.objects.ground.material = mat_ground")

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

        # Own 3D grass patches, four variants from the Blender environment kit.
        grass_choice = photo.get("grass", "mixed")
        variant_letters = {"lush": "a", "olive": "b", "dry": "c", "dark": "d"}
        letters = (variant_letters[grass_choice],) if grass_choice in variant_letters else ("a", "b", "c", "d")
        grass_entries = {}
        for letter in letters:
            grass_entries[letter] = glb_entries(
                "grass_patch_" + letter,
                assets_root / "environment" / "grass_patch" / f"grass_patch_{letter}.glb",
                False)
        rng = random.Random(17)
        regions = [
            (x0 - 4.2, x1 + 4.2, y0 - 10.0, y0 - 0.35),
            (x0 - 4.2, x0 - 0.3, y0 - 0.35, y1 + 1.0),
            (x1 + 0.3, x1 + 4.2, y0 - 0.35, y1 + 1.0),
        ]
        patch_index = 0
        for x_start, x_end, y_start, y_end in regions:
            count_x = max(1, int(math.ceil((x_end - x_start) / 1.3)))
            count_y = max(1, int(math.ceil((y_end - y_start) / 1.3)))
            for ix in range(count_x):
                for iy in range(count_y):
                    x = x_start + (ix + 0.5) * (x_end - x_start) / count_x
                    y = y_start + (iy + 0.5) * (y_end - y_start) / count_y
                    if bed_ok and bed_x0 - 0.3 < x < bed_x1 + 0.3 and bed_y0 - 0.3 < y < bed_y1 + 0.3:
                        continue
                    if x0 - 0.25 < x < x1 + 0.25 and y0 - 0.25 < y < y1 + 0.25:
                        continue
                    entries = grass_entries[letters[patch_index % len(letters)]]
                    scale = 1.5 / 1.3 * rng.uniform(0.94, 1.02)
                    rotation = rng.uniform(0.0, math.tau)
                    for geometry_index, (shape, material) in enumerate(entries):
                        add_instance(f"grass_{patch_index}_{geometry_index}", shape,
                                     material, (x, y, ground), rotation, scale)
                    patch_index += 1

        tree_limit = int(photo.get("trees", 3))
        if tree_limit > 0:
            tree_entries = glb_entries(
                "island_tree_02",
                assets_root / "environment" / "island_tree_02" / "island_tree_02.gltf",
                True)
            tree_specs = [
                (x0 - 4.5, y1 + 0.6, 2.0, 1.7),
                (x1 + 2.8, y1 + 2.6, 2.35, 0.4),
                (x1 + 0.4, y1 + 5.5, 2.55, 2.6),
                (x0 - 1.0, y1 + 4.0, 2.15, 0.9),
                (x1 + 4.2, y1 + 1.2, 2.0, 2.0)]
            for instance, (x, y, scale, rotation) in enumerate(tree_specs[:tree_limit]):
                for geometry_index, (shape, material) in enumerate(tree_entries):
                    add_instance(f"tree_{instance}_{geometry_index}", shape, material,
                                 (x, y, ground), rotation, scale)

        if garden_on:
            soil = assets_root / "environment" / "brown_mud"
            soil_mat = add_env_material("mat_env_soil", (0.25, 0.18, 0.12),
                                        soil / "albedo.jpg", soil / "normal.jpg", 1.0)
            vertices = []
            for x, y in [(bed_x0, bed_y0), (bed_x1, bed_y0), (bed_x1, bed_y1), (bed_x0, bed_y1)]:
                vertices.append((x, y, ground + 0.04, x * 0.55, y * 0.55))
            add_mesh("garden_bed", [(vertices[0], vertices[1], vertices[2]),
                                   (vertices[0], vertices[2], vertices[3])], soil_mat, True)
            boulder_entries = glb_entries(
                "boulder_01",
                assets_root / "environment" / "boulder_01" / "boulder_01.gltf",
                True)
            for instance, (x, y, scale) in enumerate([
                    (bed_x0 + 0.55, bed_y0 + 0.45, 0.30),
                    (bed_x1 - 0.45, bed_y0 + 0.85, 0.24)]):
                for geometry_index, (shape, material) in enumerate(boulder_entries):
                    add_instance(f"boulder_{instance}_{geometry_index}", shape, material,
                                 (x, y, ground + 0.05), 0.0, scale)

        if photo.get("fence", True):
            fence_mat = add_env_material("mat_env_fence", (0.95, 0.93, 0.90))
            triangles = []
            triangles.extend(fence_triangles((x1 + 3.4, y0 - 2.2), (x1 + 3.4, y1 + 1.2), ground, False))
            triangles.extend(fence_triangles((x0 - 2.0, y1 + 2.2), (x1 + 3.4, y1 + 2.2), ground, True))
            add_mesh("fence", triangles, fence_mat)

    lines.extend(material_lines)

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

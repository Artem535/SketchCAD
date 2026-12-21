#!/usr/bin/env python3
"""Render a SketchCAD house scene JSON with Blender/Cycles.

This is the experimental second renderer for the house plugin. It consumes the
neutral `sketchcad-house-scene-v1` export (millimetres, Y-up) and produces a
PNG. It does not import SketchCAD code and is invoked as an external process.

Usage:
  blender --background --factory-startup --python render_house_scene.py -- \
    --scene scene.json --output out.png --hdri sky.hdr
"""

import argparse
import json
import math
import os
import random
import sys
from pathlib import Path

import bpy
from mathutils import Vector


def parse_args():
    argv = sys.argv
    if "--" in argv:
        argv = argv[argv.index("--") + 1:]
    else:
        argv = []
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scene", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--hdri", required=True)
    parser.add_argument("--width", type=int, default=1280)
    parser.add_argument("--height", type=int, default=720)
    parser.add_argument("--samples", type=int, default=64)
    parser.add_argument("--exposure", type=float, default=-0.25)
    parser.add_argument("--world-strength", type=float, default=0.6)
    parser.add_argument("--sun-energy", type=float, default=2.6)
    parser.add_argument("--samples-denoise", action="store_true", default=True)
    parser.add_argument("--fill-energy", type=float, default=600.0)
    parser.add_argument(
        "--assets-root",
        default=str(Path(__file__).resolve().parents[2] / "assets"))
    parser.add_argument("--environment", choices=("garden", "none"),
                        default="garden")
    parser.add_argument("--environment-root", default="")
    parser.add_argument("--report", default="")
    parser.add_argument("--hdri-rotation", type=float, default=0.0)
    return parser.parse_args(argv)


def srgb_to_linear(value):
    value = max(0.0, min(1.0, value / 255.0))
    if value <= 0.04045:
        return value / 12.92
    return ((value + 0.055) / 1.055) ** 2.4


def hex_to_linear(color):
    return (
        srgb_to_linear((color >> 16) & 0xFF),
        srgb_to_linear((color >> 8) & 0xFF),
        srgb_to_linear(color & 0xFF),
        1.0,
    )


def scale_color(color, factor):
    return (
        max(0.0, min(1.0, color[0] * factor)),
        max(0.0, min(1.0, color[1] * factor)),
        max(0.0, min(1.0, color[2] * factor)),
        1.0,
    )


def set_input(node, names, value):
    if isinstance(names, str):
        names = [names]
    for name in names:
        socket = node.inputs.get(name)
        if socket is not None:
            socket.default_value = value
            return True
    return False


def add_bump(nodes, links, bsdf, height_socket, strength=0.18, distance=0.02):
    bump = nodes.new("ShaderNodeBump")
    set_input(bump, "Strength", strength)
    set_input(bump, "Distance", distance)
    if height_socket is not None:
        links.new(height_socket, bump.inputs["Height"])
    links.new(bump.outputs["Normal"], bsdf.inputs["Normal"])


def add_noise(nodes, links, vector_socket, scale, detail=5.0, roughness=0.55):
    noise = nodes.new("ShaderNodeTexNoise")
    set_input(noise, "Scale", scale)
    set_input(noise, "Detail", detail)
    set_input(noise, "Roughness", roughness)
    if vector_socket is not None:
        links.new(vector_socket, noise.inputs["Vector"])
    return noise


def add_ramp(nodes, links, fac_socket, low, high):
    ramp = nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.interpolation = "EASE"
    ramp.color_ramp.elements[0].position = 0.25
    ramp.color_ramp.elements[0].color = low
    ramp.color_ramp.elements[1].position = 0.8
    ramp.color_ramp.elements[1].color = high
    if fac_socket is not None:
        links.new(fac_socket, ramp.inputs["Fac"])
    return ramp


def coordinate_scale(nodes, links, scale):
    coord = nodes.new("ShaderNodeTexCoord")
    mapping = nodes.new("ShaderNodeMapping")
    mapping.inputs["Scale"].default_value = (scale, scale, scale)
    links.new(coord.outputs["Object"], mapping.inputs["Vector"])
    return mapping.outputs["Vector"]


def material_principled(name, color, roughness, metallic=0.0):
    material = bpy.data.materials.new(name=name)
    material.use_nodes = True
    nodes = material.node_tree.nodes
    links = material.node_tree.links
    bsdf = nodes.get("Principled BSDF")
    if bsdf is None:
        bsdf = nodes.new("ShaderNodeBsdfPrincipled")
        output = nodes.get("Material Output")
        if output is None:
            output = nodes.new("ShaderNodeOutputMaterial")
        links.new(bsdf.outputs["BSDF"], output.inputs["Surface"])
    set_input(bsdf, "Base Color", hex_to_linear(color))
    set_input(bsdf, "Roughness", roughness)
    set_input(bsdf, "Metallic", metallic)
    return material, nodes, links, bsdf


def add_plaster(material, nodes, links, bsdf, color):
    base = hex_to_linear(color)
    vector = coordinate_scale(nodes, links, 0.35)
    noise = add_noise(nodes, links, vector, scale=4.0, detail=5.0)
    ramp = add_ramp(nodes, links, noise.outputs["Fac"],
                    scale_color(base, 0.78), scale_color(base, 1.05))
    links.new(ramp.outputs["Color"], bsdf.inputs["Base Color"])
    add_bump(nodes, links, bsdf, noise.outputs["Fac"], strength=0.22,
             distance=0.015)


def add_wood(material, nodes, links, bsdf, color, factor=1.0):
    base = scale_color(hex_to_linear(color), factor)
    vector = coordinate_scale(nodes, links, 0.4)
    wave = nodes.new("ShaderNodeTexWave")
    wave.wave_type = "BANDS"
    wave.bands_direction = "Z"
    set_input(wave, "Scale", 12.0)
    set_input(wave, "Distortion", 3.0)
    set_input(wave, "Detail", 3.0)
    set_input(wave, "Detail Scale", 2.0)
    links.new(vector, wave.inputs["Vector"])
    ramp = add_ramp(nodes, links, wave.outputs["Fac"],
                    scale_color(base, 0.62), scale_color(base, 1.08))
    links.new(ramp.outputs["Color"], bsdf.inputs["Base Color"])
    add_bump(nodes, links, bsdf, wave.outputs["Fac"], strength=0.25,
             distance=0.012)


def add_roof(material, nodes, links, bsdf, color):
    base = hex_to_linear(color)
    vector = coordinate_scale(nodes, links, 0.45)
    noise = add_noise(nodes, links, vector, scale=8.0, detail=4.0)
    wave = nodes.new("ShaderNodeTexWave")
    wave.wave_type = "BANDS"
    wave.bands_direction = "Z"
    set_input(wave, "Scale", 18.0)
    set_input(wave, "Distortion", 2.0)
    set_input(wave, "Detail", 2.0)
    links.new(vector, wave.inputs["Vector"])
    mix = nodes.new("ShaderNodeMixRGB")
    mix.blend_type = "MULTIPLY"
    mix.inputs["Fac"].default_value = 0.45
    links.new(noise.outputs["Color"], mix.inputs["Color1"])
    links.new(wave.outputs["Color"], mix.inputs["Color2"])
    ramp = add_ramp(nodes, links, mix.outputs["Color"],
                    scale_color(base, 0.55), scale_color(base, 1.25))
    links.new(ramp.outputs["Color"], bsdf.inputs["Base Color"])
    add_bump(nodes, links, bsdf, mix.outputs["Color"], strength=0.35,
             distance=0.02)


def add_stone(material, nodes, links, bsdf, color):
    base = hex_to_linear(color)
    vector = coordinate_scale(nodes, links, 0.35)
    voronoi = nodes.new("ShaderNodeTexVoronoi")
    voronoi.feature = "F1"
    set_input(voronoi, "Scale", 5.0)
    links.new(vector, voronoi.inputs["Vector"])
    noise = add_noise(nodes, links, vector, scale=7.0, detail=5.0)
    ramp = add_ramp(nodes, links, noise.outputs["Fac"],
                    scale_color(base, 0.55), scale_color(base, 1.12))
    links.new(ramp.outputs["Color"], bsdf.inputs["Base Color"])
    add_bump(nodes, links, bsdf, voronoi.outputs["Distance"], strength=0.45,
             distance=0.03)


def add_slab(material, nodes, links, bsdf, color):
    base = hex_to_linear(color)
    vector = coordinate_scale(nodes, links, 0.45)
    noise = add_noise(nodes, links, vector, scale=6.0, detail=4.0)
    ramp = add_ramp(nodes, links, noise.outputs["Fac"],
                    scale_color(base, 0.78), scale_color(base, 1.08))
    links.new(ramp.outputs["Color"], bsdf.inputs["Base Color"])
    add_bump(nodes, links, bsdf, noise.outputs["Fac"], strength=0.22,
             distance=0.015)


def add_trim(material, nodes, links, bsdf, color):
    # White painted fascia/gutters: keep them smooth, like the Filament PBR.
    base = hex_to_linear(color)
    vector = coordinate_scale(nodes, links, 0.6)
    noise = add_noise(nodes, links, vector, scale=10.0, detail=3.0)
    ramp = add_ramp(nodes, links, noise.outputs["Fac"],
                    scale_color(base, 0.93), scale_color(base, 1.02))
    links.new(ramp.outputs["Color"], bsdf.inputs["Base Color"])
    add_bump(nodes, links, bsdf, noise.outputs["Fac"], strength=0.08,
             distance=0.01)


def hex_string_to_linear(value):
    return hex_to_linear(int(value.lstrip("#"), 16))


def make_environment_material(name, color_int, map_dir, uv_scale, roughness,
                                metallic=0.0):
    """PBR material for the ground/garden using object coordinates."""
    map_dir = Path(map_dir)
    albedo_path = map_dir / "albedo.jpg"
    if not albedo_path.exists():
        return None
    material, nodes, links, bsdf = material_principled(
        name, color_int, roughness, metallic)
    vector = coordinate_scale(nodes, links, uv_scale)

    def image_node(path, colorspace):
        if not path.exists():
            return None
        image = bpy.data.images.load(str(path), check_existing=True)
        try:
            image.colorspace_settings.name = colorspace
        except Exception:
            pass
        node = nodes.new("ShaderNodeTexImage")
        node.image = image
        node.extension = "REPEAT"
        links.new(vector, node.inputs["Vector"])
        return node

    albedo = image_node(albedo_path, "sRGB")
    if albedo is None:
        return None
    links.new(albedo.outputs["Color"], bsdf.inputs["Base Color"])
    normal = image_node(map_dir / "normal.jpg", "Non-Color")
    if normal is not None:
        normal_map = nodes.new("ShaderNodeNormalMap")
        links.new(normal.outputs["Color"], normal_map.inputs["Color"])
        links.new(normal_map.outputs["Normal"], bsdf.inputs["Normal"])
    rough = image_node(map_dir / "roughness.jpg", "Non-Color")
    if rough is not None:
        links.new(rough.outputs["Color"], bsdf.inputs["Roughness"])
    return material


def make_pbr_material(definition, assets_root):
    """Build a Principled material from the scene's material definition.

    Returns None when a texture referenced by the definition is missing, so
    the caller keeps the procedural fallback and the render still succeeds.
    """
    material_id = definition["id"]
    color = hex_string_to_linear(definition["base_color"])
    roughness = float(definition.get("roughness_value", 0.7))
    metallic = float(definition.get("metallic", 0.0))
    material, nodes, links, bsdf = material_principled(
        "pbr_" + material_id, int(definition["base_color"].lstrip("#"), 16),
        roughness, metallic)
    set_input(bsdf, "Base Color", color)
    albedo_rel = definition.get("albedo", "")
    if not albedo_rel:
        return material
    root = Path(assets_root)
    albedo_path = root / albedo_rel
    if not albedo_path.exists():
        print("WARNING: missing material map", albedo_path)
        return None
    coord = nodes.new("ShaderNodeTexCoord")
    mapping = nodes.new("ShaderNodeMapping")
    scale = float(definition.get("uv_scale", 0.5))
    mapping.inputs["Scale"].default_value = (scale, scale, 1.0)
    links.new(coord.outputs["UV"], mapping.inputs["Vector"])

    def texture(relative, colorspace):
        path = root / relative
        if not relative or not path.exists():
            return None
        image = bpy.data.images.load(str(path), check_existing=True)
        try:
            image.colorspace_settings.name = colorspace
        except Exception:
            pass
        node = nodes.new("ShaderNodeTexImage")
        node.image = image
        node.extension = "REPEAT"
        links.new(mapping.outputs["Vector"], node.inputs["Vector"])
        return node

    albedo = texture(albedo_rel, "sRGB")
    if albedo is None:
        return None
    tint = definition.get("tint", [1.0, 1.0, 1.0])
    if abs(tint[0] - 1.0) > 0.01 or abs(tint[1] - 1.0) > 0.01 or abs(tint[2] - 1.0) > 0.01:
        mix = nodes.new("ShaderNodeMixRGB")
        mix.blend_type = "MULTIPLY"
        mix.inputs["Fac"].default_value = 1.0
        links.new(albedo.outputs["Color"], mix.inputs["Color1"])
        mix.inputs["Color2"].default_value = (tint[0], tint[1], tint[2], 1.0)
        links.new(mix.outputs["Color"], bsdf.inputs["Base Color"])
    else:
        links.new(albedo.outputs["Color"], bsdf.inputs["Base Color"])
    normal_node = texture(definition.get("normal", ""), "Non-Color")
    if normal_node is not None:
        normal_map = nodes.new("ShaderNodeNormalMap")
        set_input(normal_map, "Strength", 1.0)
        links.new(normal_node.outputs["Color"], normal_map.inputs["Color"])
        links.new(normal_map.outputs["Normal"], bsdf.inputs["Normal"])
    rough_node = texture(definition.get("roughness_map", ""), "Non-Color")
    if rough_node is not None:
        links.new(rough_node.outputs["Color"], bsdf.inputs["Roughness"])
    return material


def apply_material_assignments(materials, scene_data, assets_root):
    definitions = {
        item.get("id"): item for item in scene_data.get("materials", [])
        if item.get("id")
    }
    for kind, material_id in enumerate(scene_data.get("kind_materials", [])):
        if not material_id or material_id not in definitions:
            continue
        material = make_pbr_material(definitions[material_id], assets_root)
        if material is not None:
            materials[kind] = material


def make_materials(scene_data, assets_root):
    materials = {}
    colors = scene_data["kind_colors"]
    names = scene_data["kind_names"]
    wall_finish = scene_data.get("wall_finish", 1)
    for kind, name in enumerate(names):
        color = colors[kind]
        if kind == 0:
            material, nodes, links, bsdf = material_principled(
                "wall_" + name, color, 0.86)
            if wall_finish in (1, 6, 2, 3, 5, 4):
                # The spike's example is plaster; other finishes use the same
                # procedural family until the material library lands.
                add_plaster(material, nodes, links, bsdf, color)
            materials[kind] = material
        elif kind in (1, 2, 3):
            material, nodes, links, bsdf = material_principled(
                name, color, 0.7)
            add_wood(material, nodes, links, bsdf, color)
            materials[kind] = material
        elif kind == 9:
            material, nodes, links, bsdf = material_principled(
                "roof", color, 0.6)
            add_roof(material, nodes, links, bsdf, color)
            materials[kind] = material
        elif kind == 10:
            material, nodes, links, bsdf = material_principled(
                "slab", color, 0.75)
            add_slab(material, nodes, links, bsdf, color)
            materials[kind] = material
        elif kind == 13:
            material, nodes, links, bsdf = material_principled(
                "glass", color, 0.05, 0.9)
            materials[kind] = material
        elif kind == 14:
            material, nodes, links, bsdf = material_principled(
                "door_wood", color, 0.55)
            add_wood(material, nodes, links, bsdf, color)
            materials[kind] = material
        elif kind == 15:
            material, nodes, links, bsdf = material_principled(
                "stone", color, 0.8)
            add_stone(material, nodes, links, bsdf, color)
            materials[kind] = material
        elif kind == 16:
            material, nodes, links, bsdf = material_principled(
                "trim", color, 0.42)
            add_trim(material, nodes, links, bsdf, color)
            materials[kind] = material
        else:
            material, nodes, links, bsdf = material_principled(
                name, color, 0.55, 0.0)
            materials[kind] = material
    soffit, soffit_nodes, soffit_links, soffit_bsdf = material_principled(
        "roof_soffit", colors[16], 0.55)
    add_trim(soffit, soffit_nodes, soffit_links, soffit_bsdf, colors[16])
    materials[18] = soffit
    door, door_nodes, door_links, door_bsdf = material_principled(
        "door_dark", colors[3], 0.45)
    add_wood(door, door_nodes, door_links, door_bsdf, colors[3], factor=0.35)
    materials[19] = door
    apply_material_assignments(materials, scene_data, assets_root)
    return materials


def box_vertices(box):
    xa, xb = box["x0"] * 0.001, box["x1"] * 0.001
    ya, yb = -box["z1"] * 0.001, -box["z0"] * 0.001
    za, zb = box["y0"] * 0.001, box["y1"] * 0.001
    return [
        (xa, ya, za), (xb, ya, za), (xb, yb, za), (xa, yb, za),
        (xa, ya, zb), (xb, ya, zb), (xb, yb, zb), (xa, yb, zb),
    ]


BOX_FACES = (
    (0, 3, 2, 1), (4, 5, 6, 7),
    (0, 1, 5, 4), (1, 2, 6, 5),
    (2, 3, 7, 6), (3, 0, 4, 7),
)


def create_geometry(scene_data, collection):
    groups = {}
    for box in scene_data.get("boxes", []):
        vertices = box_vertices(box)
        group = groups.setdefault(box["kind"], {"verts": [], "faces": []})
        base = len(group["verts"])
        group["verts"].extend(vertices)
        for face in BOX_FACES:
            group["faces"].append(tuple(base + index for index in face))
    for triangle in scene_data.get("triangles", []):
        converted = [
            (vertex[0] * 0.001, -vertex[2] * 0.001, vertex[1] * 0.001)
            for vertex in triangle["v"]
        ]
        kind = triangle["kind"]
        if kind == 9:
            a = Vector(converted[0])
            b = Vector(converted[1])
            c = Vector(converted[2])
            normal = (b - a).cross(c - a)
            if normal.length > 0.0:
                normal.normalize()
            centroid = (a + b + c) / 3.0
            if normal.z < -0.25:
                kind = 18
            elif (abs(normal.x) > 0.7 and centroid.z < 2.3
                  and centroid.x > -1.0):
                # entry_door currently shares kRoof with the roof; keep the
                # spike's door vertical and dark instead of shingled.
                kind = 19
        group = groups.setdefault(kind, {"verts": [], "faces": []})
        base = len(group["verts"])
        group["verts"].extend(converted)
        group["faces"].append((base, base + 1, base + 2))
    return groups


def add_uvs(mesh):
    uv_layer = mesh.uv_layers.new(name="UVMap")
    for polygon in mesh.polygons:
        normal = polygon.normal
        for loop_index in polygon.loop_indices:
            co = mesh.vertices[mesh.loops[loop_index].vertex_index].co
            if abs(normal.z) >= abs(normal.x) and abs(normal.z) >= abs(normal.y):
                u, v = co.x, co.y
            elif abs(normal.x) >= abs(normal.y):
                u, v = co.y, co.z
            else:
                u, v = co.x, co.z
            uv_layer.data[loop_index].uv = (u, v)


def build_objects(scene_data, collection, materials):
    groups = create_geometry(scene_data, collection)
    names = scene_data["kind_names"]
    for kind, group in groups.items():
        if not group["verts"]:
            continue
        kind_name = (names[kind] if kind < len(names)
                     else ("roof_soffit" if kind == 18 else "door_dark"))
        mesh = bpy.data.meshes.new("house_kind_%02d_%s" % (kind, kind_name))
        mesh.from_pydata(group["verts"], [], group["faces"])
        mesh.validate(verbose=False)
        mesh.update()
        add_uvs(mesh)
        obj = bpy.data.objects.new(mesh.name, mesh)
        collection.objects.link(obj)
        obj.data.materials.append(materials[kind])


def add_ground(scene_data, collection, ground_y, assets_root=None, use_pbr=False):
    bounds = scene_data["bounds"]
    minimum = bounds["min"]
    maximum = bounds["max"]
    center_x = (minimum[0] + maximum[0]) / 2.0
    center_z = (minimum[2] + maximum[2]) / 2.0
    size = max(maximum[0] - minimum[0], maximum[2] - minimum[2]) * 2.5 + 20000.0
    half = size / 2.0
    z = ground_y
    vertices = [
        ((center_x - half) * 0.001, (center_z - half) * 0.001, z * 0.001),
        ((center_x + half) * 0.001, (center_z - half) * 0.001, z * 0.001),
        ((center_x + half) * 0.001, (center_z + half) * 0.001, z * 0.001),
        ((center_x - half) * 0.001, (center_z + half) * 0.001, z * 0.001),
    ]
    mesh = bpy.data.meshes.new("ground")
    mesh.from_pydata(vertices, [], [(0, 1, 2, 3)])
    mesh.update()
    obj = bpy.data.objects.new("ground", mesh)
    collection.objects.link(obj)
    material = None
    if use_pbr and assets_root:
        material = make_environment_material(
            "grass_ground_pbr", 0x7a8f58,
            Path(assets_root) / "environment" / "lawn", 0.22, 0.9)
    if material is None:
        material = bpy.data.materials.new(name="grass")
        material.use_nodes = True
        nodes = material.node_tree.nodes
        links = material.node_tree.links
        bsdf = nodes.get("Principled BSDF")
        base = hex_to_linear(0x728A54)
        set_input(bsdf, "Base Color", base)
        set_input(bsdf, "Roughness", 0.9)
        vector = coordinate_scale(nodes, links, 0.04)
        noise = add_noise(nodes, links, vector, scale=9.0, detail=5.0)
        ramp = add_ramp(nodes, links, noise.outputs["Fac"],
                        scale_color(base, 0.62), scale_color(base, 1.12))
        links.new(ramp.outputs["Color"], bsdf.inputs["Base Color"])
        add_bump(nodes, links, bsdf, noise.outputs["Fac"], strength=0.3,
                 distance=0.03)
    obj.data.materials.append(material)


def import_environment_file(path, source_collection):
    path = Path(path)
    if not path.exists():
        print("WARNING: missing environment model", path)
        return []
    before = set(bpy.data.objects)
    try:
        bpy.ops.import_scene.gltf(filepath=str(path))
    except Exception as exception:
        print("WARNING: cannot import environment model", path, exception)
        return []
    new_objects = [obj for obj in bpy.data.objects if obj not in before]
    for obj in new_objects:
        for collection in list(obj.users_collection):
            collection.objects.unlink(obj)
        source_collection.objects.link(obj)
        obj.hide_render = True
        obj.hide_viewport = True
    return new_objects


def import_environment_gltf(name, environment_root, source_collection):
    path = Path(environment_root) / name / (name + ".gltf")
    if not path.exists():
        path = Path(environment_root) / name / (name + ".glb")
    return import_environment_file(path, source_collection)


def instance_environment_object(source, collection, location, scale,
                                rotation_z=0.0):
    duplicate = source.copy()
    duplicate.data = source.data
    duplicate.parent = None
    duplicate.hide_render = False
    duplicate.hide_viewport = False
    duplicate.location = location
    duplicate.rotation_euler = (0.0, 0.0, rotation_z)
    duplicate.scale = (scale, scale, scale) if isinstance(scale, (int, float)) else scale
    collection.objects.link(duplicate)
    return duplicate


def append_box(vertices, faces, center, size):
    cx, cy, cz = center
    hx, hy, hz = size[0] / 2.0, size[1] / 2.0, size[2] / 2.0
    base = len(vertices)
    vertices.extend([
        (cx - hx, cy - hy, cz - hz),
        (cx + hx, cy - hy, cz - hz),
        (cx + hx, cy + hy, cz - hz),
        (cx - hx, cy + hy, cz - hz),
        (cx - hx, cy - hy, cz + hz),
        (cx + hx, cy - hy, cz + hz),
        (cx + hx, cy + hy, cz + hz),
        (cx - hx, cy + hy, cz + hz),
    ])
    faces.extend([
        (base + 0, base + 3, base + 2, base + 1),
        (base + 4, base + 5, base + 6, base + 7),
        (base + 0, base + 1, base + 5, base + 4),
        (base + 1, base + 2, base + 6, base + 5),
        (base + 2, base + 3, base + 7, base + 6),
        (base + 3, base + 0, base + 4, base + 7),
    ])


def build_fence(collection, start, end, ground, material, name, along_x):
    vertices = []
    faces = []
    if along_x:
        cx = (start[0] + end[0]) / 2.0
        length = abs(end[0] - start[0])
        for offset in [0.35, 0.78]:
            append_box(vertices, faces, (cx, start[1], ground + offset),
                       (length, 0.035, 0.075))
        count = max(2, int(length / 0.14) + 1)
        for index in range(count):
            x = min(start[0], end[0]) + 0.3 + index * (length - 0.6) / max(1, count - 1)
            append_box(vertices, faces, (x, start[1], ground + 0.58),
                       (0.07, 0.025, 0.95))
        posts = max(2, int(length / 2.0) + 1)
        for index in range(posts):
            x = min(start[0], end[0]) + index * length / max(1, posts - 1)
            append_box(vertices, faces, (x, start[1], ground + 0.62),
                       (0.10, 0.10, 1.18))
    else:
        cy = (start[1] + end[1]) / 2.0
        length = abs(end[1] - start[1])
        for offset in [0.35, 0.78]:
            append_box(vertices, faces, (start[0], cy, ground + offset),
                       (0.035, length, 0.075))
        count = max(2, int(length / 0.14) + 1)
        for index in range(count):
            y = min(start[1], end[1]) + 0.3 + index * (length - 0.6) / max(1, count - 1)
            append_box(vertices, faces, (start[0], y, ground + 0.58),
                       (0.025, 0.07, 0.95))
        posts = max(2, int(length / 2.0) + 1)
        for index in range(posts):
            y = min(start[1], end[1]) + index * length / max(1, posts - 1)
            append_box(vertices, faces, (start[0], y, ground + 0.62),
                       (0.10, 0.10, 1.18))
    if not vertices:
        return None
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(vertices, [], faces)
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    collection.objects.link(obj)
    obj.data.materials.append(material)
    return obj


def add_environment(scene, scene_data, collection, assets_root, environment_root,
                    photo=None):
    report = {
        "environment": "garden",
        "grass_pbr": (Path(environment_root) / "lawn" / "albedo.jpg").exists()
        if environment_root else False,
        "grass_model": "grass_patch",
        "grass_variants": 0,
        "grass_patches": 0,
        "grass_blades": 0,
        "tree_instances": 0,
        "shrub_instances": 0,
        "shrubs": 0,
        "boulders": 0,
        "fence_segments": 0,
        "garden_bed": False,
    }
    if not environment_root:
        environment_root = str(Path(assets_root) / "environment")
    environment_root = Path(environment_root)
    bounds = scene_data["bounds"]
    x0 = bounds["min"][0] * 0.001
    x1 = bounds["max"][0] * 0.001
    y0 = -bounds["max"][2] * 0.001
    y1 = -bounds["min"][2] * 0.001
    ground = scene_data["ground_y"] * 0.001
    print("ENV bounds", (x0, x1, y0, y1, ground))

    env_collection = bpy.data.collections.new("environment")
    scene.collection.children.link(env_collection)
    source_collection = bpy.data.collections.new("environment_sources")
    scene.collection.children.link(source_collection)
    grass_sources = []
    for letter in ("a", "b", "c", "d"):
        objects = import_environment_file(
            environment_root / "grass_patch" / ("grass_patch_" + letter + ".glb"),
            source_collection)
        source = next((obj for obj in objects if obj.type == "MESH"), None)
        if source is not None:
            grass_sources.append(source)
    tree_objects = import_environment_gltf("island_tree_02", environment_root,
                                           source_collection)
    tree_source = next((obj for obj in tree_objects if obj.type == "MESH"), None)
    shrub_objects = import_environment_gltf("shrub_02", environment_root,
                                            source_collection)
    shrub01_objects = import_environment_gltf("shrub_01", environment_root,
                                              source_collection)
    boulder_objects = import_environment_gltf("boulder_01", environment_root,
                                              source_collection)

    shrub_variants = [obj for obj in shrub_objects if "shrub_02_" in obj.name]
    wide_shrubs = [obj for obj in shrub01_objects if "shrub_01_" in obj.name]
    grass_choice = (photo or {}).get("grass", "mixed")
    variant_letters = {"lush": "a", "olive": "b", "dry": "c", "dark": "d"}
    if grass_choice in variant_letters:
        wanted = variant_letters[grass_choice]
        grass_sources = [source for source, letter in
                         zip(grass_sources, ("a", "b", "c", "d"))
                         if letter == wanted]
    report["grass_variants"] = len(grass_sources)
    print("ENV imported grass variants", len(grass_sources),
          "tree", tree_source.name if tree_source else "-",
          "shrubs", len(shrub_variants), "wide", len(wide_shrubs),
          "boulders", len(boulder_objects))

    bed_x0 = max(x0 + 0.5, 0.2)
    bed_x1 = min(x1 - 0.25, 3.8)
    bed_y0 = y0 - 1.45
    bed_y1 = y0 - 0.15
    bed_ok = bed_x1 - bed_x0 > 1.0 and bed_y1 - bed_y0 > 0.5
    if photo is not None and not photo.get("garden", True):
        bed_ok = False

    soil_material = None
    if bed_ok:
        soil_material = make_environment_material(
            "soil_pbr", 0x4a3528,
            environment_root / "brown_mud", 0.55, 0.9)
        if soil_material is None:
            soil_material = bpy.data.materials.new("soil")
            soil_material.use_nodes = True
            bsdf = soil_material.node_tree.nodes.get("Principled BSDF")
            set_input(bsdf, "Base Color", hex_to_linear(0x4a3528))
            set_input(bsdf, "Roughness", 0.9)
        vertices = []
        faces = []
        append_box(vertices, faces,
                   ((bed_x0 + bed_x1) / 2.0, (bed_y0 + bed_y1) / 2.0,
                    ground + 0.02),
                   (bed_x1 - bed_x0, bed_y1 - bed_y0, 0.08))
        mesh = bpy.data.meshes.new("garden_bed")
        mesh.from_pydata(vertices, [], faces)
        mesh.update()
        bed = bpy.data.objects.new("garden_bed", mesh)
        env_collection.objects.link(bed)
        bed.data.materials.append(soil_material)
        report["garden_bed"] = True

    # Own 3D grass model: a 1.5 m patch instanced as a grid over the visible
    # front and side lawns. The patches overlap slightly so the area is fully
    # covered; the PBR lawn underneath is only a base.
    grass_blades_per_patch = 1200
    if grass_sources:
        rng = random.Random(17)
        patch_size = 1.5
        spacing = 1.3
        regions = [
            (x0 - 4.2, x1 + 4.2, y0 - 10.0, y0 - 0.35),
            (x0 - 4.2, x0 - 0.3, y0 - 0.35, y1 + 1.0),
            (x1 + 0.3, x1 + 4.2, y0 - 0.35, y1 + 1.0),
        ]
        for x_start, x_end, y_start, y_end in regions:
            count_x = max(1, int(math.ceil((x_end - x_start) / spacing)))
            count_y = max(1, int(math.ceil((y_end - y_start) / spacing)))
            for ix in range(count_x):
                for iy in range(count_y):
                    x = x_start + (ix + 0.5) * (x_end - x_start) / count_x
                    y = y_start + (iy + 0.5) * (y_end - y_start) / count_y
                    if (bed_ok and bed_x0 - 0.3 < x < bed_x1 + 0.3
                            and bed_y0 - 0.3 < y < bed_y1 + 0.3):
                        continue
                    if (x0 - 0.25 < x < x1 + 0.25
                            and y0 - 0.25 < y < y1 + 0.25):
                        continue
                    scale = patch_size / spacing * rng.uniform(0.94, 1.02)
                    choose = (report["grass_patches"] + ix + iy) % len(grass_sources)
                    instance_environment_object(
                        grass_sources[choose], env_collection, (x, y, ground),
                        scale, rng.uniform(0.0, math.tau))
                    report["grass_patches"] += 1
        report["grass_blades"] = report["grass_patches"] * grass_blades_per_patch

    # 3D background trees give real shadows and hide the horizon.
    tree_limit = (photo or {}).get("trees", 3)
    if tree_source is not None and tree_limit > 0:
        tree_specs = [
            (x0 - 4.5, y1 + 0.6, 2.0, 1.7),
            (x1 + 2.8, y1 + 2.6, 2.35, 0.4),
            (x1 + 0.4, y1 + 5.5, 2.55, 2.6),
            (x0 - 1.0, y1 + 4.0, 2.15, 0.9),
            (x1 + 4.2, y1 + 1.2, 2.0, 2.0),
        ]
        for x, y, scale, rotation in tree_specs[:int(tree_limit)]:
            instance_environment_object(
                tree_source, env_collection, (x, y, ground), scale, rotation)
            report["tree_instances"] += 1

    # Shrubs and rocks along the garden bed.
    if bed_ok and shrub_variants:
        fractions = [0.16, 0.36, 0.56, 0.76, 0.92]
        for index, fraction in enumerate(fractions):
            source = shrub_variants[index % len(shrub_variants)]
            x = bed_x0 + (bed_x1 - bed_x0) * fraction
            y = bed_y0 + (bed_y1 - bed_y0) * (0.45 + 0.10 * (index % 3))
            scale = 0.52 + 0.07 * (index % 4)
            instance_environment_object(
                source, env_collection, (x, y, ground + 0.05), scale,
                (index * 1.37) % math.tau)
            report["shrubs"] += 1
    if bed_ok and wide_shrubs:
        for index in range(2):
            source = wide_shrubs[index % len(wide_shrubs)]
            x = bed_x0 + (bed_x1 - bed_x0) * (0.25 + 0.45 * index)
            y = bed_y0 + 0.35
            instance_environment_object(
                source, env_collection, (x, y, ground + 0.05), 0.38,
                (index * 0.8) % math.tau)
            report["shrubs"] += 1
    if bed_ok and boulder_objects:
        positions = [(bed_x0 + 0.55, bed_y0 + 0.45, 0.30),
                     (bed_x1 - 0.45, bed_y0 + 0.85, 0.24)]
        for index, (x, y, scale) in enumerate(positions):
            instance_environment_object(
                boulder_objects[0], env_collection, (x, y, ground + 0.05),
                scale, index * 0.9)
            report["boulders"] += 1
    if bed_ok and tree_source is not None:
        for x, y, scale, rotation in [
                (bed_x0 + 1.0, bed_y0 + 0.85, 0.34, 0.7),
                (bed_x1 - 0.9, bed_y0 + 0.75, 0.40, 2.0)]:
            instance_environment_object(
                tree_source, env_collection, (x, y, ground + 0.05), scale,
                rotation)
            report["shrub_instances"] += 1

    white = bpy.data.materials.new("fence_white")
    white.use_nodes = True
    bsdf = white.node_tree.nodes.get("Principled BSDF")
    set_input(bsdf, "Base Color", hex_to_linear(0xF8F4EC))
    set_input(bsdf, "Roughness", 0.55)
    fence_specs = [
        ("fence_right", (x1 + 3.4, y0 - 2.2), (x1 + 3.4, y1 + 1.2), False),
        ("fence_back", (x0 - 2.0, y1 + 2.2), (x1 + 3.4, y1 + 2.2), True),
    ]
    if photo is None or photo.get("fence", True):
        for name, start, end, along_x in fence_specs:
            fence = build_fence(env_collection, start, end, ground, white, name,
                                along_x)
            if fence is not None:
                report["fence_segments"] += 1
    report["shrub_instances"] += report["shrubs"]
    return report


def setup_world(scene, hdri_path, strength, rotation_degrees=0.0):
    world = bpy.data.worlds.new("house_world")
    scene.world = world
    world.use_nodes = True
    nodes = world.node_tree.nodes
    links = world.node_tree.links
    nodes.clear()
    output = nodes.new("ShaderNodeOutputWorld")
    background = nodes.new("ShaderNodeBackground")
    environment = nodes.new("ShaderNodeTexEnvironment")
    environment.image = bpy.data.images.load(hdri_path, check_existing=True)
    coordinate = nodes.new("ShaderNodeTexCoord")
    mapping = nodes.new("ShaderNodeMapping")
    mapping.inputs["Rotation"].default_value = (
        0.0, 0.0, math.radians(rotation_degrees))
    links.new(coordinate.outputs["Generated"], mapping.inputs["Vector"])
    links.new(mapping.outputs["Vector"], environment.inputs["Vector"])
    links.new(environment.outputs["Color"], background.inputs["Color"])
    background.inputs["Strength"].default_value = strength
    links.new(background.outputs["Background"], output.inputs["Surface"])


def setup_camera(scene, scene_data, collection):
    bounds = scene_data["bounds"]
    minimum = bounds["min"]
    maximum = bounds["max"]
    cx = (minimum[0] + maximum[0]) / 2.0
    cy = (minimum[1] + maximum[1]) / 2.0
    cz = (minimum[2] + maximum[2]) / 2.0
    radius = max(
        1.0,
        math.sqrt(
            (maximum[0] - minimum[0]) ** 2
            + (maximum[1] - minimum[1]) ** 2
            + (maximum[2] - minimum[2]) ** 2
        ) / 2.0,
    )
    fov = math.radians(35.0)
    preset = scene_data.get("view_preset", "iso_left")
    photo = preset == "photo_left"
    azimuth = math.radians(-35.0 if preset in ("iso_left", "photo_left") else 35.0)
    elevation = math.radians(8.0)
    horizontal = radius / math.sin(fov / 2.0) * (0.66 if photo else 1.0)
    eye_x = cx + math.sin(azimuth) * horizontal
    eye_z = cz + math.cos(azimuth) * horizontal
    ground = scene_data["ground_y"]
    if photo:
        eye_y = ground + 2100.0
        target_y = ground + 2700.0
    else:
        eye_y = cy + math.sin(elevation) * horizontal
        target_y = cy
    camera_data = bpy.data.cameras.new("house_camera")
    camera_data.sensor_fit = "VERTICAL"
    camera_data.angle_y = fov
    camera = bpy.data.objects.new("house_camera", camera_data)
    collection.objects.link(camera)
    camera.location = (eye_x * 0.001, -eye_z * 0.001, eye_y * 0.001)
    target = Vector((cx * 0.001, -cz * 0.001, target_y * 0.001))
    direction = target - camera.location
    camera.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
    scene.camera = camera
    return camera


def setup_sun(scene, scene_data, collection, energy):
    bounds = scene_data["bounds"]
    minimum = bounds["min"]
    maximum = bounds["max"]
    center = Vector((
        (minimum[0] + maximum[0]) / 2000.0,
        -(minimum[2] + maximum[2]) / 2000.0,
        (minimum[1] + maximum[1]) / 2000.0,
    ))
    position = center + Vector((-12.0, -16.0, 18.0))
    light_data = bpy.data.lights.new("house_sun", type="SUN")
    light_data.energy = energy
    light_data.angle = math.radians(4.0)
    light_data.color = (1.0, 0.88, 0.72)
    sun = bpy.data.objects.new("house_sun", light_data)
    collection.objects.link(sun)
    sun.location = position
    direction = center - position
    sun.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()


def setup_fill(scene, scene_data, collection, energy):
    bounds = scene_data["bounds"]
    minimum = bounds["min"]
    maximum = bounds["max"]
    center = Vector((
        (minimum[0] + maximum[0]) / 2000.0,
        -(minimum[2] + maximum[2]) / 2000.0,
        (minimum[1] + maximum[1]) / 2000.0,
    ))
    position = center + Vector((-6.0, -10.0, 3.0))
    light_data = bpy.data.lights.new("house_fill", type="AREA")
    light_data.energy = energy
    light_data.shape = "DISK"
    light_data.size = 7.0
    light_data.color = (0.82, 0.9, 1.0)
    light_data.use_shadow = False
    fill = bpy.data.objects.new("house_fill", light_data)
    collection.objects.link(fill)
    fill.location = position
    direction = center - position
    fill.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()


def setup_render(scene, args):
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = max(1, args.samples)
    scene.cycles.use_denoising = bool(args.samples_denoise)
    try:
        scene.cycles.denoiser = "OPENIMAGEDENOISE"
    except Exception:
        pass
    scene.render.resolution_x = args.width
    scene.render.resolution_y = args.height
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGB"
    scene.render.film_transparent = False
    scene.render.filepath = os.path.abspath(args.output)
    try:
        scene.view_settings.view_transform = "AgX"
        scene.view_settings.look = "AgX - Base Contrast"
    except Exception:
        pass
    scene.view_settings.exposure = args.exposure


def main():
    args = parse_args()
    with open(args.scene, "r", encoding="utf-8") as handle:
        scene_data = json.load(handle)

    photo = scene_data.get("photo")
    if not isinstance(photo, dict):
        photo = None
    if photo is not None:
        environment = photo.get("environment")
        if environment in ("garden", "none"):
            args.environment = environment
        sky = photo.get("sky")
        hdri_files = {
            "partly_cloudy": "kloofendal_48d_partly_cloudy_puresky_4k.hdr",
            "clear": "kloofendal_43d_clear_puresky_4k.hdr",
        }
        if sky in hdri_files:
            args.hdri = str(Path(args.assets_root) / "hdri" /
                            hdri_files[sky])
        light = photo.get("light")
        if light == "daylight":
            args.sun_energy = 2.6
            args.world_strength = 0.5
            args.exposure = -0.15
        elif light == "golden":
            args.sun_energy = 2.3
            args.world_strength = 0.45
            args.exposure = -0.10
        elif light == "overcast":
            args.sun_energy = 1.2
            args.world_strength = 0.7
            args.exposure = -0.05

    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    collection = bpy.data.collections.new("house")
    scene.collection.children.link(collection)
    setup_render(scene, args)
    setup_world(scene, args.hdri, args.world_strength, args.hdri_rotation)
    materials = make_materials(scene_data, args.assets_root)
    build_objects(scene_data, collection, materials)
    environment_root = args.environment_root or str(
        Path(args.assets_root) / "environment")
    add_ground(scene_data, collection, scene_data["ground_y"],
               args.assets_root, args.environment == "garden")
    report = {"environment": args.environment}
    if args.environment == "garden":
        report = add_environment(scene, scene_data, collection, args.assets_root,
                                 environment_root, photo)
    setup_sun(scene, scene_data, collection, args.sun_energy)
    setup_fill(scene, scene_data, collection, args.fill_energy)
    setup_camera(scene, scene_data, collection)
    if args.report:
        path = Path(args.report)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(report, indent=2), encoding="utf-8")
        print("SketchCAD environment report:", path)
    bpy.ops.render.render(write_still=True)
    print("SketchCAD Blender render:", os.path.abspath(args.output))


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Build the SketchCAD 3D grass patch used by the photo environment.

The patch is a transparent 1.5 x 1.5 m tile of individually modelled grass
blades. It is generated from scripts (no downloaded textures or geometry) and
dedicated to CC0 1.0. Run headless:

  blender --background --factory-startup --python make_grass_patch.py -- \
    --output ../../assets/environment/grass_patch/grass_patch.glb
"""

import argparse
import math
import random
import sys
from pathlib import Path

import bpy


def parse_args():
    argv = sys.argv
    argv = argv[argv.index("--") + 1:] if "--" in argv else []
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True)
    parser.add_argument("--size", type=float, default=1.5)
    parser.add_argument("--blades", type=int, default=1200)
    parser.add_argument("--seed", type=int, default=20261221)
    parser.add_argument("--palette", choices=("lush", "olive", "dry", "dark"),
                        default="lush")
    parser.add_argument("--height-scale", type=float, default=1.0)
    return parser.parse_args(argv)


def add_blade(vertices, faces, material_indices, base, height, width, yaw,
              lean, material_index):
    direction = (math.cos(yaw), math.sin(yaw))
    perpendicular = (-direction[1], direction[0])
    segments = 4
    start = len(vertices)
    for index in range(segments):
        t = index / segments
        curve = t ** 1.7
        center = (
            base[0] + direction[0] * lean * curve,
            base[1] + direction[1] * lean * curve,
            height * t,
        )
        half_width = width * 0.5 * max(0.12, 1.0 - t * 0.88)
        vertices.append((center[0] - perpendicular[0] * half_width,
                         center[1] - perpendicular[1] * half_width,
                         center[2]))
        vertices.append((center[0] + perpendicular[0] * half_width,
                         center[1] + perpendicular[1] * half_width,
                         center[2]))
    tip = (
        base[0] + direction[0] * lean,
        base[1] + direction[1] * lean,
        height,
    )
    tip_index = len(vertices)
    vertices.append(tip)
    for index in range(segments - 1):
        a = start + index * 2
        b = a + 1
        c = a + 2
        d = a + 3
        faces.append((a, b, d, c))
        material_indices.append(material_index)
    a = start + (segments - 1) * 2
    b = a + 1
    faces.append((a, b, tip_index))
    material_indices.append(material_index)


def make_material(name, color, roughness=0.58):
    material = bpy.data.materials.new(name=name)
    material.use_nodes = True
    material.use_backface_culling = False
    bsdf = material.node_tree.nodes.get("Principled BSDF")
    bsdf.inputs["Base Color"].default_value = (*color, 1.0)
    bsdf.inputs["Roughness"].default_value = roughness
    try:
        bsdf.inputs["Specular IOR Level"].default_value = 0.25
    except Exception:
        pass
    return material


def build_patch(args):
    rng = random.Random(args.seed)
    vertices = []
    faces = []
    material_indices = []
    half = args.size * 0.5
    for _ in range(args.blades):
        base = (rng.uniform(-half, half), rng.uniform(-half, half))
        height = rng.uniform(0.055, 0.145) * args.height_scale
        width = rng.uniform(0.004, 0.008)
        yaw = rng.uniform(0.0, math.tau)
        lean = rng.uniform(0.015, 0.065)
        material_index = rng.choices([0, 1, 2], weights=[0.25, 0.5, 0.25])[0]
        add_blade(vertices, faces, material_indices, base, height, width, yaw,
                  lean, material_index)

    mesh = bpy.data.meshes.new("grass_patch")
    mesh.from_pydata(vertices, [], faces)
    palettes = {
        "lush": ((0.035, 0.13, 0.025), (0.055, 0.18, 0.035), (0.09, 0.24, 0.05)),
        "olive": ((0.05, 0.11, 0.025), (0.08, 0.16, 0.035), (0.12, 0.20, 0.055)),
        "dry": ((0.09, 0.11, 0.035), (0.13, 0.15, 0.045), (0.18, 0.18, 0.065)),
        "dark": ((0.022, 0.08, 0.018), (0.035, 0.12, 0.025), (0.055, 0.17, 0.035)),
    }
    colors = palettes[args.palette]
    mesh.materials.append(make_material("grass_dark", colors[0]))
    mesh.materials.append(make_material("grass_mid", colors[1]))
    mesh.materials.append(make_material("grass_light", colors[2]))
    for polygon, material_index in zip(mesh.polygons, material_indices):
        polygon.material_index = material_index
    mesh.update()
    obj = bpy.data.objects.new("grass_patch", mesh)
    bpy.context.scene.collection.objects.link(obj)
    return obj


def main():
    args = parse_args()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    obj = build_patch(args)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.export_scene.gltf(
        filepath=str(output),
        export_format="GLB",
        use_selection=True,
        export_apply=True,
        export_materials="EXPORT",
        export_texcoords=False,
        export_normals=True,
        export_animations=False,
    )
    print("Grass patch:", output, "blades", args.blades,
          "vertices", len(obj.data.vertices), "triangles",
          len(obj.data.polygons))


if __name__ == "__main__":
    main()

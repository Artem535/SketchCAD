#!/usr/bin/env python3
"""Check the generated Galaxy speaker artifacts against the current spec.

The Galaxy models are project data rather than a library API.  This verifier
encodes the acceptance criteria of the pair/assembly (17 unique models and 56
components, side plates, dark inlays and driver holes) and can be run against
any generated project directory:

    python3 tools/verify_galaxy_artifacts.py ~/Documents/galaxy_speakers
"""

from __future__ import annotations

import json
import math
import re
import struct
import sys
import zipfile
from collections import Counter
from pathlib import Path

import numpy as np

EXPECTED_COMPONENTS = {
    "Section1_GalaxyLeft": 1,
    "Section1_GalaxyRight": 1,
    "Section2": 2,
    "Baffle": 2,
    "Port": 2,
    "Grille": 2,
    "GalaxyInlay1": 2,
    "StarInlay1": 6,
    "StarInlay2": 6,
    "StarInlay3": 6,
    "StarInlay4": 6,
    "StarInlay5": 6,
    "StarInlay6": 6,
    "SidePlate_Galaxy": 2,
    "SidePlate_Stars0": 4,
    "SidePlate_Stars1": 1,
    "SidePlate_Stars2": 1,
}
PLATE_MODELS = {
    "SidePlate_Galaxy",
    "SidePlate_Stars0",
    "SidePlate_Stars1",
    "SidePlate_Stars2",
}
SECTION_MODELS = {
    "Section1_GalaxyLeft",
    "Section1_GalaxyRight",
    "Section2",
}
PLATE_BOUNDS = (146.0, 206.0, 4.0)
PLATE_POCKET_DEPTH = 1.8
DRIVER_BOLT_CIRCLE = 156.0
DRIVER_HOLE_RADIUS = 4.5 / 2.0


def check(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(f"FAIL: {message}")


def read_stl(path: Path) -> np.ndarray:
    data = path.read_bytes()
    count = struct.unpack_from("<I", data, 80)[0]
    dtype = np.dtype([
        ("normal", "<f4", (3,)),
        ("v1", "<f4", (3,)),
        ("v2", "<f4", (3,)),
        ("v3", "<f4", (3,)),
        ("attribute", "<u2"),
    ])
    triangles = np.frombuffer(data, dtype=dtype, count=count, offset=84)
    vertices = np.stack(
        [triangles["v1"], triangles["v2"], triangles["v3"]], axis=1)
    return vertices.reshape(-1, 3).astype(np.float64)


def bounds(vertices: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    return vertices.min(0), vertices.max(0)


def circle_center(points: np.ndarray) -> tuple[float, float, float]:
    matrix = np.c_[2.0 * points[:, 0], 2.0 * points[:, 1],
                   np.ones(len(points))]
    rhs = (points ** 2).sum(1)
    solution, *_ = np.linalg.lstsq(matrix, rhs, rcond=None)
    center_x, center_y = solution[0], solution[1]
    radius = math.sqrt(solution[2] + center_x ** 2 + center_y ** 2)
    return center_x, center_y, radius


def check_driver_holes(stl_path: Path) -> None:
    vertices = read_stl(stl_path)
    _, maximum = bounds(vertices)
    minimum, _ = bounds(vertices)
    center = (minimum + maximum) / 2.0
    half_bolt = DRIVER_BOLT_CIRCLE / 2.0 / math.sqrt(2.0)
    expected = [(half_bolt, half_bolt), (half_bolt, -half_bolt),
                (-half_bolt, half_bolt), (-half_bolt, -half_bolt)]
    found = set()
    for z in np.unique(np.round(vertices[:, 2], 3)):
        points = np.unique(
            np.round(vertices[np.abs(vertices[:, 2] - z) < 0.01][:, :2], 4),
            axis=0)
        for target_x, target_y in expected:
            local = points[
                (np.abs(points[:, 0] - center[0] - target_x) < 4.0) &
                (np.abs(points[:, 1] - center[1] - target_y) < 4.0)]
            if len(local) < 8:
                continue
            hole_x, hole_y, radius = circle_center(local)
            if (abs(radius - DRIVER_HOLE_RADIUS) < 0.02 and
                    abs(hole_x - center[0] - target_x) < 0.02 and
                    abs(hole_y - center[1] - target_y) < 0.02):
                found.add((round(hole_x, 3), round(hole_y, 3)))
    check(len(found) == 4,
          f"Baffle: expected 4 driver holes Ø4.5 on Ø156 at 45°, "
          f"found {len(found)}")


def check_plate_stl(name: str, stl_path: Path) -> None:
    vertices = read_stl(stl_path)
    minimum, maximum = bounds(vertices)
    size = np.sort(maximum - minimum)
    expected = np.sort(np.array(PLATE_BOUNDS))
    check(np.allclose(size, expected, atol=0.02),
          f"{name}: expected plate bounds 146×206×4, got {size}")
    back = round(float(maximum[2] - PLATE_POCKET_DEPTH), 3)
    levels = set(np.round(vertices[:, 2], 3))
    check(back in levels,
          f"{name}: no pocket floor at depth {PLATE_POCKET_DEPTH} "
          f"(z={back})")


def check_inlay_stl(name: str, stl_path: Path) -> None:
    vertices = read_stl(stl_path)
    minimum, maximum = bounds(vertices)
    size = np.sort(maximum - minimum)
    check(abs(size[0] - PLATE_POCKET_DEPTH) < 0.02,
          f"{name}: inlay thickness must be 1.8, got {size[0]}")


def sketch_for(features: list[dict], feature_id: int) -> dict:
    for feature in features:
        if str(feature.get("id")) == str(feature_id):
            return feature
    raise SystemExit(f"FAIL: sketch feature {feature_id} not found")


def line_only_rectangle(feature: dict) -> bool:
    sketch = feature.get("sketch") or {}
    entities = sketch.get("entities", [])
    kinds = Counter(entity.get("kind") for entity in entities)
    return kinds == Counter({"point": 4, "line": 4})


def check_section_model(name: str, path: Path) -> None:
    document = json.loads(path.read_text())
    features = document.get("features", [])
    cuts = [feature for feature in features if feature.get("kind") == "cut_depth"]
    check(len(cuts) == 2,
          f"{name}: expected 2 plate pockets, found {len(cuts)}")
    for cut in cuts:
        check(abs(float(cut.get("depth", 0)) - PLATE_BOUNDS[2]) < 1e-6,
              f"{name}: plate pocket depth must be 4, got {cut.get('depth')}")
        sketch = sketch_for(features, int(cut["source"]))
        check(line_only_rectangle(sketch),
              f"{name}: plate pocket sketch must be a 4-line rectangle")


def check_plate_model(name: str, path: Path) -> None:
    document = json.loads(path.read_text())
    features = document.get("features", [])
    base_sketches = [feature for feature in features
                     if feature.get("kind") == "sketch" and
                     line_only_rectangle(feature)]
    check(len(base_sketches) == 1,
          f"{name}: expected one rectangular base sketch")
    extrusions = [feature for feature in features
                  if feature.get("kind") == "extrusion"]
    check(len(extrusions) == 1 and
          abs(float(extrusions[0].get("height", 0)) - PLATE_BOUNDS[2]) < 1e-6,
          f"{name}: expected one 4 mm extrusion")
    cuts = [feature for feature in features if feature.get("kind") == "cut_depth"]
    check(len(cuts) == 1 and
          abs(float(cuts[0].get("depth", 0)) - PLATE_POCKET_DEPTH) < 1e-6,
          f"{name}: expected one 1.8 mm art pocket")
    art_sketch = sketch_for(features, int(cuts[0]["source"]))
    art_entities = art_sketch.get("sketch", {}).get("entities", [])
    check(any(entity.get("kind") in ("spline", "line")
              for entity in art_entities),
          f"{name}: art pocket sketch is empty")


def check_print_project(path: Path, component_names: list[str]) -> None:
    with zipfile.ZipFile(path) as archive:
        root = archive.read("3D/3dmodel.model").decode("utf-8")
        settings = archive.read("Metadata/model_settings.config").decode("utf-8")
    items = root.count("<item ")
    check(items == len(component_names),
          f"galaxy_print.3mf: expected {len(component_names)} "
          f"objects, found {items}")
    names = re.findall(r'<metadata key="name" value="([^"]*)"', settings)
    object_names = Counter(names[0::2])
    check(object_names == Counter(component_names),
          "galaxy_print.3mf: object names differ from the assembly")


def main() -> int:
    if len(sys.argv) != 2:
        raise SystemExit(f"usage: {sys.argv[0]} <galaxy_project_dir>")
    project = Path(sys.argv[1]).expanduser().resolve()
    models_dir = project / "galaxy_models"
    stl_dir = project / "galaxy_models_stl"

    assembly = json.loads((project / "galaxy_assembly.sketchcad").read_text())
    check(assembly.get("version") == 33,
          f"assembly version must be 33, got {assembly.get('version')}")
    entries = assembly.get("assembly", {}).get("models", [])
    components = Counter(Path(entry["path"]).stem for entry in entries)
    check(components == Counter(EXPECTED_COMPONENTS),
          f"assembly components differ from spec:\n"
          f"  expected {dict(EXPECTED_COMPONENTS)}\n"
          f"  actual   {dict(components)}")
    check(len(entries) == sum(EXPECTED_COMPONENTS.values()),
          f"assembly must have {sum(EXPECTED_COMPONENTS.values())} components")

    expected_files = {f"{name}.sketchcad" for name in EXPECTED_COMPONENTS}
    actual_files = {path.name for path in models_dir.glob("*.sketchcad")}
    check(actual_files == expected_files,
          f"galaxy_models/ files differ from spec: "
          f"{sorted(actual_files ^ expected_files)}")
    expected_stls = {f"{name}.stl" for name in EXPECTED_COMPONENTS}
    actual_stls = {path.name for path in stl_dir.glob("*.stl")}
    check(actual_stls == expected_stls,
          f"galaxy_models_stl/ files differ from spec: "
          f"{sorted(actual_stls ^ expected_stls)}")

    check_driver_holes(stl_dir / "Baffle.stl")
    for name in sorted(PLATE_MODELS):
        check_plate_stl(name, stl_dir / f"{name}.stl")
    for name in sorted(EXPECTED_COMPONENTS):
        if name.startswith(("GalaxyInlay", "StarInlay")):
            check_inlay_stl(name, stl_dir / f"{name}.stl")
    for name in sorted(SECTION_MODELS):
        check_section_model(name, models_dir / f"{name}.sketchcad")
    for name in sorted(PLATE_MODELS):
        check_plate_model(name, models_dir / f"{name}.sketchcad")
    check_print_project(project / "galaxy_print.3mf",
                        [entry["name"] for entry in entries])
    print(f"OK: {len(expected_files)} models, "
          f"{sum(EXPECTED_COMPONENTS.values())} components, "
          f"driver holes, side plates, inlays and print project verified")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

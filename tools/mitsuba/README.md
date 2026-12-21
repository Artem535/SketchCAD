# Mitsuba 3 v0 spike

Python API prototype of the third photo backend. House, PBR albedo maps,
glass, ground and HDRI; no Blender.

```sh
python3 -m venv build/mitsuba-venv
build/mitsuba-venv/bin/pip install -r tools/mitsuba/requirements.txt
build/mitsuba-venv/bin/python tools/mitsuba/render_house_scene.py \
  --scene build/filament/blender/photo-house-gable-carport-scene.json \
  --output build/mitsuba/photo-house-gable-carport-mitsuba.png \
  --samples 32 --width 960 --height 540 --assets-root assets
```

The scene JSON comes from `HouseController::export_render_scene()` or the
Blender test. C++ adapter: `SKETCHCAD_PHOTO_BACKEND=mitsuba`; set
`SKETCHCAD_MITSUBA_PYTHON` when the venv is not at `build/mitsuba-venv`.
Environment, normal maps and C++ embedding are subsequent slices.

Environment v0.1: the script also loads grass, tree, boulder, ground/soil
assets via trimesh and builds the fence procedurally; `photo` controls trees,
grass variant, fence, garden and environment=none.

C++ prototype: `tools/mitsuba/cpp_embed/` renders an XML scene through the
Mitsuba C++ API; the Python script's `--export-xml` produces that XML.
Optional app build: `SKETCHCAD_BUILD_MITSUBA_EMBED=ON` plus source/build paths;
`SKETCHCAD_PHOTO_BACKEND=mitsuba-embedded` uses the in-process C++ renderer and
the C++ scene exporter (reflect-cpp + cgltf). The Python script remains a
standalone converter and powers the separate `mitsuba` backend.

Source build for the C++ backend: `tools/mitsuba/build_cpp_source.sh` clones
Mitsuba 3.9.1, applies the documented no-JIT CMake fixes, and builds
`scalar_rgb` + plugins. It is still a local patch until a clean JIT/Dr.Jit
build is available.

Color/noise: directional sunlight points `[0.45, -0.60, -0.68]`, material
`tint` is baked into albedo textures (Pillow), and the default is 1024 spp.
The embedded C++ backend can denoise in-process with OIDN
(`SKETCHCAD_OIDN_LIBRARY`); the showcase final image also used OIDN.

Grass: default margin 6 m, front 14 m, back 4 m, side-back 3 m, patch spacing
1.2 m; CLI options `--grass-*`; default 1024 spp.

# LuxCore v0 spike

Python API prototype of the second photo backend. It needs no Blender but does
need a separate venv with `pyluxcore`:

```sh
python3 -m venv build/luxcore-venv
build/luxcore-venv/bin/pip install -r tools/luxcore/requirements.txt
build/luxcore-venv/bin/python tools/luxcore/render_house_scene.py \
  --scene build/filament/blender/photo-house-gable-carport-scene.json \
  --output build/luxcore/photo-house-gable-carport-luxcore.png \
  --seconds 12 --width 960 --height 540 --assets-root assets
```

The scene JSON comes from `HouseController::export_render_scene()` or from the
Blender test. The spike renders the house with PBR albedo/normal maps, glass,
ground and HDRI sky. Environment and a C++/Qt backend are next.

C++ adapter: `HouseController::render_photo_snapshot()` selects the backend
with `SKETCHCAD_PHOTO_BACKEND=luxcore`. Set `SKETCHCAD_LUXCORE_PYTHON` to the
venv Python when it is not at `build/luxcore-venv/bin/python`.

Environment (v0.3): the script also loads the tree, grass patch, boulder and
ground/soil assets with `trimesh` and builds the fence procedurally. The
`photo` block controls trees, grass variant, fence, garden and
environment=none.

# Mitsuba C++ embedding prototype

`mitsuba_embed` loads a Mitsuba XML scene and renders it through the C++
Mitsuba 3 API (`parser::parse_file` + `Integrator::render`). It proves the
source-built `scalar_rgb` library/plugins work from a standalone C++ program.

The same renderer is available in the application with
`-DSKETCHCAD_BUILD_MITSUBA_EMBED=ON -DSKETCHCAD_MITSUBA_SOURCE=... -DSKETCHCAD_MITSUBA_BUILD=...`
and `SKETCHCAD_PHOTO_BACKEND=mitsuba-embedded`. Scene XML and PLY are still
produced by `tools/mitsuba/render_house_scene.py`:

```sh
build/mitsuba-venv/bin/python tools/mitsuba/render_house_scene.py \
  --scene build/filament/blender/photo-house-gable-carport-scene.json \
  --output /tmp/export.png --export-xml build/mitsuba/house-scene.xml \
  --assets-root assets
```

Build the prototype against a source build of Mitsuba 3.9.1:

```sh
cmake -S tools/mitsuba/cpp_embed -B build/mitsuba-cpp -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DMITSUBA_SOURCE="$PWD/build/mitsuba3-src" \
  -DMITSUBA_BUILD="$PWD/build/mitsuba3-scalar"
cmake --build build/mitsuba-cpp -j 8
LD_LIBRARY_PATH="$PWD/build/mitsuba3-scalar:$PWD/build/mitsuba3-scalar/ext/drjit/drjit" \
  build/mitsuba-cpp/mitsuba_embed build/mitsuba/house-scene.xml \
  build/mitsuba/house-cpp.exr
```

Known constraints:

* The source build in this spike uses local CMake fixes in
  `build/mitsuba3-src` for the no-JIT configuration (duplicate nanothread
  target and missing drjit-core/drjit-extra links). A clean build with proper
  JIT/Dr.Jit configuration is still needed.
* Output is OpenEXR by the film default; PNG conversion is a separate step.
* Scene XML/PLY conversion remains Python for now. Replacing that converter in
  C++ is the next integration step.

# Rendering options for the SketchCAD house/facade plugin

Research note, 2026-12-19. Primary sources only (vendor documentation, official
repositories, licence files, release notes). Access dates: 2026-12-19. This is
not a specification or a licence decision; the project licence is still open.

## Context in this repository

- The current house/facade image is a software QPainter preview plus a software
  axonometric painter; the spec explicitly says it is not a photorealistic
  renderer ([house-facade.adoc](../modules/ROOT/pages/house-facade.adoc)).
- Desktop 3D uses OCCT AIS through Qt RHI/OpenGL. The Android APK currently
  builds the 2D sketch application only; OCCT/Part mode is not built or tested
  on Android ([android-build.adoc](../modules/ROOT/pages/android-build.adoc)).
- Target tablet: Android, Qt 6.12. Qt 6.12 supports Android 9–17 and
  `arm64-v8a`/`x86_64`/`x86`/`armeabi-v7a`
  (<https://doc.qt.io/qt-6.12/supported-platforms.html>; Qt 6.12.1 docs).

## Executive summary

1. **Interactive tablet rendering: Qt Quick 3D is the lowest-friction option,
   but it has a licensing catch.** It is a real-time PBR rasterizer integrated
   with Qt Quick, supports Android, IBL, shadows, SSAO, screen-space GI/reflections
   and temporal AA. It is *not* a frame path tracer; its lightmap baker does use
   path tracing. Qt Quick 3D is offered under **commercial or GPLv3 only**
   (not LGPLv3) ([module page](https://doc.qt.io/qt-6/qtquick3d-index.html),
   [Qt licensing](https://doc.qt.io/qt-6/licensing.html)).
2. **Filament is the strongest Android-first, permissively licensed alternative**
   (Apache 2.0): real-time PBR, IBL, shadows, SSAO, SSR, TAA/FXAA/MSAA, glTF
   importer, offscreen `RenderTarget`, AAR releases. But there is **no official
   Qt integration**; compositing Filament output into a Qt Quick scene requires
   custom native/RHI texture interop
   (<https://github.com/google/filament>,
   <https://google.github.io/filament/dup/android_samples.html>).
3. **Photoreal final images: offline/server path tracing is the practical
   answer.** Embree/OIDN and Mitsuba/pbrt/LuxCore/Blender are desktop/server
   technologies; none lists Android as a supported platform. The important
   counter-example is **Live Home 3D 5, which ships Cycles rendering on Android
   12+, requiring 4 GB RAM and 4 GB free storage**
   (<https://www.livehome3d.com/android/live-home-3d>). So offline path tracing
   on a high-end tablet is feasible, but it is an engineering project, not an
   off-the-shelf embed for SketchCAD.
4. **Real-time path tracing on an Android tablet is not production-ready.**
   Unreal's Lumen on Android is experimental and still a rasterized desktop
   renderer, not a path tracer
   ([Epic docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-lumen-global-illumination-on-mobile-in-unreal-engine)).
   ThreeRT is MIT and path traces on macOS/Linux with ray-tracing hardware, but
   its Android host uses a **raster** renderer and the previous Android
   path-tracing demo is retired
   (<https://github.com/meshy-dev/ThreeRT>). Blender on tablets is an official
   plan (2026-11-18) but not a released product
   (<https://code.blender.org/2026/11/tablet-path-to-release/>).
5. **Recommended shortlist for SketchCAD:**
   - interactive tablet preview: **Qt Quick 3D** if a GPLv3/commercial Qt
     decision is acceptable; otherwise **Filament** (with an integration spike)
     or a custom Qt RHI PBR renderer;
   - final image: **server-side Cycles (headless Blender/bpy)** as the primary
     path, with Mitsuba 3 or pbrt-v4 as the self-contained alternative;
   - on-device offline Cycles rendering: future R&D only, gated on high-end
     tablets and a separate spec.

## Comparison table — real-time / interactive

| Name | Licence | Mode | PBR / path tracing | Android / tablet | Qt integration | Notes |
|---|---|---|---|---|---|---|
| **Qt Quick 3D** (Qt 6.12.1) | Commercial or **GPLv3** (not LGPL) | Real-time | PBR metallic/roughness + specular/glossiness; IBL; shadow maps/CSM; SSAO; SSGI/SSR (6.11+); TAA/FXAA/MSAA/SSAA; custom materials/effects; RenderPass pipeline | Yes, listed as a Qt for Android module; GLES 3.0 recommended, GLES 2.0 loses IBL/shadows/SSAO/MSAA | Native (QML `View3D`, Qt RHI) | Baked lightmaps are path traced; runtime is raster. GPL-only is decisive for a non-GPL app. |
| **Filament** v1.82.0 (2026-12-14) | **Apache 2.0** | Real-time | Clustered forward PBR; IBL; all light types; SSAO/SSR; TAA/FXAA/MSAA; glTF 2.0 | Android-first (GLES 3.0+/Vulkan), AAR on Maven Central | **High** — no official Qt bridge; native `Surface`/`SwapChain` or offscreen `RenderTarget` then interop | Material compiler `matc`, IBL tools `cmgen`; release artifacts for Android. |
| **Godot 4.8** (2026-12-10) | **MIT** | Real-time | PBR; Mobile renderer lacks SSAO, TAA, SSR, SSIL, VoxelGI, SDFGI; LightmapGI supported; Forward+ desktop only | Yes; Android library and AAR export/embedding | High — separate engine and event loop; LibGodot is desktop-only | Mobile renderer is the default on Android; Forward+ is documented as desktop-only / poorly optimized for mobile. |
| **Unity 6.3 LTS** | Proprietary subscription (Personal free under revenue/funding cap) | Real-time | URP on Android; HDRP **not** supported on Android; real-time GI/ray tracing is an HDRP/desktop feature | Yes via URP; Unity as a Library for Android/iOS/Windows | Very high | Runtime fee cancelled (2024); Unity as a Library is specialist native integration. |
| **Unreal Engine 5.9** | Proprietary EULA; 5% royalty after first $1M per product for games; linear rendered content has separate terms | Real-time (Lumen/Nanite desktop) | Mobile forward/deferred; Lumen on Android **experimental**, only high-end Android Vulkan SM5 with the desktop renderer | Yes; ES 3.2 default, Vulkan high-end, desktop renderer experimental | Very high — no current official in-process library path found; Pixel Streaming is the server route | Heavy runtime; EULA/revenue terms and custom-licence questions need legal review. |
| **Three.js / Babylon.js / Filament.js** | MIT / Apache-2.0 / Apache-2.0 | Real-time (WebGL2/WebGPU) | Web rasterizers; no built-in path tracer | Browser/WebView only; **Qt WebEngine is not available on Android** | Low–high (Qt WebView) but constrained | Qt WebView on Android uses the system WebView and cannot be overlapped with other QML items. |
| **ThreeRT** | **MIT** | Real-time path tracing on macOS/Linux RT hardware | Hardware path tracer; WebGPU hybrid | Android host selects **raster**; old Android path-tracing demo retired | High (native runtime, three.js API) | Not an Android path-tracing solution today. |

## Comparison table — offline / path tracing

| Name | Licence | Android / tablet | Notes |
|---|---|---|---|
| **Blender Cycles** (Blender 5.3 manual) | Cycles source **Apache 2.0**; Blender application **GPL** | No official Android build. Official tablet plan (2026-11-18): initial Android support in progress, high-end Android/iOS targets, keyboard/mouse first, not released. **Live Home 3D 5 ships Cycles on Android 12+, 4 GB RAM, 4 GB storage.** | Production path tracer; CPU and GPU (CUDA/OptiX, HIP, oneAPI, Metal). Headless render and `bpy` Python module are the practical server routes. |
| **Mitsuba 3** | **BSD-3-Clause** | Not listed (tested Linux x86_64, macOS aarch64/x86_64, Windows x86_64) | Python-first, differentiable, path tracing; LLVM CPU and CUDA/OptiX (NVIDIA) backends. |
| **pbrt-v4** | **Apache 2.0** | Not listed (verified Ubuntu 20.04, macOS 10.14+, Windows 10/11) | Spectral path tracer; C++17; GPU path needs CUDA 11+ and OptiX 7.1+ (Linux/Windows). |
| **LuxCoreRender 2.x** | **Apache 2.0** | Not listed (Windows, Linux, macOS Arm toolchains) | Unbiased path tracing; CPU + OpenCL/CUDA. |
| **Intel Embree 4.5.0** | **Apache 2.0** | Not listed (x86 Linux/macOS/Windows; ARM Linux/macOS; Intel GPUs) | Ray-tracing kernels, not a renderer. No Android target in the official platform list. |
| **Intel OIDN 2.5.1** | **Apache 2.0** | Not listed (64-bit Windows/Linux/macOS; x86-64/ARM64) | Denoiser library, CPU/GPU; useful inside a custom server path tracer. |
| **OCCT AIS ray tracing** | **LGPL-2.1 with exception** or commercial | Viewer runs on Android GLES (3.1+ recommended); **ray tracing is explicitly not available on mobile** | Desktop path tracing uses OpenGL shaders (OpenGL 4.0+ or 3.3+ extension), not CUDA; progressive accumulation. Already in the desktop stack. |
| **Apple Metal ray tracing** | Apple proprietary SDK | Apple devices only (availability iOS 14+/macOS 11+) | Not Android. |
| **NVIDIA OptiX** | Proprietary SDK | NVIDIA GPUs only; Windows, Linux, ARM downloads; Turing+ | Not Android tablet hardware. Cycles' GPU backend also supports AMD HIP. |
| **ThreeRT path renderer** | **MIT** | Path tracing is macOS/Linux only; Android host is raster | MIT licence, but not usable for Android path tracing today. |

## Comparison table — other embeddable C++ renderers

| Name | Licence | Android | Notes |
|---|---|---|---|
| **bgfx** | BSD-2-Clause | Yes (Android 4.0+, GLES 3.0+/Vulkan) | "Bring your own engine" rendering library; no built-in PBR material/asset pipeline. |
| **Magnum** | MIT | Yes | Graphics middleware (OpenGL/GLES/WebGL in README); not a full PBR engine. |
| **Ogre3D (OGRECave)** | MIT | Android sample browser exists | Scene-oriented C++ renderer with PBR, Vulkan/D3D/OpenGL; heavier than a library; Qt integration is custom. |
| **VTK** | BSD-3-Clause | Mobile devices supported | Scientific visualization, not photoreal rendering. |
| **Qt RHI** | Part of Qt GUI (general Qt open-source terms or commercial) | Android via GLES/Vulkan | Low-level abstraction (OpenGL/GLES, D3D11/12, Metal, Vulkan); no PBR engine; private API with limited compatibility guarantees; already used by the existing OCCT AIS view. |
| **Qt 3D** | LGPLv3 or GPLv2 or commercial | Android supported | Separate older Qt module. If Qt Quick 3D's GPLv3 is a blocker, check this before a custom renderer, but expect a weaker modern PBR/realism feature set. |

## 1. Qt Quick 3D

### What it actually is

Qt Quick 3D extends the Qt Quick scene graph with a spatial scene graph and
renderer. Rendering happens through render passes: depth, shadow, SSAO,
opaque/transparent, optional post-processing. It is a real-time rasterizer
([architecture](https://doc.qt.io/qt-6/qtquick3d-architecture.html)). There is
no frame path-tracing integrator in the runtime. It does ship an **offline
lightmap baker that path traces indirect lighting**; lightmaps are generated on
demand (`--bake-lightmaps` / `QT_QUICK3D_BAKE_LIGHTMAPS`) and are only valid for
static geometry/transforms/materials and static lights
([Lightmaps and GI](https://doc.qt.io/qt-6/quick3d-lightmap.html)).

### Realism features

- **PrincipledMaterial**: metal/roughness PBR with base color, metalness,
  roughness, normal, occlusion, emissive, clearcoat, transmission, IOR,
  anisotropy/vertex-color masks, etc.
  ([PrincipledMaterial](https://doc.qt.io/qt-6/qml-qtquick3d-principledmaterial.html)).
  Specular/glossiness is also available.
- **Image-based lighting**: `SceneEnvironment.lightProbe` accepts HDR/cubemap;
  docs recommend pre-generating a `.ktx` cubemap with Balsam/CMake, because
  runtime prefiltering is expensive on embedded and mobile hardware
  ([IBL guide](https://doc.qt.io/qt-6/quick3d-asset-conditioning-ibl.html)).
- **Lights and shadows**: directional, point, spot; hard and PCF soft shadows;
  cascaded shadow maps for directional lights; 32-bit shadow maps
  ([shadow mapping](https://doc.qt.io/qt-6/quick3d-shadow-mapping.html)).
- **Screening-space effects** (Qt 6.12 docs): SSAO (`aoEnabled`, since 6.5);
  temporal AA; SSAA up to 2.0x; specular AA; FXAA in
  `ExtendedSceneEnvironment`; **SSGI (since 6.11), SSR (since 6.11)**; depth of
  field, glow/bloom, lens flare, vignette, colour grading, fog
  ([SceneEnvironment](https://doc.qt.io/qt-6/qml-qtquick3d-sceneenvironment.html),
  [ExtendedSceneEnvironment](https://doc.qt.io/qt-6/qml-qtquick3d-helpers-extendedsceneenvironment.html)).
  The SSGI docs warn of "big impact on GPU load and performance".
- **Programmability**: `CustomMaterial` (shading-model light processors,
  screen/depth textures), `Effect` for custom post-processing, procedural
  `QQuick3DGeometry`/`QQuick3DTextureData` from C++, and full user-defined
  `RenderPass` pipelines with MRT in Qt 6.12
  ([custom materials](https://doc.qt.io/qt-6/qtquick3d-custom.html),
  [user render passes](https://doc.qt.io/qt-6/qtquick3d-userpasses.html)).
  These are raster/graphics pipelines; the documentation does not describe a
  compute-based path tracer.
- **Assets**: Balsam converts OBJ/COLLADA/FBX/STL/PLY/glTF at build time;
  `RuntimeLoader` (`QtQuick3D.AssetUtils`) loads `.obj` and glTF 2.0
  `.gltf`/`.glb` at runtime
  ([Balsam](https://doc.qt.io/qt-6/qtquick3d-tool-balsam.html),
  [RuntimeLoader](https://doc.qt.io/qt-6/qml-qtquick3d-assetutils-runtimeloader.html)).
  For SketchCAD's procedural facade, generating geometry in C++ is a direct fit.

### Backends, Android and limits

Supported via Qt RHI: OpenGL 3.0+ (3.3+ recommended), OpenGL ES 2.0+ (3.0+
recommended), Direct3D 11.1/12, Vulkan 1.0+, Metal 1.2+
([graphics requirements](https://doc.qt.io/qt-6/qtquick3d-requirements.html)).
On **OpenGL ES 2.0**, IBL/light probes/skybox, shadow mapping, SSAO,
multisampling, some post-processing and some custom shaders are unavailable.
Default RHI backends are D3D11 on Windows, Metal on macOS, OpenGL elsewhere.
Qt 6.12's Qt for Android page lists Qt Quick 3D as a module you can use
(<https://doc.qt.io/qt-6/android.html>). Qt Quick 3D is not listed as a
platform exception in the supported-platforms page.

### Offscreen and high resolution

`View3D` renders to an offscreen texture by default. Whole Qt Quick scenes can be
rendered application-controlled, offscreen and hardware accelerated through
`QQuickRenderControl`; it can adopt an existing graphics device/context
([QQuickRenderControl](https://doc.qt.io/qt-6/qquickrendercontrol.html)).
`QQuickWindow::grabWindow()` is described as the performance-limited
alternative. SSAA up to 2x is documented, with a warning that the required
texture may exceed hardware limits. There is no documented tile-based or EXR
batch renderer; "high-res" means rendering a larger offscreen target and reading
it back, subject to GPU limits. This is acceptable for a final still of a
facade, but not a production still-render pipeline.

**Licence implication.** Qt Quick 3D is "Commercial or GPLv3"; the Qt licensing
page lists it among modules available under GPLv3 rather than LGPLv3
(<https://doc.qt.io/qt-6/licensing.html>). If SketchCAD is to be distributed
under a non-GPL licence, Qt Quick 3D requires a commercial Qt licence; it cannot
be used under LGPL. This must be a recorded project decision before adoption.
Qt 3D, by contrast, is documented as LGPLv3/GPLv2/commercial and Android
supported (<https://doc.qt.io/qt-6/qt3d-index.html>), but is an older module.

## 2. Filament (Google)

- **Licence:** Apache 2.0
  (<https://github.com/google/filament/blob/main/LICENSE>).
- **Platforms and backends:** official README lists Android, iOS, Linux, macOS,
  Windows, WASM; OpenGL 4.1+ desktop, OpenGL ES 3.0+ Android/iOS, Metal, Vulkan
  1.0 (Android/Linux/macOS/Windows), WebGPU, WebGL 2.0
  (<https://github.com/google/filament>).
- **Latest release checked:** v1.82.0, published 2026-12-14; includes Android
  AAR and native artifacts
  (<https://github.com/google/filament/releases/tag/v1.82.0>).
- **PBR realism:** clustered forward renderer; Cook-Torrance specular + Lambert
  diffuse; custom lighting/surface shading; clear coat, anisotropy, sheen,
  subsurface/transmission; normal/AO maps; IBL; physical camera/lights; point,
  spot and directional shadows with CSM and EVSM/PCSS/DPCF/PCF; SSAO/SSR/SSR
  refraction; HDR bloom, DOF, multiple tone mappers; TAA/FXAA/MSAA; glTF 2.0
  loader with many extensions.
- **Offscreen rendering:** the Android "texture-target" sample renders a scene
  offscreen into a texture using a `RenderTarget` and then samples it on a quad;
  the Java API's `View.setRenderTarget` documents an offscreen render target.
  The engine can render into a `Surface`/`SwapChain` (SurfaceView/TextureView on
  Android) or a `RenderTarget`
  (<https://google.github.io/filament/dup/android_samples.html>).
- **Qt integration:** no official Qt module or bridge is documented. A Qt
  integration would need either (a) Filament offscreen `RenderTarget` →
  shared/external texture → present in Qt Quick through Qt RHI/native texture
  interop, or (b) a native `SurfaceView`/window composition outside the QML
  tree. Both are custom native work and should be validated on the target
  ARM64 Android device. The offscreen sample uses an Android HardwareBuffer
  backed external texture, which is exactly the kind of interop that must be
  proven for Qt.
- **Tooling:** material compilation with `matc`, IBL generation with `cmgen`;
  versions of host tools must match the runtime release.
- **Verdict:** best non-Qt real-time candidate for Android; significant
  integration cost; rasterizer, not a path tracer.

## 3. Full game engines on tablets

### Godot 4.8

- MIT licence, including commercial/proprietary derivatives, with only the
  notice requirement (<https://godotengine.org/license/>).
- Renderers: Forward+ (desktop only), Mobile (mobile and desktop, default on
  mobile), Compatibility (OpenGL). Forward+ and Mobile use Vulkan/D3D12/Metal.
  The Mobile renderer does **not** support SSAO, TAA, SSR, SSIL, VoxelGI or
  SDFGI; LightmapGI, ReflectionProbe, MSAA/FXAA/SMAA/SSAA, glow and DOF are
  supported. Forward+ on mobile is "supported, but poorly optimized"
  (<https://docs.godotengine.org/en/stable/tutorials/rendering/renderers.html>).
- Android embedding: the Godot Android library is an AAR on Maven Central and
  is designed for embedding in existing Android apps; Godot 4.8 also added
  Android Archive (AAR) export for projects
  (<https://docs.godotengine.org/en/stable/tutorials/platform/android/android_library.html>,
  <https://godotengine.org/releases/4.8/>).
- Desktop embedding: LibGodot was introduced in 4.6 for Linux/Windows/macOS; the
  4.8 notes still describe it as "currently available on desktop platforms"
  (<https://godotengine.org/releases/4.6/>,
  <https://godotengine.org/releases/4.8/>).
- Fit: a whole engine with its own UI/runtime and scene workflow. For a facade
  plugin inside a Qt CAD app this duplicates the application stack and the
  Mobile renderer loses several features Qt Quick 3D has on tablet.

### Unity 6.3 LTS

- Proprietary; seat-based subscription. Unity Personal is free with revenue and
  funding capped at $200,000 (after Unity 6); the Runtime Fee was cancelled
  (<https://support.unity.com/hc/en-us/articles/30322080156692-Cancellation-of-the-Runtime-Fee-and-Pricing-Changes>).
- URP is supported on Android; HDRP is **not** supported on Android (official
  render-pipeline feature comparison:
  <https://docs.unity.com/en-us/engine/6000.3/manual/render-pipelines/choose-a-render-pipeline/feature-comparison>).
  So the high-end HDRP/ray-tracing path is not available in an Android tablet
  build; the mobile path is URP.
- Unity as a Library supports embedding in native apps (Android/iOS/Windows
  native projects are named in the docs), with known limitations; it is aimed at
  specialist native integration
  (<https://docs.unity.com/en-us/engine/6000.3/manual/platform-specific/cross-platform-features/unityasa-library>).
- Fit: proprietary runtime, large dependency, URP is raster/baked GI on Android.
  Not proportionate for a house/facade plugin.

### Unreal Engine 5.9

- Proprietary EULA. The 5.9 EULA (effective 2026-12-10) raises the company
  revenue threshold for seat licences to $10M, keeps the 5% royalty after the
  first $1M gross revenue per product for games, and removes seat licences for
  **linear content production** (rendered video/image files) regardless of
  company size, per Epic's official announcement
  (<https://www.unrealengine.com/news/whats-changing-in-the-unreal-engine-eula-with-5-9>).
  An interactive CAD feature is not "linear content"; do not assume the
  exception applies. Legal review is required.
- Mobile: ES 3.2 is the default Android feature level, Android Vulkan is a
  high-end feature level, mobile forward/deferred shading modes exist; the
  desktop renderer on Android Vulkan is **experimental**
  (<https://dev.epicgames.com/documentation/en-us/unreal-engine/mobile-feature-levels-and-rendering-modes-in-unreal-engine>).
- Lumen on mobile: experimental from UE 5.4, only high-end Android Vulkan SM5
  profiles with the desktop renderer (e.g. Adreno 7xx, Mali G7xx, Xclipse 9xx),
  not iOS; Epic explicitly says the desktop renderer on mobile has significant
  performance cost and "we do not recommend shipping projects with it yet"
  (<https://dev.epicgames.com/documentation/en-us/unreal-engine/using-lumen-global-illumination-on-mobile-in-unreal-engine>).
  That is Lumen, not a path tracer.
- Embedding: the official "Building Unreal Engine as a Library" page I found is
  versioned 4.27 and describes a Win64 monolithic editor build
  (<https://dev.epicgames.com/documentation/en-us/unreal-engine/building-unreal-engine-as-a-library>);
  no current 5.9 official in-process embedding guide was found. Treat in-process
  embedding as unsupported/unverified.
- Server alternative: **Pixel Streaming**. The server needs Windows/Linux/macOS
  with NVIDIA NVENC, AMD AMF or Apple VideoToolbox hardware encoding; clients
  can be modern desktop/mobile browsers over WebRTC; default ports 80 and 8888;
  LAN/VPN first, STUN/TURN for internet; `-RenderOffscreen` is recommended for
  headless servers (<https://dev.epicgames.com/documentation/en-us/unreal-engine/getting-started-with-pixel-streaming-in-unreal-engine>,
  <https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-pixel-streaming-reference>).
  No latency guarantee is documented; it depends on network and GPU.

## 4. Offline physically based/path-traced renderers

- **pbrt-v4** — Apache 2.0; spectral path tracing with volumetric scattering;
  CPU by default, GPU path requires CUDA 11+ and OptiX 7.1+ (Linux/Windows);
  builds verified on Ubuntu 20.04, macOS 10.14+, Windows 10/11; no Android claim
  (<https://github.com/mmp/pbrt-v4>).
- **Mitsuba 3** — BSD-3-Clause; tested Linux x86_64, macOS aarch64/x86_64,
  Windows x86_64; LLVM CPU and CUDA/OptiX GPU; Python-first; no Android claim
  (<https://github.com/mitsuba-renderer/mitsuba3>).
- **Blender Cycles** — Cycles source is Apache 2.0 by default; Blender as an
  application is GPL and not available under other licences
  (<https://github.com/blender/blender/blob/main/intern/cycles/doc/license/readme.txt>,
  <https://github.com/blender/blender/blob/main/COPYING>). Blender's render
  feature list includes unidirectional path tracing with MIS, multi-core CPU
  SIMD and GPU rendering via NVIDIA CUDA/OptiX, AMD HIP, Intel oneAPI and Apple
  Metal (<https://www.blender.org/features/rendering/>). Headless CLI rendering
  and the `bpy` Python module are the server-friendly entry points
  (<https://docs.blender.org/manual/en/latest/advanced/command_line/render.html>,
  <https://docs.blender.org/api/current/info_advanced_blender_as_bpy.html>).
  Official Android support is not released; the Blender tablet plan (2026-11-18)
  targets high-end Android tablets and iOS, keyboard/mouse first, and notes the
  GPL/store-licence issue (<https://code.blender.org/2026/11/tablet-path-to-release/>).
  **Live Home 3D 5** ships Cycles offline rendering on Android 12+ (4 GB RAM,
  4 GB storage), showing that on-device Cycles is feasible
  (<https://www.livehome3d.com/android/live-home-3d>).
- **LuxCoreRender** — Apache 2.0; physically correct, unbiased engine; CPU and
  OpenCL/CUDA; Windows/Linux/macOS build requirements; no Android claim
  (<https://github.com/LuxCoreRender/LuxCore>,
  <https://luxcorerender.org/heterogeneous-computing/>).
- **Embree 4.5.0** — Apache 2.0 ray-tracing kernels; x86 Linux/macOS/Windows,
  ARM Linux/macOS (Apple M1), Intel GPUs; Android is not in the supported
  platform list. It is a component for a renderer, not a renderer
  (<https://github.com/RenderKit/embree>).
- **Open Image Denoise 2.5.1** — Apache 2.0; CPU x86-64/ARM64 and GPU backends;
  64-bit Windows/Linux/macOS; Android is not listed. Useful for denoising a
  custom server path tracer (<https://github.com/RenderKit/oidn>).
- **OCCT AIS GPU path tracing** — already in the desktop stack. Path tracing is
  enabled by `Graphic3d_RenderingParams::Method = Graphic3d_RM_RAYTRACING` plus
  `IsGlobalIlluminationEnabled`; it is implemented with OpenGL shaders (not
  CUDA) and is progressive
  (<https://occt3d.com/dev/content/gpu-path-tracing/>). The OCCT overview says
  ray tracing needs OpenGL 4.0+ (or 3.3+ with an extension) and is not available
  on mobile platforms; mobile 3D viewing requires OpenGL ES 2.0+ (3.1+
  recommended). `V3d_View::ToPixMap` can render the view into an offscreen image
  buffer at a requested size, but OCCT's OpenGL view needs a native window to
  initialize (<https://dev.opencascade.org/doc/occt-7.9.0/refman/html/class_v3d___view.html>;
  <https://occt3d.com/dev/content/how-proper-render-pixmap/>;
  OCCT overview graphics requirements in `dox/overview/overview.md`).
  Licence: LGPL-2.1 with exception, or commercial
  (<https://github.com/Open-Cascade-SAS/OCCT>). Worth a desktop spike, not an
  Android answer.
- **Vendor-specific ray tracing:** Apple Metal `supportsRaytracing` is available
  on iOS 14+/macOS 11+ and is Apple-only
  (<https://developer.apple.com/documentation/metal/mtldevice/supportsraytracing>).
  NVIDIA OptiX is Windows/Linux/ARM but requires NVIDIA Turing-or-newer GPUs
  (<https://developer.nvidia.com/designworks/optix/download>). AMD's documented
  Blender path is HIP; Radeon ProRender was not evaluated here. None of these
  is an Android tablet path-tracing runtime.
- **ThreeRT** — MIT; real-time path tracing on macOS/Linux with ray-tracing
  hardware; its Android host selects a raster renderer and the previous Android
  path-tracing demo is retired
  (<https://github.com/meshy-dev/ThreeRT>). Relevant as evidence that the
  Android path-tracing gap is real, not as a SketchCAD option.

### Tablet feasibility verdict

- **Interactive, photoreal-quality path tracing on Android: no**, not in
  production. The closest commercial options are experimental (Unreal Lumen on
  high-end Android, which is not path tracing) or desktop-only (ThreeRT path).
- **Offline final-frame path tracing on a high-end Android tablet: yes, but
  expensive.** Live Home 3D demonstrates Cycles on Android 12+/4 GB. The user
  waits; the process must handle multi-GB memory/asset budgets. Blender Android
  may eventually provide an app, not an embeddable library.
- **Server-side/offline remains the pragmatic default** for SketchCAD because
  the tablet must also run the CAD UI and because final images may be large
  (Live Home 3D advertises exports up to 16384×16384 pixels). Network/upload
  connectivity and privacy must be part of the product decision if SketchCAD
  sends scenes to a server.

## 5. Web-based options

- **Three.js** (MIT, <https://github.com/mrdoob/three.js/blob/dev/LICENSE>),
  **Babylon.js** (Apache 2.0, <https://github.com/BabylonJS/Babylon.js>),
  **Filament.js** (Filament's JavaScript binding, WebGL2/WebGPU per the Filament
  README). The core libraries are real-time raster/WebGL/WebGPU engines; they
  do not provide a built-in native Android path-tracing runtime. (ThreeRT is a
  separate three.js-style path tracer, see above.)
- **Qt WebEngine is not available on Android**: Qt's WebEngine docs state it
  supports only Windows, Linux and macOS
  (<https://doc.qt.io/qt-6.11/qtwebengine-deploying.html>; also the Qt 6.5
  overview archive). So a Qt tablet app cannot embed Three.js/Babylon.js via Qt
  WebEngine.
- **Qt WebView** exists for Android/iOS and uses native platform web views; on
  Android that is the system WebView. Qt documents that overlapping a WebView
  with other QML components is unsupported and events do not propagate through
  Qt's system (<https://doc.qt.io/qt-6/qtwebview-index.html>). Licence:
  LGPLv3/GPLv2/commercial. This makes a WebView-embedded three.js view a
  full-area/separate-view component, not an ordinary QML item; WebGL support and
  performance depend on the system WebView.
- **ThreeRT** is web-adjacent, MIT, and has a native runtime, but Android path
  tracing is explicitly retired; Android host is raster
  (<https://github.com/meshy-dev/ThreeRT>).
- Verdict: web renderers are not a path to native Qt/Android embedding. Use them
  only for an optional HTML preview/help surface, not for the facade renderer.

## 6. Server/cloud rendering

- **Server-side offline renderer** (Cycles/Mitsuba/pbrt/LuxCore) launched as a
  separate process, receiving an exported scene (e.g. glTF or the plugin's JSON
  plus PBR parameters and camera), returning an image. Blender's `bpy` module is
  explicitly described as a way to use Blender in studio pipelines and web
  services (<https://docs.blender.org/api/current/info_advanced_blender_as_bpy.html>).
  The renderer's GPL (for Blender) does not have to be linked into SketchCAD if
  it runs as a separate process; this is an architecture choice, not legal
  advice. Cycles source is Apache 2.0.
- **Unreal Pixel Streaming** — official docs: GPU-encoded WebRTC stream to
  browsers, including mobile; needs NVENC/AMF/VideoToolbox server hardware,
  Windows/Linux/macOS; LAN/VPN first; STUN/TURN for internet; default ports
  80/8888; `-RenderOffscreen`; no documented latency guarantee
  (<https://dev.epicgames.com/documentation/en-us/unreal-engine/getting-started-with-pixel-streaming-in-unreal-engine>,
  <https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-pixel-streaming-reference>).
  This is a remote interactive viewport, not an offline final-image API; it adds
  a persistent GPU server and network dependency.
- **NVIDIA Omniverse** — as of May 2026, free for development and production use
  with no NVIDIA AI Enterprise subscription; enterprise support is paid
  (<https://docs.omniverse.nvidia.com/guide-sdg/latest/common/NVIDIA_Omniverse_License_Agreement.html>).
  It is a USD/3D platform and server stack, not a drop-in Qt tablet widget. Not
  recommended for this plugin's scope.
- **Connectivity/latency:** offline rendering tolerates latency but requires
  upload/download of scene and image; interactive streaming requires a
  low-latency network and a GPU per session. The Qt docs do not provide an
  offline renderer; Qt Quick 3D is a local renderer. For The tablet-first
  product, keep the interactive facade view local and make "final render"
  explicitly online/offline (server or desktop) in the UI.

## 7. Other embeddable C++ renderers

- **bgfx** — BSD-2-Clause; Android 4.0+, OpenGL ES 3.0+, Vulkan, WebGPU, Metal
  and other backends; explicitly "bring your own engine" — no built-in PBR
  material system or scene pipeline
  (<https://github.com/bkaradzic/bgfx>). Licence-friendly, but you implement
  PBR/shadows/IBL yourself.
- **Magnum** — MIT; Linux/Windows/macOS/iOS/Android/Web; OpenGL/OpenGL ES/WebGL
  APIs per README; modular graphics middleware, not a PBR engine
  (<https://github.com/mosra/magnum>).
- **Ogre3D** — MIT; PBR, shadows, Vulkan/Direct3D/OpenGL, Android sample
  browser on F-Droid; scene-oriented renderer with a larger API surface
  (<https://github.com/OGRECave/ogre>). Qt integration would be custom.
- **VTK** — BSD-3-Clause; cross-platform including mobile; visualization
  toolkit, not photoreal
  (<https://vtk.org/about/>).
- **Qt RHI** — part of Qt GUI; OpenGL/OpenGL ES, Direct3D 11/12, Metal, Vulkan;
  graphics API abstraction with buffers/textures/pipelines and backend feature
  flags. It explicitly warns that QRhi classes have limited source/binary
  compatibility guarantees and must be included with the `rhi` prefix via
  `Qt::GuiPrivate` (<https://doc.qt.io/qt-6.12/qrhi.html>). It is the right tool
  if the team wants a bespoke PBR renderer inside Qt, but it provides no
  materials, lights, IBL or asset pipeline.
- **OCCT AIS** — visualization and offscreen stills via `V3d_View::ToPixMap`;
  raster PBR and desktop-only GPU path tracing (see section 4). Not a general
  photoreal production renderer.

## Recommendation for SketchCAD's house/facade plugin

1. **Keep the existing QPainter/elevation preview as a fast fallback, and
   replace only the 3D facade preview with Qt Quick 3D** (desktop first, then
   Android) — *provided the project accepts GPLv3 for Qt Quick 3D or buys
   commercial Qt*. Use a `View3D` in the house page:
   - generate the battens, panels, corners, J-profile and drip cap as
     `QQuick3DGeometry` in C++ or QML `Model`s (the facade model is already
     parametric and deterministic);
   - one `PrincipledMaterial` per part type with manufacturer colours and
     measured/estimated roughness/metalness, normal maps for the panel texture
     later;
   - a prefiltered HDR light probe baked at build time (Balsam/`ktx` or
     `qt_add_lightprobe_images`) plus a directional sun with shadows; enable
     SSAO and TAA; expose SSGI/SSR only as a high-quality toggle because Qt
     documents a large GPU cost;
   - minimum OpenGL ES 3.0 on Android (GLES 2.0 loses the realism features);
   - for static facade-only stills on desktop, evaluate Qt Quick 3D's baked
     lightmaps; remember they are static and require a separate bake step.
2. **If the project cannot be GPLv3/non-commercial, do not adopt Qt Quick 3D
   without a commercial Qt licence.** The fallback order is:
   - **Filament** (Apache 2.0) for the interactive tablet renderer, after a
     time-boxed spike that proves offscreen `RenderTarget` → Qt RHI/native
     texture → Qt Quick display on an ARM64 Android device;
   - **Qt RHI custom PBR** if Filament interop fails; more work, but LGPL/Qt
     terms and full control;
   - consider **Qt 3D** only as an LGPL stop-gap if its PBR/realism feature set
     is sufficient.
3. **Final images: server-side/offline path tracing, not on-tablet.** Shortlist:
   - **Blender Cycles headless or `bpy`** — broadest material/lighting ecosystem,
     Cycles Apache 2.0, proven offline on Android by Live Home 3D; run it as a
     separate process/service to isolate GPL and app-lifecycle concerns;
   - **Mitsuba 3** (BSD-3, Python-first, differentiable) if a compact in-house
     pipeline is preferred;
   - **pbrt-v4** (Apache 2.0) if the team wants a reference/spectral path tracer
     and is comfortable with its scene format;
   - **OIDN** (Apache 2.0) for denoising in a custom server pipeline;
   - **OCCT path tracing** only as a desktop spike: already present, no new
     dependency, but OpenGL-desktop-only, progressive and not on mobile.
4. **On-device offline path tracing is a later R&D item, not a v1 promise.**
   Live Home 3D shows it can ship on Android 12+/4 GB, but there is no official
   Android build of Cycles, Mitsuba, pbrt or Embree/OIDN; Blender's Android build
   is an unreleased app project; ThreeRT's Android path tracing is retired.
   Gate any work on a specific high-end tablet, memory/thermal budgets, and a
   separate specification and issue.
5. **Do not embed a full game engine for this plugin.** Godot's mobile renderer
   drops SSAO/TAA/SSR, Unity's HDRP is unavailable on Android and its runtime is
   proprietary, Unreal is oversized and its in-process embedding path is
   unverified; Unity as a Library, Godot AAR/LibGodot and Unreal Pixel Streaming
   are all larger commitments than the facade feature justifies.

## Verified limitations and uncertain points

Verified:

- Qt Quick 3D is GPLv3/commercial, **not LGPLv3**; Qt 3D is LGPLv3/GPLv2/
  commercial (<https://doc.qt.io/qt-6/licensing.html>,
  <https://doc.qt.io/qt-6/qt3d-index.html>).
- Qt Quick 3D runtime is raster; its lightmap baker uses path tracing; no frame
  path tracer is documented
  (<https://doc.qt.io/qt-6/qtquick3d-architecture.html>,
  <https://doc.qt.io/qt-6/quick3d-lightmap.html>).
- Qt Quick 3D GLES 2.0 lacks IBL/shadows/SSAO/MSAA; GLES 3.0 recommended
  (<https://doc.qt.io/qt-6/qtquick3d-requirements.html>).
- Qt WebEngine supports only Windows, Linux and macOS; Qt WebView on Android uses
  the system WebView and cannot overlap QML items
  (<https://doc.qt.io/qt-6.11/qtwebengine-deploying.html>,
  <https://doc.qt.io/qt-6/qtwebview-index.html>).
- Filament is Apache 2.0 and has Android AAR releases; offscreen rendering uses
  `RenderTarget`; no official Qt bridge is documented.
- Godot Mobile renderer lacks SSAO/TAA/SSR/SSIL/VoxelGI/SDFGI; Godot
  embedding is Android AAR/library, LibGodot desktop-only in 4.8.
- Unity URP is supported on Android, HDRP is not; Runtime Fee cancelled; Personal
  cap $200k.
- Unreal mobile has ES 3.2 default and Vulkan; Lumen on mobile is experimental
  on high-end Android with the desktop renderer; Pixel Streaming requires
  GPU-encoded hardware and browsers.
- pbrt-v4/Mitsuba/LuxCore/Embree/OIDN do not list Android; pbrt GPU is
  CUDA/OptiX-only; Mitsuba GPU is CUDA/OptiX-only.
- Blender application is GPL, Cycles source is Apache 2.0; Blender tablet support
  is an in-progress plan, not released; Live Home 3D 5 ships Cycles on Android
  12+.
- OCCT ray tracing requires desktop OpenGL and is not available on mobile; AIS
  viewer on mobile uses GLES (3.1+ recommended).

Uncertain / needs a spike or legal review:

- Actual frame rate, thermal throttling and memory of Qt Quick 3D or Filament on
  SketchCAD's target Android tablet; no device benchmarks are in the official
  docs, and SketchCAD's Android build has not built OCCT/3D yet.
- Whether Filament's offscreen texture can be shared with Qt 6.12's RHI/Android
  surface cleanly and in which backend; no official integration exists.
- Whether the SketchCAD facade scene can be exported to Cycles/Mitsuba/pbrt
  losslessly (UVs, normals, PBR parameters, openings, per-panel materials) and
  what the server round-trip latency will be.
- Exact Unity Pro pricing and current Unreal 5.9 EULA wording for non-game
  products; only the official announcements were used here. Legal review needed.
- Current official Unreal 5.9 in-process library support; the only official
  "Unreal Engine as a Library" page found is 4.27.
- Whether OCCT's progressive path tracer can run fully headless/offscreen for a
  final still (OCCT needs a native window to initialise the OpenGL view) and
  whether its quality is acceptable for facades.
- Blender Android release timing/visibility; the official blog gives targets,
  not a release date.
- How Live Home 3D integrates Cycles on Android (embedded library vs processes,
  threading, memory management) is not documented; it is an existence proof,
  not a reusable integration recipe.
- Whether the tablet target's GLES/Vulkan driver meets Qt Quick 3D's GLES 3.0
  feature expectations for IBL/shadows/SSAO/SSGI/SSR (especially low-end
  devices). Use per-device feature checking and fall back to a raster preview.

## Primary sources (all accessed 2026-12-19)

Qt:

- <https://doc.qt.io/qt-6/qtquick3d-index.html> — Qt Quick 3D, licence and module overview (Qt 6.12.1)
- <https://doc.qt.io/qt-6/licensing.html> — Qt licensing, GPL-only module list
- <https://doc.qt.io/qt-6/qtquick3d-requirements.html> — graphics APIs and GLES limits
- <https://doc.qt.io/qt-6/qtquick3d-architecture.html> — raster render pipeline
- <https://doc.qt.io/qt-6/qml-qtquick3d-sceneenvironment.html> — AA, AO, IBL, tonemapping
- <https://doc.qt.io/qt-6/qml-qtquick3d-helpers-extendedsceneenvironment.html> — SSGI/SSR/post effects
- <https://doc.qt.io/qt-6/qml-qtquick3d-principledmaterial.html> — PBR material
- <https://doc.qt.io/qt-6/quick3d-asset-conditioning-ibl.html> — IBL/prefiltering
- <https://doc.qt.io/qt-6/quick3d-shadow-mapping.html> — shadows/CSM
- <https://doc.qt.io/qt-6/quick3d-lightmap.html> — path-traced baked lightmaps
- <https://doc.qt.io/qt-6/qtquick3d-custom.html> — custom materials/effects/geometry
- <https://doc.qt.io/qt-6/qtquick3d-userpasses.html> — user-defined render passes
- <https://doc.qt.io/qt-6/qtquick3d-tool-balsam.html> — asset import
- <https://doc.qt.io/qt-6/qml-qtquick3d-assetutils-runtimeloader.html> — runtime glTF/OBJ
- <https://doc.qt.io/qt-6/android.html> — Qt for Android lists Qt Quick 3D
- <https://doc.qt.io/qt-6.12/supported-platforms.html> — Android versions/ABIs
- <https://doc.qt.io/qt-6/qquickrendercontrol.html> — offscreen Qt Quick
- <https://doc.qt.io/qt-6.12/qrhi.html> — Qt RHI backends and API stability warning
- <https://doc.qt.io/qt-6/qt3d-index.html> — Qt 3D licence, Android support
- <https://doc.qt.io/qt-6.11/qtwebengine-deploying.html> — WebEngine target platforms
- <https://doc.qt.io/qt-6/qtwebview-index.html> — WebView platforms and limitations

Filament:

- <https://github.com/google/filament> — platforms, backends, features, offscreen/SwapChain
- <https://github.com/google/filament/blob/main/LICENSE> — Apache 2.0
- <https://github.com/google/filament/releases/tag/v1.82.0> — release date/artifacts
- <https://google.github.io/filament/dup/android_samples.html> — Android offscreen texture-target sample

Godot:

- <https://godotengine.org/license/> — MIT
- <https://docs.godotengine.org/en/stable/tutorials/rendering/renderers.html> — renderer feature comparison
- <https://docs.godotengine.org/en/stable/tutorials/platform/android/android_library.html> — Android library
- <https://godotengine.org/releases/4.6/> — LibGodot initial desktop support
- <https://godotengine.org/releases/4.8/> — AAR export, LibGodot desktop-only note
- <https://godotengine.org/versions.json> — Godot 4.8 stable release date 2026-12-10

Unity:

- <https://docs.unity.com/en-us/engine/6000.3/manual/platform-specific/cross-platform-features/unityasa-library> — Unity as a Library
- <https://docs.unity.com/en-us/engine/6000.3/manual/render-pipelines/choose-a-render-pipeline/feature-comparison> — URP/HDRP platform support
- <https://support.unity.com/hc/en-us/articles/30322080156692-Cancellation-of-the-Runtime-Fee-and-Pricing-Changes> — pricing/runtime fee

Unreal:

- <https://dev.epicgames.com/documentation/en-us/unreal-engine/using-lumen-global-illumination-on-mobile-in-unreal-engine> — Lumen on mobile
- <https://dev.epicgames.com/documentation/en-us/unreal-engine/mobile-feature-levels-and-rendering-modes-in-unreal-engine> — mobile renderer modes
- <https://dev.epicgames.com/documentation/en-us/unreal-engine/getting-started-with-pixel-streaming-in-unreal-engine> — Pixel Streaming
- <https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-pixel-streaming-reference> — hardware/ports/encode
- <https://www.unrealengine.com/news/whats-changing-in-the-unreal-engine-eula-with-5-9> — 5.9 EULA announcement
- <https://dev.epicgames.com/documentation/en-us/unreal-engine/building-unreal-engine-as-a-library> — engine as a library (4.27)

Offline renderers and accelerators:

- <https://github.com/mmp/pbrt-v4> and <https://github.com/mmp/pbrt-v4/blob/master/LICENSE.txt> — pbrt-v4, Apache 2.0
- <https://github.com/mitsuba-renderer/mitsuba3> and its LICENSE — Mitsuba 3, BSD-3-Clause
- <https://www.blender.org/features/rendering/> — Cycles features/GPU backends
- <https://github.com/blender/blender/blob/main/COPYING> — GPL
- <https://github.com/blender/blender/blob/main/intern/cycles/doc/license/readme.txt> — Cycles Apache 2.0
- <https://docs.blender.org/manual/en/latest/advanced/command_line/render.html> — headless rendering
- <https://docs.blender.org/api/current/info_advanced_blender_as_bpy.html> — bpy module
- <https://code.blender.org/2026/11/tablet-path-to-release/> — Blender on tablet plan
- <https://www.livehome3d.com/android/live-home-3d> — Cycles on Android 12+/4 GB
- <https://github.com/LuxCoreRender/LuxCore> and <https://luxcorerender.org/heterogeneous-computing/> — LuxCore
- <https://github.com/RenderKit/embree> — Embree platforms
- <https://github.com/RenderKit/oidn> — OIDN platforms
- <https://github.com/Open-Cascade-SAS/OCCT> — OCCT licence
- <https://occt3d.com/dev/content/gpu-path-tracing/> — OCCT path tracing setup/OpenGL shaders
- <https://dev.opencascade.org/doc/occt-7.9.0/refman/html/class_v3d___view.html> — V3d_View::ToPixMap
- <https://occt3d.com/dev/content/how-proper-render-pixmap/> — Open CASCADE forum on window/OpenGL initialization for ToPixMap
- <https://developer.apple.com/documentation/metal/mtldevice/supportsraytracing> — Metal ray tracing availability
- <https://developer.nvidia.com/designworks/optix/download> — OptiX platforms

Web and streaming:

- <https://github.com/mrdoob/three.js/blob/dev/LICENSE> — three.js MIT
- <https://github.com/BabylonJS/Babylon.js> — Babylon.js Apache 2.0
- <https://github.com/meshy-dev/ThreeRT> — ThreeRT MIT; Android raster, retired path demo
- <https://docs.omniverse.nvidia.com/guide-sdg/latest/common/NVIDIA_Omniverse_License_Agreement.html> — Omniverse licence

Other embeddable renderers:

- <https://github.com/bkaradzic/bgfx> — bgfx BSD-2-Clause, platforms/backends
- <https://github.com/mosra/magnum> — Magnum MIT, platforms
- <https://github.com/OGRECave/ogre> — Ogre MIT, PBR, Android sample
- <https://vtk.org/about/> — VTK BSD-3, mobile

#include "house_filament_abi.h"

#include <filament/Camera.h>
#include <filament/Engine.h>
#include <filament/IndirectLight.h>
#include <filament/IndexBuffer.h>
#include <filament/LightManager.h>
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <filament/RenderTarget.h>
#include <filament/RenderableManager.h>
#include <filament/Renderer.h>
#include <filament/Scene.h>
#include <filament/Skybox.h>
#include <filament/SwapChain.h>
#include <filament/Texture.h>
#include <filament/TransformManager.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include <filament/VertexBuffer.h>

#include <filament-iblprefilter/IBLPrefilterContext.h>
#include <stb_image.h>

#include <utils/EntityManager.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#ifndef SKETCHCAD_FILAMENT_MATERIAL
#error "SKETCHCAD_FILAMENT_MATERIAL must point to the compiled material"
#endif
#ifndef SKETCHCAD_HDRI_PATH
#define SKETCHCAD_HDRI_PATH ""
#endif

using namespace filament;
using namespace filament::math;
using utils::Entity;

namespace {

constexpr int kKindCount = 7;
constexpr int kGroundMesh = 7;
constexpr int kMeshCount = 8;
constexpr int kMaxDimension = 8192;
constexpr float kEnvironmentIntensity = 30000.0f;
constexpr float kSunIntensity = 80000.0f;
constexpr float kFillIntensity = 10000.0f;

const uint32_t kColors[kKindCount] = {
    0x9aa5b1,  // wall
    0xb98a4f,  // batten
    0xa97b43,  // framing
    0xd9d0bd,  // panel
    0xece7dd,  // corner
    0xf4f4f4,  // J-profile
    0x59606b,  // drip cap
};
const float kRoughness[kKindCount] = {0.85f, 0.80f, 0.80f, 0.65f,
                                      0.60f, 0.35f, 0.55f};
constexpr uint32_t kGroundColor = 0x7f8c63;

struct Vertex {
  float3 position;
  float4 tangent;
};

struct Mesh {
  std::vector<Vertex> vertices;
  std::vector<uint32_t> indices;
};

struct Built {
  Entity entity;
  VertexBuffer* vertex_buffer = nullptr;
  IndexBuffer* index_buffer = nullptr;
  MaterialInstance* instance = nullptr;
};

struct Readback {
  std::vector<uint8_t>* pixels = nullptr;
  size_t expected = 0;
  bool done = false;
};

void set_error(char* buffer, int capacity, const std::string& text) {
  if (!buffer || capacity <= 0) return;
  const int count = std::min(static_cast<int>(text.size()), capacity - 1);
  std::memcpy(buffer, text.data(), static_cast<size_t>(count));
  buffer[count] = '\0';
}

std::string with_exception(const char* prefix, const std::exception& error) {
  std::string text = prefix;
  text += ": ";
  text += error.what();
  return text;
}

float srgb_to_linear(float channel) {
  return channel <= 0.04045f ? channel / 12.92f
                             : std::pow((channel + 0.055f) / 1.055f, 2.4f);
}

float4 hex_color(uint32_t rgb) {
  const float r = static_cast<float>((rgb >> 16) & 0xff) / 255.0f;
  const float g = static_cast<float>((rgb >> 8) & 0xff) / 255.0f;
  const float b = static_cast<float>(rgb & 0xff) / 255.0f;
  return {srgb_to_linear(r), srgb_to_linear(g), srgb_to_linear(b), 1.0f};
}

float4 normal_quaternion(float3 normal) {
  if (normal.x > 0.5f) return {0.0f, 0.7071068f, 0.0f, 0.7071068f};
  if (normal.x < -0.5f) return {0.0f, -0.7071068f, 0.0f, 0.7071068f};
  if (normal.y > 0.5f) return {-0.7071068f, 0.0f, 0.0f, 0.7071068f};
  if (normal.y < -0.5f) return {0.7071068f, 0.0f, 0.0f, 0.7071068f};
  if (normal.z < -0.5f) return {0.0f, 1.0f, 0.0f, 0.0f};
  return {0.0f, 0.0f, 0.0f, 1.0f};
}

void add_quad(Mesh& mesh, float3 a, float3 b, float3 c, float3 d,
              float3 normal) {
  const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
  const float4 tangent = normal_quaternion(normal);
  mesh.vertices.push_back({a, tangent});
  mesh.vertices.push_back({b, tangent});
  mesh.vertices.push_back({c, tangent});
  mesh.vertices.push_back({d, tangent});
  mesh.indices.push_back(base + 0);
  mesh.indices.push_back(base + 1);
  mesh.indices.push_back(base + 2);
  mesh.indices.push_back(base + 0);
  mesh.indices.push_back(base + 2);
  mesh.indices.push_back(base + 3);
}

void add_box(Mesh& mesh, const sketchcad::FacadeBox& box) {
  const float x0 = static_cast<float>(box.x0);
  const float y0 = static_cast<float>(box.y0);
  const float z0 = static_cast<float>(box.z0);
  const float x1 = static_cast<float>(box.x1);
  const float y1 = static_cast<float>(box.y1);
  const float z1 = static_cast<float>(box.z1);
  add_quad(mesh, {x1, y0, z1}, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1},
           {1, 0, 0});
  add_quad(mesh, {x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0},
           {-1, 0, 0});
  add_quad(mesh, {x0, y1, z0}, {x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0},
           {0, 1, 0});
  add_quad(mesh, {x0, y0, z1}, {x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1},
           {0, -1, 0});
  add_quad(mesh, {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1},
           {0, 0, 1});
  add_quad(mesh, {x1, y0, z0}, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0},
           {0, 0, -1});
}

void on_read_pixels(void* buffer, size_t size, void* user) {
  auto* readback = static_cast<Readback*>(user);
  if (readback && readback->pixels && size == readback->expected) {
    std::memcpy(readback->pixels->data(), buffer, size);
    readback->done = true;
  }
  std::free(buffer);
}

bool read_file(const char* path, std::vector<uint8_t>* out) {
  std::FILE* file = std::fopen(path, "rb");
  if (!file) return false;
  std::fseek(file, 0, SEEK_END);
  const long size = std::ftell(file);
  if (size <= 0) {
    std::fclose(file);
    return false;
  }
  std::fseek(file, 0, SEEK_SET);
  out->resize(static_cast<size_t>(size));
  const size_t read = std::fread(out->data(), 1, out->size(), file);
  std::fclose(file);
  return read == out->size();
}

struct SceneState {
  Engine* engine = nullptr;
  Renderer* renderer = nullptr;
  Scene* scene = nullptr;
  View* view = nullptr;
  Texture* color = nullptr;
  Texture* depth = nullptr;
  RenderTarget* target = nullptr;
  SwapChain* swap_chain = nullptr;
  Material* material = nullptr;
  Skybox* skybox = nullptr;
  IndirectLight* indirect = nullptr;
  Texture* equirect = nullptr;
  Texture* environment = nullptr;
  Texture* reflections = nullptr;
  Entity camera_entity;
  Entity key_entity;
  Entity fill_entity;
  bool has_camera = false;
  bool has_key = false;
  bool has_fill = false;
  std::vector<Built> built;

  ~SceneState() { cleanup(); }

  void cleanup() noexcept {
    if (!engine) return;
    for (const Built& item : built) {
      if (!item.entity.isNull()) engine->destroy(item.entity);
      if (item.vertex_buffer) engine->destroy(item.vertex_buffer);
      if (item.index_buffer) engine->destroy(item.index_buffer);
      if (item.instance) engine->destroy(item.instance);
    }
    built.clear();
    if (skybox) engine->destroy(skybox);
    if (indirect) engine->destroy(indirect);
    if (environment) engine->destroy(environment);
    if (reflections) engine->destroy(reflections);
    if (equirect) engine->destroy(equirect);
    if (has_key) engine->destroy(key_entity);
    if (has_fill) engine->destroy(fill_entity);
    if (has_camera) {
      engine->destroyCameraComponent(camera_entity);
      engine->destroy(camera_entity);
    }
    if (target) engine->destroy(target);
    if (color) engine->destroy(color);
    if (depth) engine->destroy(depth);
    if (swap_chain) engine->destroy(swap_chain);
    if (scene) engine->destroy(scene);
    if (view) engine->destroy(view);
    if (renderer) engine->destroy(renderer);
    if (material) engine->destroy(material);
    Engine::destroy(&engine);
  }
};


bool box_is_valid(const sketchcad::FacadeBox& box) {
  const double values[] = {box.x0, box.y0, box.z0, box.x1, box.y1, box.z1};
  for (const double value : values) {
    if (!std::isfinite(value)) return false;
  }
  return box.x0 <= box.x1 && box.y0 <= box.y1 && box.z0 <= box.z1;
}

}  // namespace

extern "C" int sketchcad_house_filament_render(
    const sketchcad::FacadeBox* boxes, int box_count, int width, int height,
    const char* hdri_path, const SketchcadFilamentCamera* camera_params,
    unsigned char** out_rgba, int* out_width, int* out_height,
    char* error, int error_capacity) {
  if (out_rgba) *out_rgba = nullptr;
  if (out_width) *out_width = 0;
  if (out_height) *out_height = 0;
  if (error && error_capacity > 0) error[0] = '\0';

  if (!boxes || box_count <= 0) {
    set_error(error, error_capacity, "no facade boxes");
    return 0;
  }
  if (!out_rgba || !out_width || !out_height) {
    set_error(error, error_capacity, "missing output pointers");
    return 0;
  }
  if (width <= 0 || height <= 0 || width > kMaxDimension ||
      height > kMaxDimension) {
    set_error(error, error_capacity, "invalid render size");
    return 0;
  }
#if defined(__linux__) && !defined(__ANDROID__)
  if (!std::getenv("DISPLAY")) {
    set_error(error, error_capacity, "no X11 display for Filament/GLX");
    return 0;
  }
#endif

  try {
    std::array<Mesh, kMeshCount> meshes;
    constexpr float kLarge = 1.0e9f;
    float3 minimum{kLarge, kLarge, kLarge};
    float3 maximum{-kLarge, -kLarge, -kLarge};
    for (int i = 0; i < box_count; ++i) {
      const sketchcad::FacadeBox& box = boxes[i];
      if (!box_is_valid(box)) {
        set_error(error, error_capacity, "invalid facade box");
        return 0;
      }
      const int kind = static_cast<int>(box.kind);
      if (kind < 0 || kind >= kKindCount) {
        set_error(error, error_capacity, "unknown facade box kind");
        return 0;
      }
      add_box(meshes[static_cast<size_t>(kind)], box);
      minimum = min(minimum, float3{static_cast<float>(box.x0),
                                    static_cast<float>(box.y0),
                                    static_cast<float>(box.z0)});
      maximum = max(maximum, float3{static_cast<float>(box.x1),
                                    static_cast<float>(box.y1),
                                    static_cast<float>(box.z1)});
    }

    const float3 span = maximum - minimum;
    const float ground_extent = std::max(span.x, span.z) * 4.0f + 3000.0f;
    const float ground_y = minimum.y - 1.0f;
    add_quad(meshes[kGroundMesh],
             {minimum.x - ground_extent, ground_y, minimum.z - ground_extent},
             {minimum.x - ground_extent, ground_y, maximum.z + ground_extent},
             {maximum.x + ground_extent, ground_y, maximum.z + ground_extent},
             {maximum.x + ground_extent, ground_y, minimum.z - ground_extent},
             {0, 1, 0});

    SceneState state;
    state.engine = Engine::Builder().backend(Engine::Backend::OPENGL).build();
    if (!state.engine) {
      set_error(error, error_capacity, "Filament engine creation failed");
      return 0;
    }
    state.renderer = state.engine->createRenderer();
    state.scene = state.engine->createScene();
    state.view = state.engine->createView();
    if (!state.renderer || !state.scene || !state.view) {
      set_error(error, error_capacity, "Filament scene creation failed");
      return 0;
    }
    state.view->setPostProcessingEnabled(true);
    MultiSampleAntiAliasingOptions msaa;
    msaa.enabled = true;
    msaa.sampleCount = 4;
    state.view->setMultiSampleAntiAliasingOptions(msaa);

    std::vector<uint8_t> package;
    if (!read_file(SKETCHCAD_FILAMENT_MATERIAL, &package)) {
      set_error(error, error_capacity, "Filament material is not readable");
      return 0;
    }
    state.material = Material::Builder()
                         .package(package.data(), package.size())
                         .build(*state.engine);
    if (!state.material) {
      set_error(error, error_capacity, "Filament material build failed");
      return 0;
    }
    utils::EntityManager& entity_manager = state.engine->getEntityManager();
    for (size_t mesh_index = 0; mesh_index < kMeshCount; ++mesh_index) {
      const Mesh& mesh = meshes[mesh_index];
      if (mesh.vertices.empty()) continue;
      VertexBuffer* vertex_buffer =
          VertexBuffer::Builder()
              .vertexCount(static_cast<uint32_t>(mesh.vertices.size()))
              .bufferCount(1)
              .attribute(VertexAttribute::POSITION, 0,
                         VertexBuffer::AttributeType::FLOAT3, 0, sizeof(Vertex))
              .attribute(VertexAttribute::TANGENTS, 0,
                         VertexBuffer::AttributeType::FLOAT4,
                         offsetof(Vertex, tangent), sizeof(Vertex))
              .build(*state.engine);
      auto* vertices = new std::vector<Vertex>(mesh.vertices);
      vertex_buffer->setBufferAt(
          *state.engine, 0,
          VertexBuffer::BufferDescriptor(
              vertices->data(), vertices->size() * sizeof(Vertex),
              [](void*, size_t, void* user) {
                delete static_cast<std::vector<Vertex>*>(user);
              },
              vertices));
      IndexBuffer* index_buffer =
          IndexBuffer::Builder()
              .indexCount(static_cast<uint32_t>(mesh.indices.size()))
              .bufferType(IndexBuffer::IndexType::UINT)
              .build(*state.engine);
      auto* indices = new std::vector<uint32_t>(mesh.indices);
      index_buffer->setBuffer(
          *state.engine,
          IndexBuffer::BufferDescriptor(
              indices->data(), indices->size() * sizeof(uint32_t),
              [](void*, size_t, void* user) {
                delete static_cast<std::vector<uint32_t>*>(user);
              },
              indices));
      MaterialInstance* instance = state.material->createInstance();
      instance->setParameter(
          "baseColor",
          hex_color(mesh_index == kGroundMesh ? kGroundColor
                                              : kColors[mesh_index]));
      instance->setParameter(
          "roughness", mesh_index == kGroundMesh ? 0.95f
                                                 : kRoughness[mesh_index]);
      instance->setParameter("metallic", 0.0f);
      Entity entity = entity_manager.create();
      state.built.push_back({entity, vertex_buffer, index_buffer, instance});
      float3 mesh_min{kLarge, kLarge, kLarge};
      float3 mesh_max{-kLarge, -kLarge, -kLarge};
      for (const Vertex& vertex : mesh.vertices) {
        mesh_min = min(mesh_min, vertex.position);
        mesh_max = max(mesh_max, vertex.position);
      }
      RenderableManager::Builder(1)
          .boundingBox({mesh_min, mesh_max})
          .material(0, instance)
          .geometry(0, RenderableManager::PrimitiveType::TRIANGLES,
                    vertex_buffer, index_buffer, 0,
                    static_cast<uint32_t>(mesh.indices.size()))
          .culling(true)
          .receiveShadows(true)
          .castShadows(mesh_index != kGroundMesh)
          .build(*state.engine, entity);
      state.scene->addEntity(entity);
    }

    // Environment: load the HDRI, prefilter it for PBR and use the same
    // cubemap as the skybox. The image is flipped vertically because Filament
    // expects the opposite row order to stb_image.
    const std::string hdri =
        (hdri_path && *hdri_path) ? std::string(hdri_path)
                                  : std::string(SKETCHCAD_HDRI_PATH);
    if (hdri.empty()) {
      set_error(error, error_capacity, "HDRI path is empty");
      return 0;
    }
    int hdr_width = 0;
    int hdr_height = 0;
    int hdr_channels = 0;
    float* hdr_raw = stbi_loadf(hdri.c_str(), &hdr_width, &hdr_height,
                                &hdr_channels, 3);
    if (!hdr_raw) {
      set_error(error, error_capacity, "HDRI load failed: " + hdri);
      return 0;
    }
    struct StbiFree {
      void operator()(float* data) const { stbi_image_free(data); }
    };
    std::unique_ptr<float, StbiFree> hdr(hdr_raw);
    if (hdr_width <= 0 || hdr_height <= 0 ||
        hdr_width != hdr_height * 2) {
      set_error(error, error_capacity, "HDRI is not equirectangular");
      return 0;
    }
    state.equirect = Texture::Builder()
                         .width(static_cast<uint32_t>(hdr_width))
                         .height(static_cast<uint32_t>(hdr_height))
                         .levels(0xff)
                         .format(Texture::InternalFormat::R11F_G11F_B10F)
                         .sampler(Texture::Sampler::SAMPLER_2D)
                         .usage(Texture::Usage::DEFAULT |
                                Texture::Usage::GEN_MIPMAPPABLE)
                         .build(*state.engine);
    const size_t hdr_size = static_cast<size_t>(hdr_width) * hdr_height * 3 *
                            sizeof(float);
    Texture::PixelBufferDescriptor hdr_buffer(
        hdr.get(), hdr_size, Texture::Format::RGB, Texture::Type::FLOAT,
        [](void* data, size_t, void*) { stbi_image_free(data); });
    hdr.release();
    state.equirect->setImage(*state.engine, 0, std::move(hdr_buffer));

    {
      IBLPrefilterContext prefilter_context(*state.engine);
      IBLPrefilterContext::EquirectangularToCubemap to_cubemap(
          prefilter_context);
      state.environment = to_cubemap(state.equirect);
      IBLPrefilterContext::SpecularFilter specular_filter(prefilter_context);
      state.reflections = specular_filter(state.environment);
    }
    state.engine->destroy(state.equirect);
    state.equirect = nullptr;
    if (!state.environment || !state.reflections) {
      set_error(error, error_capacity, "HDRI prefilter failed");
      return 0;
    }
    state.engine->flushAndWait();
    const bool orthographic = camera_params && camera_params->orthographic;
    if (orthographic) {
      const float bg_r = std::isfinite(camera_params->background[0])
                             ? static_cast<float>(camera_params->background[0])
                             : 0.875f;
      const float bg_g = std::isfinite(camera_params->background[1])
                             ? static_cast<float>(camera_params->background[1])
                             : 0.906f;
      const float bg_b = std::isfinite(camera_params->background[2])
                             ? static_cast<float>(camera_params->background[2])
                             : 0.933f;
      state.skybox = Skybox::Builder()
                         .color({bg_r, bg_g, bg_b, 1.0f})
                         .build(*state.engine);
    } else {
      state.skybox =
          Skybox::Builder().environment(state.environment).build(*state.engine);
    }
    state.indirect = IndirectLight::Builder()
                         .reflections(state.reflections)
                         .intensity(kEnvironmentIntensity)
                         .build(*state.engine);
    if (!state.skybox || !state.indirect) {
      set_error(error, error_capacity, "HDRI environment build failed");
      return 0;
    }
    state.scene->setSkybox(state.skybox);
    state.scene->setIndirectLight(state.indirect);

    state.key_entity = entity_manager.create();
    state.has_key = true;
    LightManager::ShadowOptions shadow_options;
    shadow_options.mapSize = 2048;
    LightManager::Builder(LightManager::Type::DIRECTIONAL)
        .color({1.0f, 0.96f, 0.9f})
        .intensity(kSunIntensity)
        .direction({0.5f, -0.7f, -0.5f})
        .castShadows(true)
        .shadowOptions(shadow_options)
        .build(*state.engine, state.key_entity);
    state.scene->addEntity(state.key_entity);

    state.fill_entity = entity_manager.create();
    state.has_fill = true;
    LightManager::Builder(LightManager::Type::DIRECTIONAL)
        .color({0.65f, 0.75f, 1.0f})
        .intensity(kFillIntensity)
        .direction({-0.8f, -0.5f, 0.6f})
        .castShadows(false)
        .build(*state.engine, state.fill_entity);
    state.scene->addEntity(state.fill_entity);

    // A live viewport camera takes precedence over the fixed POC fallback
    // (perspective at 35 degrees, fitted to the boxes). The orthographic
    // branch uses the viewport background color because Filament's equirect
    // Skybox is distorted under an orthographic projection.
    state.camera_entity = entity_manager.create();
    state.has_camera = true;
    Camera* camera = state.engine->createCamera(state.camera_entity);
    camera->setExposure(16.0f, 1.0f / 250.0f, 100.0f);
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    if (camera_params) {
      camera->lookAt(
          {static_cast<float>(camera_params->eye[0]),
           static_cast<float>(camera_params->eye[1]),
           static_cast<float>(camera_params->eye[2])},
          {static_cast<float>(camera_params->center[0]),
           static_cast<float>(camera_params->center[1]),
           static_cast<float>(camera_params->center[2])},
          {static_cast<float>(camera_params->up[0]),
           static_cast<float>(camera_params->up[1]),
           static_cast<float>(camera_params->up[2])});
      float near_plane =
          static_cast<float>(camera_params->near_plane) > 0.0f
              ? static_cast<float>(camera_params->near_plane)
              : 0.1f;
      float far_plane = static_cast<float>(camera_params->far_plane);
      if (!(far_plane > near_plane)) far_plane = near_plane + 100000.0f;
      if (camera_params->orthographic) {
        const float half_height =
            std::max(1.0f, static_cast<float>(camera_params->ortho_height) *
                               0.5f);
        const float half_width = half_height * aspect;
        camera->setProjection(Camera::Projection::ORTHO, -half_width,
                              half_width, -half_height, half_height, near_plane,
                              far_plane);
      } else {
        float fov = static_cast<float>(camera_params->fov_y);
        if (!(fov > 1.0f && fov < 170.0f)) fov = 35.0f;
        camera->setProjection(fov, aspect, near_plane, far_plane);
      }
    } else {
      constexpr float kAzimuth = 35.0f * 3.14159265358979323846f / 180.0f;
      constexpr float kElevation = 0.0f * 3.14159265358979323846f / 180.0f;
      const float3 view_direction{
          std::sin(kAzimuth) * std::cos(kElevation), std::sin(kElevation),
          std::cos(kAzimuth) * std::cos(kElevation)};
      const float3 center = (minimum + maximum) * 0.5f;
      const float3 diagonal = maximum - minimum;
      const float radius = length(diagonal) * 0.5f;
      constexpr float kFovDegrees = 35.0f;
      constexpr float kPi = 3.14159265358979323846f;
      const float distance =
          radius / std::sin(kFovDegrees * kPi / 180.0f * 0.5f) * 1.15f;
      const float3 eye = center + view_direction * distance;
      camera->lookAt(eye, center, {0, 1, 0});
      camera->setProjection(kFovDegrees, aspect, 0.1f,
                            distance + radius * 6.0f);
    }
    state.view->setCamera(camera);
    state.view->setScene(state.scene);

    state.color = Texture::Builder()
                      .width(static_cast<uint32_t>(width))
                      .height(static_cast<uint32_t>(height))
                      .levels(1)
                      .format(Texture::InternalFormat::RGBA8)
                      .usage(Texture::Usage::COLOR_ATTACHMENT |
                             Texture::Usage::BLIT_SRC)
                      .build(*state.engine);
    state.depth = Texture::Builder()
                      .width(static_cast<uint32_t>(width))
                      .height(static_cast<uint32_t>(height))
                      .levels(1)
                      .format(Texture::InternalFormat::DEPTH24)
                      .usage(Texture::Usage::DEPTH_ATTACHMENT)
                      .build(*state.engine);
    state.target = RenderTarget::Builder()
                       .texture(RenderTarget::AttachmentPoint::COLOR,
                                state.color)
                       .texture(RenderTarget::AttachmentPoint::DEPTH,
                                state.depth)
                       .build(*state.engine);
    state.view->setRenderTarget(state.target);
    state.view->setViewport({0, 0, static_cast<uint32_t>(width),
                             static_cast<uint32_t>(height)});
    state.swap_chain = state.engine->createSwapChain(
        static_cast<uint32_t>(width), static_cast<uint32_t>(height),
        SwapChain::CONFIG_READABLE);
    if (!state.color || !state.depth || !state.target || !state.swap_chain) {
      set_error(error, error_capacity, "Filament render target failed");
      return 0;
    }

    const size_t pixel_bytes = static_cast<size_t>(width) * height * 4;
    std::vector<uint8_t> pixels(pixel_bytes);
    Readback readback;
    readback.pixels = &pixels;
    readback.expected = pixel_bytes;
    void* buffer = std::malloc(pixel_bytes);
    if (!buffer) {
      set_error(error, error_capacity, "out of memory for readback");
      return 0;
    }
    state.renderer->beginFrame(state.swap_chain);
    state.renderer->render(state.view);
    state.renderer->readPixels(
        state.target, 0, 0, static_cast<uint32_t>(width),
        static_cast<uint32_t>(height),
        backend::PixelBufferDescriptor(
            buffer, pixel_bytes, backend::PixelDataFormat::RGBA,
            backend::PixelDataType::UBYTE, 1, 0, 0,
            static_cast<uint32_t>(width), on_read_pixels, &readback));
    state.renderer->endFrame();
    for (int i = 0; i < 200 && !readback.done; ++i) {
      state.engine->flushAndWait();
    }
    if (!readback.done) {
      set_error(error, error_capacity, "Filament readback failed");
      return 0;
    }
    unsigned char* result =
        static_cast<unsigned char*>(std::malloc(pixel_bytes));
    if (!result) {
      set_error(error, error_capacity, "out of memory for image");
      return 0;
    }
    std::memcpy(result, pixels.data(), pixel_bytes);
    *out_rgba = result;
    *out_width = width;
    *out_height = height;
    if (error && error_capacity > 0) error[0] = '\0';
    return 1;
  } catch (const std::exception& exception) {
    set_error(error, error_capacity,
              with_exception("Filament render failed", exception));
    return 0;
  } catch (...) {
    set_error(error, error_capacity, "Filament render failed");
    return 0;
  }
}

extern "C" void sketchcad_house_filament_free(unsigned char* pixels) {
  std::free(pixels);
}

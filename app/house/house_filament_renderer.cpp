#include "house_filament_abi.h"

#include <filament/Camera.h>
#include <filament/ColorGrading.h>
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
#include <filament/TextureSampler.h>
#include <filament/ToneMapper.h>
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

constexpr int kKindCount = 19;
constexpr int kGroundMesh = 19;
constexpr int kMeshCount = 20;
constexpr int kMaxDimension = 8192;
constexpr float kEnvironmentIntensity = 38000.0f;
constexpr float kSunIntensity = 70000.0f;
constexpr float kFillIntensity = 16000.0f;

const uint32_t kColors[kKindCount] = {
    0xb9ad99,  // wall
    0xb98a4f,  // batten
    0xa97b43,  // framing
    0xd9d0bd,  // panel
    0xece7dd,  // corner
    0xf4f4f4,  // J-profile
    0x59606b,  // drip cap
    0xb9c3ce,  // NFS metal profile
    0xe7edf3,  // NFS bracket
    0xa34d3d,  // roof
    0x9a9a9a,  // slab
    0x45515e,  // NFS fastener
    0xf2f0ea,  // window/door frame
    0x7d95a8,  // glass
    0xa87545,  // door leaf / window wood frame
    0x6f6a60,  // plinth
    0x4a4f55,  // gutter/downspout
    0x8a8175,  // accent wall
    0xf2f0ea,  // column
};
const float kRoughness[kKindCount] = {0.85f, 0.80f, 0.80f, 0.65f,
                                      0.60f, 0.35f, 0.55f, 0.35f, 0.45f,
                                      0.60f, 0.70f, 0.45f, 0.45f, 0.08f,
                                      0.55f, 0.80f, 0.45f, 0.80f, 0.45f};
const float kMetallic[kKindCount] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                     0.20f, 0.85f, 0.55f, 0.0f, 0.0f, 0.80f,
                                     0.0f, 0.85f, 0.0f, 0.0f, 0.0f, 0.0f,
                                     0.0f};
constexpr uint32_t kGroundColor = 0x748a55;

struct Vertex {
  float3 position;
  float4 tangent;
  float2 uv;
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
  const float3 n = normalize(normal);
  if (n.x > 0.5f) return {0.0f, 0.7071068f, 0.0f, 0.7071068f};
  if (n.x < -0.5f) return {0.0f, -0.7071068f, 0.0f, 0.7071068f};
  if (n.y > 0.5f) return {-0.7071068f, 0.0f, 0.0f, 0.7071068f};
  if (n.y < -0.5f) return {0.7071068f, 0.0f, 0.0f, 0.7071068f};
  if (n.z > 0.9999f) return {0.0f, 0.0f, 0.0f, 1.0f};
  if (n.z < -0.9999f) return {0.0f, 1.0f, 0.0f, 0.0f};
  // Quaternion rotating +Z onto an arbitrary sloped face normal.
  const float w = 1.0f + n.z;
  const float inv_length = 1.0f / std::sqrt(n.y * n.y + n.x * n.x + w * w);
  return {-n.y * inv_length, n.x * inv_length, 0.0f, w * inv_length};
}

float2 face_uv(float3 p, float3 normal) {
  constexpr float kUvScale = 0.001f;  // one texture tile per metre
  if (std::fabs(normal.z) > 0.5f) return {p.x * kUvScale, p.y * kUvScale};
  if (std::fabs(normal.x) > 0.5f) return {p.z * kUvScale, p.y * kUvScale};
  return {p.x * kUvScale, p.z * kUvScale};
}

void add_quad(Mesh& mesh, float3 a, float3 b, float3 c, float3 d,
              float3 normal) {
  const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
  const float4 tangent = normal_quaternion(normal);
  mesh.vertices.push_back({a, tangent, face_uv(a, normal)});
  mesh.vertices.push_back({b, tangent, face_uv(b, normal)});
  mesh.vertices.push_back({c, tangent, face_uv(c, normal)});
  mesh.vertices.push_back({d, tangent, face_uv(d, normal)});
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

void add_triangle(Mesh& mesh, float3 a, float3 b, float3 c) {
  const float3 edge1 = b - a;
  const float3 edge2 = c - a;
  const float3 normal = normalize(cross(edge1, edge2));
  const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
  const float4 tangent = normal_quaternion(normal);
  mesh.vertices.push_back({a, tangent, face_uv(a, normal)});
  mesh.vertices.push_back({b, tangent, face_uv(b, normal)});
  mesh.vertices.push_back({c, tangent, face_uv(c, normal)});
  mesh.indices.push_back(base + 0);
  mesh.indices.push_back(base + 1);
  mesh.indices.push_back(base + 2);
}

float hash01(uint32_t x, uint32_t y, uint32_t seed) {
  uint32_t value = x * 374761393u + y * 668265263u + seed * 2246822519u;
  value = (value ^ (value >> 13)) * 1274126177u;
  value ^= value >> 16;
  return static_cast<float>(value & 0xffffu) / 65535.0f;
}

float value_noise(float u, float v, uint32_t seed) {
  const int x = static_cast<int>(std::floor(u));
  const int y = static_cast<int>(std::floor(v));
  const float fx = u - static_cast<float>(x);
  const float fy = v - static_cast<float>(y);
  const float sx = fx * fx * (3.0f - 2.0f * fx);
  const float sy = fy * fy * (3.0f - 2.0f * fy);
  const float a = hash01(static_cast<uint32_t>(x), static_cast<uint32_t>(y), seed);
  const float b = hash01(static_cast<uint32_t>(x + 1), static_cast<uint32_t>(y), seed);
  const float c = hash01(static_cast<uint32_t>(x), static_cast<uint32_t>(y + 1), seed);
  const float d = hash01(static_cast<uint32_t>(x + 1), static_cast<uint32_t>(y + 1), seed);
  return (a + (b - a) * sx) * (1.0f - sy) +
         (c + (d - c) * sx) * sy;
}

// Grayscale detail maps multiply the per-kind base colour. They are generated
// deterministically at runtime so the build needs no extra image assets.
std::vector<uint8_t> make_detail_pixels(int kind, bool ground, int size,
                                        int wall_finish, int accent_finish) {
  std::vector<uint8_t> pixels(static_cast<size_t>(size) * size * 4);
  for (int y = 0; y < size; ++y) {
    for (int x = 0; x < size; ++x) {
      const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(size);
      const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(size);
      float level = 1.0f;
      if (ground) {
        level = 0.66f + 0.16f * value_noise(u * 7.0f, v * 7.0f, 7) +
                0.10f * value_noise(u * 31.0f, v * 31.0f, 11) +
                0.08f * value_noise(u * 110.0f, v * 110.0f, 29);
      } else if (kind == 0 || kind == 17) {
        const int finish = kind == 17 ? accent_finish : wall_finish;
        if (finish == 1) {
          // Plaster: soft trowel noise, slightly uneven warm surface.
          level = 0.88f + 0.08f * value_noise(u * 6.0f, v * 6.0f, 101) +
                  0.04f * value_noise(u * 28.0f, v * 28.0f, 103) +
                  0.02f * value_noise(u * 80.0f, v * 80.0f, 105);
        } else if (finish == 2) {
          // Stone: large irregular blocks with darker joints.
          const float row = std::floor(v * 3.0f);
          const float bx = std::fmod(u * 2.5f + (static_cast<int>(row) & 1) * 0.35f, 1.0f);
          const float by = std::fmod(v * 3.0f, 1.0f);
          const bool joint = bx < 0.025f || by < 0.035f;
          level = joint ? 0.60f
                        : 0.78f + 0.10f * value_noise(u * 9.0f, v * 7.0f, 107) +
                              0.06f * value_noise(u * 31.0f, v * 29.0f, 109);
        } else if (finish == 3) {
          // Wood cladding: vertical grain with narrow board seams.
          const float seam = std::min(std::fmod(u * 12.0f, 1.0f),
                                      1.0f - std::fmod(u * 12.0f, 1.0f));
          const float grain = 0.5f + 0.5f * std::sin(
              (v * 12.0f + value_noise(u * 4.0f, v * 2.0f, 113) * 2.0f) *
              6.2831853f);
          level = (seam < 0.03f ? 0.70f : 0.90f) *
                  (0.84f + 0.10f * grain +
                   0.04f * value_noise(u * 50.0f, v * 50.0f, 127));
        } else if (finish == 5) {
          // Siding: horizontal boards with a shadow under each lower edge.
          const float rows = v * 8.0f;
          const float fy = rows - std::floor(rows);
          const float seam = fy < 0.10f ? 0.62f : 1.0f - 0.10f * fy;
          level = seam * (0.90f +
                          0.06f * value_noise(u * 6.0f, v * 6.0f, 131) +
                          0.03f * value_noise(u * 42.0f, v * 42.0f, 137));
        } else {
          // Existing wall: large beige bricks with darker mortar joints.
          const float row = std::floor(v * 4.0f);
          const float bx = std::fmod(u * 2.0f + static_cast<float>(static_cast<int>(row) & 1) * 0.5f, 1.0f);
          const float by = std::fmod(v * 4.0f, 1.0f);
          const bool mortar = bx < 0.035f || by < 0.055f;
          level = mortar ? 0.58f
                         : 0.80f + 0.12f * value_noise(u * 12.0f, v * 12.0f, 3) +
                               0.05f * value_noise(u * 70.0f, v * 70.0f, 7);
        }
      } else if (kind == 1 || kind == 2) {
        // Vertical wood grain for battens/framing.
        const float grain = 0.5f + 0.5f * std::sin(
            (u * 34.0f + value_noise(u * 3.0f, v * 2.0f, 13) * 3.5f) *
            6.2831853f);
        level = 0.76f + 0.14f * grain +
                0.09f * value_noise(u * 5.0f, v * 70.0f, 17) +
                0.04f * value_noise(u * 45.0f, v * 180.0f, 23);
      } else if (kind == 3) {
        // Front gable planks: ~180 mm horizontal boards with dark shadow
        // gaps and per-board tone variation. The grain runs along the board.
        const float boards = v * 5.5f;
        const int board = static_cast<int>(std::floor(boards));
        const float seam = boards - std::floor(boards);
        const float grain = 0.5f + 0.5f * std::sin(
            (u * 11.0f + value_noise(u * 3.0f, v * 4.0f, 31) * 2.2f +
             static_cast<float>(board) * 1.7f) *
            6.2831853f);
        const float tone =
            0.86f + 0.10f * hash01(static_cast<uint32_t>(board), 0u, 37);
        level = (seam < 0.055f ? 0.55f : 0.86f + 0.08f * grain) * tone;
      } else if (kind == 4 || kind == 5) {
        // Painted white profiles/corners.
        level = 0.94f + 0.04f * value_noise(u * 28.0f, v * 28.0f, 43) +
                0.02f * value_noise(u * 80.0f, v * 80.0f, 47);
      } else if (kind == 9) {
        // Roof: overlapping shingles, 10 rows and 5 tabs per metre, staggered
        // joints, soft seams and a granular surface. The stronger granule
        // noise reduces the regular "brick" look of the old 8x4 pattern.
        const float rows = v * 10.0f;
        const int row = static_cast<int>(std::floor(rows));
        const float fy = rows - std::floor(rows);
        const float fx = std::fmod(u * 5.0f + (row & 1) * 0.5f, 1.0f);
        const float seam = std::min(fx, 1.0f - fx) < 0.03f ? 0.72f : 1.0f;
        const float overlap = fy < 0.10f ? 0.74f : 0.90f + 0.08f * fy;
        level = overlap * seam *
                (0.90f + 0.06f * value_noise(u * 17.0f, v * 17.0f, 71) +
                 0.06f * value_noise(u * 90.0f, v * 90.0f, 73) +
                 0.03f * value_noise(u * 37.0f, v * 37.0f, 79));
      } else if (kind == 10) {
        // Slab/paving: rectangular pavers with narrow, darker joints.
        const float rows = v * 8.0f;
        const int row = static_cast<int>(std::floor(rows));
        const float fy = rows - std::floor(rows);
        const float fx = std::fmod(u * 4.0f + (row & 1) * 0.5f, 1.0f);
        const bool joint = fx < 0.035f || fy < 0.075f;
        const float tone = 0.84f +
                           0.10f * value_noise(u * 8.0f, v * 8.0f, 151) +
                           0.06f * value_noise(u * 33.0f, v * 31.0f, 157);
        level = joint ? 0.58f : tone;
      } else if (kind == 13) {
        // Window glass: nearly flat, only a soft sky-like streak.
        level = 0.95f + 0.03f * value_noise(u * 3.0f, v * 3.0f, 501) +
                0.02f * value_noise(u * 18.0f, v * 18.0f, 503);
      } else if (kind == 16) {
        // Painted white fascia/gutter: clean satin paint, not brushed metal.
        level = 0.94f + 0.03f * value_noise(u * 24.0f, v * 24.0f, 401) +
                0.02f * value_noise(u * 70.0f, v * 70.0f, 403);
      } else if (kind == 15) {
        // Stone plinth: irregular light blocks with deep recessed joints.
        const float row = std::floor(v * 4.0f);
        const float bx =
            std::fmod(u * 2.5f + static_cast<float>(static_cast<int>(row) & 1) * 0.37f,
                      1.0f);
        const float by = std::fmod(v * 4.0f, 1.0f);
        const bool joint = bx < 0.035f || by < 0.055f;
        level = joint ? 0.62f
                      : 0.76f +
                            0.14f * value_noise(u * 7.0f, v * 6.0f, 201) +
                            0.07f * value_noise(u * 23.0f, v * 21.0f, 203) +
                            0.04f * value_noise(u * 61.0f, v * 59.0f, 211);
      } else {
        // Brushed metal for NFS profiles, brackets and the drip cap.
        level = 0.82f + 0.10f * value_noise(u * 10.0f, v * 190.0f, 53) +
                0.05f * value_noise(u * 190.0f, v * 8.0f, 59) +
                0.03f * value_noise(u * 25.0f, v * 25.0f, 61);
      }
      const uint8_t c = static_cast<uint8_t>(
          std::clamp(level, 0.0f, 1.0f) * 255.0f + 0.5f);
      const size_t at = (static_cast<size_t>(y) * size + x) * 4;
      pixels[at + 0] = c;
      pixels[at + 1] = c;
      pixels[at + 2] = c;
      pixels[at + 3] = 255;
    }
  }
  return pixels;
}

Texture* pixels_texture(Engine* engine, std::vector<uint8_t> pixels, int size) {
  auto* data = new std::vector<uint8_t>(std::move(pixels));
  Texture* texture = Texture::Builder()
                         .width(size)
                         .height(size)
                         .levels(1)
                         .format(Texture::InternalFormat::RGBA8)
                         .sampler(Texture::Sampler::SAMPLER_2D)
                         .usage(Texture::Usage::DEFAULT)
                         .build(*engine);
  if (!texture) {
    delete data;
    return nullptr;
  }
  Texture::PixelBufferDescriptor descriptor(
      data->data(), data->size(), Texture::Format::RGBA, Texture::Type::UBYTE,
      [](void*, size_t, void* user) {
        delete static_cast<std::vector<uint8_t>*>(user);
      },
      data);
  texture->setImage(*engine, 0, std::move(descriptor));
  return texture;
}

Texture* make_detail_texture(Engine* engine, int kind, bool ground,
                             int wall_finish, int accent_finish) {
  constexpr int kSize = 256;
  return pixels_texture(
      engine, make_detail_pixels(kind, ground, kSize, wall_finish, accent_finish),
      kSize);
}

Texture* make_normal_texture(Engine* engine, int kind, bool ground,
                             int wall_finish, int accent_finish) {
  constexpr int kSize = 256;
  const std::vector<uint8_t> height =
      make_detail_pixels(kind, ground, kSize, wall_finish, accent_finish);
  float strength = 1.0f;
  if (ground) strength = 1.2f;
  else if (kind == 0 || kind == 17) {
    const int finish = kind == 17 ? accent_finish : wall_finish;
    strength = finish == 1 ? 1.1f
                           : (finish == 2 ? 2.6f
                                          : (finish == 3 ? 1.6f
                                                         : (finish == 5 ? 1.8f
                                                                        : 3.0f)));
  }
  else if (kind == 1 || kind == 2) strength = 1.8f;  // wood grain
  else if (kind == 3) strength = 2.0f;       // plank gaps and grain
  else if (kind == 4 || kind == 5) strength = 0.4f;
  else if (kind == 9) strength = 1.6f;       // roof tile seams
  else if (kind == 10) strength = 1.5f;      // paving joints
  else if (kind == 13) strength = 0.05f;     // glass
  else if (kind == 15) strength = 2.8f;      // stone plinth
  else if (kind == 16) strength = 0.2f;      // painted white trim
  else strength = 0.9f;                      // brushed metal
  auto height_at = [&](int x, int y) {
    const int xx = (x + kSize) % kSize;
    const int yy = (y + kSize) % kSize;
    return static_cast<float>(
               height[(static_cast<size_t>(yy) * kSize + xx) * 4]) /
           255.0f;
  };
  std::vector<uint8_t> pixels(static_cast<size_t>(kSize) * kSize * 4);
  for (int y = 0; y < kSize; ++y) {
    for (int x = 0; x < kSize; ++x) {
      const float dx = (height_at(x + 1, y) - height_at(x - 1, y)) * strength;
      const float dy = (height_at(x, y + 1) - height_at(x, y - 1)) * strength;
      const float3 n = normalize(float3{-dx, -dy, 1.0f});
      const size_t at = (static_cast<size_t>(y) * kSize + x) * 4;
      pixels[at + 0] = static_cast<uint8_t>((n.x * 0.5f + 0.5f) * 255.0f + 0.5f);
      pixels[at + 1] = static_cast<uint8_t>((n.y * 0.5f + 0.5f) * 255.0f + 0.5f);
      pixels[at + 2] = static_cast<uint8_t>((n.z * 0.5f + 0.5f) * 255.0f + 0.5f);
      pixels[at + 3] = 255;
    }
  }
  return pixels_texture(engine, std::move(pixels), kSize);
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
  ColorGrading* color_grading = nullptr;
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
  std::vector<Texture*> detail_textures;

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
    for (Texture* texture : detail_textures) {
      if (texture) engine->destroy(texture);
    }
    detail_textures.clear();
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
    if (color_grading) engine->destroy(color_grading);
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

static int render_impl(
    const sketchcad::FacadeBox* boxes, int box_count,
    const SketchcadFilamentTriangle* triangles, int triangle_count,
    int quality, int width, int height, const char* hdri_path,
    const SketchcadFilamentCamera* camera_params,
    const SketchcadFilamentColors* colors, unsigned char** out_rgba,
    int* out_width, int* out_height, char* error, int error_capacity) {
  if (out_rgba) *out_rgba = nullptr;
  if (out_width) *out_width = 0;
  if (out_height) *out_height = 0;
  if (error && error_capacity > 0) error[0] = '\0';

  if ((!boxes || box_count <= 0) && (!triangles || triangle_count <= 0)) {
    set_error(error, error_capacity, "no facade boxes");
    return 0;
  }
  if (box_count < 0 || triangle_count < 0) {
    set_error(error, error_capacity, "negative primitive count");
    return 0;
  }
  if (quality < 0 || quality > 2) {
    set_error(error, error_capacity, "invalid render quality");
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

    for (int i = 0; i < triangle_count; ++i) {
      const SketchcadFilamentTriangle& triangle = triangles[i];
      if (triangle.kind < 0 || triangle.kind >= kKindCount) {
        set_error(error, error_capacity, "unknown facade triangle kind");
        return 0;
      }
      bool finite = true;
      for (int vertex = 0; vertex < 3; ++vertex)
        for (int axis = 0; axis < 3; ++axis)
          finite = finite && std::isfinite(triangle.v[vertex][axis]);
      if (!finite) {
        set_error(error, error_capacity, "invalid facade triangle");
        return 0;
      }
      const float3 a{static_cast<float>(triangle.v[0][0]),
                     static_cast<float>(triangle.v[0][1]),
                     static_cast<float>(triangle.v[0][2])};
      const float3 b{static_cast<float>(triangle.v[1][0]),
                     static_cast<float>(triangle.v[1][1]),
                     static_cast<float>(triangle.v[1][2])};
      const float3 c{static_cast<float>(triangle.v[2][0]),
                     static_cast<float>(triangle.v[2][1]),
                     static_cast<float>(triangle.v[2][2])};
      add_triangle(meshes[static_cast<size_t>(triangle.kind)], a, b, c);
      minimum = min(minimum, min(a, min(b, c)));
      maximum = max(maximum, max(a, max(b, c)));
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
    state.view->setPostProcessingEnabled(quality > 0);
    if (quality > 0) {
      // Soft, contact-hardening sun shadows instead of hard PCF edges.
      state.view->setShadowType(ShadowType::PCSS);
      // A filmic response keeps the white plaster from clipping and adds a
      // little contrast and colour separation to the warm materials.
      FilmicToneMapper tone_mapper;
      state.color_grading = ColorGrading::Builder()
                                .quality(ColorGrading::QualityLevel::HIGH)
                                .toneMapper(&tone_mapper)
                                .exposure(1.0f)
                                .contrast(1.04f)
                                .saturation(1.04f)
                                .vibrance(1.08f)
                                .build(*state.engine);
      if (state.color_grading) {
        state.view->setColorGrading(state.color_grading);
      }
    }
    View::AmbientOcclusionOptions ambient;
    ambient.enabled = quality > 0;
    ambient.aoType = View::AmbientOcclusionOptions::AmbientOcclusionType::SAO;
    ambient.quality = QualityLevel::HIGH;
    ambient.resolution = 1.0f;
    ambient.radius = 180.0f;
    ambient.power = 2.0f;
    ambient.bias = 0.5f;
    ambient.intensity = 1.2f;
    ambient.lowPassFilter = QualityLevel::MEDIUM;
    ambient.upsampling = QualityLevel::HIGH;
    state.view->setAmbientOcclusionOptions(ambient);
    MultiSampleAntiAliasingOptions msaa;
    msaa.enabled = quality > 0;
    msaa.sampleCount = quality >= 2 ? 8 : 4;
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
              .attribute(VertexAttribute::UV0, 0,
                         VertexBuffer::AttributeType::FLOAT2,
                         offsetof(Vertex, uv), sizeof(Vertex))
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
      const bool ground = mesh_index == kGroundMesh;
      const int wall_finish = colors ? colors->wall_finish : 0;
      Texture* detail_texture =
          make_detail_texture(state.engine, static_cast<int>(mesh_index), ground,
                              wall_finish, colors ? colors->accent_finish : 0);
      if (!detail_texture) {
        set_error(error, error_capacity, "detail texture creation failed");
        return 0;
      }
      state.detail_textures.push_back(detail_texture);
      Texture* normal_texture =
          make_normal_texture(state.engine, static_cast<int>(mesh_index), ground,
                              wall_finish, colors ? colors->accent_finish : 0);
      if (!normal_texture) {
        set_error(error, error_capacity, "normal texture creation failed");
        return 0;
      }
      state.detail_textures.push_back(normal_texture);
      const TextureSampler sampler(TextureSampler::MinFilter::LINEAR,
                                   TextureSampler::MagFilter::LINEAR,
                                   TextureSampler::WrapMode::REPEAT);
      instance->setParameter("baseColorMap", detail_texture, sampler);
      instance->setParameter("normalMap", normal_texture, sampler);
      uint32_t base_color =
          mesh_index == kGroundMesh ? kGroundColor : kColors[mesh_index];
      if (colors && mesh_index == 0) base_color = colors->wall;
      else if (colors && mesh_index == 3) base_color = colors->panel;
      else if (colors && mesh_index == 9) base_color = colors->roof;
      else if (colors && mesh_index == 15) base_color = colors->plinth;
      else if (colors && mesh_index == 17) base_color = colors->accent;
      else if (colors && mesh_index == 16) base_color = colors->trim;
      else if (colors && mesh_index == 12) base_color = colors->window_frame;
      else if (colors && mesh_index == 13) base_color = colors->glass;
      else if (colors && mesh_index == 14) base_color = colors->door;
      else if (colors && mesh_index == 18) base_color = colors->column;
      instance->setParameter("baseColor", hex_color(base_color));
      instance->setParameter(
          "roughness", mesh_index == kGroundMesh ? 0.95f
                                                 : kRoughness[mesh_index]);
      instance->setParameter("metallic", mesh_index == kGroundMesh
                                               ? 0.0f
                                               : kMetallic[mesh_index]);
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
    shadow_options.mapSize =
        quality == 0 ? 1024 : (quality >= 2 ? 4096 : 2048);
    shadow_options.shadowBulbRadius = 0.035f;
    shadow_options.penumbraScale = 1.1f;
    LightManager::Builder(LightManager::Type::DIRECTIONAL)
        .color({1.0f, 0.94f, 0.84f})
        .intensity(kSunIntensity)
        .direction({-0.45f, -0.60f, -0.55f})
        .castShadows(true)
        .shadowOptions(shadow_options)
        .build(*state.engine, state.key_entity);
    state.scene->addEntity(state.key_entity);

    state.fill_entity = entity_manager.create();
    state.has_fill = true;
    LightManager::Builder(LightManager::Type::DIRECTIONAL)
        .color({0.68f, 0.78f, 1.0f})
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
    camera->setExposure(16.0f, 1.0f / 220.0f, 100.0f);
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

extern "C" int sketchcad_house_filament_render(
    const sketchcad::FacadeBox* boxes, int box_count, int width, int height,
    const char* hdri_path, const SketchcadFilamentCamera* camera_params,
    unsigned char** out_rgba, int* out_width, int* out_height,
    char* error, int error_capacity) {
  return render_impl(boxes, box_count, nullptr, 0, 1, width, height,
                     hdri_path, camera_params, nullptr, out_rgba, out_width,
                     out_height, error, error_capacity);
}

extern "C" int sketchcad_house_filament_render_mesh(
    const sketchcad::FacadeBox* boxes, int box_count,
    const SketchcadFilamentTriangle* triangles, int triangle_count,
    int width, int height, const char* hdri_path,
    const SketchcadFilamentCamera* camera_params, unsigned char** out_rgba,
    int* out_width, int* out_height, char* error, int error_capacity) {
  return render_impl(boxes, box_count, triangles, triangle_count, 1, width,
                     height, hdri_path, camera_params, nullptr, out_rgba,
                     out_width, out_height, error, error_capacity);
}

extern "C" int sketchcad_house_filament_render_mesh_quality(
    const sketchcad::FacadeBox* boxes, int box_count,
    const SketchcadFilamentTriangle* triangles, int triangle_count,
    int quality, int width, int height, const char* hdri_path,
    const SketchcadFilamentCamera* camera_params, unsigned char** out_rgba,
    int* out_width, int* out_height, char* error, int error_capacity) {
  return render_impl(boxes, box_count, triangles, triangle_count, quality,
                     width, height, hdri_path, camera_params, nullptr, out_rgba,
                     out_width, out_height, error, error_capacity);
}

extern "C" int sketchcad_house_filament_render_mesh_quality_colors(
    const sketchcad::FacadeBox* boxes, int box_count,
    const SketchcadFilamentTriangle* triangles, int triangle_count,
    int quality, int width, int height, const char* hdri_path,
    const SketchcadFilamentCamera* camera_params,
    const SketchcadFilamentColors* colors, unsigned char** out_rgba,
    int* out_width, int* out_height, char* error, int error_capacity) {
  return render_impl(boxes, box_count, triangles, triangle_count, quality,
                     width, height, hdri_path, camera_params, colors, out_rgba,
                     out_width, out_height, error, error_capacity);
}

extern "C" void sketchcad_house_filament_free(unsigned char* pixels) {
  std::free(pixels);
}

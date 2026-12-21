#include "photo/mitsuba_scene.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QTextStream>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include <rfl/json.hpp>

#define CGLTF_IMPLEMENTATION
#include <cgltf.h>

namespace sketchcad::photo {
namespace scene_wire {

constexpr double kPi = 3.14159265358979323846;

struct BoundsJson {
  std::vector<double> min;
  std::vector<double> max;
};
struct BoxJson {
  int kind = 0;
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
};
struct TriangleJson {
  int kind = 0;
  std::vector<std::vector<double>> v;
};
struct MaterialJson {
  std::string id;
  std::string title;
  std::string category;
  std::string base_color;
  std::string albedo;
  std::string normal;
  std::string roughness_map;
  double roughness_value = 0.5;
  double metallic = 0.0;
  double uv_scale = 0.5;
  std::vector<double> tint;
  std::string license;
  std::string source;
};
struct SceneObjectJson {
  std::string kind;
  double x = 0.0;
  double y = 0.0;
  double width = 0.0;
  double depth = 0.0;
  double scale = 1.0;
  double rotation = 0.0;
};
struct PhotoJson {
  std::string sky = "partly_cloudy";
  std::string light = "golden";
  std::string grass = "mixed";
  int trees = 3;
  bool fence = true;
  bool garden = true;
  std::string environment = "garden";
  std::optional<std::vector<SceneObjectJson>> objects;
};
struct CameraJson {
  std::vector<double> eye;
  std::vector<double> target;
  std::vector<double> up;
  double fov_y = 35.0;
  bool orthographic = false;
};
struct SceneJson {
  std::string format;
  std::string units;
  std::string up;
  std::vector<BoxJson> boxes;
  std::vector<TriangleJson> triangles;
  std::vector<int> kind_colors;
  std::vector<std::string> kind_names;
  std::vector<std::optional<std::string>> kind_materials;
  std::vector<MaterialJson> materials;
  std::optional<PhotoJson> photo;
  std::optional<CameraJson> camera;
  std::optional<std::vector<std::vector<double>>> footprint;
  BoundsJson bounds;
  double ground_y = 0.0;
  std::string view_preset;
  int wall_finish = 0;
  int accent_finish = 0;
};
}  // namespace scene_wire

namespace {
using namespace scene_wire;

struct PVertex {
  double x = 0, y = 0, z = 0, u = 0, v = 0;
};
using PTri = std::array<PVertex, 3>;

struct Material {
  bool glass = false;
  QString texture;
  std::array<double, 3> color{{1.0, 1.0, 1.0}};
};
struct Shape {
  QString name;
  QString ply;
  Material material;
  bool transformed = false;
  double tx = 0, ty = 0, tz = 0, scale = 1, rotation = 0;
};

QString safeName(const QString& value) {
  QString out;
  for (QChar ch : value) {
    out.append(ch.isLetterOrNumber() || ch == '_' || ch == '-' ? ch : '_');
  }
  return out.isEmpty() ? QStringLiteral("item") : out;
}

QString xmlEscape(QString value) {
  value.replace('&', QStringLiteral("&amp;"));
  value.replace('<', QStringLiteral("&lt;"));
  value.replace('>', QStringLiteral("&gt;"));
  value.replace('"', QStringLiteral("&quot;"));
  return value;
}

QString num(double value) { return QString::number(value, 'g', 10); }

double srgbToLinear(double value) {
  return value <= 0.04045 ? value / 12.92
                           : std::pow((value + 0.055) / 1.055, 2.4);
}
double linearToSrgb(double value) {
  value = std::max(0.0, value);
  return value <= 0.0031308 ? value * 12.92
                             : 1.055 * std::pow(value, 1.0 / 2.4) - 0.055;
}
std::array<double, 3> colorLinear(const QColor& color) {
  return {srgbToLinear(color.redF()), srgbToLinear(color.greenF()),
          srgbToLinear(color.blueF())};
}
QColor colorFromKind(int value) {
  return QColor::fromRgb((value >> 16) & 255, (value >> 8) & 255, value & 255);
}
std::array<double, 3> tintOf(const MaterialJson& definition) {
  if (definition.tint.size() < 3) return {1.0, 1.0, 1.0};
  return {definition.tint[0], definition.tint[1], definition.tint[2]};
}
Material materialFromDefinition(const MaterialJson& definition, const QString& assets,
                                const QDir& work, const QString& name,
                                const QColor& fallback, QString* error) {
  Material material;
  if (definition.id == "glass_clear") {
    material.glass = true;
    return material;
  }
  const std::array<double, 3> tint = tintOf(definition);
  const bool has_tint = std::abs(tint[0] - 1.0) > 0.01 ||
                        std::abs(tint[1] - 1.0) > 0.01 ||
                        std::abs(tint[2] - 1.0) > 0.01;
  const QColor base = QColor(QString::fromStdString(definition.base_color));
  const QColor source = base.isValid() ? base : fallback;
  if (!definition.albedo.empty()) {
    const QString albedo =
        QFileInfo(QDir(assets).filePath(QString::fromStdString(definition.albedo)))
            .absoluteFilePath();
    if (QFileInfo::exists(albedo)) {
      if (has_tint) {
        QImage image(albedo);
        if (!image.isNull()) {
          image = image.convertToFormat(QImage::Format_RGB888);
          for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
              const QColor c = image.pixelColor(x, y);
              const std::array<double, 3> linear = colorLinear(c);
              const QColor out = QColor::fromRgbF(
                  std::min(1.0, linearToSrgb(linear[0] * tint[0])),
                  std::min(1.0, linearToSrgb(linear[1] * tint[1])),
                  std::min(1.0, linearToSrgb(linear[2] * tint[2])));
              image.setPixelColor(x, y, out);
            }
          }
          const QString target = work.filePath(
              QStringLiteral("tint_") + safeName(name) + QStringLiteral(".png"));
          if (image.save(target)) {
            material.texture = target;
            return material;
          }
        }
        if (error) *error = QStringLiteral("cannot tint texture for ") + name;
      } else {
        material.texture = albedo;
        return material;
      }
    }
  }
  const std::array<double, 3> linear = colorLinear(source);
  material.color = {linear[0] * tint[0], linear[1] * tint[1], linear[2] * tint[2]};
  return material;
}

void writePly(const QString& path, const std::vector<PTri>& triangles,
              bool withUv) {
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) return;
  QTextStream out(&file);
  out.setRealNumberPrecision(9);
  out << "ply\nformat ascii 1.0\nelement vertex " << triangles.size() * 3 << "\n";
  out << "property float x\nproperty float y\nproperty float z\n";
  if (withUv) out << "property float s\nproperty float t\n";
  out << "element face " << triangles.size() << "\n";
  out << "property list uchar int vertex_indices\nend_header\n";
  for (const PTri& triangle : triangles) {
    for (const PVertex& vertex : triangle) {
      out << vertex.x << ' ' << vertex.y << ' ' << vertex.z;
      if (withUv) out << ' ' << vertex.u << ' ' << vertex.v;
      out << '\n';
    }
  }
  for (size_t i = 0; i < triangles.size(); ++i) {
    const int index = static_cast<int>(i * 3);
    out << "3 " << index << ' ' << index + 1 << ' ' << index + 2 << '\n';
  }
}

void writeBsdf(QTextStream& out, const Material& material) {
  if (material.glass) {
    out << "      <bsdf type=\"dielectric\">\n"
        << "        <float name=\"int_ior\" value=\"1.5\"/>\n"
        << "        <float name=\"ext_ior\" value=\"1.0\"/>\n"
        << "      </bsdf>\n";
    return;
  }
  out << "      <bsdf type=\"diffuse\">\n";
  if (!material.texture.isEmpty()) {
    out << "        <texture type=\"bitmap\" name=\"reflectance\">\n"
        << "          <string name=\"filename\" value=\""
        << xmlEscape(QFileInfo(material.texture).absoluteFilePath()) << "\"/>\n"
        << "          <string name=\"wrap_mode\" value=\"repeat\"/>\n"
        << "          <boolean name=\"raw\" value=\"false\"/>\n"
        << "        </texture>\n";
  } else {
    out << "        <rgb name=\"reflectance\" value=\"" << num(material.color[0])
        << ' ' << num(material.color[1]) << ' ' << num(material.color[2])
        << "\"/>\n";
  }
  out << "      </bsdf>\n";
}

void writeShape(QTextStream& out, const Shape& shape) {
  out << "  <shape type=\"ply\" name=\"" << safeName(shape.name) << "\">\n"
      << "    <string name=\"filename\" value=\""
      << xmlEscape(QFileInfo(shape.ply).absoluteFilePath()) << "\"/>\n";
  writeBsdf(out, shape.material);
  if (shape.transformed) {
    out << "    <transform name=\"to_world\">\n";
    if (std::abs(shape.scale - 1.0) > 1e-9)
      out << "      <scale value=\"" << num(shape.scale) << "\"/>\n";
    if (std::abs(shape.rotation) > 1e-9)
      out << "      <rotate z=\"1\" angle=\"" << num(shape.rotation * 180.0 / kPi)
          << "\"/>\n";
    if (std::abs(shape.tx) + std::abs(shape.ty) + std::abs(shape.tz) > 1e-9)
      out << "      <translate x=\"" << num(shape.tx) << "\" y=\"" << num(shape.ty)
          << "\" z=\"" << num(shape.tz) << "\"/>\n";
    out << "    </transform>\n";
  }
  out << "  </shape>\n";
}

bool point_inside_polygon(
    double x, double y, const std::vector<std::pair<double, double>>& polygon) {
  bool inside = false;
  const std::size_t count = polygon.size();
  for (std::size_t i = 0, j = count - 1; i < count; j = i++) {
    const double xi = polygon[i].first, yi = polygon[i].second;
    const double xj = polygon[j].first, yj = polygon[j].second;
    const bool crosses = (yi > y) != (yj > y);
    if (crosses && x < (xj - xi) * (y - yi) / (yj - yi) + xi)
      inside = !inside;
  }
  return inside;
}

PTri transformTri(const PTri& triangle, double x, double y, double z,
                  double rotation, double scale) {
  PTri result = triangle;
  const double c = std::cos(rotation), s = std::sin(rotation);
  for (PVertex& vertex : result) {
    const double ox = vertex.x, oy = vertex.y, oz = vertex.z;
    vertex.x = scale * (c * ox - s * oy) + x;
    vertex.y = scale * (s * ox + c * oy) + y;
    vertex.z = scale * oz + z;
  }
  return result;
}

void appendBox(std::vector<PTri>& triangles, double cx, double cy, double cz,
               double sx, double sy, double sz) {
  const double hx = sx / 2, hy = sy / 2, hz = sz / 2;
  const std::array<std::array<double, 3>, 8> corners{{
      {cx - hx, cy - hy, cz - hz}, {cx + hx, cy - hy, cz - hz},
      {cx + hx, cy + hy, cz - hz}, {cx - hx, cy + hy, cz - hz},
      {cx - hx, cy - hy, cz + hz}, {cx + hx, cy - hy, cz + hz},
      {cx + hx, cy + hy, cz + hz}, {cx - hx, cy + hy, cz + hz}}};
  const int faces[][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4},
                          {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}};
  for (const auto& face : faces) {
    PTri a, b;
    for (int i = 0; i < 3; ++i) {
      const auto& p = corners[face[i]];
      a[i] = {p[0], p[1], p[2], 0, 0};
      const auto& q = corners[face[(i + 1) % 4]];
      b[i] = {q[0], q[1], q[2], 0, 0};
    }
    a[0] = {corners[face[0]][0], corners[face[0]][1], corners[face[0]][2], 0, 0};
    a[1] = {corners[face[1]][0], corners[face[1]][1], corners[face[1]][2], 0, 0};
    a[2] = {corners[face[2]][0], corners[face[2]][1], corners[face[2]][2], 0, 0};
    b[0] = a[0];
    b[1] = a[2];
    b[2] = {corners[face[3]][0], corners[face[3]][1], corners[face[3]][2], 0, 0};
    triangles.push_back(a);
    triangles.push_back(b);
  }
}

std::vector<PTri> fenceTriangles(double x0, double y0, double x1, double y1,
                                 double ground) {
  std::vector<PTri> triangles;
  const bool alongX = std::abs(x1 - x0) > std::abs(y1 - y0);
  // Rails.
  if (alongX) {
    const double length = std::abs(x1 - x0), cx = (x0 + x1) / 2;
    for (double offset : {0.35, 0.78})
      appendBox(triangles, cx, y0, ground + offset, length, 0.035, 0.075);
    const int count = std::max(2, static_cast<int>(length / 0.14) + 1);
    for (int i = 0; i < count; ++i) {
      const double x = std::min(x0, x1) + 0.3 +
                       i * (length - 0.6) / std::max(1, count - 1);
      appendBox(triangles, x, y0, ground + 0.58, 0.07, 0.025, 0.95);
    }
    const int posts = std::max(2, static_cast<int>(length / 2.0) + 1);
    for (int i = 0; i < posts; ++i) {
      const double x = std::min(x0, x1) + i * length / std::max(1, posts - 1);
      appendBox(triangles, x, y0, ground + 0.62, 0.10, 0.10, 1.18);
    }
  } else {
    const double length = std::abs(y1 - y0), cy = (y0 + y1) / 2;
    for (double offset : {0.35, 0.78})
      appendBox(triangles, x0, cy, ground + offset, 0.035, length, 0.075);
    const int count = std::max(2, static_cast<int>(length / 0.14) + 1);
    for (int i = 0; i < count; ++i) {
      const double y = std::min(y0, y1) + 0.3 +
                       i * (length - 0.6) / std::max(1, count - 1);
      appendBox(triangles, x0, y, ground + 0.58, 0.025, 0.07, 0.95);
    }
    const int posts = std::max(2, static_cast<int>(length / 2.0) + 1);
    for (int i = 0; i < posts; ++i) {
      const double y = std::min(y0, y1) + i * length / std::max(1, posts - 1);
      appendBox(triangles, x0, y, ground + 0.62, 0.10, 0.10, 1.18);
    }
  }
  return triangles;
}

std::array<double, 3> pointAt(const std::vector<std::vector<double>>& v,
                              size_t index) {
  return {v[index][0], v[index][1], v[index][2]};
}

struct CgltfFile {
  cgltf_data* data = nullptr;
  ~CgltfFile() { if (data) cgltf_free(data); }
};

struct EnvEntry {
  QString name;
  Material material;
  std::vector<PTri> local;
  std::vector<PTri> merged;
};

std::array<double, 3> accessorValue(const cgltf_accessor* accessor,
                                    cgltf_size index) {
  std::array<double, 3> value{0, 0, 0};
  if (accessor) {
    float out[3] = {0, 0, 0};
    cgltf_accessor_read_float(accessor, index, out, accessor->type ==
                             cgltf_type_vec2 ? 2 : 3);
    value = {out[0], out[1], out[2]};
  }
  return value;
}

Material materialFromCgltf(const cgltf_material* source, const QDir& assetDir) {
  Material material;
  if (!source) return material;
  if (source->has_pbr_metallic_roughness) {
    const cgltf_texture_view& view =
        source->pbr_metallic_roughness.base_color_texture;
    if (view.texture && view.texture->image && view.texture->image->uri) {
      const QString texture =
          QFileInfo(assetDir.filePath(QString::fromUtf8(view.texture->image->uri)))
              .absoluteFilePath();
      if (QFileInfo::exists(texture)) {
        material.texture = texture;
        return material;
      }
    }
    const auto& factor = source->pbr_metallic_roughness.base_color_factor;
    material.color = {factor[0], factor[1], factor[2]};
  }
  return material;
}

bool loadCgltfEntries(const QString& path, const QString& assetName,
                      const QString& work, bool withUv,
                      std::vector<EnvEntry>* entries, QString* error) {
  cgltf_options options{};
  CgltfFile file;
  const QByteArray nativePath = path.toUtf8();
  if (cgltf_parse_file(&options, nativePath.constData(), &file.data) !=
      cgltf_result_success) {
    if (error) *error = QStringLiteral("cannot parse glTF: ") + path;
    return false;
  }
  if (cgltf_load_buffers(&options, file.data, nativePath.constData()) !=
      cgltf_result_success) {
    if (error) *error = QStringLiteral("cannot load glTF buffers: ") + path;
    return false;
  }
  const QDir assetDir = QFileInfo(path).absoluteDir();
  int entryIndex = 0;
  for (cgltf_size meshIndex = 0; meshIndex < file.data->meshes_count; ++meshIndex) {
    const cgltf_mesh& mesh = file.data->meshes[meshIndex];
    for (cgltf_size primitiveIndex = 0; primitiveIndex < mesh.primitives_count;
         ++primitiveIndex) {
      const cgltf_primitive& primitive = mesh.primitives[primitiveIndex];
      if (primitive.type != cgltf_primitive_type_triangles) continue;
      const cgltf_accessor* positions = nullptr;
      const cgltf_accessor* texcoords = nullptr;
      for (cgltf_size a = 0; a < primitive.attributes_count; ++a) {
        const cgltf_attribute& attribute = primitive.attributes[a];
        if (attribute.type == cgltf_attribute_type_position)
          positions = attribute.data;
        if (attribute.type == cgltf_attribute_type_texcoord &&
            (attribute.index == 0 || !texcoords))
          texcoords = attribute.data;
      }
      if (!positions) continue;
      EnvEntry entry;
      entry.name = assetName + QStringLiteral("_") + QString::number(entryIndex++);
      entry.material = materialFromCgltf(primitive.material, assetDir);
      const size_t indexCount = primitive.indices ? primitive.indices->count
                                                  : positions->count;
      for (size_t i = 0; i + 2 < indexCount; i += 3) {
        PTri triangle;
        for (int corner = 0; corner < 3; ++corner) {
          const cgltf_size index = primitive.indices
              ? cgltf_accessor_read_index(primitive.indices, i + corner)
              : i + corner;
          const std::array<double, 3> p = accessorValue(positions, index);
          PVertex vertex;
          vertex.x = p[0];
          vertex.y = -p[2];
          vertex.z = p[1];
          if (withUv && texcoords) {
            float uv[2] = {0, 0};
            cgltf_accessor_read_float(texcoords, index, uv, 2);
            vertex.u = uv[0];
            vertex.v = uv[1];
          }
          triangle[corner] = vertex;
        }
        entry.local.push_back(triangle);
      }
      if (!entry.local.empty()) entries->push_back(std::move(entry));
    }
  }
  Q_UNUSED(work);
  return true;
}

}  // namespace

bool export_mitsuba_scene(const QString& scene_json_path, const QString& xml_path,
                          const MitsubaSceneOptions& options, QString* error) {
  if (error) error->clear();
  QFile jsonFile(scene_json_path);
  if (!jsonFile.open(QIODevice::ReadOnly)) {
    if (error) *error = QStringLiteral("cannot read scene JSON: ") + scene_json_path;
    return false;
  }
  const QByteArray json = jsonFile.readAll();
  const auto parsed = rfl::json::read<SceneJson>(std::string(json.constData(), json.size()));
  if (!parsed) {
    if (error) *error = QString::fromStdString(parsed.error().what());
    return false;
  }
  const SceneJson& scene = *parsed;
  if (scene.bounds.min.size() < 3 || scene.bounds.max.size() < 3) {
    if (error) *error = QStringLiteral("scene has no bounds");
    return false;
  }
  const PhotoJson photo = scene.photo.value_or(PhotoJson{});
  const QString assets = options.assets_root;
  const QFileInfo xmlInfo(xml_path);
  const QDir work = QDir(xmlInfo.absolutePath()).filePath(
      xmlInfo.completeBaseName() + QStringLiteral("-mitsuba"));
  if (!QDir().mkpath(work.path())) {
    if (error) *error = QStringLiteral("cannot create scene work directory");
    return false;
  }

  const QString meshPrefix = work.filePath(QStringLiteral("mesh_"));
  std::map<std::string, MaterialJson> definitions;
  for (const MaterialJson& material : scene.materials)
    definitions[material.id] = material;

  struct Group {
    Material material;
    std::vector<PTri> triangles;
  };
  std::map<std::string, Group> groups;
  for (const TriangleJson& triangle : scene.triangles) {
    if (triangle.v.size() < 3 || triangle.kind < 0 ||
        triangle.kind >= static_cast<int>(scene.kind_colors.size()))
      continue;
    std::string groupName;
    const MaterialJson* definition = nullptr;
    if (triangle.kind < static_cast<int>(scene.kind_materials.size()) &&
        scene.kind_materials[triangle.kind])
      groupName = *scene.kind_materials[triangle.kind];
    if (!groupName.empty()) {
      const auto found = definitions.find(groupName);
      if (found != definitions.end()) definition = &found->second;
    } else {
      groupName = "kind_" + std::to_string(triangle.kind);
    }
    auto& group = groups[groupName];
    if (group.material.color == std::array<double, 3>{{1, 1, 1}} &&
        group.material.texture.isEmpty() && !group.material.glass && group.triangles.empty()) {
      const QColor kindColor = colorFromKind(scene.kind_colors[triangle.kind]);
      if (definition) {
        group.material = materialFromDefinition(*definition, assets, work,
                                                QString::fromStdString(groupName),
                                                kindColor, error);
      } else {
        group.material.color = colorLinear(kindColor);
      }
    }
    std::array<PVertex, 3> converted;
    for (int i = 0; i < 3; ++i) {
      const std::array<double, 3> p = pointAt(triangle.v, i);
      converted[i] = {p[0] * 0.001, -p[2] * 0.001, p[1] * 0.001, 0, 0};
    }
    const double ux = converted[1].x - converted[0].x;
    const double uy = converted[1].y - converted[0].y;
    const double uz = converted[1].z - converted[0].z;
    const double vx = converted[2].x - converted[0].x;
    const double vy = converted[2].y - converted[0].y;
    const double vz = converted[2].z - converted[0].z;
    const double nx = std::abs(uy * vz - uz * vy);
    const double ny = std::abs(uz * vx - ux * vz);
    const double nz = std::abs(ux * vy - uy * vx);
    for (PVertex& vertex : converted) {
      if (nz >= nx && nz >= ny) {
        vertex.u = vertex.x;
        vertex.v = vertex.y;
      } else if (nx >= ny) {
        vertex.u = vertex.y;
        vertex.v = vertex.z;
      } else {
        vertex.u = vertex.x;
        vertex.v = vertex.z;
      }
    }
    group.triangles.push_back(converted);
  }

  std::vector<Shape> shapes;
  for (auto& [name, group] : groups) {
    const QString ply = meshPrefix + safeName(QString::fromStdString(name)) + ".ply";
    writePly(ply, group.triangles, true);
    Shape shape;
    shape.name = QStringLiteral("house_") + QString::fromStdString(name);
    shape.ply = ply;
    shape.material = group.material;
    shapes.push_back(std::move(shape));
  }

  std::vector<std::pair<double, double>> footprint;
  if (scene.footprint) {
    for (const std::vector<double>& point : *scene.footprint) {
      if (point.size() >= 2 && std::isfinite(point[0]) &&
          std::isfinite(point[1]))
        footprint.emplace_back(point[0] * 0.001, point[1] * 0.001);
    }
  }
  if (footprint.size() < 3) footprint.clear();
  const double minX = scene.bounds.min[0] * 0.001;
  const double maxX = scene.bounds.max[0] * 0.001;
  const double minY = scene.bounds.min[1] * 0.001;
  const double maxY = scene.bounds.max[1] * 0.001;
  const double y0 = -scene.bounds.max[2] * 0.001;
  const double y1 = -scene.bounds.min[2] * 0.001;
  const double ground = scene.ground_y * 0.001;

  {
    Shape groundShape;
    groundShape.name = QStringLiteral("ground");
    groundShape.ply = work.filePath(QStringLiteral("ground.ply"));
    const std::vector<PTri> groundTriangles{
        {{{-30, -30, ground, -30 * 0.18, -30 * 0.18},
          {30, -30, ground, 30 * 0.18, -30 * 0.18},
          {30, 30, ground, 30 * 0.18, 30 * 0.18}}},
        {{{-30, -30, ground, -30 * 0.18, -30 * 0.18},
          {30, 30, ground, 30 * 0.18, 30 * 0.18},
          {-30, 30, ground, -30 * 0.18, 30 * 0.18}}}};
    writePly(groundShape.ply, groundTriangles, true);
    groundShape.material.texture =
        QFileInfo(QDir(assets).filePath(QStringLiteral("environment/lawn/albedo.jpg")))
            .absoluteFilePath();
    shapes.push_back(std::move(groundShape));
  }

  if (photo.environment != "none") {
    const bool garden = photo.garden;
    const double bedX0 = std::max(minX + 0.5, 0.2);
    const double bedX1 = std::min(maxX - 0.25, 3.8);
    const double bedY0 = y0 - 1.45;
    const double bedY1 = y0 - 0.15;
    const bool bedOk = garden && bedX1 - bedX0 > 1.0 && bedY1 - bedY0 > 0.5;
    const double margin = 6.0, front = 14.0, back = 4.0, spacing = 1.2;

    const std::map<QString, QString> variantFiles{
        {QStringLiteral("lush"), QStringLiteral("a")},
        {QStringLiteral("olive"), QStringLiteral("b")},
        {QStringLiteral("dry"), QStringLiteral("c")},
        {QStringLiteral("dark"), QStringLiteral("d")}};
    std::vector<QString> letters;
    const QString grassChoice = QString::fromStdString(photo.grass);
    if (variantFiles.count(grassChoice))
      letters.push_back(variantFiles.at(grassChoice));
    else
      letters = {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"),
                 QStringLiteral("d")};
    std::map<QString, std::vector<EnvEntry>> grass;
    for (const QString& letter : letters) {
      const QString path =
          QDir(assets).filePath(QStringLiteral("environment/grass_patch/grass_patch_") +
                                letter + QStringLiteral(".glb"));
      if (!loadCgltfEntries(path, QStringLiteral("grass_") + letter, work.path(),
                            false, &grass[letter], error))
        return false;
    }
    std::mt19937 rng(17);
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    int patchIndex = 0;
    struct Region { double x0, x1, y0, y1; };
    const std::vector<Region> regions{{minX - margin, maxX + margin,
                                       y0 - front, y1 + back}};
    for (const Region& region : regions) {
      const int countX = std::max(1, static_cast<int>(std::ceil(
                                         (region.x1 - region.x0) / spacing)));
      const int countY = std::max(1, static_cast<int>(std::ceil(
                                         (region.y1 - region.y0) / spacing)));
      for (int ix = 0; ix < countX; ++ix) {
        for (int iy = 0; iy < countY; ++iy) {
          const double x = region.x0 + (ix + 0.5) * (region.x1 - region.x0) / countX;
          const double y = region.y0 + (iy + 0.5) * (region.y1 - region.y0) / countY;
          if (bedOk && x > bedX0 - 0.3 && x < bedX1 + 0.3 && y > bedY0 - 0.3 &&
              y < bedY1 + 0.3)
            continue;
          if (!footprint.empty()) {
            if (point_inside_polygon(x, y, footprint)) continue;
          } else if (x > minX - 0.25 && x < maxX + 0.25 &&
                     y > y0 - 0.25 && y < y1 + 0.25) {
            continue;
          }
          const QString& letter = letters[patchIndex % letters.size()];
          const double scale = 1.5 / spacing * (0.94 + 0.08 * unit(rng));
          const double rotation = 2.0 * kPi * unit(rng);
          for (EnvEntry& entry : grass[letter]) {
            for (const PTri& triangle : entry.local)
              entry.merged.push_back(transformTri(triangle, x, y, ground,
                                                  rotation, scale));
          }
          ++patchIndex;
        }
      }
    }
    for (auto& [letter, entries] : grass) {
      for (size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].merged.empty()) continue;
        const QString pl = work.filePath(QStringLiteral("env_grass_") + letter +
                                         QStringLiteral("_") + QString::number(i) +
                                         QStringLiteral(".ply"));
        writePly(pl, entries[i].merged, false);
        Shape shape;
        shape.name = QStringLiteral("env_grass_") + letter + QStringLiteral("_") +
                     QString::number(i);
        shape.ply = pl;
        shape.material = entries[i].material;
        shapes.push_back(std::move(shape));
      }
    }

    if (photo.trees > 0) {
      std::vector<EnvEntry> trees;
      if (!loadCgltfEntries(
              QDir(assets).filePath(
                  QStringLiteral("environment/island_tree_02/island_tree_02.gltf")),
              QStringLiteral("tree"), work.path(), true, &trees, error))
        return false;
      const std::vector<std::array<double, 4>> specs{{
          {minX - 4.5, y1 + 0.6, 2.0, 1.7}, {maxX + 2.8, y1 + 2.6, 2.35, 0.4},
          {maxX + 0.4, y1 + 5.5, 2.55, 2.6}, {minX - 1.0, y1 + 4.0, 2.15, 0.9},
          {maxX + 4.2, y1 + 1.2, 2.0, 2.0}, {minX - 6.5, y0 - 3.0, 2.3, 0.8},
          {maxX + 6.0, y0 - 2.0, 2.4, 1.4}, {minX + 4.0, y1 + 8.0, 2.5, 2.2}}};
      for (const EnvEntry& entry : trees) {
        writePly(work.filePath(entry.name + QStringLiteral(".ply")), entry.local,
                 true);
      }
      for (int instance = 0; instance < std::min<int>(photo.trees, 8); ++instance) {
        for (size_t i = 0; i < trees.size(); ++i) {
          Shape shape;
          shape.name = QStringLiteral("env_tree_") + QString::number(instance) +
                       QStringLiteral("_") + QString::number(i);
          shape.ply = work.filePath(trees[i].name + QStringLiteral(".ply"));
          shape.material = trees[i].material;
          shape.transformed = true;
          shape.tx = specs[instance][0];
          shape.ty = specs[instance][1];
          shape.tz = ground;
          shape.scale = specs[instance][2];
          shape.rotation = specs[instance][3];
          shapes.push_back(std::move(shape));
        }
      }
    }

    if (garden) {
      const QString bedPly = work.filePath(QStringLiteral("env_garden_bed.ply"));
      std::vector<PTri> bed{{{bedX0, bedY0, ground + 0.04, bedX0 * 0.55, bedY0 * 0.55},
                             {bedX1, bedY0, ground + 0.04, bedX1 * 0.55, bedY0 * 0.55},
                             {bedX1, bedY1, ground + 0.04, bedX1 * 0.55, bedY1 * 0.55}}};
      bed.push_back({{{bedX0, bedY0, ground + 0.04, bedX0 * 0.55, bedY0 * 0.55},
                      {bedX1, bedY1, ground + 0.04, bedX1 * 0.55, bedY1 * 0.55},
                      {bedX0, bedY1, ground + 0.04, bedX0 * 0.55, bedY1 * 0.55}}});
      writePly(bedPly, bed, true);
      Shape shape;
      shape.name = QStringLiteral("env_garden_bed");
      shape.ply = bedPly;
      shape.material.texture = QFileInfo(QDir(assets).filePath(
          QStringLiteral("environment/brown_mud/albedo.jpg"))).absoluteFilePath();
      shapes.push_back(std::move(shape));

      std::vector<EnvEntry> boulders;
      if (!loadCgltfEntries(
              QDir(assets).filePath(
                  QStringLiteral("environment/boulder_01/boulder_01.gltf")),
              QStringLiteral("boulder"), work.path(), true, &boulders, error))
        return false;
      for (const EnvEntry& entry : boulders)
        writePly(work.filePath(entry.name + QStringLiteral(".ply")), entry.local, true);
      const std::vector<std::array<double, 3>> positions{
          {bedX0 + 0.55, bedY0 + 0.45, 0.30}, {bedX1 - 0.45, bedY0 + 0.85, 0.24}};
      for (int instance = 0; instance < 2; ++instance) {
        for (const EnvEntry& entry : boulders) {
          Shape shape;
          shape.name = QStringLiteral("env_boulder_") + QString::number(instance) +
                       QStringLiteral("_") + entry.name;
          shape.ply = work.filePath(entry.name + QStringLiteral(".ply"));
          shape.material = entry.material;
          shape.transformed = true;
          shape.tx = positions[instance][0];
          shape.ty = positions[instance][1];
          shape.tz = ground + 0.05;
          shape.scale = positions[instance][2];
          shapes.push_back(std::move(shape));
        }
      }
    }

    if (photo.fence) {
      const QString fencePly = work.filePath(QStringLiteral("env_fence.ply"));
      std::vector<PTri> triangles;
      const std::vector<PTri> side = fenceTriangles(maxX + 3.4, y0 - 2.2,
                                                     maxX + 3.4, y1 + 1.2, ground);
      triangles.insert(triangles.end(), side.begin(), side.end());
      const std::vector<PTri> rear = fenceTriangles(minX - 2.0, y1 + 2.2,
                                                     maxX + 3.4, y1 + 2.2, ground);
      triangles.insert(triangles.end(), rear.begin(), rear.end());
      writePly(fencePly, triangles, false);
      Shape shape;
      shape.name = QStringLiteral("env_fence");
      shape.ply = fencePly;
      shape.material.color = {0.95, 0.93, 0.90};
      shapes.push_back(std::move(shape));
    }

    if (photo.objects) {
      const std::vector<SceneObjectJson>& objects = *photo.objects;
      const auto has_kind = [&objects](const std::string& kind) {
        return std::any_of(objects.begin(), objects.end(),
                           [&kind](const SceneObjectJson& object) {
                             return object.kind == kind;
                           });
      };
      const auto write_entries = [&](const std::vector<EnvEntry>& entries) {
        for (const EnvEntry& entry : entries)
          writePly(work.filePath(entry.name + QStringLiteral(".ply")), entry.local,
                   true);
      };
      if (has_kind("tree")) {
        std::vector<EnvEntry> entries;
        if (!loadCgltfEntries(
                QDir(assets).filePath(
                    QStringLiteral("environment/island_tree_02/island_tree_02.gltf")),
                QStringLiteral("explicit_tree"), work.path(), true, &entries,
                error))
          return false;
        write_entries(entries);
        int index = 0;
        for (const SceneObjectJson& object : objects) {
          if (object.kind != "tree") continue;
          for (const EnvEntry& entry : entries) {
            Shape shape;
            shape.name = QStringLiteral("env_explicit_tree_") +
                         QString::number(index) + QStringLiteral("_") + entry.name;
            shape.ply = work.filePath(entry.name + QStringLiteral(".ply"));
            shape.material = entry.material;
            shape.transformed = true;
            shape.tx = object.x * 0.001;
            shape.ty = object.y * 0.001;
            shape.tz = ground;
            shape.scale = object.scale;
            shape.rotation = object.rotation * kPi / 180.0;
            shapes.push_back(std::move(shape));
          }
          ++index;
        }
      }
      if (has_kind("shrub")) {
        std::vector<EnvEntry> entries;
        if (!loadCgltfEntries(
                QDir(assets).filePath(
                    QStringLiteral("environment/shrub_01/shrub_01.gltf")),
                QStringLiteral("explicit_shrub"), work.path(), true, &entries,
                error))
          return false;
        write_entries(entries);
        int index = 0;
        for (const SceneObjectJson& object : objects) {
          if (object.kind != "shrub") continue;
          for (const EnvEntry& entry : entries) {
            Shape shape;
            shape.name = QStringLiteral("env_explicit_shrub_") +
                         QString::number(index) + QStringLiteral("_") + entry.name;
            shape.ply = work.filePath(entry.name + QStringLiteral(".ply"));
            shape.material = entry.material;
            shape.transformed = true;
            shape.tx = object.x * 0.001;
            shape.ty = object.y * 0.001;
            shape.tz = ground;
            shape.scale = object.scale;
            shape.rotation = object.rotation * kPi / 180.0;
            shapes.push_back(std::move(shape));
          }
          ++index;
        }
      }
      if (has_kind("boulder")) {
        std::vector<EnvEntry> entries;
        if (!loadCgltfEntries(
                QDir(assets).filePath(
                    QStringLiteral("environment/boulder_01/boulder_01.gltf")),
                QStringLiteral("explicit_boulder"), work.path(), true, &entries,
                error))
          return false;
        write_entries(entries);
        int index = 0;
        for (const SceneObjectJson& object : objects) {
          if (object.kind != "boulder") continue;
          for (const EnvEntry& entry : entries) {
            Shape shape;
            shape.name = QStringLiteral("env_explicit_boulder_") +
                         QString::number(index) + QStringLiteral("_") + entry.name;
            shape.ply = work.filePath(entry.name + QStringLiteral(".ply"));
            shape.material = entry.material;
            shape.transformed = true;
            shape.tx = object.x * 0.001;
            shape.ty = object.y * 0.001;
            shape.tz = ground + 0.05;
            shape.scale = object.scale;
            shape.rotation = object.rotation * kPi / 180.0;
            shapes.push_back(std::move(shape));
          }
          ++index;
        }
      }
      const auto add_flat = [&](const QString& name, const SceneObjectJson& object,
                                double z, const QString& texture_path) {
        const double angle = object.rotation * kPi / 180.0;
        const double cx = object.x * 0.001, cy = object.y * 0.001;
        const double hw = object.width * 0.0005, hd = object.depth * 0.0005;
        const auto rotate_point = [&](double x, double y) {
          return std::array<double, 2>{cx + std::cos(angle) * x -
                                             std::sin(angle) * y,
                                       cy + std::sin(angle) * x +
                                             std::cos(angle) * y};
        };
        const auto p0 = rotate_point(-hw, -hd);
        const auto p1 = rotate_point(hw, -hd);
        const auto p2 = rotate_point(hw, hd);
        const auto p3 = rotate_point(-hw, hd);
        const auto vertex = [z](const std::array<double, 2>& p) {
          return PVertex{p[0], p[1], z, p[0] * 0.5, p[1] * 0.5};
        };
        const std::vector<PTri> triangles{
            {vertex(p0), vertex(p1), vertex(p2)},
            {vertex(p0), vertex(p2), vertex(p3)}};
        const QString path = work.filePath(name + QStringLiteral(".ply"));
        writePly(path, triangles, true);
        Shape shape;
        shape.name = name;
        shape.ply = path;
        shape.material.texture =
            QFileInfo(QDir(assets).filePath(texture_path)).absoluteFilePath();
        shapes.push_back(std::move(shape));
      };
      int index = 0;
      for (const SceneObjectJson& object : objects) {
        if (object.kind == "path") {
          add_flat(QStringLiteral("env_explicit_path_") + QString::number(index),
                   object, ground + 0.025, QStringLiteral("materials/paving_gray/albedo.jpg"));
        } else if (object.kind == "garden") {
          add_flat(QStringLiteral("env_explicit_garden_") + QString::number(index),
                   object, ground + 0.04,
                   QStringLiteral("environment/brown_mud/albedo.jpg"));
        } else if (object.kind == "fence") {
          const double angle = object.rotation * kPi / 180.0;
          const double cx = object.x * 0.001, cy = object.y * 0.001;
          const double half = object.width * 0.0005;
          const double x0 = cx - std::cos(angle) * half;
          const double y0 = cy - std::sin(angle) * half;
          const double x1 = cx + std::cos(angle) * half;
          const double y1 = cy + std::sin(angle) * half;
          const QString path = work.filePath(
              QStringLiteral("env_explicit_fence_") + QString::number(index) +
              QStringLiteral(".ply"));
          writePly(path, fenceTriangles(x0, y0, x1, y1, ground), false);
          Shape shape;
          shape.name = QStringLiteral("env_explicit_fence_") +
                       QString::number(index);
          shape.ply = path;
          shape.material.color = {0.95, 0.93, 0.90};
          shapes.push_back(std::move(shape));
        }
        ++index;
      }
    }
  }

  QString xml;
  QTextStream out(&xml);
  out.setRealNumberPrecision(10);
  out << "<scene version=\"3.9.1\">\n";
  out << "  <integrator type=\"path\"><integer name=\"max_depth\" value=\"8\"/></integrator>\n";
  const double centerX = (minX + maxX) / 2.0;
  const double centerZ = (scene.bounds.min[2] * 0.001 + scene.bounds.max[2] * 0.001) / 2.0;
  const double radius = std::max(
      1.0, std::sqrt(std::pow(maxX - minX, 2) + std::pow(maxY - minY, 2) +
                         std::pow(-scene.bounds.min[2] * 0.001 -
                                  -scene.bounds.max[2] * 0.001, 2)) / 2.0);
  const double aspect =
      static_cast<double>(options.width) / std::max(1, options.height);
  double originX = 0.0, originY = 0.0, originZ = 0.0;
  double targetX = 0.0, targetY = 0.0, targetZ = 0.0;
  double upX = 0.0, upY = 0.0, upZ = 1.0;
  double horizontalFov = 0.0;
  const bool hasCamera =
      scene.camera && scene.camera->eye.size() >= 3 &&
      scene.camera->target.size() >= 3 && scene.camera->up.size() >= 3 &&
      std::isfinite(scene.camera->fov_y) && scene.camera->fov_y > 1.0;
  if (hasCamera) {
    // The scene is Y-up and in millimetres; Mitsuba uses metres and Z-up.
    const CameraJson& camera = *scene.camera;
    originX = camera.eye[0] * 0.001;
    originY = -camera.eye[2] * 0.001;
    originZ = camera.eye[1] * 0.001;
    targetX = camera.target[0] * 0.001;
    targetY = -camera.target[2] * 0.001;
    targetZ = camera.target[1] * 0.001;
    upX = camera.up[0];
    upY = -camera.up[2];
    upZ = camera.up[1];
    horizontalFov =
        std::atan(std::tan(camera.fov_y * kPi / 180.0 / 2.0) * aspect);
  } else {
    const bool photoView = scene.view_preset == "photo_left";
    const double fov = 35.0 * kPi / 180.0;
    const double azimuth = (photoView ? -35.0 : 35.0) * kPi / 180.0;
    const double horizontal = radius / std::sin(fov / 2.0) * (photoView ? 0.78 : 1.0);
    const double eyeX = centerX + std::sin(azimuth) * horizontal;
    const double eyeZ = centerZ + std::cos(azimuth) * horizontal;
    const double eyeY = photoView ? ground + 1.5 : (minY + maxY) / 2.0;
    const double targetYValue = photoView ? ground + 1.0 : (minY + maxY) / 2.0;
    originX = eyeX;
    originY = -eyeZ;
    originZ = eyeY;
    targetX = centerX;
    targetY = -centerZ;
    targetZ = targetYValue;
    upX = 0.0;
    upY = 0.0;
    upZ = 1.0;
    horizontalFov = std::atan(std::tan(fov / 2.0) * aspect);
  }
  out << "  <sensor type=\"perspective\">\n"
      << "    <float name=\"fov\" value=\"" << num(horizontalFov * 2.0 * 180.0 / kPi * 0.87)
      << "\"/>\n"
      << "    <transform name=\"to_world\"><lookat origin=\"" << num(originX) << ", "
      << num(originY) << ", " << num(originZ) << "\" target=\"" << num(targetX)
      << ", " << num(targetY) << ", " << num(targetZ) << "\" up=\"" << num(upX)
      << ", " << num(upY) << ", " << num(upZ) << "\"/></transform>\n"
      << "    <film type=\"hdrfilm\"><integer name=\"width\" value=\"" << options.width
      << "\"/><integer name=\"height\" value=\"" << options.height
      << "\"/><string name=\"pixel_format\" value=\"rgb\"/></film>\n"
      << "    <sampler type=\"independent\"><integer name=\"sample_count\" value=\""
      << options.samples << "\"/></sampler>\n"
      << "  </sensor>\n";
  const QString hdri = QFileInfo(QDir(assets).filePath(
      QStringLiteral("hdri/") +
      (photo.sky == "clear" ? QStringLiteral("kloofendal_43d_clear_puresky_4k.hdr")
                            : QStringLiteral("kloofendal_48d_partly_cloudy_puresky_4k.hdr"))))
                             .absoluteFilePath();
  out << "  <emitter type=\"envmap\"><string name=\"filename\" value=\"" << xmlEscape(hdri)
      << "\"/><float name=\"scale\" value=\"1\"/></emitter>\n"
      << "  <emitter type=\"directional\"><vector name=\"direction\" x=\""
      << (photo.light == "golden" ? "0.62" : photo.light == "overcast" ? "0.25" : "0.45")
      << "\" y=\""
      << (photo.light == "golden" ? "-0.35" : photo.light == "overcast" ? "-0.80" : "-0.60")
      << "\" z=\""
      << (photo.light == "golden" ? "-0.70" : photo.light == "overcast" ? "-0.54" : "-0.68")
      << "\"/><rgb name=\"irradiance\" value=\""
      << (photo.light == "golden" ? "2.6 1.8 1.0" : photo.light == "overcast" ? "1.2 1.25 1.35" : "2.5 2.2 1.8")
      << "\"/></emitter>\n";
  for (const Shape& shape : shapes) writeShape(out, shape);
  out << "</scene>\n";

  QFile xmlFile(xml_path);
  if (!xmlFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
    if (error) *error = QStringLiteral("cannot write Mitsuba XML: ") + xml_path;
    return false;
  }
  xmlFile.write(xml.toUtf8());
  if (!xmlFile.flush()) {
    if (error) *error = QStringLiteral("cannot flush Mitsuba XML");
    return false;
  }
  return true;
}

}  // namespace sketchcad::photo

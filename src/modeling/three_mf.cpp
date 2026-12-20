#include "sketchcad/shape_export.h"

#include "sketchcad/assembly_geometry.h"

#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Tool.hxx>
#include <gp_Ax1.hxx>
#include <gp_Dir.hxx>
#include <gp_Vec.hxx>
#include <Poly_Triangulation.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace sketchcad {
namespace {

struct ZipEntry {
  std::string name;
  std::string data;
  std::uint32_t crc = 0;
  std::uint32_t size = 0;
  std::uint32_t offset = 0;
};

std::uint32_t crc32(const std::string& data) {
  static std::array<std::uint32_t, 256> table = [] {
    std::array<std::uint32_t, 256> values{};
    for (std::uint32_t index = 0; index < 256; ++index) {
      std::uint32_t value = index;
      for (int bit = 0; bit < 8; ++bit)
        value = (value & 1u) ? (value >> 1) ^ 0xEDB88320u : value >> 1;
      values[index] = value;
    }
    return values;
  }();
  std::uint32_t value = 0xFFFFFFFFu;
  for (const unsigned char byte : data)
    value = table[(value ^ byte) & 0xFFu] ^ (value >> 8);
  return value ^ 0xFFFFFFFFu;
}

void put16(std::ofstream& file, std::uint32_t value) {
  const std::uint16_t low = static_cast<std::uint16_t>(value & 0xFFFFu);
  file.write(reinterpret_cast<const char*>(&low), sizeof(low));
}

void put32(std::ofstream& file, std::uint32_t value) {
  file.write(reinterpret_cast<const char*>(&value), sizeof(value));
}

struct MeshData {
  std::vector<std::array<double, 3>> vertices;
  std::vector<std::array<int, 3>> triangles;
};

MeshData mesh_shape(const TopoDS_Shape& shape) {
  std::vector<std::array<double, 3>> vertices;
  std::vector<std::array<int, 3>> triangles;
  BRepMesh_IncrementalMesh mesh(shape, 0.1, false, 0.3, true);
  if (!mesh.IsDone()) return {};
  for (TopExp_Explorer explorer(shape, TopAbs_FACE); explorer.More();
       explorer.Next()) {
    const TopoDS_Face& face = TopoDS::Face(explorer.Current());
    TopLoc_Location location;
    const Handle(Poly_Triangulation)& triangulation =
        BRep_Tool::Triangulation(face, location);
    if (triangulation.IsNull()) continue;
    const gp_Trsf& transform = location.Transformation();
    const bool reversed = face.Orientation() == TopAbs_REVERSED;
    const int base = static_cast<int>(vertices.size());
    for (int index = 1; index <= triangulation->NbNodes(); ++index) {
      const gp_Pnt point = triangulation->Node(index).Transformed(transform);
      vertices.push_back({point.X(), point.Y(), point.Z()});
    }
    for (int index = 1; index <= triangulation->NbTriangles(); ++index) {
      int first = 0, second = 0, third = 0;
      triangulation->Triangle(index).Get(first, second, third);
      if (reversed) std::swap(second, third);
      triangles.push_back(
          {base + first - 1, base + second - 1, base + third - 1});
    }
  }
  return {std::move(vertices), std::move(triangles)};
}

std::string xml_escape(std::string_view value) {
  std::string escaped;
  escaped.reserve(value.size());
  for (const char c : value) {
    switch (c) {
      case '&': escaped += "&amp;"; break;
      case '<': escaped += "&lt;"; break;
      case '>': escaped += "&gt;"; break;
      case '"': escaped += "&quot;"; break;
      case '\'': escaped += "&apos;"; break;
      default: escaped += c; break;
    }
  }
  return escaped;
}

struct XmlObject {
  MeshData mesh;
  std::string name;
  std::string color;
};

std::string objects_xml(const std::vector<XmlObject>& objects) {
  if (objects.empty()) return {};
  // Slicers read the Materials Extension's colorgroup/color resources; the
  // core basematerials element is ignored by Bambu Studio and OrcaSlicer.
  // One group per unique colour avoids their single-colour-per-group quirk.
  std::vector<std::string> colors;
  std::map<std::string, std::size_t> color_ids;
  std::vector<std::size_t> object_colors(objects.size());
  std::vector<bool> has_color(objects.size(), false);
  for (std::size_t index = 0; index < objects.size(); ++index) {
    if (objects[index].color.empty()) continue;
    auto found = color_ids.find(objects[index].color);
    if (found == color_ids.end()) {
      found = color_ids.emplace(objects[index].color, colors.size()).first;
      colors.push_back(objects[index].color);
    }
    object_colors[index] = found->second;
    has_color[index] = true;
  }
  const bool colored = !colors.empty();
  const std::size_t group_base = objects.size() + 1;

  std::ostringstream xml;
  xml.imbue(std::locale::classic());
  xml << std::fixed << std::setprecision(6);
  xml << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
         "<model unit=\"millimeter\" xml:lang=\"en-US\" "
         "xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\"";
  if (colored)
    xml << " xmlns:m=\"http://schemas.microsoft.com/3dmanufacturing/material/2015/02\"";
  xml << ">\n <resources>\n";
  if (colored) {
    for (std::size_t index = 0; index < colors.size(); ++index) {
      xml << "  <m:colorgroup id=\"" << (group_base + index) << "\">\n"
          << "   <m:color color=\"" << xml_escape(colors[index]) << "\"/>\n"
          << "  </m:colorgroup>\n";
    }
  }
  for (std::size_t index = 0; index < objects.size(); ++index) {
    const XmlObject& object = objects[index];
    xml << "  <object id=\"" << (index + 1) << "\" type=\"model\" name=\""
        << xml_escape(object.name) << "\"";
    if (has_color[index])
      xml << " pid=\"" << (group_base + object_colors[index])
          << "\" pindex=\"0\"";
    xml << ">\n   <mesh>\n    <vertices>\n";
    for (const auto& vertex : object.mesh.vertices)
      xml << "     <vertex x=\"" << vertex[0] << "\" y=\"" << vertex[1]
          << "\" z=\"" << vertex[2] << "\"/>\n";
    xml << "    </vertices>\n    <triangles>\n";
    for (const auto& triangle : object.mesh.triangles) {
      xml << "     <triangle v1=\"" << triangle[0] << "\" v2=\""
          << triangle[1] << "\" v3=\"" << triangle[2] << "\"";
      if (has_color[index]) xml << " p1=\"0\"";
      xml << "/>\n";
    }
    xml << "    </triangles>\n   </mesh>\n  </object>\n";
  }
  xml << " </resources>\n <build>\n";
  for (std::size_t index = 0; index < objects.size(); ++index)
    xml << "  <item objectid=\"" << (index + 1) << "\"/>\n";
  xml << " </build>\n</model>\n";
  return xml.str();
}

std::string model_xml(const std::vector<TopoDS_Shape>& shapes,
                      const std::vector<ThreeMfStyle>& styles) {
  std::vector<XmlObject> objects;
  for (std::size_t index = 0; index < shapes.size(); ++index) {
    if (shapes[index].IsNull()) continue;
    MeshData mesh = mesh_shape(shapes[index]);
    if (mesh.triangles.empty()) continue;
    XmlObject object;
    object.mesh = std::move(mesh);
    const std::size_t number = objects.size() + 1;
    if (index < styles.size()) {
      object.name = styles[index].name;
      object.color = styles[index].color;
    }
    if (object.name.empty()) object.name = "Body " + std::to_string(number);
    objects.push_back(std::move(object));
  }
  return objects_xml(objects);
}

std::string instances_xml(const std::vector<TopoDS_Shape>& shapes,
                          const std::vector<ThreeMfStyle>& styles,
                          const std::vector<ThreeMfPlacement>& placements) {
  if (shapes.empty() || placements.empty()) return {};
  std::vector<MeshData> meshes(shapes.size());
  std::vector<bool> meshed(shapes.size(), false);
  std::vector<std::array<double, 6>> bounds(shapes.size());
  std::vector<bool> has_bounds(shapes.size(), false);
  std::vector<XmlObject> objects;
  objects.reserve(placements.size());
  for (const ThreeMfPlacement& placement : placements) {
    if (placement.shape >= shapes.size()) return {};
    if (shapes[placement.shape].IsNull()) return {};
    for (const double value : placement.translation)
      if (!std::isfinite(value)) return {};
    for (const double value : placement.rotation)
      if (!std::isfinite(value)) return {};
    if (!meshed[placement.shape]) {
      meshes[placement.shape] = mesh_shape(shapes[placement.shape]);
      meshed[placement.shape] = true;
    }
    const MeshData& mesh = meshes[placement.shape];
    if (mesh.triangles.empty()) return {};
    if (!has_bounds[placement.shape]) {
      const auto shape_bounds_value = shape_bounds(shapes[placement.shape]);
      if (!shape_bounds_value) return {};
      bounds[placement.shape] = *shape_bounds_value;
      has_bounds[placement.shape] = true;
    }
    const std::array<double, 6>& box = bounds[placement.shape];
    const gp_Pnt centre((box[0] + box[3]) / 2.0, (box[1] + box[4]) / 2.0,
                        (box[2] + box[5]) / 2.0);
    constexpr double kRadians = std::numbers::pi_v<double> / 180.0;
    gp_Trsf rotate_x;
    gp_Trsf rotate_y;
    gp_Trsf rotate_z;
    rotate_x.SetRotation(gp_Ax1(centre, gp_Dir(1, 0, 0)),
                         placement.rotation[0] * kRadians);
    rotate_y.SetRotation(gp_Ax1(centre, gp_Dir(0, 1, 0)),
                         placement.rotation[1] * kRadians);
    rotate_z.SetRotation(gp_Ax1(centre, gp_Dir(0, 0, 1)),
                         placement.rotation[2] * kRadians);
    gp_Trsf rotate = rotate_z * rotate_y * rotate_x;
    gp_Trsf translate;
    translate.SetTranslation(gp_Vec(placement.translation[0],
                                    placement.translation[1],
                                    placement.translation[2]));
    const gp_Trsf transform = translate * rotate;
    XmlObject object;
    object.mesh.triangles = mesh.triangles;
    object.mesh.vertices.reserve(mesh.vertices.size());
    for (const auto& vertex : mesh.vertices) {
      gp_Pnt point(vertex[0], vertex[1], vertex[2]);
      point.Transform(transform);
      object.mesh.vertices.push_back({point.X(), point.Y(), point.Z()});
    }
    const ThreeMfStyle* style =
        placement.shape < styles.size() ? &styles[placement.shape] : nullptr;
    if (!placement.name.empty())
      object.name = placement.name;
    else if (style)
      object.name = style->name;
    if (object.name.empty())
      object.name = "Body " + std::to_string(objects.size() + 1);
    if (style) object.color = style->color;
    objects.push_back(std::move(object));
  }
  return objects_xml(objects);
}

const char kContentTypes[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/"
    "content-types\">\n"
    " <Default Extension=\"rels\" ContentType=\"application/"
    "vnd.openxmlformats-package.relationships+xml\"/>\n"
    " <Default Extension=\"model\" ContentType=\"application/"
    "vnd.ms-package.3dmanufacturing-3dmodel+xml\"/>\n"
    "</Types>\n";

const char kRelationships[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/"
    "relationships\">\n"
    " <Relationship Target=\"/3D/3dmodel.model\" Id=\"rel0\" Type=\"http://"
    "schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel\"/>\n"
    "</Relationships>\n";

bool write_archive(const std::string& path, std::vector<ZipEntry>& entries) {
  const std::string temporary = path + ".tmp";
  std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
  if (!file) return false;
  std::uint32_t offset = 0;
  for (auto& entry : entries) {
    entry.crc = crc32(entry.data);
    entry.size = static_cast<std::uint32_t>(entry.data.size());
    entry.offset = offset;
    put32(file, 0x04034b50u);
    put16(file, 20);
    put16(file, 0);
    put16(file, 0);
    put16(file, 0);
    put16(file, 0x21);
    put32(file, entry.crc);
    put32(file, entry.size);
    put32(file, entry.size);
    put16(file, static_cast<std::uint32_t>(entry.name.size()));
    put16(file, 0);
    file.write(entry.name.data(), static_cast<std::streamsize>(entry.name.size()));
    file.write(entry.data.data(), static_cast<std::streamsize>(entry.data.size()));
    offset += 30u + static_cast<std::uint32_t>(entry.name.size()) +
              entry.size;
    if (!file) break;
  }
  const std::uint32_t directory_offset = offset;
  for (const auto& entry : entries) {
    put32(file, 0x02014b50u);
    put16(file, 20);
    put16(file, 20);
    put16(file, 0);
    put16(file, 0);
    put16(file, 0);
    put16(file, 0x21);
    put32(file, entry.crc);
    put32(file, entry.size);
    put32(file, entry.size);
    put16(file, static_cast<std::uint32_t>(entry.name.size()));
    put16(file, 0);
    put16(file, 0);
    put16(file, 0);
    put16(file, 0);
    put32(file, 0);
    put32(file, entry.offset);
    file.write(entry.name.data(), static_cast<std::streamsize>(entry.name.size()));
    offset += 46u + static_cast<std::uint32_t>(entry.name.size());
  }
  const std::uint32_t directory_size = offset - directory_offset;
  put32(file, 0x06054b50u);
  put16(file, 0);
  put16(file, 0);
  put16(file, static_cast<std::uint32_t>(entries.size()));
  put16(file, static_cast<std::uint32_t>(entries.size()));
  put32(file, directory_size);
  put32(file, directory_offset);
  put16(file, 0);
  file.close();
  if (!file) {
    std::error_code ignored;
    std::filesystem::remove(temporary, ignored);
    return false;
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error) {
    std::filesystem::remove(temporary, error);
    return false;
  }
  return true;
}

}  // namespace

bool write_3mf(const TopoDS_Shape& shape, const std::string& path) {
  return write_3mf(std::vector<TopoDS_Shape>{shape}, path);
}

bool write_3mf(const std::vector<TopoDS_Shape>& shapes,
               const std::string& path) {
  return write_3mf_styles(shapes, std::vector<ThreeMfStyle>{}, path);
}

bool write_3mf_styles(const std::vector<TopoDS_Shape>& shapes,
                 const std::vector<ThreeMfStyle>& styles,
               const std::string& path) {
  if (shapes.empty() || path.empty()) return false;
  const std::string model = model_xml(shapes, styles);
  if (model.empty()) return false;
  std::vector<ZipEntry> entries{
      {"[Content_Types].xml", kContentTypes},
      {"_rels/.rels", kRelationships},
      {"3D/3dmodel.model", model},
  };
  return write_archive(path, entries);
}

bool write_3mf_instances(const std::vector<TopoDS_Shape>& shapes,
                         const std::vector<ThreeMfStyle>& styles,
                         const std::vector<ThreeMfPlacement>& placements,
                         const std::string& path) {
  if (shapes.empty() || placements.empty() || path.empty()) return false;
  const std::string model = instances_xml(shapes, styles, placements);
  if (model.empty()) return false;
  std::vector<ZipEntry> entries{
      {"[Content_Types].xml", kContentTypes},
      {"_rels/.rels", kRelationships},
      {"3D/3dmodel.model", model},
  };
  return write_archive(path, entries);
}

bool write_3mf(const std::vector<TopoDS_Shape>& shapes,
               const std::vector<std::string>& colors,
               const std::string& path) {
  if (shapes.empty() || path.empty()) return false;
  std::vector<ThreeMfStyle> styles(shapes.size());
  for (std::size_t index = 0; index < shapes.size(); ++index) {
    styles[index].name = "Body " + std::to_string(index + 1);
    styles[index].material = "Body " + std::to_string(index + 1);
    if (!colors.empty())
      styles[index].color = colors[index % colors.size()];
  }
  return write_3mf_styles(shapes, styles, path);
}

}  // namespace sketchcad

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
#include <limits>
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
  // Share vertices between triangles and B-Rep faces; slicers read 3MF
  // meshes without welding coincident points, so unwelded output has open
  // edges and is rejected as non-manifold.
  std::map<std::array<long long, 3>, int> welded_index;
  std::vector<std::array<double, 3>> welded_vertices;
  for (auto& triangle : triangles) {
    for (int corner = 0; corner < 3; ++corner) {
      const std::array<double, 3>& point = vertices[triangle[corner]];
      const std::array<long long, 3> key{
          std::llround(point[0] * 1e5), std::llround(point[1] * 1e5),
          std::llround(point[2] * 1e5)};
      auto found = welded_index.find(key);
      if (found == welded_index.end()) {
        const int index = static_cast<int>(welded_vertices.size());
        welded_index.emplace(key, index);
        welded_vertices.push_back(point);
        triangle[corner] = index;
      } else {
        triangle[corner] = found->second;
      }
    }
  }
  return {std::move(welded_vertices), std::move(triangles)};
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

std::string print_number(double value) {
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << std::fixed << std::setprecision(6) << value;
  std::string text = out.str();
  while (text.size() > 1 && text.back() == '0') text.pop_back();
  if (!text.empty() && text.back() == '.') text.pop_back();
  if (text == "-0") text = "0";
  return text;
}

std::string print_padded(unsigned long long value, int width) {
  std::ostringstream out;
  out << std::setw(width) << std::setfill('0') << value;
  return out.str();
}

MeshData transform_mesh(const MeshData& mesh,
                        const std::array<double, 3>& translation,
                        const std::array<double, 3>& rotation) {
  MeshData moved;
  if (mesh.vertices.empty() || mesh.triangles.empty()) return moved;
  std::array<double, 3> low = mesh.vertices.front();
  std::array<double, 3> high = mesh.vertices.front();
  for (const auto& vertex : mesh.vertices) {
    low = {std::min(low[0], vertex[0]), std::min(low[1], vertex[1]),
           std::min(low[2], vertex[2])};
    high = {std::max(high[0], vertex[0]), std::max(high[1], vertex[1]),
            std::max(high[2], vertex[2])};
  }
  const gp_Pnt centre((low[0] + high[0]) / 2.0, (low[1] + high[1]) / 2.0,
                      (low[2] + high[2]) / 2.0);
  constexpr double kRadians = std::numbers::pi_v<double> / 180.0;
  gp_Trsf rotate_x;
  gp_Trsf rotate_y;
  gp_Trsf rotate_z;
  rotate_x.SetRotation(gp_Ax1(centre, gp_Dir(1, 0, 0)),
                       rotation[0] * kRadians);
  rotate_y.SetRotation(gp_Ax1(centre, gp_Dir(0, 1, 0)),
                       rotation[1] * kRadians);
  rotate_z.SetRotation(gp_Ax1(centre, gp_Dir(0, 0, 1)),
                       rotation[2] * kRadians);
  gp_Trsf rotate = rotate_z * rotate_y * rotate_x;
  gp_Trsf translate;
  translate.SetTranslation(gp_Vec(translation[0], translation[1],
                                  translation[2]));
  const gp_Trsf transform = translate * rotate;
  moved.triangles = mesh.triangles;
  moved.vertices.reserve(mesh.vertices.size());
  for (const auto& vertex : mesh.vertices) {
    gp_Pnt point(vertex[0], vertex[1], vertex[2]);
    point.Transform(transform);
    moved.vertices.push_back({point.X(), point.Y(), point.Z()});
  }
  return moved;
}

bool write_print_project(const std::vector<TopoDS_Shape>& shapes,
                         const std::vector<ThreeMfPrintPlate>& plates,
                         int filament_count, double bed_width, double bed_depth,
                         double bed_height,
                         std::string_view project_settings_json,
                         const std::string& path) {
  if (shapes.empty() || plates.empty() || path.empty()) return false;
  if (filament_count < 1 || project_settings_json.empty()) return false;
  if (!std::isfinite(bed_width) || !std::isfinite(bed_depth) ||
      !std::isfinite(bed_height) || bed_width <= 0 || bed_depth <= 0 ||
      bed_height <= 0)
    return false;

  struct PreparedPart {
    MeshData mesh;
    std::string name;
    int filament = 1;
  };
  struct PreparedPlate {
    std::string name;
    int filament = 1;
    std::vector<PreparedPart> parts;
  };
  std::vector<MeshData> meshes(shapes.size());
  std::vector<bool> meshed(shapes.size(), false);
  std::vector<PreparedPlate> prepared;
  prepared.reserve(plates.size());
  for (const ThreeMfPrintPlate& plate : plates) {
    if (plate.filament < 1 || plate.filament > filament_count ||
        plate.parts.empty())
      return false;
    PreparedPlate target;
    target.name = plate.name;
    target.filament = plate.filament;
    for (const ThreeMfPrintPart& part : plate.parts) {
      if (part.shape >= shapes.size() || shapes[part.shape].IsNull())
        return false;
      if (part.filament < 1 || part.filament > filament_count) return false;
      for (const double value : part.translation)
        if (!std::isfinite(value)) return false;
      for (const double value : part.rotation)
        if (!std::isfinite(value)) return false;
      if (!meshed[part.shape]) {
        meshes[part.shape] = mesh_shape(shapes[part.shape]);
        meshed[part.shape] = true;
      }
      if (meshes[part.shape].triangles.empty()) return false;
      PreparedPart item;
      item.mesh = transform_mesh(meshes[part.shape], part.translation,
                                 part.rotation);
      if (item.mesh.triangles.empty()) return false;
      item.name = part.name;
      item.filament = part.filament;
      target.parts.push_back(std::move(item));
    }
    double lowest = std::numeric_limits<double>::infinity();
    for (const PreparedPart& part : target.parts)
      for (const auto& vertex : part.mesh.vertices)
        lowest = std::min(lowest, vertex[2]);
    if (!std::isfinite(lowest)) return false;
    for (PreparedPart& part : target.parts) {
      for (auto& vertex : part.mesh.vertices) {
        vertex[2] -= lowest;
        if (!std::isfinite(vertex[0]) || !std::isfinite(vertex[1]) ||
            !std::isfinite(vertex[2]))
          return false;
        if (vertex[0] < -1e-6 || vertex[1] < -1e-6 ||
            vertex[0] > bed_width + 1e-6 || vertex[1] > bed_depth + 1e-6 ||
            vertex[2] > bed_height + 1e-6)
          return false;
      }
    }
    prepared.push_back(std::move(target));
  }

  const int plate_cols =
      std::max(1, static_cast<int>(std::ceil(std::sqrt(
                      static_cast<double>(prepared.size())))));
  const double stride_x = bed_width * 1.2;
  const double stride_y = bed_depth * 1.2;
  std::size_t part_number = 0;
  std::string wrappers;
  std::string build_items;
  std::string object_relationships;
  std::string settings_objects;
  std::string settings_plates;
  std::string assemble_items;
  std::vector<std::pair<std::string, std::string>> object_files;
  for (std::size_t plate_index = 0; plate_index < prepared.size();
       ++plate_index) {
    const PreparedPlate& plate = prepared[plate_index];
    const std::size_t wrapper_number = plate_index + 1;
    const unsigned long long wrapper_id = 2 * wrapper_number;
    const unsigned long long wrapper_uuid_number = wrapper_number;
    const bool row_wrap = plate_index / plate_cols > 0;
    const double origin_x =
        static_cast<double>(plate_index % plate_cols) * stride_x;
    const double origin_y =
        -static_cast<double>(plate_index / plate_cols) * stride_y;
    (void)row_wrap;
    const std::string transform =
        "1 0 0 0 1 0 0 0 1 " + print_number(origin_x) + " " +
        print_number(origin_y) + " 0";
    std::string components;
    std::string parts_xml;
    std::size_t total_faces = 0;
    for (std::size_t part_index = 0; part_index < plate.parts.size();
         ++part_index) {
      const PreparedPart& part = plate.parts[part_index];
      ++part_number;
      const unsigned long long mesh_id = 2 * part_number - 1;
      const std::string part_file =
          "3D/Objects/object_" + std::to_string(part_number) + ".model";
      const std::string mesh_uuid =
          print_padded(part_number, 4) +
          "0000-81cb-4c03-9d28-80fed5dfa1dc";
      const std::string component_uuid =
          print_padded(part_number, 4) +
          "0000-b206-40ff-9872-83e8017abed1";
      std::ostringstream part_xml;
      part_xml << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                  "<model unit=\"millimeter\" xml:lang=\"en-US\" "
                  "xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\" "
                  "xmlns:BambuStudio=\"http://schemas.bambulab.com/package/2021\" "
                  "xmlns:p=\"http://schemas.microsoft.com/3dmanufacturing/production/2015/06\" "
                  "requiredextensions=\"p\">\n"
                  " <metadata name=\"BambuStudio:3mfVersion\">1</metadata>\n"
                  " <resources>\n"
                  "  <object id=\""
               << mesh_id << "\" p:UUID=\"" << mesh_uuid
               << "\" type=\"model\">\n"
                  "   <mesh>\n    <vertices>\n";
      for (const auto& vertex : part.mesh.vertices)
        part_xml << "     <vertex x=\"" << print_number(vertex[0])
                 << "\" y=\"" << print_number(vertex[1]) << "\" z=\""
                 << print_number(vertex[2]) << "\"/>\n";
      part_xml << "    </vertices>\n    <triangles>\n";
      for (const auto& triangle : part.mesh.triangles)
        part_xml << "     <triangle v1=\"" << triangle[0] << "\" v2=\""
                 << triangle[1] << "\" v3=\"" << triangle[2] << "\"/>\n";
      part_xml << "    </triangles>\n   </mesh>\n  </object>\n </resources>\n"
                  " <build/>\n</model>\n";
      object_files.emplace_back(part_file, part_xml.str());
      components += "    <component p:path=\"/" + part_file +
                    "\" objectid=\"" + std::to_string(mesh_id) +
                    "\" p:UUID=\"" + component_uuid +
                    "\" transform=\"1 0 0 0 1 0 0 0 1 0 0 0\"/>\n";
      const std::string part_name =
          part.name.empty()
              ? (plate.name.empty()
                     ? "Part " + std::to_string(part_number)
                     : plate.name + " part " + std::to_string(part_index + 1))
              : part.name;
      const std::string safe_part = xml_escape(part_name);
      parts_xml += "    <part id=\"" + std::to_string(mesh_id) +
                   "\" subtype=\"normal_part\">\n"
                   "      <metadata key=\"name\" value=\"" +
                   safe_part + "\"/>\n"
                   "      <metadata key=\"matrix\" value=\"1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1\"/>\n"
                   "      <metadata key=\"source_file\" value=\"" +
                   safe_part + ".stl\"/>\n"
                   "      <metadata key=\"source_object_id\" value=\"0\"/>\n"
                   "      <metadata key=\"source_volume_id\" value=\"0\"/>\n"
                   "      <metadata key=\"source_offset_x\" value=\"0\"/>\n"
                   "      <metadata key=\"source_offset_y\" value=\"0\"/>\n"
                   "      <metadata key=\"source_offset_z\" value=\"0\"/>\n"
                   "      <metadata key=\"extruder\" value=\"" +
                   std::to_string(part.filament) + "\"/>\n"
                   "      <mesh_stat face_count=\"" +
                   std::to_string(part.mesh.triangles.size()) +
                   "\" edges_fixed=\"0\" degenerate_facets=\"0\" "
                   "facets_removed=\"0\" facets_reversed=\"0\" "
                   "backwards_edges=\"0\"/>\n"
                   "    </part>\n";
      total_faces += part.mesh.triangles.size();
      object_relationships += "  <Relationship Target=\"/" + part_file +
                              "\" Id=\"rel-" +
                              std::to_string(part_number) + "\" Type=\"" +
                              "http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel\""
                              "/>\n";
    }
    const std::string wrapper_uuid =
        print_padded(wrapper_uuid_number, 8) +
        "-61cb-4c03-9d28-80fed5dfa1dc";
    wrappers += "  <object id=\"" + std::to_string(wrapper_id) + "\" p:UUID=\"" +
                wrapper_uuid + "\" type=\"model\">\n   <components>\n" +
                components + "   </components>\n  </object>\n";
    build_items += "  <item objectid=\"" + std::to_string(wrapper_id) +
                   "\" p:UUID=\"" + print_padded(wrapper_id, 8) +
                   "-b1ec-4553-aec9-835e5b724bb4\" transform=\"" + transform +
                   "\" printable=\"1\"/>\n";
    const std::string object_name =
        plate.name.empty()
            ? "Plate " + std::to_string(plate_index + 1)
            : plate.name;
    const std::string safe_object = xml_escape(object_name);
    settings_objects += "  <object id=\"" + std::to_string(wrapper_id) +
                        "\">\n    <metadata key=\"name\" value=\"" +
                        safe_object + "\"/>\n    <metadata key=\"extruder\" value=\"" +
                        std::to_string(plate.filament) +
                        "\"/>\n    <metadata face_count=\"" +
                        std::to_string(total_faces) + "\"/>\n" + parts_xml +
                        "  </object>\n";
    std::string filament_maps;
    std::string volume_maps;
    for (int filament = 0; filament < filament_count; ++filament) {
      if (filament > 0) {
        filament_maps += ' ';
        volume_maps += ' ';
      }
      filament_maps += '1';
      volume_maps += '0';
    }
    settings_plates += "  <plate>\n    <metadata key=\"plater_id\" value=\"" +
                       std::to_string(plate_index + 1) +
                       "\"/>\n    <metadata key=\"plater_name\" value=\"\"/>\n"
                       "    <metadata key=\"locked\" value=\"false\"/>\n"
                       "    <metadata key=\"filament_map_mode\" value=\"Auto For Flush\"/>\n"
                       "    <metadata key=\"filament_maps\" value=\"" +
                       filament_maps +
                       "\"/>\n    <metadata key=\"filament_volume_maps\" value=\"" +
                       volume_maps +
                       "\"/>\n    <model_instance>\n"
                       "      <metadata key=\"object_id\" value=\"" +
                       std::to_string(wrapper_id) +
                       "\"/>\n      <metadata key=\"instance_id\" value=\"0\"/>\n"
                       "      <metadata key=\"identify_id\" value=\"" +
                       std::to_string(100 + wrapper_id * 10 + plate_index) +
                       "\"/>\n    </model_instance>\n  </plate>\n";
    assemble_items += "   <assemble_item object_id=\"" +
                      std::to_string(wrapper_id) +
                      "\" instance_id=\"0\" transform=\"" + transform +
                      "\" offset=\"0 0 0\" />\n";
  }

  std::string root_model =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<model unit=\"millimeter\" xml:lang=\"en-US\" "
      "xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\" "
      "xmlns:BambuStudio=\"http://schemas.bambulab.com/package/2021\" "
      "xmlns:p=\"http://schemas.microsoft.com/3dmanufacturing/production/2015/06\" "
      "requiredextensions=\"p\">\n"
      " <metadata name=\"Application\">BambuStudio-02.05.00.66</metadata>\n"
      " <metadata name=\"BambuStudio:3mfVersion\">1</metadata>\n"
      " <metadata name=\"Title\">SketchCAD print project</metadata>\n"
      " <resources>\n" +
      wrappers +
      " </resources>\n"
      " <build p:UUID=\"2c7c17d8-22b5-4d84-8835-197602200001\">\n" +
      build_items + " </build>\n</model>\n";
  std::string relationships =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">\n" +
      object_relationships + "</Relationships>\n";
  std::string model_settings =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<config>\n" +
      settings_objects + settings_plates + "  <assemble>\n" + assemble_items +
      "  </assemble>\n</config>\n";
  std::string content_types =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">\n"
      " <Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>\n"
      " <Default Extension=\"model\" ContentType=\"application/vnd.ms-package.3dmanufacturing-3dmodel+xml\"/>\n"
      " <Default Extension=\"png\" ContentType=\"image/png\"/>\n"
      " <Default Extension=\"gcode\" ContentType=\"text/x.gcode\"/>\n"
      "</Types>\n";
  std::string root_relationships =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">\n"
      " <Relationship Target=\"/3D/3dmodel.model\" Id=\"rel-1\" "
      "Type=\"http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel\"/>\n"
      "</Relationships>\n";
  std::vector<ZipEntry> entries{
      {"[Content_Types].xml", content_types},
      {"3D/", ""},
      {"3D/Objects/", ""},
      {"3D/_rels/", ""},
      {"Metadata/", ""},
      {"_rels/", ""},
      {"_rels/.rels", root_relationships},
      {"3D/3dmodel.model", root_model},
  };
  for (const auto& file : object_files)
    entries.push_back({file.first, file.second});
  entries.push_back({"3D/_rels/3dmodel.model.rels", relationships});
  entries.push_back({"Metadata/model_settings.config", model_settings});
  entries.push_back({"Metadata/project_settings.config",
                     std::string(project_settings_json)});
  return write_archive(path, entries);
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

bool write_3mf_print_project(const std::vector<TopoDS_Shape>& shapes,
                             const std::vector<ThreeMfPrintPlate>& plates,
                             int filament_count, double bed_width,
                             double bed_depth, double bed_height,
                             std::string_view project_settings_json,
                             const std::string& path) {
  return write_print_project(shapes, plates, filament_count, bed_width,
                             bed_depth, bed_height, project_settings_json,
                             path);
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

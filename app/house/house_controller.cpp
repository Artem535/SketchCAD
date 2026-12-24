#include "house/house_controller.h"

#include "photo/photo_render_backend.h"

#include <algorithm>
#include <sstream>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLinearGradient>
#include <QPainter>
#include <QPen>
#include <QPointer>
#include <QProcess>
#include <QPolygonF>
#include <QSaveFile>
#include <QUrl>
#include <QUuid>
#include <QVariant>

#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBndLib.hxx>
#include <Bnd_Box.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Poly_Triangulation.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <gp_Ax1.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <variant>
#include <vector>

#include "ai_key.h"
#include "ai_settings.h"
#include "cad_colored_shape.h"
#include "cad_view.h"
#include "house/house_ai_worker.h"
#include "house/house_component_builder.h"
#include "house/house_component_catalog.h"
#include "house/house_component_style.h"
#include "house/house_object_builder.h"
#ifdef SKETCHCAD_WITH_FILAMENT
#include "house/house_filament_abi.h"
#include "house/house_filament_image.h"
#endif
#include "sketchcad/house_declarative.h"
#include "sketchcad/house_materials.h"
#include "sketchcad/house_object_library.h"
#include "sketchcad/house_plan.h"
#include "sketchcad/parameters.h"
#include "sketchcad/project_io.h"
#include "sketchcad/sketch_profile.h"
#include "sketchcad/house_shell_polygon.h"

namespace {

constexpr const char* kWallColor = "#b9ad99";
constexpr const char* kBattenColor = "#b98a4f";
constexpr const char* kFramingColor = "#a97b43";
constexpr const char* kPanelColor = "#d9d0bd";
constexpr const char* kCornerColor = "#ece7dd";
constexpr const char* kJProfileColor = "#f4f4f4";
constexpr const char* kDripCapColor = "#59606b";
constexpr const char* kProfileColor = "#b9c3ce";
constexpr const char* kRoofColor = "#a34d3d";
constexpr const char* kSlabColor = "#9a9a9a";
constexpr const char* kBracketColor = "#e7edf3";
constexpr const char* kFastenerColor = "#45515e";
constexpr const char* kWindowFrameColor = "#f2f0ea";
constexpr const char* kGlassColor = "#405f78";

const sketchcad::HouseComponentInstance* top_shell_polygon(
    const sketchcad::HouseComponentInstance& root) {
  for (const sketchcad::HouseComponentInstance& child : root.children)
    if (child.component_id == "house.shell_polygon") return &child;
  return nullptr;
}

std::string locked_shell_error(
    const sketchcad::HouseComponentInstance* current_root,
    const sketchcad::HouseComponentInstance* candidate_root) {
  if (!current_root) return {};
  const sketchcad::HouseComponentInstance* current =
      top_shell_polygon(*current_root);
  if (!current) return {};
  const sketchcad::HouseComponentInstance* candidate =
      candidate_root ? top_shell_polygon(*candidate_root) : nullptr;
  if (!candidate)
    return "ai_locked_footprint_changed: confirmed house.shell_polygon is missing";
  const bool same =
      current->component_id == candidate->component_id &&
      current->version == candidate->version &&
      current->parameters == candidate->parameters &&
      current->translation == candidate->translation &&
      current->rotation == candidate->rotation;
  if (!same)
    return "ai_locked_footprint_changed: confirmed contour vertices/parameters changed";
  return {};
}

constexpr const char* kDoorColor = "#a87545";
constexpr const char* kPlinthColor = "#6f6a60";
constexpr const char* kGutterColor = "#4a4f55";
constexpr const char* kAccentColor = "#8a8175";
constexpr const char* kBackgroundColor = "#f0f2f5";

int finish_code(const QString& finish) {
  if (finish == QStringLiteral("plaster")) return 1;
  if (finish == QStringLiteral("stone")) return 2;
  if (finish == QStringLiteral("wood")) return 3;
  if (finish == QStringLiteral("siding")) return 5;
  return 0;
}

sketchcad::FacadeBoxKind component_render_kind(
    const sketchcad::HouseComponentDefinition& definition) {
  const std::string& id = definition.id;
  if (id.rfind("roof.", 0) == 0) return sketchcad::FacadeBoxKind::kRoof;
  if (id.rfind("gable.", 0) == 0 || definition.category == "gable")
    return sketchcad::FacadeBoxKind::kPanel;
  if (id.rfind("glazing.", 0) == 0) return sketchcad::FacadeBoxKind::kGlass;
  if (id.rfind("window.", 0) == 0) return sketchcad::FacadeBoxKind::kWindowFrame;
  if (id.rfind("door.", 0) == 0) return sketchcad::FacadeBoxKind::kDoor;
  if (id.rfind("gutter.", 0) == 0 || id.rfind("downspout.", 0) == 0 ||
      id.rfind("trim.", 0) == 0)
    return sketchcad::FacadeBoxKind::kGutter;
  if (id == "site.plinth") return sketchcad::FacadeBoxKind::kPlinth;
  if (id == "site.chimney_cap") return sketchcad::FacadeBoxKind::kRoof;
  if (id == "site.paving" || id == "site.step" || id == "porch.deck" ||
      id == "porch.step")
    return sketchcad::FacadeBoxKind::kSlab;
  if (id.find("column") != std::string::npos ||
      id.find("railing") != std::string::npos)
    return sketchcad::FacadeBoxKind::kWindowFrame;
  if (definition.category == "roof" || definition.category == "carport")
    return sketchcad::FacadeBoxKind::kRoof;
  if (definition.category == "trim") return sketchcad::FacadeBoxKind::kGutter;
  if (definition.category == "scene")
    return id == "scene.fence" ? sketchcad::FacadeBoxKind::kPanel
                               : sketchcad::FacadeBoxKind::kAccent;
  if (definition.category == "opening")
    return sketchcad::FacadeBoxKind::kWindowFrame;
  return sketchcad::FacadeBoxKind::kWall;
}

std::string component_material_slot(const std::string& slot) {
  if (slot == "wall") return "wall";
  if (slot == "roof") return "roof";
  if (slot == "panel") return "panel";
  if (slot == "plinth") return "plinth";
  if (slot == "slab") return "slab";
  if (slot == "trim") return "trim";
  if (slot == "frame") return "window_frame";
  if (slot == "glass") return "glass";
  if (slot == "door") return "wood_frame";
  if (slot == "cap") return "roof";
  if (slot == "railing") return "trim";
  if (slot == "leaves") return "accent";
  if (slot == "fence") return "panel";
  return {};
}

void collect_component_material_assignments(
    const sketchcad::HouseComponentInstance& instance,
    std::map<std::string, std::string>* assignments) {
  for (const auto& [slot, material] : instance.materials) {
    const std::string house_slot = component_material_slot(slot);
    if (house_slot.empty() ||
        sketchcad::find_house_material(material) == nullptr)
      continue;
    (*assignments)[house_slot] = material;
  }
  for (const sketchcad::HouseComponentInstance& child : instance.children)
    collect_component_material_assignments(child, assignments);
}

void append_ai_plan_objects(
    std::vector<sketchcad::HouseLevel>& levels,
    const std::array<std::vector<sketchcad::FacadeOpening>, 4>& openings) {
  for (sketchcad::HouseLevel& level : levels) {
    for (int side = 0; side < 4; ++side) {
      for (const sketchcad::FacadeOpening& opening :
           openings[static_cast<std::size_t>(side)]) {
        const bool is_door = opening.y <= 1.0;
        sketchcad::HousePlanObject window;
        window.type_id = is_door ? "door" : "window";
        window.wall = side;
        window.offset = opening.x;
        window.width = opening.width;
        window.height = opening.height;
        window.sill = opening.y;
        window.label = is_door ? "AI дверь" : "AI окно";
        level.objects.push_back(window);
        sketchcad::HousePlanObject glazing = window;
        glazing.type_id = "glazing";
        glazing.label = "AI остекление";
        level.objects.push_back(glazing);
        if (is_door) {
          sketchcad::HousePlanObject trim = window;
          trim.type_id = "door_trim";
          const double outer_width = opening.width * 2800.0 / 2600.0;
          const double outer_height = opening.height * 2300.0 / 2200.0;
          trim.offset = opening.x - (outer_width - opening.width) / 2.0;
          trim.width = outer_width;
          trim.height = outer_height;
          trim.sill = 0.0;
          trim.label = "AI наличник двери";
          level.objects.push_back(trim);
        }
        if (!is_door && opening.y >= 100.0) {
          sketchcad::HousePlanObject trim = window;
          trim.type_id = "window_trim";
          trim.offset = opening.x - 50.0;
          trim.width = opening.width + 100.0;
          trim.height = opening.height + 100.0;
          trim.sill = opening.y - 50.0;
          trim.label = "AI наличник";
          level.objects.push_back(trim);
          sketchcad::HousePlanObject sill = window;
          sill.type_id = "window_sill";
          sill.offset = opening.x - 50.0;
          sill.width = opening.width + 100.0;
          sill.height = 100.0;
          sill.sill = opening.y - 100.0;
          sill.label = "AI подоконник";
          level.objects.push_back(sill);
        }
      }
    }
  }
}

struct FacadeLayerDef {
  const char* id;
  const char* title;
  sketchcad::FacadeBoxKind kind;
};

constexpr std::array<FacadeLayerDef, 8> kFacadeLayerDefs{{
    {"wall", "Стена", sketchcad::FacadeBoxKind::kWall},
    {"batten", "Обрешётка", sketchcad::FacadeBoxKind::kBatten},
    {"framing", "Рама", sketchcad::FacadeBoxKind::kFraming},
    {"panel", "Панели", sketchcad::FacadeBoxKind::kPanel},
    {"corner", "Углы", sketchcad::FacadeBoxKind::kCorner},
    {"jprofile", "J-профиль", sketchcad::FacadeBoxKind::kJProfile},
    {"dripcap", "Отлив", sketchcad::FacadeBoxKind::kDripCap},
    {"fastener", "Крепёж", sketchcad::FacadeBoxKind::kFastener},
}};

QString house_object_root() {
#ifdef SKETCHCAD_SOURCE_DIR
  return QString::fromLatin1(SKETCHCAD_SOURCE_DIR) + QStringLiteral("/examples");
#else
  return QDir::current().absoluteFilePath(QStringLiteral("examples"));
#endif
}

sketchcad::FacadeBoxKind house_object_kind(
    const sketchcad::HouseObjectType& type) {
  if (type.id == "door") return sketchcad::FacadeBoxKind::kDoor;
  if (type.id == "window" || type.id == "window_trim" ||
      type.id == "window_sill" || type.id == "door_trim")
    return sketchcad::FacadeBoxKind::kWindowFrame;
  if (type.id == "glazing") return sketchcad::FacadeBoxKind::kGlass;
  if (type.id == "porch_deck" || type.id == "porch_step" ||
      type.id == "porch_railing")
    return sketchcad::FacadeBoxKind::kSlab;
  if (type.id == "porch_column")
    return sketchcad::FacadeBoxKind::kWindowFrame;
  if (type.id == "paving") return sketchcad::FacadeBoxKind::kPlinth;
  if (type.id == "roof_trim_gable_y" || type.id == "roof_trim_lean_to" ||
      type.id == "roof_trim_gable_carport" || type.id == "gable_band")
    return sketchcad::FacadeBoxKind::kGutter;
  if (type.id == "entry_door")
    return sketchcad::FacadeBoxKind::kDoor;
  if (type.id == "chimney")
    return sketchcad::FacadeBoxKind::kRoof;
  if (type.id == "window_curtain")
    return sketchcad::FacadeBoxKind::kWindowFrame;
  switch (type.family) {
    case sketchcad::HouseObjectFamily::kOpening:
      return sketchcad::FacadeBoxKind::kDoor;
    case sketchcad::HouseObjectFamily::kColumn:
      return sketchcad::FacadeBoxKind::kWindowFrame;
    case sketchcad::HouseObjectFamily::kRoof:
      return sketchcad::FacadeBoxKind::kRoof;
    case sketchcad::HouseObjectFamily::kPorch:
      return sketchcad::FacadeBoxKind::kSlab;
    case sketchcad::HouseObjectFamily::kStructure:
      return sketchcad::FacadeBoxKind::kPlinth;
    case sketchcad::HouseObjectFamily::kDrainage:
      return sketchcad::FacadeBoxKind::kGutter;
    case sketchcad::HouseObjectFamily::kChimney:
      return sketchcad::FacadeBoxKind::kRoof;
    case sketchcad::HouseObjectFamily::kFinish:
      return sketchcad::FacadeBoxKind::kPanel;
    case sketchcad::HouseObjectFamily::kOther:
      return sketchcad::FacadeBoxKind::kWall;
  }
  return sketchcad::FacadeBoxKind::kWall;
}

void append_shape_triangles(
    const TopoDS_Shape& shape, sketchcad::FacadeBoxKind kind,
    std::vector<sketchcad::FacadeTriangle>* triangles) {
  if (shape.IsNull() || !triangles) return;
  BRepMesh_IncrementalMesh mesh(shape, 2.0, false, 0.5, true);
  for (TopExp_Explorer faces(shape, TopAbs_FACE); faces.More();
       faces.Next()) {
    const TopoDS_Face face = TopoDS::Face(faces.Current());
    TopLoc_Location location;
    const Handle(Poly_Triangulation) triangulation =
        BRep_Tool::Triangulation(face, location);
    if (triangulation.IsNull()) continue;
    const gp_Trsf& transform = location.Transformation();
    const bool reversed = face.Orientation() == TopAbs_REVERSED;
    for (int index = 1; index <= triangulation->NbTriangles(); ++index) {
      int a = 0, b = 0, c = 0;
      triangulation->Triangle(index).Get(a, b, c);
      const gp_Pnt p1 = triangulation->Node(a).Transformed(transform);
      const gp_Pnt p2 = triangulation->Node(b).Transformed(transform);
      const gp_Pnt p3 = triangulation->Node(c).Transformed(transform);
      sketchcad::FacadeTriangle triangle;
      triangle.kind = kind;
      const gp_Pnt points[3] = {p1, p2, p3};
      for (int i = 0; i < 3; ++i) {
        triangle.v[i][0] = points[i].X();
        triangle.v[i][1] = points[i].Z();
        triangle.v[i][2] = -points[i].Y();
      }
      if (reversed) {
        for (int axis = 0; axis < 3; ++axis)
          std::swap(triangle.v[1][axis], triangle.v[2][axis]);
      }
      if (kind == sketchcad::FacadeBoxKind::kRoof) {
        const double ab[3] = {
            triangle.v[1][0] - triangle.v[0][0],
            triangle.v[1][1] - triangle.v[0][1],
            triangle.v[1][2] - triangle.v[0][2]};
        const double ac[3] = {
            triangle.v[2][0] - triangle.v[0][0],
            triangle.v[2][1] - triangle.v[0][1],
            triangle.v[2][2] - triangle.v[0][2]};
        const double normal[3] = {ab[1] * ac[2] - ab[2] * ac[1],
                                  ab[2] * ac[0] - ab[0] * ac[2],
                                  ab[0] * ac[1] - ab[1] * ac[0]};
        const double centroid[3] = {
            (triangle.v[0][0] + triangle.v[1][0] + triangle.v[2][0]) / 3.0,
            (triangle.v[0][1] + triangle.v[1][1] + triangle.v[2][1]) / 3.0,
            (triangle.v[0][2] + triangle.v[1][2] + triangle.v[2][2]) / 3.0};
        Bnd_Box box;
        BRepBndLib::Add(shape, box);
        double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
        box.Get(x0, y0, z0, x1, y1, z1);
        const double center[3] = {(x0 + x1) / 2.0, (z0 + z1) / 2.0,
                                  -(y0 + y1) / 2.0};
        const double outward[3] = {centroid[0] - center[0],
                                   centroid[1] - center[1],
                                   centroid[2] - center[2]};
        const double dot = normal[0] * outward[0] + normal[1] * outward[1] +
                           normal[2] * outward[2];
        if (dot < 0.0) {
          for (int axis = 0; axis < 3; ++axis)
            std::swap(triangle.v[1][axis], triangle.v[2][axis]);
        }
      }
      triangles->push_back(triangle);
    }
  }
}

int layer_index(sketchcad::FacadeBoxKind kind) {
  if (kind == sketchcad::FacadeBoxKind::kProfile ||
      kind == sketchcad::FacadeBoxKind::kBracket)
    return 1;  // part of the batten layer
  for (size_t i = 0; i < kFacadeLayerDefs.size(); ++i)
    if (kFacadeLayerDefs[i].kind == kind) return static_cast<int>(i);
  return -1;
}

// The facade layout is Y-up (X across, Y up, Z out). The OCCT viewport and
// the rest of CAD are Z-up, so the displayed geometry is rotated:
// (x, y, z) -> (x, -z, y): height along Z, thickness/out along Y.
struct DisplayBox {
  double x0 = 0;
  double y0 = 0;
  double z0 = 0;
  double x1 = 0;
  double y1 = 0;
  double z1 = 0;
};

DisplayBox to_z_up(const sketchcad::FacadeBox& box) {
  return {box.x0, -box.z1, box.y0, box.x1, -box.z0, box.y1};
}

// First stage-2 slice accepts one axis-aligned rectangle per level.
bool rectangular_level(const sketchcad::HouseLevel& level, PlanRectangle* rectangle) {
  const sketchcad::HouseWalls walls = sketchcad::build_level_walls(level);
  if (!walls.ok() || walls.walls.size() != 4) return false;
  double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
  for (const sketchcad::PlanWall& wall : walls.walls) {
    x0 = std::min({x0, wall.start.x, wall.end.x});
    x1 = std::max({x1, wall.start.x, wall.end.x});
    y0 = std::min({y0, wall.start.y, wall.end.y});
    y1 = std::max({y1, wall.start.y, wall.end.y});
  }
  if (!(x1 > x0) || !(y1 > y0)) return false;
  constexpr double kEps = 1e-6;
  int bottom = 0, top = 0, left = 0, right = 0;
  for (const sketchcad::PlanWall& wall : walls.walls) {
    const double dx = wall.end.x - wall.start.x;
    const double dy = wall.end.y - wall.start.y;
    if (std::fabs(dy) <= kEps) {
      const double y = wall.start.y;
      if (std::fabs(y - y0) <= kEps && std::fabs(std::min(wall.start.x, wall.end.x) - x0) <= kEps &&
          std::fabs(std::max(wall.start.x, wall.end.x) - x1) <= kEps)
        ++bottom;
      else if (std::fabs(y - y1) <= kEps && std::fabs(std::min(wall.start.x, wall.end.x) - x0) <= kEps &&
               std::fabs(std::max(wall.start.x, wall.end.x) - x1) <= kEps)
        ++top;
      else return false;
    } else if (std::fabs(dx) <= kEps) {
      const double x = wall.start.x;
      if (std::fabs(x - x0) <= kEps && std::fabs(std::min(wall.start.y, wall.end.y) - y0) <= kEps &&
          std::fabs(std::max(wall.start.y, wall.end.y) - y1) <= kEps)
        ++left;
      else if (std::fabs(x - x1) <= kEps && std::fabs(std::min(wall.start.y, wall.end.y) - y0) <= kEps &&
               std::fabs(std::max(wall.start.y, wall.end.y) - y1) <= kEps)
        ++right;
      else return false;
    } else {
      return false;
    }
  }
  if (bottom != 1 || top != 1 || left != 1 || right != 1) return false;
  rectangle->x0 = x0;
  rectangle->y0 = y0;
  rectangle->x1 = x1;
  rectangle->y1 = y1;
  return true;
}

#ifdef SKETCHCAD_WITH_FILAMENT
bool to_filament_camera(const CadCameraState& state,
                        SketchcadFilamentCamera* camera) {
  if (!camera || !state.valid) return false;
  const auto to_y_up = [](const std::array<double, 3>& p, double* out) {
    out[0] = p[0];
    out[1] = p[2];
    out[2] = -p[1];
  };
  camera->orthographic = state.orthographic ? 1 : 0;
  to_y_up(state.eye, camera->eye);
  to_y_up(state.center, camera->center);
  to_y_up(state.up, camera->up);
  camera->fov_y = state.fov_y;
  camera->ortho_height = state.ortho_height;
  camera->near_plane = state.near_plane;
  camera->far_plane = state.far_plane;
  camera->background[0] = state.background[0];
  camera->background[1] = state.background[1];
  camera->background[2] = state.background[2];
  return true;
}
#endif

}  // namespace

QColor HouseController::material_color(sketchcad::FacadeBoxKind kind) const {
  if (const sketchcad::HouseMaterialSlot* slot =
          sketchcad::house_material_slot_for_kind(kind)) {
    const auto assignment = plan_material_assignments_.find(slot->id);
    if (assignment != plan_material_assignments_.end()) {
      if (const sketchcad::HouseMaterial* material =
              sketchcad::find_house_material(assignment->second)) {
        const QColor assigned(QString::fromStdString(material->base_color));
        if (assigned.isValid()) return assigned;
      }
    }
  }
  switch (kind) {
    case sketchcad::FacadeBoxKind::kWall:
      return QColor(plan_wall_color_);
    case sketchcad::FacadeBoxKind::kBatten:
      return QColor(QString::fromLatin1(kBattenColor));
    case sketchcad::FacadeBoxKind::kFraming:
      return QColor(QString::fromLatin1(kFramingColor));
    case sketchcad::FacadeBoxKind::kPanel:
      return QColor(plan_panel_color_);
    case sketchcad::FacadeBoxKind::kCorner:
      return QColor(QString::fromLatin1(kCornerColor));
    case sketchcad::FacadeBoxKind::kJProfile:
      return QColor(QString::fromLatin1(kJProfileColor));
    case sketchcad::FacadeBoxKind::kDripCap:
      return QColor(QString::fromLatin1(kDripCapColor));
    case sketchcad::FacadeBoxKind::kProfile:
      return QColor(QString::fromLatin1(kProfileColor));
    case sketchcad::FacadeBoxKind::kBracket:
      return QColor(QString::fromLatin1(kBracketColor));
    case sketchcad::FacadeBoxKind::kRoof:
      return QColor(plan_roof_color_);
    case sketchcad::FacadeBoxKind::kSlab:
      return QColor(QString::fromLatin1(kSlabColor));
    case sketchcad::FacadeBoxKind::kFastener:
      return QColor(QString::fromLatin1(kFastenerColor));
    case sketchcad::FacadeBoxKind::kWindowFrame:
      return QColor(QString::fromLatin1(kWindowFrameColor));
    case sketchcad::FacadeBoxKind::kGlass:
      return QColor(QString::fromLatin1(kGlassColor));
    case sketchcad::FacadeBoxKind::kDoor:
      return QColor(QString::fromLatin1(kDoorColor));
    case sketchcad::FacadeBoxKind::kPlinth:
      return QColor(plan_plinth_color_);
    case sketchcad::FacadeBoxKind::kGutter:
      return QColor(plan_trim_color_);
    case sketchcad::FacadeBoxKind::kAccent:
      return QColor(plan_accent_color_);
  }
  return Qt::gray;
}

namespace {

bool assign_parameter(sketchcad::FacadeParams& params, const QString& name,
                      double value) {
  if (name == QStringLiteral("wall_width")) params.wall_width = value;
  else if (name == QStringLiteral("wall_height")) params.wall_height = value;
  else if (name == QStringLiteral("wall_thickness")) params.wall_thickness = value;
  else if (name == QStringLiteral("batten_width")) params.batten_width = value;
  else if (name == QStringLiteral("batten_depth")) params.batten_depth = value;
  else if (name == QStringLiteral("max_batten_step")) params.max_batten_step = value;
  else if (name == QStringLiteral("bottom_gap")) params.bottom_gap = value;
  else if (name == QStringLiteral("vent_gap")) params.vent_gap = value;
  else if (name == QStringLiteral("panel_length")) params.panel_length = value;
  else if (name == QStringLiteral("panel_height")) params.panel_height = value;
  else if (name == QStringLiteral("panel_thickness")) params.panel_thickness = value;
  else if (name == QStringLiteral("row_offset")) params.row_offset = value;
  else if (name == QStringLiteral("corner_width")) params.corner_width = value;
  else if (name == QStringLiteral("corner_thickness")) params.corner_thickness = value;
  else if (name == QStringLiteral("expansion_gap")) params.expansion_gap = value;
  else if (name == QStringLiteral("j_profile_size")) params.j_profile_size = value;
  else if (name == QStringLiteral("j_profile_thickness"))
    params.j_profile_thickness = value;
  else if (name == QStringLiteral("drip_cap_depth")) params.drip_cap_depth = value;
  else if (name == QStringLiteral("drip_cap_height")) params.drip_cap_height = value;
  else if (name == QStringLiteral("framing_width")) params.framing_width = value;
  else return false;
  return true;
}

struct RenderVec {
  double x = 0;
  double y = 0;
  double z = 0;
};

double dot(const RenderVec& a, const RenderVec& b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

RenderVec cross(const RenderVec& a, const RenderVec& b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z,
          a.x * b.y - a.y * b.x};
}

RenderVec normalized(const RenderVec& v) {
  const double length = std::sqrt(dot(v, v));
  if (length <= 1e-12) return v;
  return {v.x / length, v.y / length, v.z / length};
}

QColor shaded(const QColor& color, double factor) {
  return QColor::fromRgbF(
      std::clamp(color.redF() * factor, 0.0, 1.0),
      std::clamp(color.greenF() * factor, 0.0, 1.0),
      std::clamp(color.blueF() * factor, 0.0, 1.0));
}

struct RenderFace {
  std::vector<RenderVec> points;
  RenderVec normal;
  double depth = 0;
  int layer = 0;
  QColor color;
};

// The facade is layered: wall, battens/framing, panels, corners/J-profile,
// drip cap. Ordinary painter depth sorting by face centre fails for a large
// wall face spanning the whole facade, so the material layer is the primary
// order and depth only refines inside one layer.
int render_layer(sketchcad::FacadeBoxKind kind) {
  switch (kind) {
    case sketchcad::FacadeBoxKind::kWall:
      return 0;
    case sketchcad::FacadeBoxKind::kBatten:
    case sketchcad::FacadeBoxKind::kFraming:
    case sketchcad::FacadeBoxKind::kProfile:
    case sketchcad::FacadeBoxKind::kBracket:
      return 1;
    case sketchcad::FacadeBoxKind::kPanel:
      return 2;
    case sketchcad::FacadeBoxKind::kCorner:
    case sketchcad::FacadeBoxKind::kJProfile:
      return 3;
    case sketchcad::FacadeBoxKind::kDripCap:
      return 4;
    case sketchcad::FacadeBoxKind::kRoof:
      return 5;
    case sketchcad::FacadeBoxKind::kFastener:
      return 4;
    case sketchcad::FacadeBoxKind::kWindowFrame:
    case sketchcad::FacadeBoxKind::kGlass:
    case sketchcad::FacadeBoxKind::kDoor:
    case sketchcad::FacadeBoxKind::kPlinth:
    case sketchcad::FacadeBoxKind::kGutter:
    case sketchcad::FacadeBoxKind::kAccent:
      return 0;
    case sketchcad::FacadeBoxKind::kSlab:
      return 0;
  }
  return 0;
}

}  // namespace

bool point_in_any_face(const sketchcad::ProfileAnalysis& profile,
                       sketchcad::Position point) {
  for (const sketchcad::ProfileFace& face : profile.faces) {
    if (sketchcad::profile_face_contains_point(face, point)) return true;
  }
  return false;
}

bool rectangular_envelope(const sketchcad::HouseLevel& level,
                          PlanRectangle* rectangle) {
  const sketchcad::HouseWalls walls = sketchcad::build_level_walls(level);
  if (!walls.ok() || walls.walls.empty()) return false;
  double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
  for (const sketchcad::PlanWall& wall : walls.walls) {
    x0 = std::min({x0, wall.start.x, wall.end.x});
    x1 = std::max({x1, wall.start.x, wall.end.x});
    y0 = std::min({y0, wall.start.y, wall.end.y});
    y1 = std::max({y1, wall.start.y, wall.end.y});
  }
  if (!(x1 > x0) || !(y1 > y0)) return false;
  constexpr double kEps = 1e-6;
  bool bottom = false, top = false, left = false, right = false;
  for (const sketchcad::PlanWall& wall : walls.walls) {
    const double dx = wall.end.x - wall.start.x;
    const double dy = wall.end.y - wall.start.y;
    if (std::fabs(dy) <= kEps) {
      const double y = wall.start.y;
      const double wall_x0 = std::min(wall.start.x, wall.end.x);
      const double wall_x1 = std::max(wall.start.x, wall.end.x);
      if (std::fabs(y - y0) <= kEps && std::fabs(wall_x0 - x0) <= kEps &&
          std::fabs(wall_x1 - x1) <= kEps)
        bottom = true;
      else if (std::fabs(y - y1) <= kEps &&
               std::fabs(wall_x0 - x0) <= kEps &&
               std::fabs(wall_x1 - x1) <= kEps)
        top = true;
    } else if (std::fabs(dx) <= kEps) {
      const double x = wall.start.x;
      const double wall_y0 = std::min(wall.start.y, wall.end.y);
      const double wall_y1 = std::max(wall.start.y, wall.end.y);
      if (std::fabs(x - x0) <= kEps && std::fabs(wall_y0 - y0) <= kEps &&
          std::fabs(wall_y1 - y1) <= kEps)
        left = true;
      else if (std::fabs(x - x1) <= kEps &&
               std::fabs(wall_y0 - y0) <= kEps &&
               std::fabs(wall_y1 - y1) <= kEps)
        right = true;
    }
  }
  if (!bottom || !top || !left || !right) return false;
  rectangle->x0 = x0;
  rectangle->y0 = y0;
  rectangle->x1 = x1;
  rectangle->y1 = y1;
  return true;
}

bool plan_bounds_envelope(const sketchcad::HouseLevel& level,
                          PlanRectangle* rectangle) {
  const sketchcad::HouseWalls walls = sketchcad::build_level_walls(level);
  if (!walls.ok() || walls.walls.empty()) return false;
  double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
  for (const sketchcad::PlanWall& wall : walls.walls) {
    x0 = std::min({x0, wall.start.x, wall.end.x});
    x1 = std::max({x1, wall.start.x, wall.end.x});
    y0 = std::min({y0, wall.start.y, wall.end.y});
    y1 = std::max({y1, wall.start.y, wall.end.y});
  }
  if (!(x1 > x0) || !(y1 > y0)) return false;
  rectangle->x0 = x0;
  rectangle->y0 = y0;
  rectangle->x1 = x1;
  rectangle->y1 = y1;
  return true;
}

int level_wall_index(const sketchcad::HouseLevel& level,
                     const sketchcad::PlanWall& wall) {
  const sketchcad::HouseWalls walls = sketchcad::build_level_walls(level);
  if (!walls.ok()) return -1;
  constexpr double kEps = 1e-6;
  const auto same = [](double a, double b) {
    return std::fabs(a - b) <= 1e-6;
  };
  for (std::size_t i = 0; i < walls.walls.size(); ++i) {
    const sketchcad::PlanWall& candidate = walls.walls[i];
    if (!same(candidate.base_z, wall.base_z) ||
        !same(candidate.top_z, wall.top_z) ||
        !same(candidate.thickness, wall.thickness))
      continue;
    const bool forward = same(candidate.start.x, wall.start.x) &&
                         same(candidate.start.y, wall.start.y) &&
                         same(candidate.end.x, wall.end.x) &&
                         same(candidate.end.y, wall.end.y);
    const bool reverse = same(candidate.start.x, wall.end.x) &&
                         same(candidate.start.y, wall.end.y) &&
                         same(candidate.end.x, wall.start.x) &&
                         same(candidate.end.y, wall.start.y);
    if (forward || reverse) return static_cast<int>(i);
  }
  return -1;
}

TopoDS_Compound hip_roof_shape(const PlanRectangle& rectangle, double thickness,
                               double eave_z, double rise, double overhang) {
  BRep_Builder builder;
  TopoDS_Compound roof;
  builder.MakeCompound(roof);
  const double ex0 = rectangle.x0 - thickness / 2.0 - overhang;
  const double ex1 = rectangle.x1 + thickness / 2.0 + overhang;
  const double ey0 = rectangle.y0 - thickness / 2.0 - overhang;
  const double ey1 = rectangle.y1 + thickness / 2.0 + overhang;
  const double width = ex1 - ex0;
  const double depth = ey1 - ey0;
  const double ridge_z = eave_z + rise;
  auto add_face = [&builder, &roof](const std::vector<gp_Pnt>& points) {
    BRepBuilderAPI_MakePolygon polygon;
    for (const gp_Pnt& point : points) polygon.Add(point);
    polygon.Close();
    if (!polygon.IsDone()) return;
    BRepBuilderAPI_MakeFace face(polygon.Wire());
    if (!face.IsDone()) return;
    builder.Add(roof, face.Face());
  };
  if (width >= depth) {
    const double ymid = (ey0 + ey1) / 2.0;
    const double x_left = ex0 + depth / 2.0;
    const double x_right = ex1 - depth / 2.0;
    if (x_right - x_left > 1e-6) {
      add_face({gp_Pnt(ex0, ey0, eave_z), gp_Pnt(ex1, ey0, eave_z),
                gp_Pnt(x_right, ymid, ridge_z), gp_Pnt(x_left, ymid, ridge_z)});
      add_face({gp_Pnt(ex0, ey1, eave_z), gp_Pnt(ex1, ey1, eave_z),
                gp_Pnt(x_right, ymid, ridge_z), gp_Pnt(x_left, ymid, ridge_z)});
      add_face({gp_Pnt(ex0, ey0, eave_z), gp_Pnt(ex0, ey1, eave_z),
                gp_Pnt(x_left, ymid, ridge_z)});
      add_face({gp_Pnt(ex1, ey0, eave_z), gp_Pnt(ex1, ey1, eave_z),
                gp_Pnt(x_right, ymid, ridge_z)});
    } else {
      const double xmid = (ex0 + ex1) / 2.0;
      add_face({gp_Pnt(ex0, ey0, eave_z), gp_Pnt(ex1, ey0, eave_z),
                gp_Pnt(xmid, ymid, ridge_z)});
      add_face({gp_Pnt(ex0, ey1, eave_z), gp_Pnt(ex1, ey1, eave_z),
                gp_Pnt(xmid, ymid, ridge_z)});
      add_face({gp_Pnt(ex0, ey0, eave_z), gp_Pnt(ex0, ey1, eave_z),
                gp_Pnt(xmid, ymid, ridge_z)});
      add_face({gp_Pnt(ex1, ey0, eave_z), gp_Pnt(ex1, ey1, eave_z),
                gp_Pnt(xmid, ymid, ridge_z)});
    }
  } else {
    const double xmid = (ex0 + ex1) / 2.0;
    const double y_left = ey0 + width / 2.0;
    const double y_right = ey1 - width / 2.0;
    if (y_right - y_left > 1e-6) {
      add_face({gp_Pnt(ex0, ey0, eave_z), gp_Pnt(ex0, ey1, eave_z),
                gp_Pnt(xmid, y_right, ridge_z), gp_Pnt(xmid, y_left, ridge_z)});
      add_face({gp_Pnt(ex1, ey0, eave_z), gp_Pnt(ex1, ey1, eave_z),
                gp_Pnt(xmid, y_right, ridge_z), gp_Pnt(xmid, y_left, ridge_z)});
      add_face({gp_Pnt(ex0, ey0, eave_z), gp_Pnt(ex1, ey0, eave_z),
                gp_Pnt(xmid, y_left, ridge_z)});
      add_face({gp_Pnt(ex0, ey1, eave_z), gp_Pnt(ex1, ey1, eave_z),
                gp_Pnt(xmid, y_right, ridge_z)});
    } else {
      const double ymid = (ey0 + ey1) / 2.0;
      add_face({gp_Pnt(ex0, ey0, eave_z), gp_Pnt(ex0, ey1, eave_z),
                gp_Pnt(xmid, ymid, ridge_z)});
      add_face({gp_Pnt(ex1, ey0, eave_z), gp_Pnt(ex1, ey1, eave_z),
                gp_Pnt(xmid, ymid, ridge_z)});
      add_face({gp_Pnt(ex0, ey0, eave_z), gp_Pnt(ex1, ey0, eave_z),
                gp_Pnt(xmid, ymid, ridge_z)});
      add_face({gp_Pnt(ex0, ey1, eave_z), gp_Pnt(ex1, ey1, eave_z),
                gp_Pnt(xmid, ymid, ridge_z)});
    }
  }
  auto add_trim_box = [&builder, &roof](double x0, double y0, double z0,
                                         double dx, double dy, double dz) {
    if (dx <= 0.0 || dy <= 0.0 || dz <= 0.0) return;
    BRepPrimAPI_MakeBox primitive(gp_Pnt(x0, y0, z0), dx, dy, dz);
    builder.Add(roof, primitive.Shape());
  };
  if (width >= depth) {
    const double ymid = (ey0 + ey1) / 2.0;
    const double x_left = ex0 + depth / 2.0;
    const double x_right = ex1 - depth / 2.0;
    if (x_right - x_left > 1e-6)
      add_trim_box(x_left, ymid - 100.0, ridge_z - 50.0, x_right - x_left,
                   200.0, 130.0);
    else
      add_trim_box((ex0 + ex1) / 2.0 - 100.0, ymid - 100.0, ridge_z - 50.0,
                   200.0, 200.0, 130.0);
  } else {
    const double xmid = (ex0 + ex1) / 2.0;
    const double y_left = ey0 + width / 2.0;
    const double y_right = ey1 - width / 2.0;
    if (y_right - y_left > 1e-6)
      add_trim_box(xmid - 100.0, y_left, ridge_z - 50.0, 200.0,
                   y_right - y_left, 130.0);
    else
      add_trim_box(xmid - 100.0, (ey0 + ey1) / 2.0 - 100.0, ridge_z - 50.0,
                   200.0, 200.0, 130.0);
  }
  return roof;
}

TopoDS_Compound gable_roof_shape(const PlanRectangle& rectangle,
                                 double thickness, double eave_z, double rise,
                                 double overhang) {
  BRep_Builder builder;
  TopoDS_Compound roof;
  builder.MakeCompound(roof);
  const double ex0 = rectangle.x0 - thickness / 2.0 - overhang;
  const double ex1 = rectangle.x1 + thickness / 2.0 + overhang;
  const double ey0 = rectangle.y0 - thickness / 2.0 - overhang;
  const double ey1 = rectangle.y1 + thickness / 2.0 + overhang;
  const double width = ex1 - ex0;
  const double depth = ey1 - ey0;
  const double ridge_z = eave_z + rise;
  auto add_face = [&builder, &roof](const std::vector<gp_Pnt>& points) {
    BRepBuilderAPI_MakePolygon polygon;
    for (const gp_Pnt& point : points) polygon.Add(point);
    polygon.Close();
    if (!polygon.IsDone()) return;
    BRepBuilderAPI_MakeFace face(polygon.Wire());
    if (!face.IsDone()) return;
    builder.Add(roof, face.Face());
  };
  if (width >= depth) {
    const double ymid = (ey0 + ey1) / 2.0;
    add_face({gp_Pnt(ex0, ey0, eave_z), gp_Pnt(ex1, ey0, eave_z),
              gp_Pnt(ex1, ymid, ridge_z), gp_Pnt(ex0, ymid, ridge_z)});
    add_face({gp_Pnt(ex0, ey1, eave_z), gp_Pnt(ex1, ey1, eave_z),
              gp_Pnt(ex1, ymid, ridge_z), gp_Pnt(ex0, ymid, ridge_z)});
  } else {
    const double xmid = (ex0 + ex1) / 2.0;
    add_face({gp_Pnt(ex0, ey0, eave_z), gp_Pnt(ex0, ey1, eave_z),
              gp_Pnt(xmid, ey1, ridge_z), gp_Pnt(xmid, ey0, ridge_z)});
    add_face({gp_Pnt(ex1, ey0, eave_z), gp_Pnt(ex1, ey1, eave_z),
              gp_Pnt(xmid, ey1, ridge_z), gp_Pnt(xmid, ey0, ridge_z)});
  }
  auto add_trim_box = [&builder, &roof](double x0, double y0, double z0,
                                        double dx, double dy, double dz) {
    if (dx <= 0.0 || dy <= 0.0 || dz <= 0.0) return;
    BRepPrimAPI_MakeBox primitive(gp_Pnt(x0, y0, z0), dx, dy, dz);
    builder.Add(roof, primitive.Shape());
  };
  if (width >= depth) {
    const double ymid = (ey0 + ey1) / 2.0;
    add_trim_box(ex0, ymid - 100.0, ridge_z - 50.0, ex1 - ex0, 200.0, 130.0);
  } else {
    const double xmid = (ex0 + ex1) / 2.0;
    add_trim_box(xmid - 100.0, ey0, ridge_z - 50.0, 200.0, ey1 - ey0, 130.0);
  }
  return roof;
}

sketchcad::Sketch plan_from_wall_specs(
    const std::vector<sketchcad::HouseWallSpec>& walls) {
  sketchcad::Sketch plan;
  for (const sketchcad::HouseWallSpec& wall : walls) {
    if (!std::isfinite(wall.x0) || !std::isfinite(wall.y0) ||
        !std::isfinite(wall.x1) || !std::isfinite(wall.y1))
      return sketchcad::Sketch();
    if (wall.x0 == wall.x1 && wall.y0 == wall.y1) return sketchcad::Sketch();
    const auto a = plan.create_point(sketchcad::Position{wall.x0, wall.y0});
    const auto b = plan.create_point(sketchcad::Position{wall.x1, wall.y1});
    if (!a || !b) return sketchcad::Sketch();
    if (!plan.create_line(*a, *b)) return sketchcad::Sketch();
  }
  return plan;
}

sketchcad::Sketch rectangle_plan(double width, double depth) {
  sketchcad::Sketch plan;
  if (!(width > 0.0) || !(depth > 0.0) || !std::isfinite(width) ||
      !std::isfinite(depth))
    return plan;
  const auto p0 = plan.create_point(sketchcad::Position{0.0, 0.0});
  const auto p1 = plan.create_point(sketchcad::Position{width, 0.0});
  const auto p2 = plan.create_point(sketchcad::Position{width, depth});
  const auto p3 = plan.create_point(sketchcad::Position{0.0, depth});
  if (!p0 || !p1 || !p2 || !p3) return plan;
  plan.create_line(*p0, *p1);
  plan.create_line(*p1, *p2);
  plan.create_line(*p2, *p3);
  plan.create_line(*p3, *p0);
  return plan;
}

struct HouseController::Impl {
  QPointer<CadView> view;
  TopoDS_Shape overall;
  std::vector<CadColoredShape> components;
  std::vector<sketchcad::FacadeBoxKind> component_kinds;
  bool geometry_ready = false;
  CadCameraState last_camera_state;
  bool plan_mode = false;
  bool component_mode = false;
  bool suppress_plan_refresh = false;
  std::vector<sketchcad::HouseLevel> plan_levels;
  int active_plan_level = 0;
  std::vector<sketchcad::PlanWall> plan_walls;
  std::optional<sketchcad::HouseComponentInstance> component_root;
  sketchcad::ParameterValues project_parameters;
  sketchcad::HouseConceptSettings component_settings;
  sketchcad::HouseFacadeSettings component_facade;
};

HouseController::HouseController(QObject* parent)
    : QObject(parent), impl_(std::make_unique<Impl>()) {
  params_.metal_profile = true;
  params_.batten_width = 40.0;
  params_.batten_depth = 40.0;
  params_.max_batten_step = 350.0;
  layout_ = sketchcad::layout_facade(params_);
  if (!layout_.error.empty()) {
    error_ = QString::fromStdString(layout_.error);
  } else {
    rebuild_geometry();
  }
  ai_worker_ = new HouseAiWorker();
  ai_worker_->set_apply_provider(
      [this](const sketchcad::house_ai::HouseAiState& state)
          -> sketchcad::house_ai::HouseAiApplyResult {
        sketchcad::house_ai::HouseAiApplyResult result;
        QMetaObject::invokeMethod(
            this,
            [this, state, &result]() {
              if (!ai_running_) {
                result.error = "ai_cancelled";
                return;
              }
              const bool applied =
                  !state.declaration.empty()
                      ? apply_ai_declaration(
                            QString::fromStdString(state.declaration),
                            ai_text_)
                      : apply_ai_plan(
                            QString::fromStdString(state.arguments_json),
                            ai_text_);
              if (!applied) {
                result.error = ai_error_.isEmpty()
                                   ? std::string("house_apply_failed")
                                   : ai_error_.toStdString();
                return;
              }
              result.ok = true;
              const int old_width = render_width_;
              const int old_height = render_height_;
              const int old_quality = render_quality_;
              set_render_size(960, 540);
              set_render_quality(2);
              const bool rendered =
                  render_preview(QStringLiteral("filament"));
              set_render_size(old_width, old_height);
              set_render_quality(old_quality);
              if (!rendered) return;
              QFile file(QUrl(preview_url_).toLocalFile());
              if (!file.open(QIODevice::ReadOnly)) return;
              const QByteArray bytes = file.readAll();
              if (bytes.isEmpty()) return;
              result.snapshot = std::string("data:image/png;base64,") +
                                bytes.toBase64().toStdString();
            },
            Qt::BlockingQueuedConnection);
        return result;
      });
  ai_worker_->moveToThread(&ai_thread_);
  connect(&ai_thread_, &QThread::finished, ai_worker_, &QObject::deleteLater);
  connect(ai_worker_, &HouseAiWorker::progress, this,
          [this](quint64 generation, const QString& line) {
            if (generation != ai_generation_ || !ai_running_) return;
            ai_status_ = line;
            emit changed();
          },
          Qt::QueuedConnection);
  connect(ai_worker_, &HouseAiWorker::token, this,
          [this](quint64 generation, const QString& content,
                 const QString& reasoning) {
            if (generation != ai_generation_ || !ai_running_) return;
            if (!reasoning.isEmpty()) {
              if (ai_text_.isEmpty())
                ai_text_ = QStringLiteral("[reasoning]\n");
              ai_text_ += reasoning;
            }
            ai_text_ += content;
            emit changed();
          },
          Qt::QueuedConnection);
  connect(ai_worker_, &HouseAiWorker::finished, this,
          &HouseController::ai_finished, Qt::QueuedConnection);
  ai_thread_.start();
}

HouseController::~HouseController() {
  ai_thread_.quit();
  ai_thread_.wait();
}

QVariantMap HouseController::parameters() const {
  QVariantMap map;
  map.insert(QStringLiteral("wall_width"), params_.wall_width);
  map.insert(QStringLiteral("wall_height"), params_.wall_height);
  map.insert(QStringLiteral("wall_thickness"), params_.wall_thickness);
  map.insert(QStringLiteral("batten_width"), params_.batten_width);
  map.insert(QStringLiteral("batten_depth"), params_.batten_depth);
  map.insert(QStringLiteral("max_batten_step"), params_.max_batten_step);
  map.insert(QStringLiteral("bottom_gap"), params_.bottom_gap);
  map.insert(QStringLiteral("vent_gap"), params_.vent_gap);
  map.insert(QStringLiteral("panel_length"), params_.panel_length);
  map.insert(QStringLiteral("panel_height"), params_.panel_height);
  map.insert(QStringLiteral("panel_thickness"), params_.panel_thickness);
  map.insert(QStringLiteral("row_offset"), params_.row_offset);
  map.insert(QStringLiteral("corner_width"), params_.corner_width);
  map.insert(QStringLiteral("corner_thickness"), params_.corner_thickness);
  map.insert(QStringLiteral("expansion_gap"), params_.expansion_gap);
  map.insert(QStringLiteral("j_profile_size"), params_.j_profile_size);
  map.insert(QStringLiteral("j_profile_thickness"), params_.j_profile_thickness);
  map.insert(QStringLiteral("drip_cap_depth"), params_.drip_cap_depth);
  map.insert(QStringLiteral("drip_cap_height"), params_.drip_cap_height);
  map.insert(QStringLiteral("framing_width"), params_.framing_width);
  map.insert(QStringLiteral("house_width"), house_width_);
  map.insert(QStringLiteral("house_depth"), house_depth_);
  return map;
}

namespace {

const char* object_family_name(sketchcad::HouseObjectFamily family) {
  switch (family) {
    case sketchcad::HouseObjectFamily::kOpening: return "opening";
    case sketchcad::HouseObjectFamily::kColumn: return "column";
    case sketchcad::HouseObjectFamily::kRoof: return "roof";
    case sketchcad::HouseObjectFamily::kPorch: return "porch";
    case sketchcad::HouseObjectFamily::kStructure: return "structure";
    case sketchcad::HouseObjectFamily::kDrainage: return "drainage";
    case sketchcad::HouseObjectFamily::kChimney: return "chimney";
    case sketchcad::HouseObjectFamily::kFinish: return "finish";
    case sketchcad::HouseObjectFamily::kOther: return "other";
  }
  return "other";
}

std::optional<sketchcad::PartDefinition> load_house_part(
    const sketchcad::HouseObjectType& type, const QString& root) {
  QFile file(QDir(root).filePath(QString::fromStdString(type.source)));
  if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
  const auto decoded =
      sketchcad::decode_project(file.readAll().toStdString());
  if (!std::holds_alternative<sketchcad::ProjectData>(decoded)) return std::nullopt;
  const auto& data = std::get<sketchcad::ProjectData>(decoded);
  if (!data.part) return std::nullopt;
  return *data.part;
}

std::vector<sketchcad::HouseObjectParameter> file_parameters(
    const sketchcad::HouseObjectType& type, const QString& root) {
  QFile file(QDir(root).filePath(QString::fromStdString(type.source)));
  if (!file.open(QIODevice::ReadOnly)) return {};
  const auto decoded =
      sketchcad::decode_project(file.readAll().toStdString());
  if (!std::holds_alternative<sketchcad::ProjectData>(decoded)) return {};
  const auto& data = std::get<sketchcad::ProjectData>(decoded);
  if (!data.part || data.part->parameter_specs.empty()) return {};
  const auto evaluated = sketchcad::evaluate_parameters(data.part->parameters);
  const auto* values =
      std::get_if<sketchcad::ParameterValues>(&evaluated);
  if (!values) return {};
  std::vector<sketchcad::HouseObjectParameter> result;
  for (const auto& spec : data.part->parameter_specs) {
    sketchcad::HouseObjectParameter parameter;
    parameter.id = spec.name;
    parameter.label = spec.label;
    parameter.unit = spec.unit;
    parameter.favorite = spec.favorite;
    parameter.group = spec.group;
    parameter.order = spec.order;
    switch (spec.type) {
      case sketchcad::PartParameterType::kLength: parameter.type = "length"; break;
      case sketchcad::PartParameterType::kNumber: parameter.type = "number"; break;
      case sketchcad::PartParameterType::kInteger: parameter.type = "integer"; break;
      case sketchcad::PartParameterType::kBoolean: parameter.type = "boolean"; break;
      case sketchcad::PartParameterType::kEnum: parameter.type = "enum"; break;
      case sketchcad::PartParameterType::kString: parameter.type = "string"; break;
    }
    parameter.role =
        spec.role == sketchcad::PartParameterRole::kDerived ? "derived" : "input";
    if (spec.minimum) parameter.min_value = *spec.minimum;
    if (spec.maximum) parameter.max_value = *spec.maximum;
    const auto value = values->find(spec.name);
    if (value != values->end()) parameter.default_value = value->second;
    result.push_back(std::move(parameter));
  }
  return result;
}

const char* object_placement_name(sketchcad::HouseObjectPlacement placement) {
  switch (placement) {
    case sketchcad::HouseObjectPlacement::kWall: return "wall";
    case sketchcad::HouseObjectPlacement::kFloorPlan: return "floor";
    case sketchcad::HouseObjectPlacement::kRoof: return "roof";
    case sketchcad::HouseObjectPlacement::kFacade: return "facade";
    case sketchcad::HouseObjectPlacement::kHouse: return "house";
  }
  return "floor";
}

}  // namespace

QVariantList HouseController::object_library() const {
  QVariantList result;
  for (const sketchcad::HouseObjectType& type :
       sketchcad::house_object_library()) {
    QVariantMap item;
    item.insert(QStringLiteral("id"), QString::fromStdString(type.id));
    item.insert(QStringLiteral("title"), QString::fromStdString(type.title));
    item.insert(QStringLiteral("family"),
                QString::fromLatin1(object_family_name(type.family)));
    item.insert(QStringLiteral("placement"),
                QString::fromLatin1(object_placement_name(type.placement)));
    item.insert(QStringLiteral("symbol"), QString::fromStdString(type.symbol));
    item.insert(QStringLiteral("builder"), QString::fromStdString(type.builder));
    item.insert(QStringLiteral("source"), QString::fromStdString(type.source));
    item.insert(QStringLiteral("cuts_opening"), type.cuts_opening);
    QVariantList parameters;
    const auto loaded = file_parameters(type, house_object_root());
    const auto& source_parameters = loaded.empty() ? type.parameters : loaded;
    for (const sketchcad::HouseObjectParameter& parameter : source_parameters) {
      QVariantMap value;
      value.insert(QStringLiteral("id"), QString::fromStdString(parameter.id));
      value.insert(QStringLiteral("label"),
                   QString::fromStdString(parameter.label));
      value.insert(QStringLiteral("unit"), QString::fromStdString(parameter.unit));
      value.insert(QStringLiteral("type"), QString::fromStdString(parameter.type));
      value.insert(QStringLiteral("role"), QString::fromStdString(parameter.role));
      value.insert(QStringLiteral("favorite"), parameter.favorite);
      value.insert(QStringLiteral("group"), QString::fromStdString(parameter.group));
      value.insert(QStringLiteral("order"), parameter.order);
      value.insert(QStringLiteral("default"), parameter.default_value);
      value.insert(QStringLiteral("min"), parameter.min_value);
      value.insert(QStringLiteral("max"), parameter.max_value);
      parameters.append(value);
    }
    item.insert(QStringLiteral("parameters"), parameters);
    result.append(item);
  }
  return result;
}

QVariantList HouseController::component_library() const {
  QVariantList result;
  const auto library = sketchcad::house_components::load();
  if (!library) return result;
  for (const sketchcad::HouseComponentDefinition& component :
       library->components()) {
    QVariantMap item;
    item.insert(QStringLiteral("id"), QString::fromStdString(component.id));
    item.insert(QStringLiteral("version"),
                QString::fromStdString(component.version));
    item.insert(QStringLiteral("title"), QString::fromStdString(component.title));
    item.insert(QStringLiteral("category"),
                QString::fromStdString(component.category));
    QVariantList parameters;
    for (const sketchcad::PartParameterSpec& parameter : component.parameters) {
      QVariantMap value;
      value.insert(QStringLiteral("id"), QString::fromStdString(parameter.name));
      value.insert(QStringLiteral("label"),
                   QString::fromStdString(parameter.label));
      value.insert(QStringLiteral("unit"), QString::fromStdString(parameter.unit));
      const auto default_value =
          component.parameter_defaults.find(parameter.name);
      if (default_value != component.parameter_defaults.end())
        value.insert(QStringLiteral("default"), default_value->second);
      if (parameter.minimum) value.insert(QStringLiteral("min"), *parameter.minimum);
      if (parameter.maximum) value.insert(QStringLiteral("max"), *parameter.maximum);
      value.insert(QStringLiteral("role"),
                   parameter.role == sketchcad::PartParameterRole::kDerived
                       ? QStringLiteral("derived")
                       : QStringLiteral("input"));
      parameters.append(value);
    }
    item.insert(QStringLiteral("parameters"), parameters);
    QVariantList material_slots;
    for (const std::string& slot : component.material_slots)
      material_slots.append(QString::fromStdString(slot));
    item.insert(QStringLiteral("material_slots"), material_slots);
    QVariantList anchors;
    for (const sketchcad::HouseComponentAnchor& anchor : component.anchors) {
      QVariantMap frame;
      frame.insert(QStringLiteral("id"), QString::fromStdString(anchor.id));
      frame.insert(QStringLiteral("origin"),
                   QVariantList{anchor.origin[0], anchor.origin[1],
                                anchor.origin[2]});
      anchors.append(frame);
    }
    item.insert(QStringLiteral("anchors"), anchors);
    result.append(item);
  }
  return result;
}

QVariantList HouseController::component_instances() const {
  QVariantList result;
  if (!impl_->component_root) return result;
  const auto append = [&](const sketchcad::HouseComponentInstance& instance,
                          const std::string& path, bool top_level,
                          auto& self) -> void {
    QVariantMap item;
    item.insert(QStringLiteral("path"), QString::fromStdString(path));
    item.insert(QStringLiteral("id"), QString::fromStdString(instance.id));
    item.insert(QStringLiteral("use"), QString::fromStdString(instance.use));
    item.insert(QStringLiteral("component_id"),
                QString::fromStdString(instance.component_id));
    item.insert(QStringLiteral("version"),
                QString::fromStdString(instance.version));
    item.insert(QStringLiteral("anchor"),
                QString::fromStdString(instance.anchor));
    item.insert(QStringLiteral("topLevel"), top_level);
    QVariantMap parameters;
    for (const auto& [name, value] : instance.parameters)
      parameters.insert(QString::fromStdString(name),
                        QString::fromStdString(value));
    item.insert(QStringLiteral("parameters"), parameters);
    QVariantMap materials;
    for (const auto& [slot, material] : instance.materials)
      materials.insert(QString::fromStdString(slot),
                       QString::fromStdString(material));
    item.insert(QStringLiteral("materials"), materials);
    item.insert(QStringLiteral("translation"),
                QVariantList{instance.translation[0], instance.translation[1],
                             instance.translation[2]});
    item.insert(QStringLiteral("rotation"),
                QVariantList{instance.rotation[0], instance.rotation[1],
                             instance.rotation[2]});
    result.append(item);
    for (const sketchcad::HouseComponentInstance& child : instance.children)
      self(child, path + "/" + child.id, false, self);
  };
  if (!impl_->component_root->component_id.empty()) {
    append(*impl_->component_root, impl_->component_root->id, true, append);
    return result;
  }
  for (const sketchcad::HouseComponentInstance& child :
       impl_->component_root->children)
    append(child, child.id, true, append);
  return result;
}

bool HouseController::add_component(const QString& component_id,
                                     const QString& version,
                                     const QString& alias, double x, double y,
                                     double z, const QVariantMap& parameters,
                                     const QVariantMap& materials) {
  if (!impl_->plan_mode && !impl_->component_mode) {
    error_ = QStringLiteral("component_requires_plan");
    emit changed();
    return false;
  }
  const std::string component = component_id.toStdString();
  const std::string component_version = version.toStdString();
  const std::string instance_id = alias.toStdString();
  if (component.empty() || component_version.empty() ||
      instance_id.empty()) {
    error_ = QStringLiteral("component_add_invalid");
    emit changed();
    return false;
  }
  sketchcad::HouseComponentInstance container;
  if (impl_->component_root) {
    if (!impl_->component_root->component_id.empty()) {
      error_ = QStringLiteral("component_root_is_not_container");
      emit changed();
      return false;
    }
    container = *impl_->component_root;
  } else {
    container.id = "house";
  }
  for (const sketchcad::HouseComponentInstance& child : container.children) {
    if (child.id == instance_id || child.use == instance_id) {
      error_ = QStringLiteral("component_alias_duplicate");
      emit changed();
      return false;
    }
  }
  sketchcad::HouseComponentInstance instance;
  instance.id = instance_id;
  instance.use = instance_id;
  instance.component_id = component;
  instance.version = component_version;
  instance.translation = {x, y, z};
  for (auto it = parameters.begin(); it != parameters.end(); ++it) {
    instance.parameters[it.key().toStdString()] = it.value().toString().toStdString();
  }
  for (auto it = materials.begin(); it != materials.end(); ++it) {
    instance.materials[it.key().toStdString()] = it.value().toString().toStdString();
  }
  container.children.push_back(instance);
  std::string library_error;
  const auto library = sketchcad::house_components::load(&library_error);
  if (!library) {
    error_ = QString::fromStdString(library_error);
    emit changed();
    return false;
  }
  sketchcad::HouseComponentBuilder builder;
  const auto built = builder.build_container(container, *library,
                                              impl_->project_parameters);
  if (const auto* failure =
          std::get_if<sketchcad::HouseComponentError>(&built)) {
    error_ = QString::fromStdString(failure->message);
    emit changed();
    return false;
  }
  impl_->component_root = std::move(container);
  rebuild_geometry();
  publish();
  emit changed();
  return error_.isEmpty();
}

bool HouseController::remove_component(const QString& alias) {
  if (!impl_->plan_mode || !impl_->component_root ||
      !impl_->component_root->component_id.empty()) {
    error_ = QStringLiteral("component_remove_unavailable");
    emit changed();
    return false;
  }
  const std::string instance_id = alias.toStdString();
  auto& children = impl_->component_root->children;
  const auto found =
      std::find_if(children.begin(), children.end(),
                   [&](const sketchcad::HouseComponentInstance& child) {
                     return child.id == instance_id;
                   });
  if (found == children.end()) {
    error_ = QStringLiteral("component_not_found");
    emit changed();
    return false;
  }
  children.erase(found);
  if (children.empty()) impl_->component_root.reset();
  rebuild_geometry();
  publish();
  emit changed();
  return error_.isEmpty();
}

bool HouseController::replace_top_level_component(
    const QString& alias,
    const std::function<void(sketchcad::HouseComponentInstance&)>& mutate) {
  if ((!impl_->plan_mode && !impl_->component_mode) || !impl_->component_root ||
      !impl_->component_root->component_id.empty()) {
    error_ = QStringLiteral("component_not_found");
    emit changed();
    return false;
  }
  const std::string instance_id = alias.toStdString();
  auto& children = impl_->component_root->children;
  if (std::find_if(children.begin(), children.end(),
                   [&](const sketchcad::HouseComponentInstance& child) {
                     return child.id == instance_id;
                   }) == children.end()) {
    error_ = QStringLiteral("component_not_found");
    emit changed();
    return false;
  }
  sketchcad::HouseComponentInstance copy = *impl_->component_root;
  auto& target = *std::find_if(
      copy.children.begin(), copy.children.end(),
      [&](const sketchcad::HouseComponentInstance& child) {
        return child.id == instance_id;
      });
  mutate(target);
  std::string library_error;
  const auto library = sketchcad::house_components::load(&library_error);
  if (!library) {
    error_ = QString::fromStdString(library_error);
    emit changed();
    return false;
  }
  sketchcad::HouseComponentBuilder builder;
  const auto built = builder.build_container(copy, *library,
                                              impl_->project_parameters);
  if (const auto* failure =
          std::get_if<sketchcad::HouseComponentError>(&built)) {
    error_ = QString::fromStdString(failure->message);
    emit changed();
    return false;
  }
  impl_->component_root = std::move(copy);
  rebuild_geometry();
  publish();
  emit changed();
  return error_.isEmpty();
}

bool HouseController::set_component_transform(const QString& alias, double x,
                                               double y, double z, double rx,
                                               double ry, double rz) {
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) ||
      !std::isfinite(rx) || !std::isfinite(ry) || !std::isfinite(rz)) {
    error_ = QStringLiteral("component_transform_invalid");
    emit changed();
    return false;
  }
  return replace_top_level_component(
      alias, [&](sketchcad::HouseComponentInstance& instance) {
        instance.translation = {x, y, z};
        instance.rotation = {rx, ry, rz};
      });
}

bool HouseController::set_component_anchor(const QString& alias,
                                            const QString& anchor) {
  return replace_top_level_component(
      alias, [&](sketchcad::HouseComponentInstance& instance) {
        instance.anchor = anchor.toStdString();
      });
}

bool HouseController::set_component_parameter(const QString& alias,
                                               const QString& name,
                                               const QString& expression) {
  if ((!impl_->plan_mode && !impl_->component_mode) || !impl_->component_root ||
      !impl_->component_root->component_id.empty()) {
    error_ = QStringLiteral("component_not_found");
    emit changed();
    return false;
  }
  const std::string instance_id = alias.toStdString();
  auto& children = impl_->component_root->children;
  const auto found =
      std::find_if(children.begin(), children.end(),
                   [&](const sketchcad::HouseComponentInstance& child) {
                     return child.id == instance_id;
                   });
  if (found == children.end()) {
    error_ = QStringLiteral("component_not_found");
    emit changed();
    return false;
  }
  sketchcad::HouseComponentInstance copy = *impl_->component_root;
  auto& target = *std::find_if(
      copy.children.begin(), copy.children.end(),
      [&](const sketchcad::HouseComponentInstance& child) {
        return child.id == instance_id;
      });
  if (expression.isEmpty()) {
    target.parameters.erase(name.toStdString());
  } else {
    target.parameters[name.toStdString()] = expression.toStdString();
  }
  std::string library_error;
  const auto library = sketchcad::house_components::load(&library_error);
  if (!library) {
    error_ = QString::fromStdString(library_error);
    emit changed();
    return false;
  }
  sketchcad::HouseComponentBuilder builder;
  const auto built = builder.build_container(copy, *library,
                                              impl_->project_parameters);
  if (const auto* failure =
          std::get_if<sketchcad::HouseComponentError>(&built)) {
    error_ = QString::fromStdString(failure->message);
    emit changed();
    return false;
  }
  impl_->component_root = std::move(copy);
  rebuild_geometry();
  publish();
  emit changed();
  return error_.isEmpty();
}

bool HouseController::set_component_material(const QString& alias,
                                             const QString& slot,
                                             const QString& material) {
  if ((!impl_->plan_mode && !impl_->component_mode) || !impl_->component_root ||
      !impl_->component_root->component_id.empty()) {
    error_ = QStringLiteral("component_not_found");
    emit changed();
    return false;
  }
  const std::string instance_id = alias.toStdString();
  auto& children = impl_->component_root->children;
  if (std::find_if(children.begin(), children.end(),
                   [&](const sketchcad::HouseComponentInstance& child) {
                     return child.id == instance_id;
                   }) == children.end()) {
    error_ = QStringLiteral("component_not_found");
    emit changed();
    return false;
  }
  sketchcad::HouseComponentInstance copy = *impl_->component_root;
  auto& target = *std::find_if(
      copy.children.begin(), copy.children.end(),
      [&](const sketchcad::HouseComponentInstance& child) {
        return child.id == instance_id;
      });
  if (material.isEmpty()) {
    target.materials.erase(slot.toStdString());
  } else {
    target.materials[slot.toStdString()] = material.toStdString();
  }
  std::string library_error;
  const auto library = sketchcad::house_components::load(&library_error);
  if (!library) {
    error_ = QString::fromStdString(library_error);
    emit changed();
    return false;
  }
  sketchcad::HouseComponentBuilder builder;
  const auto built = builder.build_container(copy, *library,
                                              impl_->project_parameters);
  if (const auto* failure =
          std::get_if<sketchcad::HouseComponentError>(&built)) {
    error_ = QString::fromStdString(failure->message);
    emit changed();
    return false;
  }
  impl_->component_root = std::move(copy);
  rebuild_geometry();
  publish();
  emit changed();
  return error_.isEmpty();
}

QVariantList HouseController::openings() const {
  QVariantList list;
  const bool house_wall_openings =
      shape_ == QStringLiteral("house") || impl_->plan_mode;
  const auto& openings = house_wall_openings ? house_openings_[active_wall_]
                                             : params_.openings;
  for (const sketchcad::FacadeOpening& opening : openings) {
    QVariantMap map;
    map.insert(QStringLiteral("x"), opening.x);
    map.insert(QStringLiteral("y"), opening.y);
    map.insert(QStringLiteral("width"), opening.width);
    map.insert(QStringLiteral("height"), opening.height);
    list.push_back(map);
  }
  return list;
}

bool HouseController::geometry_ready() const { return impl_->geometry_ready; }

int HouseController::component_count() const {
  return static_cast<int>(impl_->components.size());
}

QString HouseController::summary() const {
  if (impl_ && impl_->plan_mode) {
    return QStringLiteral("План: %1 стен · высота %2 мм")
        .arg(impl_->plan_walls.size())
        .arg(QString::number(params_.wall_height, 'g', 6));
  }
  if (shape_ == QStringLiteral("house")) {
    return QStringLiteral("Дом %1×%2: брусьев %3 · панелей %4 · рама: %5 · макс. рядов: %6")
        .arg(QString::number(house_width_, 'g', 6))
        .arg(QString::number(house_depth_, 'g', 6))
        .arg(layout_.batten_count)
        .arg(layout_.panel_count)
        .arg(layout_.framing_count)
        .arg(layout_.row_count);
  }
  return QStringLiteral("Брусьев: %1 · шаг %2 мм · рама: %3 · рядов: %4 · панелей: %5")
      .arg(layout_.batten_count)
      .arg(QString::number(layout_.step, 'g', 6))
      .arg(layout_.framing_count)
      .arg(layout_.row_count)
      .arg(layout_.panel_count);
}

bool HouseController::plan_mode() const { return impl_ && impl_->plan_mode; }

bool HouseController::component_mode() const {
  return impl_ && impl_->component_mode;
}

int HouseController::plan_wall_count() const {
  return impl_ ? static_cast<int>(impl_->plan_walls.size()) : 0;
}

bool HouseController::plan_source_available() const {
  return plan_provider_ != nullptr;
}

int HouseController::plan_level_count() const {
  return impl_ ? static_cast<int>(impl_->plan_levels.size()) : 0;
}

int HouseController::active_plan_level() const {
  return impl_ ? impl_->active_plan_level : 0;
}

QVariantList HouseController::plan_level_names() const {
  QVariantList names;
  if (!impl_) return names;
  for (const sketchcad::HouseLevel& level : impl_->plan_levels)
    names.push_back(QString::fromStdString(level.name));
  return names;
}

QString HouseController::active_plan_name() const {
  if (!impl_ || !impl_->plan_mode || impl_->plan_levels.empty()) return {};
  return QString::fromStdString(
      impl_->plan_levels[static_cast<std::size_t>(impl_->active_plan_level)].name);
}

void HouseController::set_plan_provider(PlanProvider provider) {
  plan_provider_ = std::move(provider);
  emit changed();
}

void HouseController::set_plan_loader(PlanLoader loader) {
  plan_loader_ = std::move(loader);
  emit changed();
}

bool HouseController::use_current_sketch_as_plan() {
  if (!plan_provider_) {
    error_ = QStringLiteral("plan_source_unavailable");
    emit changed();
    return false;
  }
  sketchcad::HouseLevel level;
  level.plan = plan_provider_();
  level.height = params_.wall_height;
  level.wall_thickness = params_.wall_thickness;
  if (impl_->plan_levels.empty()) {
    level.name = "Этаж 1";
    const sketchcad::HouseWalls walls = sketchcad::build_level_walls(level);
    if (!walls.ok()) {
      error_ = QString::fromStdString(walls.error);
      emit changed();
      return false;
    }
    impl_->plan_levels.push_back(std::move(level));
    impl_->active_plan_level = 0;
  } else {
    sketchcad::HouseLevel& current =
        impl_->plan_levels[static_cast<std::size_t>(impl_->active_plan_level)];
    level.name = current.name;
    level.elevation = current.elevation;
    level.height = current.height;
    level.wall_thickness = current.wall_thickness;
    const sketchcad::HouseWalls walls = sketchcad::build_level_walls(level);
    if (!walls.ok()) {
      error_ = QString::fromStdString(walls.error);
      emit changed();
      return false;
    }
    current = std::move(level);
  }
  const sketchcad::HouseWalls walls = sketchcad::build_level_walls(
      impl_->plan_levels[static_cast<std::size_t>(impl_->active_plan_level)]);
  impl_->plan_walls = walls.walls;
  impl_->plan_mode = true;
  error_.clear();
  preview_error_.clear();
  rebuild_geometry();
  publish();
  emit changed();
  return true;
}

bool HouseController::use_current_sketch_as_component_footprint() {
  if (!plan_provider_) {
    error_ = QStringLiteral("plan_source_unavailable");
    emit changed();
    return false;
  }
  const auto contour =
      sketchcad::closed_sketch_contour(plan_provider_());
  if (!contour) {
    error_ = QStringLiteral("sketch_contour_invalid");
    emit changed();
    return false;
  }
  sketchcad::HouseShellPolygonOptions options;
  options.wall_height = params_.wall_height;
  options.wall_thickness = params_.wall_thickness;
  options.material = "plaster_beige";
  const auto shell_line =
      sketchcad::house_shell_polygon_component_line(*contour, options);
  if (!shell_line) {
    error_ = QStringLiteral("sketch_contour_invalid");
    emit changed();
    return false;
  }
  double min_x = contour->front().x, max_x = contour->front().x;
  double min_y = contour->front().y, max_y = contour->front().y;
  for (const sketchcad::Position& point : *contour) {
    min_x = std::min(min_x, point.x);
    max_x = std::max(max_x, point.x);
    min_y = std::min(min_y, point.y);
    max_y = std::max(max_y, point.y);
  }
  const double roof_width =
      max_x - min_x + 2.0 * plan_roof_overhang_;
  const double roof_depth =
      max_y - min_y + 2.0 * plan_roof_overhang_;
  std::ostringstream declaration;
  declaration << "house \"sketch-component-house\"\nunits mm\nview iso\n"
              << *shell_line << "\n"
              << "component roof.hip 1.0.0 as main_roof anchor roof_support "
                 "set width "
              << roof_width << " set depth " << roof_depth << " set height "
              << plan_roof_height_ << " material roof roof_brown";
  const auto compiled =
      sketchcad::compile_house_declaration(declaration.str());
  if (!compiled.ok) {
    error_ = QString::fromStdString(compiled.error);
    emit changed();
    return false;
  }
  set_house_project(compiled.house, false);
  if (!error_.isEmpty()) {
    emit changed();
    return false;
  }
  error_.clear();
  emit changed();
  return true;
}

QVariantList HouseController::plan_objects() const {
  QVariantList result;
  if (!impl_ || impl_->active_plan_level < 0 ||
      impl_->active_plan_level >= static_cast<int>(impl_->plan_levels.size()))
    return result;
  for (const sketchcad::HousePlanObject& object :
       impl_->plan_levels[static_cast<std::size_t>(impl_->active_plan_level)]
           .objects) {
    QVariantMap item;
    item.insert(QStringLiteral("type_id"), QString::fromStdString(object.type_id));
    item.insert(QStringLiteral("wall"), object.wall);
    item.insert(QStringLiteral("offset"), object.offset);
    item.insert(QStringLiteral("width"), object.width);
    item.insert(QStringLiteral("height"), object.height);
    item.insert(QStringLiteral("sill"), object.sill);
    item.insert(QStringLiteral("x"), object.x);
    item.insert(QStringLiteral("y"), object.y);
    item.insert(QStringLiteral("depth"), object.depth);
    item.insert(QStringLiteral("label"), QString::fromStdString(object.label));
    QVariantMap overrides;
    for (const auto& [name, expression] : object.parameter_overrides)
      overrides.insert(QString::fromStdString(name),
                       QString::fromStdString(expression));
    item.insert(QStringLiteral("overrides"), overrides);
    result.append(item);
  }
  return result;
}

bool HouseController::add_plan_object(const QString& type_id, int wall,
                                      double offset, double width,
                                      double height, double sill,
                                      const QString& label) {
  if (!impl_ || !impl_->plan_mode || impl_->plan_levels.empty() ||
      impl_->active_plan_level < 0 ||
      impl_->active_plan_level >= static_cast<int>(impl_->plan_levels.size())) {
    error_ = QStringLiteral("plan_not_loaded");
    emit changed();
    return false;
  }
  const sketchcad::HouseObjectType* type =
      sketchcad::find_house_object_type(type_id.toStdString());
  if (!type) {
    error_ = QStringLiteral("plan_object_type_missing");
    emit changed();
    return false;
  }
  if (type->placement != sketchcad::HouseObjectPlacement::kWall || wall < 0) {
    error_ = QStringLiteral("plan_object_requires_wall");
    emit changed();
    return false;
  }
  sketchcad::HouseLevel& level = impl_->plan_levels[
      static_cast<std::size_t>(impl_->active_plan_level)];
  const sketchcad::HouseWalls walls = sketchcad::build_level_walls(level);
  if (!walls.ok() || wall >= static_cast<int>(walls.walls.size())) {
    error_ = QStringLiteral("plan_object_wall_invalid");
    emit changed();
    return false;
  }
  sketchcad::HousePlanObject object;
  object.type_id = type_id.toStdString();
  object.wall = wall;
  object.offset = offset;
  object.width = width;
  object.height = height;
  object.sill = sill;
  object.label = label.toStdString();
  if (!sketchcad::valid_house_plan_object(object)) {
    error_ = QStringLiteral("plan_object_invalid");
    emit changed();
    return false;
  }
  const sketchcad::PlanWall& wall_geometry =
      walls.walls[static_cast<std::size_t>(wall)];
  const double wall_length =
      std::hypot(wall_geometry.end.x - wall_geometry.start.x,
                 wall_geometry.end.y - wall_geometry.start.y);
  if (offset < 0.0 || offset + width > wall_length + 1e-6 ||
      sill + height > level.height + 1e-6) {
    error_ = QStringLiteral("plan_object_out_of_wall");
    emit changed();
    return false;
  }
  level.objects.push_back(std::move(object));
  error_.clear();
  rebuild_geometry();
  publish();
  emit changed();
  return true;
}

bool HouseController::add_floor_plan_object(const QString& type_id, double x,
                                              double y, double width,
                                              double depth, double height,
                                              double sill,
                                              const QString& label) {
  if (!impl_ || !impl_->plan_mode || impl_->plan_levels.empty() ||
      impl_->active_plan_level < 0 ||
      impl_->active_plan_level >= static_cast<int>(impl_->plan_levels.size())) {
    error_ = QStringLiteral("plan_not_loaded");
    emit changed();
    return false;
  }
  const sketchcad::HouseObjectType* type =
      sketchcad::find_house_object_type(type_id.toStdString());
  if (!type) {
    error_ = QStringLiteral("plan_object_type_missing");
    emit changed();
    return false;
  }
  if (type->placement == sketchcad::HouseObjectPlacement::kWall) {
    error_ = QStringLiteral("plan_object_requires_floor_placement");
    emit changed();
    return false;
  }
  sketchcad::HousePlanObject object;
  object.type_id = type_id.toStdString();
  object.wall = -1;
  object.x = x;
  object.y = y;
  object.width = width;
  object.depth = depth;
  object.height = height;
  object.sill = sill;
  object.label = label.toStdString();
  if (!sketchcad::valid_house_plan_object(object)) {
    error_ = QStringLiteral("plan_object_invalid");
    emit changed();
    return false;
  }
  impl_->plan_levels[static_cast<std::size_t>(impl_->active_plan_level)]
      .objects.push_back(std::move(object));
  error_.clear();
  rebuild_geometry();
  publish();
  emit changed();
  return true;
}

bool HouseController::remove_plan_object(int index) {
  if (!impl_ || impl_->active_plan_level < 0 ||
      impl_->active_plan_level >= static_cast<int>(impl_->plan_levels.size())) {
    error_ = QStringLiteral("plan_not_loaded");
    emit changed();
    return false;
  }
  sketchcad::HouseLevel& level = impl_->plan_levels[
      static_cast<std::size_t>(impl_->active_plan_level)];
  if (index < 0 || index >= static_cast<int>(level.objects.size())) {
    error_ = QStringLiteral("plan_object_index_invalid");
    emit changed();
    return false;
  }
  level.objects.erase(level.objects.begin() + index);
  error_.clear();
  rebuild_geometry();
  publish();
  emit changed();
  return true;
}

bool HouseController::set_plan_object_override(int index, const QString& name,
                                               const QString& expression) {
  if (!impl_ || impl_->active_plan_level < 0 ||
      impl_->active_plan_level >= static_cast<int>(impl_->plan_levels.size())) {
    error_ = QStringLiteral("plan_not_loaded");
    emit changed();
    return false;
  }
  sketchcad::HouseLevel& level = impl_->plan_levels[
      static_cast<std::size_t>(impl_->active_plan_level)];
  if (index < 0 || index >= static_cast<int>(level.objects.size())) {
    error_ = QStringLiteral("plan_object_index_invalid");
    emit changed();
    return false;
  }
  sketchcad::HousePlanObject& object = level.objects[static_cast<std::size_t>(index)];
  const sketchcad::HouseObjectType* type =
      sketchcad::find_house_object_type(object.type_id);
  if (!type) {
    error_ = QStringLiteral("plan_object_type_missing");
    emit changed();
    return false;
  }
  const std::string parameter_name = name.trimmed().toStdString();
  if (parameter_name.empty()) {
    error_ = QStringLiteral("plan_object_parameter_invalid");
    emit changed();
    return false;
  }
  const auto metadata = file_parameters(*type, house_object_root());
  const auto metadata_it = std::find_if(
      metadata.begin(), metadata.end(),
      [&parameter_name](const sketchcad::HouseObjectParameter& parameter) {
        return parameter.id == parameter_name;
      });
  bool known = metadata_it != metadata.end();
  bool derived = known && metadata_it->role == "derived";
  if (!known) {
    const auto fallback = std::find_if(
        type->parameters.begin(), type->parameters.end(),
        [&parameter_name](const sketchcad::HouseObjectParameter& parameter) {
          return parameter.id == parameter_name;
        });
    known = fallback != type->parameters.end();
  }
  if (!known || derived) {
    error_ = QStringLiteral("plan_object_parameter_invalid");
    emit changed();
    return false;
  }
  const auto previous = object.parameter_overrides;
  if (expression.trimmed().isEmpty())
    object.parameter_overrides.erase(parameter_name);
  else
    object.parameter_overrides[parameter_name] = expression.trimmed().toStdString();
  if (!object.parameter_overrides.empty()) {
    const auto built = sketchcad::build_house_object_shape(
        *type, house_object_root().toStdString(),
        object.parameter_overrides);
    if (!built.ok) {
      object.parameter_overrides = previous;
      error_ = QStringLiteral("plan_object_parameter_invalid");
      emit changed();
      return false;
    }
  }
  error_.clear();
  rebuild_geometry();
  publish();
  emit changed();
  return true;
}

QVariantList HouseController::plan_object_parameters(int index) const {
  QVariantList result;
  if (!impl_ || impl_->active_plan_level < 0 ||
      impl_->active_plan_level >= static_cast<int>(impl_->plan_levels.size()))
    return result;
  const auto& level =
      impl_->plan_levels[static_cast<std::size_t>(impl_->active_plan_level)];
  if (index < 0 || index >= static_cast<int>(level.objects.size()))
    return result;
  const auto& object = level.objects[static_cast<std::size_t>(index)];
  const sketchcad::HouseObjectType* type =
      sketchcad::find_house_object_type(object.type_id);
  if (!type) return result;
  auto part = load_house_part(*type, house_object_root());
  if (!part) return result;
  for (const auto& [name, expression] : object.parameter_overrides) {
    const auto parameter = std::find_if(
        part->parameters.begin(), part->parameters.end(),
        [&name](const sketchcad::PartParameter& item) {
          return item.name == name;
        });
    if (parameter != part->parameters.end()) parameter->expression = expression;
  }
  const auto evaluated = sketchcad::evaluate_parameters(part->parameters);
  const auto* values = std::get_if<sketchcad::ParameterValues>(&evaluated);
  if (!values) return result;
  for (const auto& spec : part->parameter_specs) {
    QVariantMap parameter;
    parameter.insert(QStringLiteral("id"), QString::fromStdString(spec.name));
    parameter.insert(QStringLiteral("label"), QString::fromStdString(spec.label));
    parameter.insert(QStringLiteral("unit"), QString::fromStdString(spec.unit));
    parameter.insert(QStringLiteral("favorite"), spec.favorite);
    parameter.insert(QStringLiteral("group"), QString::fromStdString(spec.group));
    parameter.insert(QStringLiteral("order"), spec.order);
    parameter.insert(QStringLiteral("role"),
                     spec.role == sketchcad::PartParameterRole::kDerived
                         ? QStringLiteral("derived")
                         : QStringLiteral("input"));
    QString type_name;
    switch (spec.type) {
      case sketchcad::PartParameterType::kLength: type_name = QStringLiteral("length"); break;
      case sketchcad::PartParameterType::kNumber: type_name = QStringLiteral("number"); break;
      case sketchcad::PartParameterType::kInteger: type_name = QStringLiteral("integer"); break;
      case sketchcad::PartParameterType::kBoolean: type_name = QStringLiteral("boolean"); break;
      case sketchcad::PartParameterType::kEnum: type_name = QStringLiteral("enum"); break;
      case sketchcad::PartParameterType::kString: type_name = QStringLiteral("string"); break;
    }
    parameter.insert(QStringLiteral("type"), type_name);
    if (spec.minimum) parameter.insert(QStringLiteral("min"), *spec.minimum);
    if (spec.maximum) parameter.insert(QStringLiteral("max"), *spec.maximum);
    const auto value = values->find(spec.name);
    if (value != values->end()) {
      parameter.insert(QStringLiteral("value"), value->second);
      parameter.insert(QStringLiteral("default"), value->second);
    }
    const auto override_value = object.parameter_overrides.find(spec.name);
    parameter.insert(QStringLiteral("override"),
                     override_value == object.parameter_overrides.end()
                         ? QString()
                         : QString::fromStdString(override_value->second));
    result.append(parameter);
  }
  return result;
}

bool HouseController::add_plan_level() {
  if (!impl_->plan_mode && !use_current_sketch_as_plan()) return false;
  if (!plan_provider_) {
    error_ = QStringLiteral("plan_source_unavailable");
    emit changed();
    return false;
  }
  sketchcad::HouseLevel current = impl_->plan_levels[static_cast<std::size_t>(
      impl_->active_plan_level)];
  current.plan = plan_provider_();
  const sketchcad::HouseWalls current_walls = sketchcad::build_level_walls(current);
  if (!current_walls.ok()) {
    error_ = QString::fromStdString(current_walls.error);
    emit changed();
    return false;
  }
  impl_->plan_levels[static_cast<std::size_t>(impl_->active_plan_level)] = current;

  double next_elevation = 0.0;
  for (const sketchcad::HouseLevel& level : impl_->plan_levels)
    next_elevation = std::max(next_elevation, level.elevation + level.height);
  sketchcad::HouseLevel next;
  next.name = "Этаж " + std::to_string(impl_->plan_levels.size() + 1);
  next.elevation = next_elevation;
  next.height = params_.wall_height;
  next.wall_thickness = params_.wall_thickness;
  const int previous = impl_->active_plan_level;
  impl_->plan_levels.push_back(std::move(next));
  impl_->active_plan_level = static_cast<int>(impl_->plan_levels.size()) - 1;
  if (plan_loader_ && !plan_loader_(sketchcad::Sketch{})) {
    impl_->plan_levels.pop_back();
    impl_->active_plan_level = previous;
    error_ = QStringLiteral("plan_load_failed");
    emit changed();
    return false;
  }
  error_.clear();
  rebuild_geometry();
  publish();
  emit changed();
  return true;
}

bool HouseController::set_active_plan_level(int index) {
  if (!impl_->plan_mode || index < 0 ||
      index >= static_cast<int>(impl_->plan_levels.size()))
    return false;
  if (index == impl_->active_plan_level) return true;
  if (!plan_provider_) {
    error_ = QStringLiteral("plan_source_unavailable");
    emit changed();
    return false;
  }
  sketchcad::HouseLevel current = impl_->plan_levels[static_cast<std::size_t>(
      impl_->active_plan_level)];
  current.plan = plan_provider_();
  const sketchcad::HouseWalls current_walls = sketchcad::build_level_walls(current);
  if (!current_walls.ok()) {
    error_ = QString::fromStdString(current_walls.error);
    emit changed();
    return false;
  }
  impl_->plan_levels[static_cast<std::size_t>(impl_->active_plan_level)] = current;
  const int previous = impl_->active_plan_level;
  impl_->active_plan_level = index;
  const sketchcad::Sketch& target =
      impl_->plan_levels[static_cast<std::size_t>(index)].plan;
  if (plan_loader_ && !plan_loader_(target)) {
    impl_->active_plan_level = previous;
    error_ = QStringLiteral("plan_load_failed");
    emit changed();
    return false;
  }
  error_.clear();
  rebuild_geometry();
  publish();
  emit changed();
  return true;
}

bool HouseController::rename_active_plan_level(const QString& name) {
  if (!impl_->plan_mode || impl_->plan_levels.empty()) return false;
  const QString trimmed = name.trimmed();
  if (trimmed.isEmpty()) {
    error_ = QStringLiteral("plan_name_empty");
    emit changed();
    return false;
  }
  impl_->plan_levels[static_cast<std::size_t>(impl_->active_plan_level)].name =
      trimmed.toStdString();
  error_.clear();
  emit changed();
  return true;
}

bool HouseController::remove_active_plan_level() {
  if (!impl_->plan_mode || impl_->plan_levels.empty()) return false;
  if (impl_->plan_levels.size() <= 1) {
    error_ = QStringLiteral("plan_last_level");
    emit changed();
    return false;
  }
  if (!plan_provider_) {
    error_ = QStringLiteral("plan_source_unavailable");
    emit changed();
    return false;
  }
  const int removed_index = impl_->active_plan_level;
  sketchcad::HouseLevel current =
      impl_->plan_levels[static_cast<std::size_t>(removed_index)];
  current.plan = plan_provider_();
  const sketchcad::HouseWalls current_walls = sketchcad::build_level_walls(current);
  if (!current_walls.ok()) {
    error_ = QString::fromStdString(current_walls.error);
    emit changed();
    return false;
  }
  impl_->plan_levels[static_cast<std::size_t>(removed_index)] = current;
  const sketchcad::HouseLevel removed = impl_->plan_levels[static_cast<std::size_t>(removed_index)];
  impl_->plan_levels.erase(impl_->plan_levels.begin() + removed_index);
  impl_->active_plan_level =
      std::min(removed_index, static_cast<int>(impl_->plan_levels.size()) - 1);
  if (plan_loader_ &&
      !plan_loader_(impl_->plan_levels[static_cast<std::size_t>(
          impl_->active_plan_level)].plan)) {
    impl_->plan_levels.insert(impl_->plan_levels.begin() + removed_index, removed);
    impl_->active_plan_level = removed_index;
    error_ = QStringLiteral("plan_load_failed");
    emit changed();
    return false;
  }
  error_.clear();
  rebuild_geometry();
  publish();
  emit changed();
  return true;
}

bool HouseController::set_plan_roof_enabled(bool enabled) {
  if (plan_roof_enabled_ == enabled) return true;
  plan_roof_enabled_ = enabled;
  if (impl_->plan_mode) {
    rebuild_geometry();
    publish();
  }
  emit changed();
  return true;
}

bool HouseController::set_plan_roof_height(double height) {
  if (!(height > 0.0) || !std::isfinite(height)) return false;
  if (plan_roof_height_ == height) return true;
  plan_roof_height_ = height;
  if (impl_->plan_mode) {
    rebuild_geometry();
    publish();
  }
  emit changed();
  return true;
}

bool HouseController::set_plan_roof_overhang(double overhang) {
  if (!(overhang >= 0.0) || !std::isfinite(overhang)) return false;
  if (plan_roof_overhang_ == overhang) return true;
  plan_roof_overhang_ = overhang;
  if (impl_->plan_mode) {
    rebuild_geometry();
    publish();
  }
  emit changed();
  return true;
}

bool HouseController::set_plan_slab_enabled(bool enabled) {
  if (plan_slab_enabled_ == enabled) return true;
  plan_slab_enabled_ = enabled;
  if (impl_->plan_mode) {
    rebuild_geometry();
    publish();
  }
  emit changed();
  return true;
}

bool HouseController::set_plan_slab_thickness(double thickness) {
  if (!(thickness > 0.0) || !std::isfinite(thickness)) return false;
  if (plan_slab_thickness_ == thickness) return true;
  plan_slab_thickness_ = thickness;
  if (impl_->plan_mode) {
    rebuild_geometry();
    publish();
  }
  emit changed();
  return true;
}

bool HouseController::set_plan_chimney(bool enabled, double x, double y,
                                        double width, double depth,
                                        double height) {
  if (enabled) {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(width) ||
        !std::isfinite(depth) || !std::isfinite(height) ||
        !(width > 0.0) || !(depth > 0.0) || !(height > 0.0)) {
      error_ = QStringLiteral("plan_chimney_invalid");
      emit changed();
      return false;
    }
  }
  if (plan_chimney_enabled_ == enabled && plan_chimney_x_ == x &&
      plan_chimney_y_ == y && plan_chimney_width_ == width &&
      plan_chimney_depth_ == depth && plan_chimney_height_ == height)
    return true;
  plan_chimney_enabled_ = enabled;
  plan_chimney_x_ = x;
  plan_chimney_y_ = y;
  plan_chimney_width_ = width;
  plan_chimney_depth_ = depth;
  plan_chimney_height_ = height;
  if (impl_->plan_mode) {
    rebuild_geometry();
    publish();
  }
  emit changed();
  return true;
}

bool HouseController::set_plan_terrace_railing(bool enabled) {
  if (plan_terrace_railing_ == enabled) return true;
  plan_terrace_railing_ = enabled;
  if (impl_->plan_mode) {
    rebuild_geometry();
    publish();
  }
  emit changed();
  return true;
}

bool HouseController::set_plan_terrace_under_roof(bool enabled) {
  if (plan_terrace_under_roof_ == enabled) return true;
  plan_terrace_under_roof_ = enabled;
  if (impl_->plan_mode) {
    rebuild_geometry();
    publish();
  }
  emit changed();
  return true;
}

bool HouseController::set_plan_terrace_steps(int steps) {
  if (steps < 0 || steps > 3) {
    error_ = QStringLiteral("plan_terrace_invalid");
    emit changed();
    return false;
  }
  if (plan_terrace_steps_ == steps) return true;
  plan_terrace_steps_ = steps;
  if (impl_->plan_mode) {
    rebuild_geometry();
    publish();
  }
  emit changed();
  return true;
}

bool HouseController::set_plan_terrace(bool enabled, const QString& side,
                                        double offset, double width,
                                        double depth, double height,
                                        int columns) {
  if (enabled) {
    if ((side != QStringLiteral("front") && side != QStringLiteral("right") &&
         side != QStringLiteral("back") && side != QStringLiteral("left")) ||
        !std::isfinite(offset) || !std::isfinite(width) ||
        !std::isfinite(depth) || !std::isfinite(height) || offset < 0.0 ||
        !(width > 0.0) || !(depth > 0.0) || !(height > 0.0) ||
        columns < 2 || columns > 4) {
      error_ = QStringLiteral("plan_terrace_invalid");
      emit changed();
      return false;
    }
  }
  if (plan_terrace_enabled_ == enabled && plan_terrace_side_ == side &&
      plan_terrace_offset_ == offset && plan_terrace_width_ == width &&
      plan_terrace_depth_ == depth && plan_terrace_height_ == height &&
      plan_terrace_columns_ == columns)
    return true;
  plan_terrace_enabled_ = enabled;
  plan_terrace_side_ = side;
  plan_terrace_offset_ = offset;
  plan_terrace_width_ = width;
  plan_terrace_depth_ = depth;
  plan_terrace_height_ = height;
  plan_terrace_columns_ = columns;
  if (impl_->plan_mode) {
    rebuild_geometry();
    publish();
  }
  emit changed();
  return true;
}

bool HouseController::set_plan_trim_color(const QString& trim_color) {
  if (!sketchcad::is_valid_hex_color(trim_color.toStdString())) {
    error_ = QStringLiteral("plan_trim_color_invalid");
    emit changed();
    return false;
  }
  if (plan_trim_color_ == trim_color) return true;
  plan_trim_color_ = trim_color;
  if (impl_->plan_mode) {
    rebuild_geometry();
    publish();
  }
  emit changed();
  return true;
}

bool HouseController::set_plan_colors(const QString& wall_color,
                                      const QString& roof_color,
                                      const QString& panel_color) {
  const std::string wall = wall_color.toStdString();
  const std::string roof = roof_color.toStdString();
  const std::string panel = panel_color.toStdString();
  if (!sketchcad::is_valid_hex_color(wall) ||
      !sketchcad::is_valid_hex_color(roof) ||
      !sketchcad::is_valid_hex_color(panel)) {
    error_ = QStringLiteral("plan_color_invalid");
    emit changed();
    return false;
  }
  if (plan_wall_color_ == wall_color && plan_roof_color_ == roof_color &&
      plan_panel_color_ == panel_color)
    return true;
  plan_wall_color_ = wall_color;
  plan_roof_color_ = roof_color;
  plan_panel_color_ = panel_color;
  if (impl_->plan_mode) {
    rebuild_geometry();
    publish();
  }
  emit changed();
  return true;
}

bool HouseController::set_plan_assumptions(const QString& text) {
  QStringList lines;
  for (const QString& part : text.split(QLatin1Char('\n'))) {
    const QString line = part.trimmed();
    if (line.isEmpty()) continue;
    if (line.size() > 500) {
      error_ = QStringLiteral("plan_assumptions_invalid");
      emit changed();
      return false;
    }
    lines.append(line);
  }
  if (lines.size() > 16) {
    error_ = QStringLiteral("plan_assumptions_invalid");
    emit changed();
    return false;
  }
  if (plan_assumptions_ == lines) return true;
  plan_assumptions_ = lines;
  emit changed();
  return true;
}

std::map<std::string, std::string> HouseController::material_assignments()
    const {
  return plan_material_assignments_;
}

bool HouseController::set_material_assignment(const std::string& slot,
                                              const std::string& material_id) {
  if (!sketchcad::find_house_material_slot(slot) || material_id.empty() ||
      material_id.size() > 64) {
    error_ = QStringLiteral("material_assignment_invalid");
    emit changed();
    return false;
  }
  plan_material_assignments_[slot] = material_id;
  error_.clear();
  emit changed();
  return true;
}

bool HouseController::clear_material_assignment(const std::string& slot) {
  if (!sketchcad::find_house_material_slot(slot)) {
    error_ = QStringLiteral("material_slot_invalid");
    emit changed();
    return false;
  }
  plan_material_assignments_.erase(slot);
  emit changed();
  return true;
}

bool HouseController::set_view_preset(const QString& preset) {
  static const QStringList allowed{
      QStringLiteral("iso"), QStringLiteral("iso_left"),
      QStringLiteral("photo_left"), QStringLiteral("top"),
      QStringLiteral("front"),
      QStringLiteral("left"), QStringLiteral("right"),
      QStringLiteral("back"), QStringLiteral("frontz"),
      QStringLiteral("backz"), QStringLiteral("backzup"),
      QStringLiteral("bottom"), QStringLiteral("lefty"),
      QStringLiteral("righty"), QStringLiteral("isoy")};
  if (!allowed.contains(preset)) {
    error_ = QStringLiteral("view_preset_invalid");
    emit changed();
    return false;
  }
  if (view_preset_ == preset) return true;
  view_preset_ = preset;
  if (impl_ && impl_->view) impl_->view->set_standard_view(view_preset_);
  emit changed();
  return true;
}

bool HouseController::set_plan_gutter(bool enabled) {
  if (enabled && (!plan_roof_enabled_ || impl_->plan_levels.size() != 1)) {
    error_ = QStringLiteral("plan_gutter_requires_roof");
    emit changed();
    return false;
  }
  if (plan_gutter_enabled_ == enabled) return true;
  plan_gutter_enabled_ = enabled;
  if (!enabled) {
    for (sketchcad::HouseLevel& level : impl_->plan_levels) {
      level.objects.erase(
          std::remove_if(level.objects.begin(), level.objects.end(),
                         [](const sketchcad::HousePlanObject& object) {
                           return object.type_id == "gutter" ||
                                  object.type_id == "downspout" ||
                                  object.type_id == "gutter_funnel" ||
                                  object.type_id == "downspout_elbow";
                         }),
          level.objects.end());
    }
  }
  if (impl_->plan_mode) {
    rebuild_geometry();
    publish();
  }
  emit changed();
  return true;
}

bool HouseController::set_plan_accent(const QString& side,
                                      const QString& finish,
                                      const QString& color) {
  if ((side != QStringLiteral("none") && side != QStringLiteral("front") &&
       side != QStringLiteral("right") && side != QStringLiteral("back") &&
       side != QStringLiteral("left")) ||
      (finish != QStringLiteral("panels") &&
       finish != QStringLiteral("plaster") &&
       finish != QStringLiteral("brick") &&
       finish != QStringLiteral("stone") &&
       finish != QStringLiteral("wood") &&
       finish != QStringLiteral("siding")) ||
      !sketchcad::is_valid_hex_color(color.toStdString())) {
    error_ = QStringLiteral("plan_accent_invalid");
    emit changed();
    return false;
  }
  if (plan_accent_side_ == side && plan_accent_finish_ == finish &&
      plan_accent_color_ == color)
    return true;
  plan_accent_side_ = side;
  plan_accent_finish_ = finish;
  plan_accent_color_ = color;
  if (impl_->plan_mode) {
    rebuild_geometry();
    publish();
  }
  emit changed();
  return true;
}

bool HouseController::set_plan_plinth(bool enabled, double height,
                                     double thickness, const QString& color) {
  if (enabled &&
      (!std::isfinite(height) || !std::isfinite(thickness) ||
       !(height > 0.0) || !(thickness > 0.0) ||
       !sketchcad::is_valid_hex_color(color.toStdString()))) {
    error_ = QStringLiteral("plan_plinth_invalid");
    emit changed();
    return false;
  }
  if (plan_plinth_enabled_ == enabled && plan_plinth_height_ == height &&
      plan_plinth_thickness_ == thickness && plan_plinth_color_ == color)
    return true;
  plan_plinth_enabled_ = enabled;
  plan_plinth_height_ = height;
  plan_plinth_thickness_ = thickness;
  plan_plinth_color_ = color;
  if (!enabled) {
    for (sketchcad::HouseLevel& level : impl_->plan_levels) {
      level.objects.erase(
          std::remove_if(level.objects.begin(), level.objects.end(),
                         [](const sketchcad::HousePlanObject& object) {
                           return object.type_id == "plinth";
                         }),
          level.objects.end());
    }
  }
  if (impl_->plan_mode) {
    rebuild_geometry();
    publish();
  }
  emit changed();
  return true;
}

bool HouseController::set_plan_roof_type(const QString& type) {
  if (type != QStringLiteral("hip") && type != QStringLiteral("gable")) {
    error_ = QStringLiteral("plan_roof_type_invalid");
    emit changed();
    return false;
  }
  if (plan_roof_type_ == type) return true;
  plan_roof_type_ = type;
  if (impl_->plan_mode) {
    rebuild_geometry();
    publish();
  }
  emit changed();
  return true;
}

bool HouseController::set_plan_wall_finish(const QString& finish) {
  if (finish != QStringLiteral("panels") &&
      finish != QStringLiteral("plaster") &&
      finish != QStringLiteral("brick") &&
      finish != QStringLiteral("stone") &&
      finish != QStringLiteral("wood") &&
      finish != QStringLiteral("siding")) {
    error_ = QStringLiteral("plan_finish_invalid");
    emit changed();
    return false;
  }
  const bool facade_enabled = finish == QStringLiteral("panels");
  if (plan_wall_finish_ == finish &&
      plan_facade_enabled_ == facade_enabled)
    return true;
  plan_wall_finish_ = finish;
  plan_facade_enabled_ = facade_enabled;
  if (impl_->plan_mode) {
    rebuild_geometry();
    publish();
  }
  emit changed();
  return true;
}

bool HouseController::set_plan_facade_enabled(bool enabled) {
  if (plan_facade_enabled_ == enabled) return true;
  plan_facade_enabled_ = enabled;
  if (impl_->plan_mode) {
    rebuild_geometry();
    publish();
  }
  emit changed();
  return true;
}

bool HouseController::clear_plan() {
  if (!impl_->plan_mode && !impl_->component_mode) return true;
  impl_->plan_mode = false;
  impl_->component_mode = false;
  impl_->plan_levels.clear();
  impl_->active_plan_level = 0;
  impl_->plan_walls.clear();
  impl_->component_root.reset();
  impl_->project_parameters.clear();
  plan_material_assignments_.clear();
  plan_photo_brief_.reset();
  error_.clear();
  preview_error_.clear();
  rebuild_geometry();
  publish();
  emit changed();
  return true;
}

void HouseController::refresh_plan() {
  if (impl_->suppress_plan_refresh) return;
  if (!impl_->plan_mode || !plan_provider_) return;
  if (impl_->plan_levels.empty()) return;
  sketchcad::HouseLevel& candidate =
      impl_->plan_levels[static_cast<std::size_t>(impl_->active_plan_level)];
  candidate.plan = plan_provider_();
  candidate.height = params_.wall_height;
  candidate.wall_thickness = params_.wall_thickness;
  const sketchcad::HouseWalls walls = sketchcad::build_house_walls(impl_->plan_levels);
  if (!walls.ok()) {
    error_ = QString::fromStdString(walls.error);
    emit changed();
    return;
  }
  impl_->plan_walls = walls.walls;
  error_.clear();
  rebuild_geometry();
  publish(false);
  emit changed();
}

std::optional<sketchcad::HouseProject> HouseController::house_project() {
  if (impl_->component_mode) {
    sketchcad::HouseProject project;
    project.component_root = impl_->component_root;
    project.project_parameters = impl_->project_parameters;
    project.settings = impl_->component_settings;
    project.facade = impl_->component_facade;
    project.settings.view_preset = view_preset_.toStdString();
    return project;
  }
  if (!impl_->plan_mode || impl_->plan_levels.empty()) return std::nullopt;
  if (plan_provider_ && impl_->active_plan_level >= 0 &&
      impl_->active_plan_level < static_cast<int>(impl_->plan_levels.size())) {
    sketchcad::HouseLevel& active = impl_->plan_levels[
        static_cast<std::size_t>(impl_->active_plan_level)];
    sketchcad::Sketch current = plan_provider_();
    const sketchcad::HouseWalls walls = sketchcad::build_level_walls(
        sketchcad::HouseLevel{active.name, active.elevation, active.height,
                              active.wall_thickness, current});
    if (!walls.ok()) {
      error_ = QString::fromStdString(walls.error);
      return std::nullopt;
    }
    active.plan = std::move(current);
  }
  sketchcad::HouseProject project;
  project.levels = impl_->plan_levels;
  project.active_level = static_cast<std::size_t>(impl_->active_plan_level);
  project.settings.roof_enabled = plan_roof_enabled_;
  project.settings.roof_height = plan_roof_height_;
  project.settings.roof_overhang = plan_roof_overhang_;
  project.settings.slab_enabled = plan_slab_enabled_;
  project.settings.slab_thickness = plan_slab_thickness_;
  project.settings.facade_enabled = plan_facade_enabled_;
  project.settings.openings = house_openings_;
  project.settings.chimney_enabled = plan_chimney_enabled_;
  project.settings.chimney_x = plan_chimney_x_;
  project.settings.chimney_y = plan_chimney_y_;
  project.settings.chimney_width = plan_chimney_width_;
  project.settings.chimney_depth = plan_chimney_depth_;
  project.settings.chimney_height = plan_chimney_height_;
  project.settings.terrace_enabled = plan_terrace_enabled_;
  project.settings.terrace_side = plan_terrace_side_.toStdString();
  project.settings.terrace_offset = plan_terrace_offset_;
  project.settings.terrace_width = plan_terrace_width_;
  project.settings.terrace_depth = plan_terrace_depth_;
  project.settings.terrace_height = plan_terrace_height_;
  project.settings.terrace_columns = plan_terrace_columns_;
  project.settings.terrace_railing = plan_terrace_railing_;
  project.settings.terrace_steps = plan_terrace_steps_;
  project.settings.terrace_under_roof = plan_terrace_under_roof_;
  project.settings.wall_color = plan_wall_color_.toStdString();
  project.settings.roof_color = plan_roof_color_.toStdString();
  project.settings.panel_color = plan_panel_color_.toStdString();
  project.settings.trim_color = plan_trim_color_.toStdString();
  project.settings.view_preset = view_preset_.toStdString();
  project.settings.wall_finish = plan_wall_finish_.toStdString();
  project.settings.roof_type = plan_roof_type_.toStdString();
  project.settings.plinth_enabled = plan_plinth_enabled_;
  project.settings.plinth_height = plan_plinth_height_;
  project.settings.plinth_thickness = plan_plinth_thickness_;
  project.settings.plinth_color = plan_plinth_color_.toStdString();
  project.settings.gutter_enabled = plan_gutter_enabled_;
  project.settings.accent_side = plan_accent_side_.toStdString();
  project.settings.accent_finish = plan_accent_finish_.toStdString();
  project.settings.accent_color = plan_accent_color_.toStdString();
  project.settings.assumptions.clear();
  for (const QString& line : plan_assumptions_)
    project.settings.assumptions.push_back(line.toStdString());
  project.settings.material_assignments = plan_material_assignments_;
  project.settings.photo_brief = plan_photo_brief_;
  project.facade.params = params_;
  project.facade.batten_type = batten_type_.toStdString();
  project.facade.shape = shape_.toStdString();
  project.facade.house_width = house_width_;
  project.facade.house_depth = house_depth_;
  project.facade.active_wall = active_wall_;
  project.component_root = impl_->component_root;
  project.project_parameters = impl_->project_parameters;
  return project;
}

void HouseController::set_house_project(
    const std::optional<sketchcad::HouseProject>& project,
    bool use_plan_provider) {
  if (!project) {
    if (impl_->plan_mode || impl_->component_mode) clear_plan();
    return;
  }
  if (project->levels.empty()) {
    if (!project->component_root) {
      if (impl_->plan_mode || impl_->component_mode) clear_plan();
      return;
    }
    impl_->plan_mode = false;
    impl_->component_mode = true;
    impl_->plan_levels.clear();
    impl_->active_plan_level = 0;
    impl_->plan_walls.clear();
    impl_->component_root = project->component_root;
    impl_->project_parameters = project->project_parameters;
    impl_->component_settings = project->settings;
    impl_->component_facade = project->facade;
    plan_wall_color_ = QString::fromStdString(project->settings.wall_color);
    plan_roof_color_ = QString::fromStdString(project->settings.roof_color);
    plan_panel_color_ = QString::fromStdString(project->settings.panel_color);
    plan_trim_color_ = QString::fromStdString(project->settings.trim_color);
    plan_plinth_color_ = QString::fromStdString(project->settings.plinth_color);
    plan_wall_finish_ = QString::fromStdString(project->settings.wall_finish);
    plan_roof_type_ = QString::fromStdString(project->settings.roof_type);
    plan_accent_side_ = QString::fromStdString(project->settings.accent_side);
    plan_accent_finish_ =
        QString::fromStdString(project->settings.accent_finish);
    plan_accent_color_ = QString::fromStdString(project->settings.accent_color);
    plan_material_assignments_ = project->settings.material_assignments;
    view_preset_ = QString::fromStdString(project->settings.view_preset);
    if (impl_->view) impl_->view->set_standard_view(view_preset_);
    error_.clear();
    rebuild_geometry();
    publish();
    emit changed();
    return;
  }
  if (project->active_level >= project->levels.size()) {
    if (impl_->plan_mode || impl_->component_mode) clear_plan();
    return;
  }
  impl_->component_mode = false;
  sketchcad::HouseProject candidate = *project;
  if (use_plan_provider && plan_provider_ &&
      candidate.active_level < candidate.levels.size()) {
    candidate.levels[candidate.active_level].plan = plan_provider_();
  }
  const sketchcad::HouseWalls walls =
      sketchcad::build_house_walls(candidate.levels);
  if (!walls.ok()) {
    error_ = QString::fromStdString(walls.error);
    emit changed();
    return;
  }
  impl_->component_root = candidate.component_root;
  impl_->project_parameters = candidate.project_parameters;
  impl_->plan_levels = std::move(candidate.levels);
  impl_->active_plan_level = static_cast<int>(candidate.active_level);
  impl_->plan_mode = true;
  plan_roof_enabled_ = candidate.settings.roof_enabled;
  plan_roof_height_ = candidate.settings.roof_height;
  plan_roof_overhang_ = candidate.settings.roof_overhang;
  plan_slab_enabled_ = candidate.settings.slab_enabled;
  plan_slab_thickness_ = candidate.settings.slab_thickness;
  plan_facade_enabled_ = candidate.settings.facade_enabled;
  house_openings_ = candidate.settings.openings;
  plan_chimney_enabled_ = candidate.settings.chimney_enabled;
  plan_chimney_x_ = candidate.settings.chimney_x;
  plan_chimney_y_ = candidate.settings.chimney_y;
  plan_chimney_width_ = candidate.settings.chimney_width;
  plan_chimney_depth_ = candidate.settings.chimney_depth;
  plan_chimney_height_ = candidate.settings.chimney_height;
  plan_terrace_enabled_ = candidate.settings.terrace_enabled;
  plan_terrace_side_ = QString::fromStdString(candidate.settings.terrace_side);
  plan_terrace_offset_ = candidate.settings.terrace_offset;
  plan_terrace_width_ = candidate.settings.terrace_width;
  plan_terrace_depth_ = candidate.settings.terrace_depth;
  plan_terrace_height_ = candidate.settings.terrace_height;
  plan_terrace_columns_ = candidate.settings.terrace_columns;
  plan_terrace_railing_ = candidate.settings.terrace_railing;
  plan_terrace_steps_ = candidate.settings.terrace_steps;
  plan_terrace_under_roof_ = candidate.settings.terrace_under_roof;
  plan_wall_color_ = QString::fromStdString(candidate.settings.wall_color);
  plan_roof_color_ = QString::fromStdString(candidate.settings.roof_color);
  plan_panel_color_ = QString::fromStdString(candidate.settings.panel_color);
  plan_trim_color_ = QString::fromStdString(candidate.settings.trim_color);
  view_preset_ = QString::fromStdString(candidate.settings.view_preset);
  if (impl_ && impl_->view) impl_->view->set_standard_view(view_preset_);
  plan_wall_finish_ = QString::fromStdString(candidate.settings.wall_finish);
  plan_roof_type_ = QString::fromStdString(candidate.settings.roof_type);
  plan_plinth_enabled_ = candidate.settings.plinth_enabled;
  plan_plinth_height_ = candidate.settings.plinth_height;
  plan_plinth_thickness_ = candidate.settings.plinth_thickness;
  plan_plinth_color_ =
      QString::fromStdString(candidate.settings.plinth_color);
  plan_gutter_enabled_ = candidate.settings.gutter_enabled;
  plan_accent_side_ = QString::fromStdString(candidate.settings.accent_side);
  plan_accent_finish_ =
      QString::fromStdString(candidate.settings.accent_finish);
  plan_accent_color_ = QString::fromStdString(candidate.settings.accent_color);
  plan_assumptions_.clear();
  for (const std::string& line : candidate.settings.assumptions)
    plan_assumptions_.append(QString::fromStdString(line));
  plan_material_assignments_ = candidate.settings.material_assignments;
  plan_photo_brief_ = candidate.settings.photo_brief;
  params_ = candidate.facade.params;
  batten_type_ = QString::fromStdString(candidate.facade.batten_type);
  if (batten_type_ != QStringLiteral("nfs") &&
      batten_type_ != QStringLiteral("wood"))
    batten_type_ = QStringLiteral("nfs");
  params_.metal_profile = batten_type_ == QStringLiteral("nfs");
  shape_ = QString::fromStdString(candidate.facade.shape);
  if (shape_ != QStringLiteral("wall") &&
      shape_ != QStringLiteral("house"))
    shape_ = QStringLiteral("wall");
  house_width_ = candidate.facade.house_width;
  house_depth_ = candidate.facade.house_depth;
  active_wall_ = candidate.facade.active_wall;
  if (active_wall_ < 0 || active_wall_ > 3) active_wall_ = 0;
  if (!(house_width_ > 0.0) || !(house_depth_ > 0.0)) {
    house_width_ = 6000.0;
    house_depth_ = 8000.0;
  }
  if (shape_ == QStringLiteral("house")) {
    sketchcad::HouseParams house;
    house.width = house_width_;
    house.depth = house_depth_;
    house.wall_height = params_.wall_height;
    house.wall_thickness = params_.wall_thickness;
    house.facade = params_;
    house.facade.openings.clear();
    house.openings = house_openings_;
    layout_ = sketchcad::layout_house(house);
  } else {
    layout_ = sketchcad::layout_facade(params_);
  }
  error_.clear();
  preview_error_.clear();
  rebuild_geometry();
  publish();
  emit changed();
}

QString HouseController::active_wall_name() const {
  switch (active_wall_) {
    case 0:
      return QStringLiteral("Передняя");
    case 1:
      return QStringLiteral("Правая");
    case 2:
      return QStringLiteral("Задняя");
    case 3:
      return QStringLiteral("Левая");
  }
  return QString();
}

bool HouseController::set_parameter(const QString& name, double value) {
  QVariantMap values;
  values.insert(name, value);
  return set_parameters(values);
}

bool HouseController::set_parameters(const QVariantMap& values) {
  sketchcad::FacadeParams next = params_;
  double next_width = house_width_;
  double next_depth = house_depth_;
  for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
    bool ok = false;
    const double value = it.value().toDouble(&ok);
    if (!ok) {
      error_ = QStringLiteral("invalid_number");
      emit changed();
      return false;
    }
    if (it.key() == QStringLiteral("house_width")) {
      next_width = value;
    } else if (it.key() == QStringLiteral("house_depth")) {
      next_depth = value;
    } else if (!assign_parameter(next, it.key(), value)) {
      error_ = QStringLiteral("unknown_parameter");
      emit changed();
      return false;
    }
  }
  return apply_state(next, shape_, next_width, next_depth, house_openings_,
                     active_wall_);
}

bool HouseController::set_shape(const QString& shape) {
  if (shape != QStringLiteral("wall") && shape != QStringLiteral("house")) {
    error_ = QStringLiteral("invalid_shape");
    emit changed();
    return false;
  }
  if (shape == shape_) return true;
  sketchcad::FacadeParams next = params_;
  auto next_openings = house_openings_;
  int next_active = active_wall_;
  if (shape == QStringLiteral("house")) {
    // The current single-wall openings become the front facade of the house.
    for (auto& list : next_openings) list.clear();
    next_openings[0] = params_.openings;
    next.openings.clear();
    next_active = 0;
  } else {
    next.openings = house_openings_[active_wall_];
    next_active = 0;
  }
  return apply_state(next, shape, house_width_, house_depth_, next_openings,
                     next_active);
}

bool HouseController::set_active_wall(int wall) {
  if (wall < 0 || wall > 3) {
    error_ = QStringLiteral("invalid_wall");
    emit changed();
    return false;
  }
  if (wall == active_wall_) return true;
  active_wall_ = wall;
  emit changed();
  return true;
}

bool HouseController::add_opening(double x, double y, double width,
                                  double height) {
  sketchcad::FacadeParams next = params_;
  auto next_openings = house_openings_;
  sketchcad::FacadeOpening opening;
  opening.x = x;
  opening.y = y;
  opening.width = width;
  opening.height = height;
  if (shape_ == QStringLiteral("house") || impl_->plan_mode) {
    next_openings[active_wall_].push_back(opening);
  } else {
    next.openings.push_back(opening);
  }
  return apply_state(next, shape_, house_width_, house_depth_, next_openings,
                     active_wall_);
}

bool HouseController::remove_opening(int index) {
  sketchcad::FacadeParams next = params_;
  auto next_openings = house_openings_;
  const bool house_wall_openings =
      shape_ == QStringLiteral("house") || impl_->plan_mode;
  const int count =
      house_wall_openings
          ? static_cast<int>(next_openings[active_wall_].size())
          : static_cast<int>(next.openings.size());
  if (index < 0 || index >= count) {
    error_ = QStringLiteral("opening_index_invalid");
    emit changed();
    return false;
  }
  if (house_wall_openings) {
    next_openings[active_wall_].erase(
        next_openings[active_wall_].begin() + index);
  } else {
    next.openings.erase(next.openings.begin() + index);
  }
  return apply_state(next, shape_, house_width_, house_depth_, next_openings,
                     active_wall_);
}

void HouseController::clear_openings() {
  sketchcad::FacadeParams next = params_;
  auto next_openings = house_openings_;
  if (shape_ == QStringLiteral("house") || impl_->plan_mode) {
    next_openings[active_wall_].clear();
  } else {
    next.openings.clear();
  }
  apply_state(next, shape_, house_width_, house_depth_, next_openings,
              active_wall_);
}

bool HouseController::apply_state(
    const sketchcad::FacadeParams& facade, const QString& shape,
    double house_width, double house_depth,
    const std::array<std::vector<sketchcad::FacadeOpening>, 4>& house_openings,
    int active_wall) {
  sketchcad::FacadeLayout layout;
  if (shape == QStringLiteral("house")) {
    sketchcad::HouseParams house;
    house.width = house_width;
    house.depth = house_depth;
    house.wall_height = facade.wall_height;
    house.wall_thickness = facade.wall_thickness;
    house.facade = facade;
    house.facade.openings.clear();
    house.openings = house_openings;
    layout = sketchcad::layout_house(house);
  } else {
    layout = sketchcad::layout_facade(facade);
  }
  if (!layout.error.empty()) {
    error_ = QString::fromStdString(layout.error);
    emit changed();
    return false;
  }
  params_ = facade;
  if (shape == QStringLiteral("house")) params_.openings.clear();
  shape_ = shape;
  house_width_ = house_width;
  house_depth_ = house_depth;
  house_openings_ = house_openings;
  active_wall_ = active_wall;
  layout_ = std::move(layout);
  error_.clear();
  if (impl_->plan_mode) {
    for (sketchcad::HouseLevel& level : impl_->plan_levels) {
      level.height = params_.wall_height;
      level.wall_thickness = params_.wall_thickness;
    }
    rebuild_geometry();
    publish();
    emit changed();
    return true;
  }
  rebuild_geometry();
  publish();
  emit changed();
  return true;
}

void HouseController::rebuild_geometry() {
  if (impl_->plan_mode) {
    build_plan_geometry();
    return;
  }
  if (impl_->component_mode) {
    build_component_geometry();
    return;
  }
  impl_->overall = TopoDS_Shape();
  impl_->components.clear();
  impl_->component_kinds.clear();
  impl_->geometry_ready = false;
  BRep_Builder builder;
  TopoDS_Compound overall;
  builder.MakeCompound(overall);
  bool has_box = false;
  const sketchcad::FacadeLayout presentation = presentation_layout(layout_);
  const std::array<sketchcad::FacadeBoxKind, 10> kinds{
      sketchcad::FacadeBoxKind::kWall,
      sketchcad::FacadeBoxKind::kBatten,
      sketchcad::FacadeBoxKind::kFraming,
      sketchcad::FacadeBoxKind::kProfile,
      sketchcad::FacadeBoxKind::kBracket,
      sketchcad::FacadeBoxKind::kPanel,
      sketchcad::FacadeBoxKind::kCorner,
      sketchcad::FacadeBoxKind::kJProfile,
      sketchcad::FacadeBoxKind::kDripCap,
      sketchcad::FacadeBoxKind::kFastener,
  };
  for (const sketchcad::FacadeBoxKind kind : kinds) {
    std::vector<const sketchcad::FacadeBox*> boxes;
    for (const sketchcad::FacadeBox& box : presentation.boxes)
      if (box.kind == kind) boxes.push_back(&box);
    if (boxes.empty()) continue;
    TopoDS_Compound component;
    builder.MakeCompound(component);
    for (const sketchcad::FacadeBox* box : boxes) {
      const DisplayBox display = to_z_up(*box);
      BRepPrimAPI_MakeBox primitive(
          gp_Pnt(display.x0, display.y0, display.z0),
          display.x1 - display.x0, display.y1 - display.y0,
          display.z1 - display.z0);
      builder.Add(component, primitive.Shape());
      has_box = true;
    }
    impl_->components.push_back(CadColoredShape{component, material_color(kind)});
    impl_->component_kinds.push_back(kind);
    builder.Add(overall, component);
  }
  if (has_box) {
    impl_->overall = overall;
    impl_->geometry_ready = true;
  }
}

void HouseController::build_component_geometry() {
  impl_->overall = TopoDS_Shape();
  impl_->components.clear();
  impl_->component_kinds.clear();
  impl_->geometry_ready = false;
  impl_->plan_walls.clear();
  plan_opening_cut_count_ = 0;
  error_.clear();
  if (!impl_->component_root) return;
  plan_material_assignments_ = impl_->component_settings.material_assignments;
  collect_component_material_assignments(*impl_->component_root,
                                         &plan_material_assignments_);
  std::string library_error;
  const auto library = sketchcad::house_components::load(&library_error);
  if (!library) {
    error_ = QString::fromStdString(library_error);
    return;
  }
  sketchcad::HouseComponentBuilder component_builder;
  sketchcad::HouseComponentBuildResult built;
  if (impl_->component_root->component_id.empty()) {
    built = component_builder.build_container(
        *impl_->component_root, *library, impl_->project_parameters);
  } else {
    const auto resolved = sketchcad::resolve_house_component_instance(
        *impl_->component_root, *library, impl_->project_parameters);
    if (const auto* failure =
            std::get_if<sketchcad::HouseComponentError>(&resolved)) {
      error_ = QString::fromStdString(failure->message);
      return;
    }
    built = component_builder.build(
        std::get<sketchcad::ResolvedHouseComponent>(resolved), *library);
  }
  if (const auto* failure = std::get_if<sketchcad::HouseComponentError>(&built)) {
    error_ = QString::fromStdString(failure->message);
    return;
  }
  BRep_Builder builder;
  TopoDS_Compound overall;
  builder.MakeCompound(overall);
  const auto& container = std::get<sketchcad::HouseComponentGeometry>(built);
  for (const sketchcad::HouseComponentGeometry& node :
       sketchcad::flatten_house_component_geometry(container)) {
    if (node.shape.IsNull()) continue;
    const TopoDS_Shape shape =
        sketchcad::compose_house_component_shape(node);
    sketchcad::FacadeBoxKind kind = sketchcad::FacadeBoxKind::kWall;
    if (const auto* definition =
            library->find(node.component_id, node.version))
      kind = component_render_kind(*definition);
    const QColor fallback = material_color(kind);
    const QColor color = sketchcad::house_component_color(
        node, *library, plan_material_assignments_, fallback);
    impl_->components.push_back(CadColoredShape{shape, color});
    impl_->component_kinds.push_back(kind);
    builder.Add(overall, shape);
  }
  impl_->overall = overall;
  impl_->geometry_ready = true;
}

void HouseController::build_plan_geometry() {
  impl_->overall = TopoDS_Shape();
  impl_->components.clear();
  impl_->component_kinds.clear();
  impl_->geometry_ready = false;
  impl_->plan_walls.clear();
  plan_opening_cut_count_ = 0;

  const sketchcad::HouseWalls plan =
      sketchcad::build_house_walls(impl_->plan_levels);
  if (!plan.ok()) {
    error_ = QString::fromStdString(plan.error);
    return;
  }
  impl_->plan_walls = plan.walls;
  plan_opening_cut_count_ = 0;
  bool plan_has_file_roof = false;
  bool plan_has_file_gable_roof = false;
  for (const auto& level : impl_->plan_levels) {
    for (const auto& object : level.objects) {
      if (object.wall >= 0) continue;
      if (object.type_id == "roof_gable" ||
          object.type_id == "roof_gable_carport" ||
          object.type_id == "roof_gable_x" ||
          object.type_id == "roof_gable_y") {
        plan_has_file_gable_roof = true;
        plan_has_file_roof = true;
      } else if (object.type_id == "roof") {
        plan_has_file_roof = true;
      }
    }
  }
  if (impl_->plan_walls.empty()) {
    error_.clear();
    return;
  }

  BRep_Builder builder;
  TopoDS_Compound overall;
  builder.MakeCompound(overall);
  TopoDS_Compound component;
  builder.MakeCompound(component);
  std::vector<TopoDS_Shape> wall_shapes;
  std::vector<std::optional<PlanRectangle>> level_envelopes(
      impl_->plan_levels.size());
  for (std::size_t i = 0; i < impl_->plan_levels.size(); ++i) {
    PlanRectangle envelope;
    if (rectangular_envelope(impl_->plan_levels[i], &envelope))
      level_envelopes[i] = envelope;
  }
  constexpr double kEps = 1e-6;
  for (const sketchcad::PlanWall& wall : impl_->plan_walls) {
    const sketchcad::HouseLevel* opening_level = nullptr;
    PlanRectangle opening_envelope;
    bool has_opening_envelope = false;
    bool has_wall_plan_objects = false;
    for (std::size_t i = 0; i < impl_->plan_levels.size(); ++i) {
      const sketchcad::HouseLevel& level = impl_->plan_levels[i];
      if (std::fabs(wall.base_z - level.elevation) > kEps ||
          std::fabs(wall.top_z - (level.elevation + level.height)) > kEps ||
          level_wall_index(level, wall) < 0)
        continue;
      opening_level = &level;
      if (level_envelopes[i]) {
        opening_envelope = *level_envelopes[i];
        has_opening_envelope = true;
      }
      for (const sketchcad::HousePlanObject& object : level.objects) {
        if (object.wall >= 0) has_wall_plan_objects = true;
      }
      break;
    }
    const double dx = wall.end.x - wall.start.x;
    const double dy = wall.end.y - wall.start.y;
    const double length = std::hypot(dx, dy);
    const double height = wall.top_z - wall.base_z;
    if (!(length > 0.0) || !(height > 0.0) || !(wall.thickness > 0.0))
      continue;
    BRepPrimAPI_MakeBox primitive(
        gp_Pnt(-length / 2.0, -wall.thickness / 2.0, 0.0), length,
        wall.thickness, height);
    gp_Trsf transform;
    transform.SetRotation(
        gp_Ax1(gp_Pnt(0.0, 0.0, 0.0), gp_Dir(0.0, 0.0, 1.0)),
        std::atan2(dy, dx));
    transform.SetTranslationPart(
        gp_Vec((wall.start.x + wall.end.x) / 2.0,
               (wall.start.y + wall.end.y) / 2.0, wall.base_z));
    BRepBuilderAPI_Transform moved(primitive.Shape(), transform, true);
    TopoDS_Shape wall_shape = moved.Shape();
    if (opening_level) {
      const int level_wall = level_wall_index(*opening_level, wall);
      if (level_wall >= 0) {
        bool has_gable = false;
        TopoDS_Shape wall_with_gables;
        for (const sketchcad::HousePlanObject& object :
             opening_level->objects) {
          if (object.wall != level_wall || object.type_id != "gable_infill")
            continue;
          const sketchcad::HouseObjectType* object_type =
              sketchcad::find_house_object_type(object.type_id);
          if (!object_type) continue;
          const sketchcad::HouseObjectBuildResult built =
              sketchcad::build_house_object_shape(
                  *object_type, house_object_root().toStdString(), object,
                  wall, opening_level->elevation);
          if (!built.ok) continue;
          if (!has_gable) {
            wall_with_gables = wall_shape;
          }
          BRepAlgoAPI_Fuse fuse(wall_with_gables, built.shape);
          if (fuse.IsDone() && !fuse.Shape().IsNull()) {
            wall_with_gables = fuse.Shape();
          } else {
            TopoDS_Compound fallback;
            builder.MakeCompound(fallback);
            builder.Add(fallback, wall_with_gables);
            builder.Add(fallback, built.shape);
            wall_with_gables = fallback;
          }
          has_gable = true;
        }
        if (has_gable) wall_shape = wall_with_gables;
      }
    }
    if (opening_level && has_opening_envelope && !has_wall_plan_objects) {
      int side = -1;
      if (std::fabs(dy) <= kEps) {
        if (std::fabs(wall.start.y - opening_envelope.y0) <= kEps)
          side = 0;
        else if (std::fabs(wall.start.y - opening_envelope.y1) <= kEps)
          side = 2;
      } else if (std::fabs(dx) <= kEps) {
        if (std::fabs(wall.start.x - opening_envelope.x0) <= kEps)
          side = 3;
        else if (std::fabs(wall.start.x - opening_envelope.x1) <= kEps)
          side = 1;
      }
      if (side >= 0) {
        const double side_length =
            (side == 0 || side == 2)
                ? (opening_envelope.x1 - opening_envelope.x0)
                : (opening_envelope.y1 - opening_envelope.y0);
        const double thickness = wall.thickness;
        const double margin = 1.0;
        for (const sketchcad::FacadeOpening& opening :
             house_openings_[static_cast<size_t>(side)]) {
          if (!(opening.x >= 0.0) || !(opening.y >= 0.0) ||
              !(opening.width > 0.0) || !(opening.height > 0.0) ||
              opening.x + opening.width > side_length + kEps ||
              opening.y + opening.height > opening_level->height + kEps)
            continue;
          double x0 = 0.0, x1 = 0.0, y0 = 0.0, y1 = 0.0;
          const double z0 = wall.base_z + opening.y;
          if (side == 0) {
            x0 = opening_envelope.x0 + opening.x;
            x1 = x0 + opening.width;
            y0 = opening_envelope.y0 - thickness / 2.0 - margin;
            y1 = opening_envelope.y0 + thickness / 2.0 + margin;
          } else if (side == 2) {
            x0 = opening_envelope.x1 - opening.x - opening.width;
            x1 = opening_envelope.x1 - opening.x;
            y0 = opening_envelope.y1 - thickness / 2.0 - margin;
            y1 = opening_envelope.y1 + thickness / 2.0 + margin;
          } else if (side == 1) {
            y0 = opening_envelope.y0 + opening.x;
            y1 = y0 + opening.width;
            x0 = opening_envelope.x1 - thickness / 2.0 - margin;
            x1 = opening_envelope.x1 + thickness / 2.0 + margin;
          } else {
            y0 = opening_envelope.y1 - opening.x - opening.width;
            y1 = opening_envelope.y1 - opening.x;
            x0 = opening_envelope.x0 - thickness / 2.0 - margin;
            x1 = opening_envelope.x0 + thickness / 2.0 + margin;
          }
          BRepPrimAPI_MakeBox cutter(gp_Pnt(x0, y0, z0), x1 - x0, y1 - y0,
                                     opening.height);
          BRepAlgoAPI_Cut cut(wall_shape, cutter.Shape());
          if (cut.IsDone()) {
            wall_shape = cut.Shape();
            ++plan_opening_cut_count_;
          }
        }
      }
    }
    if (opening_level) {
      const int level_wall = level_wall_index(*opening_level, wall);
      if (level_wall >= 0) {
        for (const sketchcad::HousePlanObject& object :
             opening_level->objects) {
          if (object.wall != level_wall) continue;
          const sketchcad::HouseObjectType* object_type =
              sketchcad::find_house_object_type(object.type_id);
          if (!object_type || !object_type->cuts_opening) continue;
          const double margin = 1.0;
          BRepPrimAPI_MakeBox cutter(
              gp_Pnt(-length / 2.0 + object.offset,
                     -wall.thickness / 2.0 - margin, object.sill),
              object.width, wall.thickness + 2.0 * margin, object.height);
          gp_Trsf cut_transform;
          cut_transform.SetRotation(
              gp_Ax1(gp_Pnt(0.0, 0.0, 0.0), gp_Dir(0.0, 0.0, 1.0)),
              std::atan2(dy, dx));
          cut_transform.SetTranslationPart(
              gp_Vec((wall.start.x + wall.end.x) / 2.0,
                     (wall.start.y + wall.end.y) / 2.0, wall.base_z));
          BRepBuilderAPI_Transform moved_cutter(cutter.Shape(),
                                                 cut_transform, true);
          BRepAlgoAPI_Cut cut(wall_shape, moved_cutter.Shape());
          if (cut.IsDone()) {
            wall_shape = cut.Shape();
            ++plan_opening_cut_count_;
          }
        }
      }
    }
    wall_shapes.push_back(wall_shape);
  }
  // Fill the quarter-square at each rectangular exterior corner and fuse the
  // wall solids. Without this the four plan-wall boxes leave a notch and a
  // visible vertical strip at every corner.
  for (std::size_t i = 0; i < impl_->plan_levels.size(); ++i) {
    if (!level_envelopes[i]) continue;
    const sketchcad::HouseLevel& level = impl_->plan_levels[i];
    const double half = level.wall_thickness / 2.0;
    const PlanRectangle& env = *level_envelopes[i];
    auto add_corner_box = [&](double x0, double x1, double y0, double y1) {
      if (!(x1 > x0) || !(y1 > y0)) return;
      BRepPrimAPI_MakeBox box(gp_Pnt(x0, y0, level.elevation), x1 - x0,
                              y1 - y0, level.height);
      wall_shapes.push_back(box.Shape());
    };
    add_corner_box(env.x0 - half, env.x0, env.y0 - half, env.y0);
    add_corner_box(env.x1, env.x1 + half, env.y0 - half, env.y0);
    add_corner_box(env.x0 - half, env.x0, env.y1, env.y1 + half);
    add_corner_box(env.x1, env.x1 + half, env.y1, env.y1 + half);
  }
  if (!wall_shapes.empty()) {
    TopoDS_Shape fused = wall_shapes.front();
    bool fused_ok = true;
    for (std::size_t i = 1; i < wall_shapes.size(); ++i) {
      BRepAlgoAPI_Fuse fuse(fused, wall_shapes[i]);
      if (fuse.IsDone() && !fuse.Shape().IsNull()) {
        fused = fuse.Shape();
      } else {
        fused_ok = false;
        break;
      }
    }
    if (fused_ok) {
      builder.Add(component, fused);
    } else {
      for (const TopoDS_Shape& shape : wall_shapes)
        builder.Add(component, shape);
    }
  }
  if (plan_chimney_enabled_) {
    if (!plan_roof_enabled_ || impl_->plan_levels.size() != 1) {
      error_ = QStringLiteral("plan_chimney_requires_roof");
      return;
    }
    PlanRectangle chimney_envelope;
    const sketchcad::HouseLevel& level = impl_->plan_levels.front();
    if (!rectangular_envelope(level, &chimney_envelope)) {
      error_ = QStringLiteral("plan_chimney_requires_roof");
      return;
    }
    const double x0 = plan_chimney_x_ - plan_chimney_width_ / 2.0;
    const double x1 = plan_chimney_x_ + plan_chimney_width_ / 2.0;
    const double y0 = plan_chimney_y_ - plan_chimney_depth_ / 2.0;
    const double y1 = plan_chimney_y_ + plan_chimney_depth_ / 2.0;
    if (x0 < chimney_envelope.x0 || x1 > chimney_envelope.x1 ||
        y0 < chimney_envelope.y0 || y1 > chimney_envelope.y1) {
      error_ = QStringLiteral("plan_chimney_invalid");
      return;
    }
    const double eave = level.elevation + level.height;
    const double top = eave + plan_roof_height_ + plan_chimney_height_;
    TopoDS_Compound chimney;
    builder.MakeCompound(chimney);
    BRepPrimAPI_MakeBox body(gp_Pnt(x0, y0, eave),
                             plan_chimney_width_, plan_chimney_depth_,
                             top - eave);
    builder.Add(chimney, body.Shape());
    BRepPrimAPI_MakeBox cap(gp_Pnt(x0 - 40.0, y0 - 40.0, top),
                            plan_chimney_width_ + 80.0,
                            plan_chimney_depth_ + 80.0, 80.0);
    builder.Add(chimney, cap.Shape());
    impl_->components.push_back(
        CadColoredShape{chimney, material_color(sketchcad::FacadeBoxKind::kRoof)});
    impl_->component_kinds.push_back(sketchcad::FacadeBoxKind::kRoof);
    builder.Add(overall, chimney);
  }
  if (plan_terrace_enabled_) {
    if (impl_->plan_levels.size() != 1) {
      error_ = QStringLiteral("ai_terrace_requires_floor");
      return;
    }
    PlanRectangle terrace_envelope;
    const sketchcad::HouseLevel& level = impl_->plan_levels.front();
    if (!rectangular_envelope(level, &terrace_envelope)) {
      error_ = QStringLiteral("ai_terrace_requires_floor");
      return;
    }
    const double half = level.wall_thickness / 2.0;
    double x0 = 0.0, x1 = 0.0, y0 = 0.0, y1 = 0.0;
    if (plan_terrace_side_ == QStringLiteral("front")) {
      x0 = terrace_envelope.x0 + plan_terrace_offset_;
      x1 = x0 + plan_terrace_width_;
      y1 = terrace_envelope.y0 - half;
      y0 = y1 - plan_terrace_depth_;
    } else if (plan_terrace_side_ == QStringLiteral("right")) {
      y0 = terrace_envelope.y0 + plan_terrace_offset_;
      y1 = y0 + plan_terrace_width_;
      x0 = terrace_envelope.x1 + half;
      x1 = x0 + plan_terrace_depth_;
    } else if (plan_terrace_side_ == QStringLiteral("back")) {
      x1 = terrace_envelope.x1 - plan_terrace_offset_;
      x0 = x1 - plan_terrace_width_;
      y0 = terrace_envelope.y1 + half;
      y1 = y0 + plan_terrace_depth_;
    } else if (plan_terrace_side_ == QStringLiteral("left")) {
      y1 = terrace_envelope.y1 - plan_terrace_offset_;
      y0 = y1 - plan_terrace_width_;
      x1 = terrace_envelope.x0 - half;
      x0 = x1 - plan_terrace_depth_;
    } else {
      error_ = QStringLiteral("plan_terrace_invalid");
      return;
    }
    const double side_length =
        (plan_terrace_side_ == QStringLiteral("front") ||
         plan_terrace_side_ == QStringLiteral("back"))
            ? (terrace_envelope.x1 - terrace_envelope.x0)
            : (terrace_envelope.y1 - terrace_envelope.y0);
    if (!(plan_terrace_width_ > 0.0) || !(plan_terrace_depth_ > 0.0) ||
        !(plan_terrace_height_ > 200.0) || plan_terrace_offset_ < 0.0 ||
        plan_terrace_offset_ + plan_terrace_width_ > side_length + 1e-6 ||
        plan_terrace_columns_ < 2 || plan_terrace_columns_ > 4) {
      error_ = QStringLiteral("plan_terrace_invalid");
      return;
    }
    if (plan_terrace_under_roof_ &&
        (!plan_roof_enabled_ || impl_->plan_levels.size() != 1 ||
         plan_roof_type_ != QStringLiteral("hip"))) {
      error_ = QStringLiteral("plan_terrace_under_roof_requires_hip");
      return;
    }
  }
  if (!plan_has_file_gable_roof && plan_roof_enabled_ &&
      plan_roof_type_ == QStringLiteral("gable") &&
      impl_->plan_levels.size() == 1) {
    PlanRectangle gable_envelope;
    const sketchcad::HouseLevel& level = impl_->plan_levels.front();
    if (plan_bounds_envelope(level, &gable_envelope)) {
      const double half = level.wall_thickness / 2.0;
      const double wx0 = gable_envelope.x0 - half;
      const double wx1 = gable_envelope.x1 + half;
      const double wy0 = gable_envelope.y0 - half;
      const double wy1 = gable_envelope.y1 + half;
      const double eave = level.elevation + level.height;
      const double ridge = eave + plan_roof_height_;
      const double xmid = (wx0 + wx1) / 2.0;
      const double ymid = (wy0 + wy1) / 2.0;
      auto add_gable_face = [&builder, &component](
                                const std::vector<gp_Pnt>& points) {
        BRepBuilderAPI_MakePolygon polygon;
        for (const gp_Pnt& point : points) polygon.Add(point);
        polygon.Close();
        if (!polygon.IsDone()) return;
        BRepBuilderAPI_MakeFace face(polygon.Wire());
        if (!face.IsDone()) return;
        builder.Add(component, face.Face());
      };
      if (gable_envelope.x1 - gable_envelope.x0 >=
          gable_envelope.y1 - gable_envelope.y0) {
        add_gable_face({gp_Pnt(wx0, wy0, eave), gp_Pnt(wx0, wy1, eave),
                        gp_Pnt(wx0, ymid, ridge)});
        add_gable_face({gp_Pnt(wx1, wy0, eave), gp_Pnt(wx1, wy1, eave),
                        gp_Pnt(wx1, ymid, ridge)});
      } else {
        add_gable_face({gp_Pnt(wx0, wy0, eave), gp_Pnt(wx1, wy0, eave),
                        gp_Pnt(xmid, wy0, ridge)});
        add_gable_face({gp_Pnt(wx0, wy1, eave), gp_Pnt(wx1, wy1, eave),
                        gp_Pnt(xmid, wy1, ridge)});
      }
    }
  }
  for (const sketchcad::HouseLevel& level : impl_->plan_levels) {
    const sketchcad::HouseWalls level_walls =
        sketchcad::build_level_walls(level);
    if (!level_walls.ok()) continue;
    for (const sketchcad::HousePlanObject& object : level.objects) {
      const sketchcad::HouseObjectType* type =
          sketchcad::find_house_object_type(object.type_id);
      if (!type) {
        error_ = QStringLiteral("plan_object_type_missing");
        return;
      }
      if (object.type_id == "gable_infill") continue;
      sketchcad::HouseObjectBuildResult built;
      if (object.wall >= 0) {
        if (static_cast<std::size_t>(object.wall) >= level_walls.walls.size())
          continue;
        built = sketchcad::build_house_object_shape(
            *type, house_object_root().toStdString(), object,
            level_walls.walls[static_cast<std::size_t>(object.wall)],
            level.elevation);
      } else {
        built = sketchcad::build_house_object_shape(
            *type, house_object_root().toStdString(), object,
            level.elevation);
      }
      if (!built.ok) {
        error_ = QString::fromStdString(built.error);
        return;
      }
      const sketchcad::FacadeBoxKind kind = house_object_kind(*type);
      impl_->components.push_back(
          CadColoredShape{built.shape, material_color(kind)});
      impl_->component_kinds.push_back(kind);
      builder.Add(overall, built.shape);
    }
  }
  impl_->components.push_back(
      CadColoredShape{component, material_color(sketchcad::FacadeBoxKind::kWall)});
  impl_->component_kinds.push_back(sketchcad::FacadeBoxKind::kWall);
  builder.Add(overall, component);
  impl_->overall = overall;
  impl_->geometry_ready = true;
  const std::vector<sketchcad::FacadeBox> terrace_details =
      plan_terrace_detail_boxes();
  for (const sketchcad::FacadeBoxKind kind :
       {sketchcad::FacadeBoxKind::kWindowFrame, sketchcad::FacadeBoxKind::kSlab,
        sketchcad::FacadeBoxKind::kRoof, sketchcad::FacadeBoxKind::kDoor,
        sketchcad::FacadeBoxKind::kGutter}) {
    TopoDS_Compound detail;
    builder.MakeCompound(detail);
    bool has_detail = false;
    for (const sketchcad::FacadeBox& box : terrace_details) {
      if (box.kind != kind) continue;
      const DisplayBox display = to_z_up(box);
      if (!(display.x1 - display.x0 > 1e-6) ||
          !(display.y1 - display.y0 > 1e-6) ||
          !(display.z1 - display.z0 > 1e-6))
        continue;
      BRepPrimAPI_MakeBox primitive(
          gp_Pnt(display.x0, display.y0, display.z0),
          display.x1 - display.x0, display.y1 - display.y0,
          display.z1 - display.z0);
      builder.Add(detail, primitive.Shape());
      has_detail = true;
    }
    if (!has_detail) continue;
    impl_->components.push_back(CadColoredShape{detail, material_color(kind)});
    impl_->component_kinds.push_back(kind);
    builder.Add(overall, detail);
  }
  const std::vector<sketchcad::FacadeBox> opening_boxes = plan_opening_boxes();
  for (const sketchcad::FacadeBoxKind kind :
       {sketchcad::FacadeBoxKind::kWindowFrame, sketchcad::FacadeBoxKind::kGlass,
        sketchcad::FacadeBoxKind::kDoor}) {
    TopoDS_Compound insert;
    builder.MakeCompound(insert);
    bool has_insert = false;
    for (const sketchcad::FacadeBox& box : opening_boxes) {
      if (box.kind != kind) continue;
      const DisplayBox display = to_z_up(box);
      if (!(display.x1 - display.x0 > 1e-6) ||
          !(display.y1 - display.y0 > 1e-6) ||
          !(display.z1 - display.z0 > 1e-6))
        continue;
      BRepPrimAPI_MakeBox primitive(
          gp_Pnt(display.x0, display.y0, display.z0),
          display.x1 - display.x0, display.y1 - display.y0,
          display.z1 - display.z0);
      builder.Add(insert, primitive.Shape());
      has_insert = true;
    }
    if (!has_insert) continue;
    impl_->components.push_back(
        CadColoredShape{insert, material_color(kind)});
    impl_->component_kinds.push_back(kind);
    builder.Add(overall, insert);
  }
  if (plan_plinth_enabled_) {
    if (impl_->plan_levels.size() != 1) {
      error_ = QStringLiteral("plan_plinth_requires_floor");
      return;
    }
    bool has_file_plinth = false;
    for (const sketchcad::HousePlanObject& object :
         impl_->plan_levels.front().objects) {
      if (object.type_id == "plinth") {
        has_file_plinth = true;
        break;
      }
    }
    if (!has_file_plinth) {
    PlanRectangle plinth_envelope;
    if (!rectangular_envelope(impl_->plan_levels.front(), &plinth_envelope)) {
      error_ = QStringLiteral("plan_plinth_requires_floor");
      return;
    }
    TopoDS_Compound plinth;
    builder.MakeCompound(plinth);
    for (const sketchcad::FacadeBox& box : plan_plinth_boxes()) {
      const DisplayBox display = to_z_up(box);
      if (!(display.x1 - display.x0 > 1e-6) ||
          !(display.y1 - display.y0 > 1e-6) ||
          !(display.z1 - display.z0 > 1e-6))
        continue;
      BRepPrimAPI_MakeBox primitive(
          gp_Pnt(display.x0, display.y0, display.z0),
          display.x1 - display.x0, display.y1 - display.y0,
          display.z1 - display.z0);
      builder.Add(plinth, primitive.Shape());
    }
    impl_->components.push_back(
        CadColoredShape{plinth, material_color(sketchcad::FacadeBoxKind::kPlinth)});
    impl_->component_kinds.push_back(sketchcad::FacadeBoxKind::kPlinth);
    builder.Add(overall, plinth);
    }
  }
  if (plan_gutter_enabled_) {
    if (!plan_roof_enabled_ || impl_->plan_levels.size() != 1) {
      error_ = QStringLiteral("plan_gutter_requires_roof");
      return;
    }
    bool has_file_gutter = false;
    for (const sketchcad::HousePlanObject& object :
         impl_->plan_levels.front().objects) {
      if (object.type_id == "gutter") {
        has_file_gutter = true;
        break;
      }
    }
    if (!has_file_gutter) {
    PlanRectangle gutter_envelope;
    if (!plan_bounds_envelope(impl_->plan_levels.front(), &gutter_envelope)) {
      error_ = QStringLiteral("plan_gutter_requires_roof");
      return;
    }
    TopoDS_Compound gutter;
    builder.MakeCompound(gutter);
    for (const sketchcad::FacadeBox& box : plan_gutter_boxes()) {
      const DisplayBox display = to_z_up(box);
      if (!(display.x1 - display.x0 > 1e-6) ||
          !(display.y1 - display.y0 > 1e-6) ||
          !(display.z1 - display.z0 > 1e-6))
        continue;
      BRepPrimAPI_MakeBox primitive(
          gp_Pnt(display.x0, display.y0, display.z0),
          display.x1 - display.x0, display.y1 - display.y0,
          display.z1 - display.z0);
      builder.Add(gutter, primitive.Shape());
    }
    impl_->components.push_back(
        CadColoredShape{gutter, material_color(sketchcad::FacadeBoxKind::kGutter)});
    impl_->component_kinds.push_back(sketchcad::FacadeBoxKind::kGutter);
    builder.Add(overall, gutter);
    }
  }
  if (plan_accent_side_ != QStringLiteral("none")) {
    if (impl_->plan_levels.size() != 1) {
      error_ = QStringLiteral("plan_accent_requires_floor");
      return;
    }
    PlanRectangle accent_envelope;
    if (!rectangular_envelope(impl_->plan_levels.front(), &accent_envelope)) {
      error_ = QStringLiteral("plan_accent_requires_floor");
      return;
    }
    TopoDS_Compound accent;
    builder.MakeCompound(accent);
    for (const sketchcad::FacadeBox& box : plan_accent_boxes()) {
      const DisplayBox display = to_z_up(box);
      if (!(display.x1 - display.x0 > 1e-6) ||
          !(display.y1 - display.y0 > 1e-6) ||
          !(display.z1 - display.z0 > 1e-6))
        continue;
      BRepPrimAPI_MakeBox primitive(
          gp_Pnt(display.x0, display.y0, display.z0),
          display.x1 - display.x0, display.y1 - display.y0,
          display.z1 - display.z0);
      builder.Add(accent, primitive.Shape());
    }
    impl_->components.push_back(
        CadColoredShape{accent, material_color(sketchcad::FacadeBoxKind::kAccent)});
    impl_->component_kinds.push_back(sketchcad::FacadeBoxKind::kAccent);
    builder.Add(overall, accent);
  }
  if (plan_facade_enabled_) {
    const sketchcad::FacadeLayout facade = plan_facade_layout();
    if (!facade.error.empty()) {
      error_ = QString::fromStdString(facade.error);
      return;
    }
    const std::array<sketchcad::FacadeBoxKind, 9> facade_kinds{
        sketchcad::FacadeBoxKind::kBatten, sketchcad::FacadeBoxKind::kFraming,
        sketchcad::FacadeBoxKind::kPanel, sketchcad::FacadeBoxKind::kCorner,
        sketchcad::FacadeBoxKind::kJProfile, sketchcad::FacadeBoxKind::kDripCap,
        sketchcad::FacadeBoxKind::kProfile, sketchcad::FacadeBoxKind::kBracket,
        sketchcad::FacadeBoxKind::kFastener};
    for (const sketchcad::FacadeBoxKind kind : facade_kinds) {
      TopoDS_Compound facade_component;
      builder.MakeCompound(facade_component);
      bool has_facade = false;
      for (const sketchcad::FacadeBox& box : facade.boxes) {
        if (box.kind != kind) continue;
        const DisplayBox display = to_z_up(box);
        if (!(display.x1 - display.x0 > 1e-6) ||
            !(display.y1 - display.y0 > 1e-6) ||
            !(display.z1 - display.z0 > 1e-6) ||
            !std::isfinite(display.x0) || !std::isfinite(display.y0) ||
            !std::isfinite(display.z0) || !std::isfinite(display.x1) ||
            !std::isfinite(display.y1) || !std::isfinite(display.z1))
          continue;
        BRepPrimAPI_MakeBox primitive(
            gp_Pnt(display.x0, display.y0, display.z0),
            display.x1 - display.x0, display.y1 - display.y0,
            display.z1 - display.z0);
        builder.Add(facade_component, primitive.Shape());
        has_facade = true;
      }
      if (!has_facade) continue;
      impl_->components.push_back(
          CadColoredShape{facade_component, material_color(kind)});
      impl_->component_kinds.push_back(kind);
      builder.Add(overall, facade_component);
    }
    impl_->overall = overall;
  }
  if (plan_slab_enabled_) {
    if (impl_->plan_levels.size() != 1) {
      error_ = QStringLiteral("plan_slab_requires_rectangular_plan");
      return;
    }
    PlanRectangle envelope;
    const sketchcad::HouseLevel& level = impl_->plan_levels.front();
    if (!rectangular_envelope(level, &envelope)) {
      error_ = QStringLiteral("plan_slab_requires_rectangular_plan");
      return;
    }
    TopoDS_Compound slab;
    builder.MakeCompound(slab);
    const double half = level.wall_thickness / 2.0;
    BRepPrimAPI_MakeBox primitive(
        gp_Pnt(envelope.x0 - half, envelope.y0 - half,
               level.elevation - plan_slab_thickness_),
        (envelope.x1 - envelope.x0) + level.wall_thickness,
        (envelope.y1 - envelope.y0) + level.wall_thickness,
        plan_slab_thickness_);
    builder.Add(slab, primitive.Shape());
    impl_->components.push_back(
        CadColoredShape{slab, material_color(sketchcad::FacadeBoxKind::kSlab)});
    impl_->component_kinds.push_back(sketchcad::FacadeBoxKind::kSlab);
    builder.Add(overall, slab);
    impl_->overall = overall;
  }
  if (plan_roof_enabled_) {
    if (impl_->plan_levels.size() != 1) {
      error_ = QStringLiteral("plan_roof_requires_rectangular_plan");
      return;
    }
    PlanRectangle envelope;
    const sketchcad::HouseLevel& level = impl_->plan_levels.front();
    if (!plan_bounds_envelope(level, &envelope)) {
      error_ = QStringLiteral("plan_roof_requires_rectangular_plan");
      return;
    }
    if (!plan_has_file_roof) {
      PlanRectangle roof_envelope = plan_roof_rectangle(envelope);
      const TopoDS_Compound roof =
          plan_roof_type_ == QStringLiteral("gable")
              ? gable_roof_shape(roof_envelope, level.wall_thickness,
                                 level.elevation + level.height,
                                 plan_roof_height_, plan_roof_overhang_)
              : hip_roof_shape(roof_envelope, level.wall_thickness,
                               level.elevation + level.height,
                               plan_roof_height_, plan_roof_overhang_);
      impl_->components.push_back(
          CadColoredShape{roof, material_color(sketchcad::FacadeBoxKind::kRoof)});
      impl_->component_kinds.push_back(sketchcad::FacadeBoxKind::kRoof);
      builder.Add(overall, roof);
      impl_->overall = overall;
    }
  }
  if (plan_roof_enabled_ && !plan_has_file_roof &&
      impl_->plan_levels.size() == 1) {
    TopoDS_Compound fascia;
    builder.MakeCompound(fascia);
    bool has_fascia = false;
    for (const sketchcad::FacadeBox& box : plan_roof_fascia_boxes()) {
      const DisplayBox display = to_z_up(box);
      if (!(display.x1 - display.x0 > 1e-6) ||
          !(display.y1 - display.y0 > 1e-6) ||
          !(display.z1 - display.z0 > 1e-6))
        continue;
      BRepPrimAPI_MakeBox primitive(
          gp_Pnt(display.x0, display.y0, display.z0),
          display.x1 - display.x0, display.y1 - display.y0,
          display.z1 - display.z0);
      builder.Add(fascia, primitive.Shape());
      has_fascia = true;
    }
    if (has_fascia) {
      impl_->components.push_back(
          CadColoredShape{fascia, material_color(sketchcad::FacadeBoxKind::kGutter)});
      impl_->component_kinds.push_back(sketchcad::FacadeBoxKind::kGutter);
      builder.Add(overall, fascia);
    }
  }
  if (impl_->component_root && !impl_->component_root->children.empty()) {
    std::string library_error;
    const auto library = sketchcad::house_components::load(&library_error);
    if (!library) {
      error_ = QString::fromStdString(library_error);
      return;
    }
    sketchcad::HouseComponentBuilder component_builder;
    const auto built = component_builder.build_container(
        *impl_->component_root, *library, impl_->project_parameters);
    if (const auto* failure =
            std::get_if<sketchcad::HouseComponentError>(&built)) {
      error_ = QString::fromStdString(failure->message);
      return;
    }
    const auto& container = std::get<sketchcad::HouseComponentGeometry>(built);
    for (const sketchcad::HouseComponentGeometry& node :
         sketchcad::flatten_house_component_geometry(container)) {
      if (node.shape.IsNull()) continue;
      const TopoDS_Shape shape =
          sketchcad::compose_house_component_shape(node);
      sketchcad::FacadeBoxKind kind = sketchcad::FacadeBoxKind::kWall;
      if (const auto* definition =
              library->find(node.component_id, node.version))
        kind = component_render_kind(*definition);
      const QColor fallback = material_color(kind);
      const QColor color = sketchcad::house_component_color(
          node, *library, plan_material_assignments_, fallback);
      impl_->components.push_back(CadColoredShape{shape, color});
      impl_->component_kinds.push_back(kind);
      builder.Add(overall, shape);
      impl_->overall = overall;
      impl_->geometry_ready = true;
    }
  }
  error_.clear();
}

sketchcad::FacadeLayout HouseController::plan_facade_layout() const {
  sketchcad::FacadeLayout result;
  if (!impl_->plan_mode || impl_->plan_levels.empty()) {
    result.error = "plan_facade_requires_rectangular_level";
    return result;
  }
  for (const sketchcad::HouseLevel& level : impl_->plan_levels) {
    const double thickness = level.wall_thickness;
    PlanRectangle rectangle;
    if (rectangular_envelope(level, &rectangle)) {
      sketchcad::HouseParams house;
      house.width = (rectangle.x1 - rectangle.x0) + thickness;
      house.depth = (rectangle.y1 - rectangle.y0) + thickness;
      house.wall_height = level.height;
      house.wall_thickness = thickness;
      house.facade = params_;
      house.facade.openings.clear();
      house.openings = house_openings_;
      const sketchcad::FacadeLayout house_layout = sketchcad::layout_house(house);
      if (!house_layout.error.empty()) {
        result.error = house_layout.error;
        return result;
      }
      const sketchcad::FacadeLayout presented = presentation_layout(house_layout);
      const double dx = rectangle.x0 - thickness / 2.0;
      const double dz = -(rectangle.y1 + thickness / 2.0);
      const double dy = level.elevation;
      for (const sketchcad::FacadeBox& box : presented.boxes) {
        if (box.kind == sketchcad::FacadeBoxKind::kWall) continue;
        sketchcad::FacadeBox moved = box;
        moved.x0 += dx;
        moved.x1 += dx;
        moved.y0 += dy;
        moved.y1 += dy;
        moved.z0 += dz;
        moved.z1 += dz;
        result.boxes.push_back(moved);
      }
      continue;
    }

    const sketchcad::HouseWalls walls = sketchcad::build_level_walls(level);
    if (!walls.ok()) {
      result.error = walls.error;
      return result;
    }
    const sketchcad::ProfileAnalysis profile = sketchcad::analyze_profiles(level.plan);
    if (profile.faces.empty() || !profile.open_endpoints.empty() ||
        !profile.invalid_intersections.empty()) {
      result.error = "plan_facade_requires_closed_plan";
      return result;
    }
    int exterior_walls = 0;
    for (const sketchcad::PlanWall& wall : walls.walls) {
      const double dx = wall.end.x - wall.start.x;
      const double dy = wall.end.y - wall.start.y;
      const double length = std::hypot(dx, dy);
      if (!(length > 0.0)) continue;
      const double nx = -dy / length;
      const double ny = dx / length;
      const double mid_x = (wall.start.x + wall.end.x) / 2.0;
      const double mid_y = (wall.start.y + wall.end.y) / 2.0;
      const double offset = wall.thickness / 2.0 + 1.0;
      const bool inside_plus = point_in_any_face(
          profile, sketchcad::Position{mid_x + nx * offset, mid_y + ny * offset});
      const bool inside_minus = point_in_any_face(
          profile, sketchcad::Position{mid_x - nx * offset, mid_y - ny * offset});
      if (inside_plus == inside_minus) continue;  // interior or detached wall
      const double out_x = inside_plus ? -nx : nx;
      const double out_y = inside_plus ? -ny : ny;
      if (std::fabs(dx) > 1e-6 && std::fabs(dy) > 1e-6) {
        result.boxes.clear();
        result.error = "plan_facade_requires_orthogonal_walls";
        return result;
      }
      sketchcad::FacadeParams wall_params = params_;
      wall_params.wall_width = length;
      wall_params.wall_height = level.height;
      wall_params.wall_thickness = wall.thickness;
      wall_params.openings.clear();
      const sketchcad::FacadeLayout wall_layout =
          sketchcad::layout_facade(wall_params);
      if (!wall_layout.error.empty()) {
        result.error = wall_layout.error;
        return result;
      }
      const sketchcad::FacadeLayout presented = presentation_layout(wall_layout);
      const double ux = dx / length;
      const double uy = dy / length;
      // Plan coordinates are Z-up; Filament plan boxes are Y-up (x, z, -y).
      const double start_y[3] = {wall.start.x, wall.base_z, -wall.start.y};
      const double u[3] = {ux, 0.0, -uy};
      const double n[3] = {out_x, 0.0, -out_y};
      const double up[3] = {0.0, 1.0, 0.0};
      const double half = wall.thickness / 2.0;
      for (const sketchcad::FacadeBox& box : presented.boxes) {
        if (box.kind == sketchcad::FacadeBoxKind::kWall) continue;
        const double xs[2] = {box.x0, box.x1};
        const double ys[2] = {box.y0, box.y1};
        const double zs[2] = {box.z0, box.z1};
        double lo[3] = {1e300, 1e300, 1e300};
        double hi[3] = {-1e300, -1e300, -1e300};
        for (double x : xs)
          for (double y : ys)
            for (double z : zs) {
              for (int k = 0; k < 3; ++k) {
                const double p = start_y[k] + u[k] * x +
                                 n[k] * (half + z) + up[k] * y;
                lo[k] = std::min(lo[k], p);
                hi[k] = std::max(hi[k], p);
              }
            }
        sketchcad::FacadeBox moved = box;
        moved.x0 = lo[0];
        moved.x1 = hi[0];
        moved.y0 = lo[1];
        moved.y1 = hi[1];
        moved.z0 = lo[2];
        moved.z1 = hi[2];
        result.boxes.push_back(moved);
      }
      ++exterior_walls;
    }
    if (exterior_walls == 0) {
      result.error = "plan_facade_requires_closed_plan";
      return result;
    }
  }
  return result;
}

std::vector<sketchcad::FacadeBox> HouseController::plan_accent_boxes() const {
  std::vector<sketchcad::FacadeBox> result;
  if (plan_accent_side_ == QStringLiteral("none") ||
      impl_->plan_levels.size() != 1)
    return result;
  const sketchcad::HouseLevel& level = impl_->plan_levels.front();
  PlanRectangle envelope;
  if (!rectangular_envelope(level, &envelope)) return result;
  const double half = level.wall_thickness / 2.0;
  const double floor = level.elevation;
  const double top = floor + level.height;
  const bool horizontal_side = plan_accent_side_ == QStringLiteral("front") ||
                               plan_accent_side_ == QStringLiteral("back");
  const double wall_u0 = horizontal_side ? envelope.x0 - half
                                         : envelope.y0 - half;
  const double wall_u1 = horizontal_side ? envelope.x1 + half
                                         : envelope.y1 + half;
  double n0 = 0.0, n1 = 0.0;
  if (plan_accent_side_ == QStringLiteral("front")) {
    n0 = envelope.y0 - half - 30.0;
    n1 = envelope.y0 - half;
  } else if (plan_accent_side_ == QStringLiteral("back")) {
    n0 = envelope.y1 + half;
    n1 = n0 + 30.0;
  } else if (plan_accent_side_ == QStringLiteral("right")) {
    n0 = envelope.x1 + half;
    n1 = n0 + 30.0;
  } else if (plan_accent_side_ == QStringLiteral("left")) {
    n0 = envelope.x0 - half - 30.0;
    n1 = envelope.x0 - half;
  } else {
    return result;
  }
  std::vector<double> us{wall_u0, wall_u1};
  std::vector<double> zs{floor, top};
  struct Rect {
    double u0, u1, z0, z1;
  };
  std::vector<Rect> holes;
  const int side_index = plan_accent_side_ == QStringLiteral("front")
                             ? 0
                             : (plan_accent_side_ == QStringLiteral("right")
                                    ? 1
                                    : (plan_accent_side_ == QStringLiteral("back")
                                           ? 2
                                           : 3));
  const double side_length = wall_u1 - wall_u0;
  for (const sketchcad::FacadeOpening& opening :
       house_openings_[static_cast<size_t>(side_index)]) {
    if (!(opening.x >= 0.0) || !(opening.y >= 0.0) ||
        !(opening.width > 0.0) || !(opening.height > 0.0) ||
        opening.x + opening.width > side_length + 1e-6 ||
        opening.y + opening.height > level.height + 1e-6)
      continue;
    double u0 = 0.0, u1 = 0.0;
    if (plan_accent_side_ == QStringLiteral("front")) {
      u0 = envelope.x0 + opening.x;
      u1 = u0 + opening.width;
    } else if (plan_accent_side_ == QStringLiteral("back")) {
      u1 = envelope.x1 - opening.x;
      u0 = u1 - opening.width;
    } else if (plan_accent_side_ == QStringLiteral("right")) {
      u0 = envelope.y0 + opening.x;
      u1 = u0 + opening.width;
    } else {
      u1 = envelope.y1 - opening.x;
      u0 = u1 - opening.width;
    }
    const double z0 = floor + opening.y;
    const double z1 = z0 + opening.height;
    holes.push_back({u0, u1, z0, z1});
    us.push_back(u0);
    us.push_back(u1);
    zs.push_back(z0);
    zs.push_back(z1);
  }
  auto sort_unique = [](std::vector<double>& values) {
    std::sort(values.begin(), values.end());
    values.erase(std::unique(values.begin(), values.end()), values.end());
  };
  sort_unique(us);
  sort_unique(zs);
  auto add = [&result, horizontal_side, n0, n1](double ua, double ub,
                                                double za, double zb) {
    if (!(ub > ua) || !(zb > za)) return;
    sketchcad::FacadeBox box;
    box.kind = sketchcad::FacadeBoxKind::kAccent;
    box.x0 = horizontal_side ? ua : n0;
    box.x1 = horizontal_side ? ub : n1;
    box.y0 = za;
    box.y1 = zb;
    box.z0 = horizontal_side ? -n1 : -ub;
    box.z1 = horizontal_side ? -n0 : -ua;
    result.push_back(box);
  };
  for (std::size_t i = 0; i + 1 < us.size(); ++i) {
    for (std::size_t j = 0; j + 1 < zs.size(); ++j) {
      const double ua = us[i], ub = us[i + 1];
      const double za = zs[j], zb = zs[j + 1];
      const double uc = (ua + ub) / 2.0;
      const double zc = (za + zb) / 2.0;
      bool in_hole = false;
      for (const Rect& hole : holes) {
        if (uc > hole.u0 && uc < hole.u1 && zc > hole.z0 && zc < hole.z1) {
          in_hole = true;
          break;
        }
      }
      if (in_hole) continue;
      add(ua, ub, za, zb);
    }
  }
  return result;
}

std::vector<sketchcad::FacadeBox> HouseController::plan_terrace_detail_boxes() const {
  std::vector<sketchcad::FacadeBox> result;
  if (!plan_terrace_enabled_ || impl_->plan_levels.size() != 1) return result;
  const sketchcad::HouseLevel& level = impl_->plan_levels.front();
  PlanRectangle envelope;
  if (!rectangular_envelope(level, &envelope)) return result;
  const double half = level.wall_thickness / 2.0;
  double x0 = 0.0, x1 = 0.0, y0 = 0.0, y1 = 0.0;
  if (plan_terrace_side_ == QStringLiteral("front")) {
    x0 = envelope.x0 + plan_terrace_offset_;
    x1 = x0 + plan_terrace_width_;
    y1 = envelope.y0 - half;
    y0 = y1 - plan_terrace_depth_;
  } else if (plan_terrace_side_ == QStringLiteral("right")) {
    y0 = envelope.y0 + plan_terrace_offset_;
    y1 = y0 + plan_terrace_width_;
    x0 = envelope.x1 + half;
    x1 = x0 + plan_terrace_depth_;
  } else if (plan_terrace_side_ == QStringLiteral("back")) {
    x1 = envelope.x1 - plan_terrace_offset_;
    x0 = x1 - plan_terrace_width_;
    y0 = envelope.y1 + half;
    y1 = y0 + plan_terrace_depth_;
  } else if (plan_terrace_side_ == QStringLiteral("left")) {
    y1 = envelope.y1 - plan_terrace_offset_;
    y0 = y1 - plan_terrace_width_;
    x1 = envelope.x0 - half;
    x0 = x1 - plan_terrace_depth_;
  } else {
    return result;
  }
  const double floor = level.elevation;
  auto add = [&result](sketchcad::FacadeBoxKind kind, double xa, double xb,
                       double ya, double yb, double za, double zb) {
    if (!(xb > xa) || !(yb > ya) || !(zb > za)) return;
    sketchcad::FacadeBox box;
    box.kind = kind;
    box.x0 = xa;
    box.x1 = xb;
    box.y0 = za;
    box.y1 = zb;
    box.z0 = -yb;
    box.z1 = -ya;
    result.push_back(box);
  };
  const double canopy_top = floor + plan_terrace_height_;
  const double canopy_bottom = canopy_top - 200.0;
  add(sketchcad::FacadeBoxKind::kSlab, x0, x1, y0, y1, floor - 300.0, floor);
  const double cx0 = x0 - 300.0;
  const double cx1 = x1 + 300.0;
  const double cy0 = y0 - 300.0;
  const double cy1 = y1 + 300.0;
  add(sketchcad::FacadeBoxKind::kRoof, cx0, cx1, cy0, cy1, canopy_bottom,
      canopy_top);
  add(sketchcad::FacadeBoxKind::kGutter, cx0, cx1, cy0, cy0 + 80.0,
      canopy_bottom, canopy_top);
  add(sketchcad::FacadeBoxKind::kGutter, cx0, cx1, cy1 - 80.0, cy1,
      canopy_bottom, canopy_top);
  add(sketchcad::FacadeBoxKind::kGutter, cx0, cx0 + 80.0, cy0, cy1,
      canopy_bottom, canopy_top);
  add(sketchcad::FacadeBoxKind::kGutter, cx1 - 80.0, cx1, cy0, cy1,
      canopy_bottom, canopy_top);
  add(sketchcad::FacadeBoxKind::kGutter, cx0, cx1, cy0, cy1,
      canopy_bottom - 40.0, canopy_bottom);
  const bool structure_horizontal = plan_terrace_side_ == QStringLiteral("front") ||
                                    plan_terrace_side_ == QStringLiteral("back");
  for (int i = 0; i < plan_terrace_columns_; ++i) {
    const double t = 0.1 + 0.8 * i / (plan_terrace_columns_ - 1);
    double px = 0.0, py = 0.0;
    if (structure_horizontal) {
      px = x0 + t * plan_terrace_width_;
      py = plan_terrace_side_ == QStringLiteral("front") ? y0 : y1 - 150.0;
    } else {
      px = plan_terrace_side_ == QStringLiteral("right") ? x1 - 150.0 : x0;
      py = y0 + t * plan_terrace_width_;
    }
    add(sketchcad::FacadeBoxKind::kDoor, px, px + 150.0, py, py + 150.0,
        floor, canopy_bottom);
  }
  if (plan_terrace_railing_) {
    const double top = floor + 1000.0;
    const double t = 80.0;
    const bool horizontal = plan_terrace_side_ == QStringLiteral("front") ||
                            plan_terrace_side_ == QStringLiteral("back");
    if (horizontal) {
      const double outer = plan_terrace_side_ == QStringLiteral("front") ? y0 : y1;
      const double r0 = plan_terrace_side_ == QStringLiteral("front") ? outer : outer - t;
      const double r1 = plan_terrace_side_ == QStringLiteral("front") ? outer + t : outer;
      add(sketchcad::FacadeBoxKind::kWindowFrame, x0, x1, r0, r1, top - 60.0, top);
      add(sketchcad::FacadeBoxKind::kWindowFrame, x0, x0 + t, y0, y1, top - 60.0, top);
      add(sketchcad::FacadeBoxKind::kWindowFrame, x1 - t, x1, y0, y1, top - 60.0, top);
    } else {
      const double outer = plan_terrace_side_ == QStringLiteral("right") ? x1 : x0;
      const double r0 = plan_terrace_side_ == QStringLiteral("right") ? outer - t : outer;
      const double r1 = plan_terrace_side_ == QStringLiteral("right") ? outer : outer + t;
      add(sketchcad::FacadeBoxKind::kWindowFrame, r0, r1, y0, y1, top - 60.0, top);
      add(sketchcad::FacadeBoxKind::kWindowFrame, x0, x1, y0, y0 + t, top - 60.0, top);
      add(sketchcad::FacadeBoxKind::kWindowFrame, x0, x1, y1 - t, y1, top - 60.0, top);
    }
    for (double px : {x0, x1 - t}) {
      for (double py : {y0, y1 - t}) {
        add(sketchcad::FacadeBoxKind::kWindowFrame, px, px + t, py, py + t,
            floor, top);
      }
    }
  }
  if (plan_terrace_steps_ > 0) {
    const double width = std::min(plan_terrace_width_, 1200.0);
    const double center_u = plan_terrace_width_ / 2.0;
    const double u0 = center_u - width / 2.0;
    const double u1 = center_u + width / 2.0;
    const bool horizontal = plan_terrace_side_ == QStringLiteral("front") ||
                            plan_terrace_side_ == QStringLiteral("back");
    for (int i = 0; i < plan_terrace_steps_; ++i) {
      const double top = floor - (i + 1) * 150.0;
      const double bottom = top - 150.0;
      if (horizontal) {
        const double a = plan_terrace_side_ == QStringLiteral("front")
                             ? y0 - (i + 1) * 300.0
                             : y1 + i * 300.0;
        const double b = plan_terrace_side_ == QStringLiteral("front")
                             ? y0 - i * 300.0
                             : y1 + (i + 1) * 300.0;
        add(sketchcad::FacadeBoxKind::kSlab, x0 + u0, x0 + u1, a, b, bottom, top);
      } else {
        const double a = plan_terrace_side_ == QStringLiteral("left")
                             ? x0 - (i + 1) * 300.0
                             : x1 + i * 300.0;
        const double b = plan_terrace_side_ == QStringLiteral("left")
                             ? x0 - i * 300.0
                             : x1 + (i + 1) * 300.0;
        add(sketchcad::FacadeBoxKind::kSlab, a, b, y0 + u0, y0 + u1, bottom, top);
      }
    }
  }
  return result;
}

PlanRectangle HouseController::plan_roof_rectangle(
    const PlanRectangle& envelope) const {
  PlanRectangle result = envelope;
  if (plan_terrace_enabled_ && plan_terrace_under_roof_) {
    if (plan_terrace_side_ == QStringLiteral("front"))
      result.y0 -= plan_terrace_depth_;
    else if (plan_terrace_side_ == QStringLiteral("back"))
      result.y1 += plan_terrace_depth_;
    else if (plan_terrace_side_ == QStringLiteral("right"))
      result.x1 += plan_terrace_depth_;
    else if (plan_terrace_side_ == QStringLiteral("left"))
      result.x0 -= plan_terrace_depth_;
  }
  return result;
}

std::vector<sketchcad::FacadeBox> HouseController::plan_roof_fascia_boxes() const {
  std::vector<sketchcad::FacadeBox> result;
  if (!plan_roof_enabled_ || impl_->plan_levels.size() != 1) return result;
  const sketchcad::HouseLevel& level = impl_->plan_levels.front();
  PlanRectangle envelope;
  if (!plan_bounds_envelope(level, &envelope)) return result;
  envelope = plan_roof_rectangle(envelope);
  const double half = level.wall_thickness / 2.0;
  const double ex0 = envelope.x0 - half - plan_roof_overhang_;
  const double ex1 = envelope.x1 + half + plan_roof_overhang_;
  const double ey0 = envelope.y0 - half - plan_roof_overhang_;
  const double ey1 = envelope.y1 + half + plan_roof_overhang_;
  const double eave = level.elevation + level.height;
  constexpr double kFascia = 220.0;
  constexpr double kFasciaThickness = 80.0;
  auto add = [&result](double x0, double x1, double y0, double y1, double z0,
                       double z1) {
    if (!(x1 > x0) || !(y1 > y0) || !(z1 > z0)) return;
    sketchcad::FacadeBox box;
    box.kind = sketchcad::FacadeBoxKind::kGutter;
    box.x0 = x0;
    box.x1 = x1;
    box.y0 = z0;
    box.y1 = z1;
    box.z0 = -y1;
    box.z1 = -y0;
    result.push_back(box);
  };
  add(ex0, ex1, ey0, ey0 + kFasciaThickness, eave - kFascia, eave);
  add(ex0, ex1, ey1 - kFasciaThickness, ey1, eave - kFascia, eave);
  add(ex0, ex0 + kFasciaThickness, ey0, ey1, eave - kFascia, eave);
  add(ex1 - kFasciaThickness, ex1, ey0, ey1, eave - kFascia, eave);
  return result;
}

std::vector<sketchcad::FacadeBox> HouseController::plan_gutter_boxes() const {
  std::vector<sketchcad::FacadeBox> result;
  if (!plan_roof_enabled_ || impl_->plan_levels.size() != 1) return result;
  const sketchcad::HouseLevel& level = impl_->plan_levels.front();
  PlanRectangle envelope;
  if (!plan_bounds_envelope(level, &envelope)) return result;
  envelope = plan_roof_rectangle(envelope);
  const double half = level.wall_thickness / 2.0;
  const double ex0 = envelope.x0 - half - plan_roof_overhang_;
  const double ex1 = envelope.x1 + half + plan_roof_overhang_;
  const double ey0 = envelope.y0 - half - plan_roof_overhang_;
  const double ey1 = envelope.y1 + half + plan_roof_overhang_;
  const double eave = level.elevation + level.height;
  auto add = [&result](double x0, double x1, double y0, double y1, double z0,
                       double z1) {
    if (!(x1 > x0) || !(y1 > y0) || !(z1 > z0)) return;
    sketchcad::FacadeBox box;
    box.kind = sketchcad::FacadeBoxKind::kGutter;
    box.x0 = x0;
    box.x1 = x1;
    box.y0 = z0;
    box.y1 = z1;
    box.z0 = -y1;
    box.z1 = -y0;
    result.push_back(box);
  };
  constexpr double kWidth = 120.0;
  constexpr double kDepth = 100.0;
  add(ex0, ex1, ey0 - kWidth, ey0, eave - kDepth, eave);
  add(ex0, ex1, ey1, ey1 + kWidth, eave - kDepth, eave);
  add(ex0 - kWidth, ex0, ey0 - kWidth, ey1 + kWidth, eave - kDepth, eave);
  add(ex1, ex1 + kWidth, ey0 - kWidth, ey1 + kWidth, eave - kDepth, eave);
  const double base = level.elevation;
  add(ex0 - kWidth - 80.0, ex0 - kWidth, ey0 - kWidth - 80.0, ey0 - kWidth,
      base, eave);
  add(ex1, ex1 + 80.0, ey1, ey1 + 80.0, base, eave);
  return result;
}

std::vector<sketchcad::FacadeBox> HouseController::plan_plinth_boxes() const {
  std::vector<sketchcad::FacadeBox> result;
  if (impl_->plan_levels.size() != 1) return result;
  const sketchcad::HouseLevel& level = impl_->plan_levels.front();
  PlanRectangle envelope;
  if (!rectangular_envelope(level, &envelope)) return result;
  const double half = level.wall_thickness / 2.0;
  const double t = plan_plinth_thickness_;
  const double base = level.elevation;
  const double top = base + plan_plinth_height_;
  auto add = [&result, base, top](double x0, double x1, double y0, double y1) {
    if (!(x1 > x0) || !(y1 > y0) || !(top > base)) return;
    sketchcad::FacadeBox box;
    box.kind = sketchcad::FacadeBoxKind::kPlinth;
    box.x0 = x0;
    box.x1 = x1;
    box.y0 = base;
    box.y1 = top;
    box.z0 = -y1;
    box.z1 = -y0;
    result.push_back(box);
  };
  add(envelope.x0 - half - t, envelope.x1 + half + t,
      envelope.y0 - half - t, envelope.y0 - half);
  add(envelope.x0 - half - t, envelope.x1 + half + t, envelope.y1 + half,
      envelope.y1 + half + t);
  add(envelope.x0 - half - t, envelope.x0 - half, envelope.y0 - half - t,
      envelope.y1 + half + t);
  add(envelope.x1 + half, envelope.x1 + half + t, envelope.y0 - half - t,
      envelope.y1 + half + t);
  return result;
}

std::vector<sketchcad::FacadeBox> HouseController::plan_opening_boxes() const {
  std::vector<sketchcad::FacadeBox> result;
  constexpr double kFrame = 60.0;
  constexpr double kGlassThickness = 30.0;
  for (const sketchcad::HouseLevel& level : impl_->plan_levels) {
    PlanRectangle envelope;
    if (!rectangular_envelope(level, &envelope)) continue;
    const double half = level.wall_thickness / 2.0;
    for (int side = 0; side < 4; ++side) {
      const double side_length =
          (side == 0 || side == 2) ? (envelope.x1 - envelope.x0)
                                   : (envelope.y1 - envelope.y0);
      for (const sketchcad::FacadeOpening& opening :
           house_openings_[static_cast<size_t>(side)]) {
        if (!(opening.x >= 0.0) || !(opening.y >= 0.0) ||
            !(opening.width > 0.0) || !(opening.height > 0.0) ||
            opening.x + opening.width > side_length + 1e-6 ||
            opening.y + opening.height > level.height + 1e-6)
          continue;
        const double u0 = opening.x;
        const double u1 = opening.x + opening.width;
        const double z0 = level.elevation + opening.y;
        const double z1 = z0 + opening.height;
        auto add_plan = [&result, side, &envelope](sketchcad::FacadeBoxKind kind,
                                                   double du0, double du1,
                                                   double dn0, double dn1,
                                                   double dz0, double dz1) {
          if (!(du1 > du0) || !(dn1 > dn0) || !(dz1 > dz0)) return;
          double x0 = 0.0, x1 = 0.0, y0 = 0.0, y1 = 0.0;
          if (side == 0) {
            x0 = envelope.x0 + du0;
            x1 = envelope.x0 + du1;
            y0 = envelope.y0 + dn0;
            y1 = envelope.y0 + dn1;
          } else if (side == 2) {
            x0 = envelope.x1 - du1;
            x1 = envelope.x1 - du0;
            y0 = envelope.y1 + dn0;
            y1 = envelope.y1 + dn1;
          } else if (side == 1) {
            x0 = envelope.x1 + dn0;
            x1 = envelope.x1 + dn1;
            y0 = envelope.y0 + du0;
            y1 = envelope.y0 + du1;
          } else {
            x0 = envelope.x0 + dn0;
            x1 = envelope.x0 + dn1;
            y0 = envelope.y1 - du1;
            y1 = envelope.y1 - du0;
          }
          sketchcad::FacadeBox box;
          box.kind = kind;
          box.x0 = x0;
          box.x1 = x1;
          box.y0 = dz0;
          box.y1 = dz1;
          box.z0 = -y1;
          box.z1 = -y0;
          result.push_back(box);
        };
        add_plan(sketchcad::FacadeBoxKind::kWindowFrame, u0, u0 + kFrame,
                 -half, half, z0, z1);
        add_plan(sketchcad::FacadeBoxKind::kWindowFrame, u1 - kFrame, u1, -half,
                 half, z0, z1);
        add_plan(sketchcad::FacadeBoxKind::kWindowFrame, u0, u1, -half, half,
                 z1 - kFrame, z1);
        add_plan(sketchcad::FacadeBoxKind::kWindowFrame, u0, u1, -half, half,
                 z0, z0 + kFrame);
        const double outward = (side == 0 || side == 3) ? -1.0 : 1.0;
        auto add_outer = [&add_plan, outward, half](
                             double du0, double du1, double depth, double dz0,
                             double dz1) {
          double dn0 = outward * half;
          double dn1 = outward * (half + depth);
          if (dn1 < dn0) std::swap(dn0, dn1);
          add_plan(sketchcad::FacadeBoxKind::kWindowFrame, du0, du1, dn0, dn1,
                   dz0, dz1);
        };
        // Exterior casing around the opening.
        add_outer(u0 - 80.0, u0, 60.0, z0, z1 + 80.0);
        add_outer(u1, u1 + 80.0, 60.0, z0, z1 + 80.0);
        add_outer(u0 - 80.0, u1 + 80.0, 60.0, z1, z1 + 80.0);
        // Window sill or door threshold.
        if (opening.y > 1e-6)
          add_outer(u0 - 100.0, u1 + 100.0, 120.0, z0 - 80.0, z0);
        else
          add_outer(u0 - 80.0, u1 + 80.0, 180.0, z0 - 80.0, z0);
        if (opening.width > 2.0 * kFrame &&
            opening.height > 2.0 * kFrame) {
          const bool door = opening.y <= 1e-6;
          const bool glazed_door = door && opening.width >= 1600.0;
          const double iu0 = u0 + kFrame;
          const double iu1 = u1 - kFrame;
          const double iz0 = z0 + kFrame;
          const double iz1 = z1 - kFrame;
          add_plan(door && !glazed_door ? sketchcad::FacadeBoxKind::kDoor
                                        : sketchcad::FacadeBoxKind::kGlass,
                   iu0, iu1, -kGlassThickness / 2.0, kGlassThickness / 2.0,
                   iz0, iz1);
          if (!door || glazed_door) {
            const int panes = std::max(
                2, static_cast<int>(std::round(opening.width / 700.0)));
            for (int i = 1; i < panes; ++i) {
              const double mullion =
                  iu0 + (iu1 - iu0) * static_cast<double>(i) / panes;
              add_plan(sketchcad::FacadeBoxKind::kDoor, mullion - 20.0,
                       mullion + 20.0, -20.0, 20.0, iz0, iz1);
            }
            const double rail = iz0 + (iz1 - iz0) * 0.72;
            add_plan(sketchcad::FacadeBoxKind::kDoor, iu0, iu1, -20.0, 20.0,
                     rail - 20.0, rail + 20.0);
          }
        }
      }
    }
  }
  return result;
}

sketchcad::FacadeLayout HouseController::plan_render_layout() const {
  sketchcad::FacadeLayout layout;
  if (!impl_->plan_mode && !impl_->component_mode) {
    layout.error = "plan_empty";
    return layout;
  }
  if (impl_->plan_mode && impl_->plan_walls.empty()) {
    layout.error = "plan_empty";
    return layout;
  }
  if (!impl_->components.empty()) {
    if (impl_->plan_mode) {
      for (const sketchcad::PlanWall& wall : impl_->plan_walls) {
        if (std::fabs(wall.end.x - wall.start.x) > 1e-6 &&
            std::fabs(wall.end.y - wall.start.y) > 1e-6) {
          layout.error = "plan_render_requires_orthogonal_walls";
          return layout;
        }
      }
    }
    for (std::size_t i = 0; i < impl_->components.size(); ++i) {
      const sketchcad::FacadeBoxKind kind = impl_->component_kinds[i];
      const int index = layer_index(kind);
      const bool base_plan_element =
          kind == sketchcad::FacadeBoxKind::kWall ||
          kind == sketchcad::FacadeBoxKind::kRoof ||
          kind == sketchcad::FacadeBoxKind::kSlab ||
          kind == sketchcad::FacadeBoxKind::kWindowFrame ||
          kind == sketchcad::FacadeBoxKind::kGlass ||
          kind == sketchcad::FacadeBoxKind::kDoor ||
          kind == sketchcad::FacadeBoxKind::kPlinth ||
          kind == sketchcad::FacadeBoxKind::kGutter ||
          kind == sketchcad::FacadeBoxKind::kAccent;
      if (!impl_->component_mode && !base_plan_element &&
          (index < 0 || !facade_layer_visible_[static_cast<std::size_t>(index)]))
        continue;
      append_shape_triangles(impl_->components[i].shape, kind,
                             &layout.triangles);
    }
    if (!layout.triangles.empty()) return layout;
  }
  if (!impl_->plan_mode) {
    layout.error = "component_empty";
    return layout;
  }
  constexpr double kEpsilon = 1e-6;
  std::vector<std::optional<PlanRectangle>> level_envelopes(
      impl_->plan_levels.size());
  for (std::size_t i = 0; i < impl_->plan_levels.size(); ++i) {
    PlanRectangle envelope;
    if (rectangular_envelope(impl_->plan_levels[i], &envelope))
      level_envelopes[i] = envelope;
  }
  for (const sketchcad::PlanWall& wall : impl_->plan_walls) {
    const double dx = wall.end.x - wall.start.x;
    const double dy = wall.end.y - wall.start.y;
    const bool horizontal = std::fabs(dy) <= kEpsilon;
    const bool vertical = std::fabs(dx) <= kEpsilon;
    if (!horizontal && !vertical) {
      layout.boxes.clear();
      layout.error = "plan_render_requires_orthogonal_walls";
      return layout;
    }
    sketchcad::FacadeBox full;
    full.kind = sketchcad::FacadeBoxKind::kWall;
    full.y0 = wall.base_z;
    full.y1 = wall.top_z;
    if (horizontal) {
      const double yc = (wall.start.y + wall.end.y) / 2.0;
      full.x0 = std::min(wall.start.x, wall.end.x);
      full.x1 = std::max(wall.start.x, wall.end.x);
      full.z0 = -(yc + wall.thickness / 2.0);
      full.z1 = -(yc - wall.thickness / 2.0);
    } else {
      const double xc = (wall.start.x + wall.end.x) / 2.0;
      full.x0 = xc - wall.thickness / 2.0;
      full.x1 = xc + wall.thickness / 2.0;
      full.z0 = -std::max(wall.start.y, wall.end.y);
      full.z1 = -std::min(wall.start.y, wall.end.y);
    }

    const sketchcad::HouseLevel* opening_level = nullptr;
    PlanRectangle opening_envelope;
    for (std::size_t i = 0; i < impl_->plan_levels.size(); ++i) {
      const sketchcad::HouseLevel& level = impl_->plan_levels[i];
      if (std::fabs(wall.base_z - level.elevation) <= kEpsilon &&
          std::fabs(wall.top_z - (level.elevation + level.height)) <= kEpsilon &&
          level_envelopes[i]) {
        opening_level = &level;
        opening_envelope = *level_envelopes[i];
        break;
      }
    }
    int side = -1;
    if (opening_level) {
      if (horizontal) {
        if (std::fabs(wall.start.y - opening_envelope.y0) <= kEpsilon)
          side = 0;
        else if (std::fabs(wall.start.y - opening_envelope.y1) <= kEpsilon)
          side = 2;
      } else {
        if (std::fabs(wall.start.x - opening_envelope.x0) <= kEpsilon)
          side = 3;
        else if (std::fabs(wall.start.x - opening_envelope.x1) <= kEpsilon)
          side = 1;
      }
    }
    std::vector<sketchcad::FacadeOpening> openings;
    const double side_length =
        (side == 0 || side == 2)
            ? (opening_envelope.x1 - opening_envelope.x0)
            : (opening_envelope.y1 - opening_envelope.y0);
    if (side >= 0) {
      for (const sketchcad::FacadeOpening& opening :
           house_openings_[static_cast<size_t>(side)]) {
        if (!(opening.x >= 0.0) || !(opening.y >= 0.0) ||
            !(opening.width > 0.0) || !(opening.height > 0.0) ||
            opening.x + opening.width > side_length + kEpsilon ||
            opening.y + opening.height > opening_level->height + kEpsilon)
          continue;
        openings.push_back(opening);
      }
    }
    if (openings.empty()) {
      layout.boxes.push_back(full);
      continue;
    }

    std::vector<double> xs{0.0, side_length};
    std::vector<double> ys{0.0, opening_level->height};
    for (const sketchcad::FacadeOpening& opening : openings) {
      xs.push_back(opening.x);
      xs.push_back(opening.x + opening.width);
      ys.push_back(opening.y);
      ys.push_back(opening.y + opening.height);
    }
    const auto sort_unique = [](std::vector<double>& values) {
      std::sort(values.begin(), values.end());
      std::vector<double> unique;
      for (const double value : values) {
        if (unique.empty() || std::fabs(value - unique.back()) > 1e-6)
          unique.push_back(value);
      }
      values = std::move(unique);
    };
    sort_unique(xs);
    sort_unique(ys);
    for (std::size_t xi = 0; xi + 1 < xs.size(); ++xi) {
      const double a = xs[xi];
      const double b = xs[xi + 1];
      if (!(b > a)) continue;
      for (std::size_t yi = 0; yi + 1 < ys.size(); ++yi) {
        const double c = ys[yi];
        const double d = ys[yi + 1];
        if (!(d > c)) continue;
        const double mid_x = (a + b) / 2.0;
        const double mid_y = (c + d) / 2.0;
        bool in_opening = false;
        for (const sketchcad::FacadeOpening& opening : openings) {
          if (mid_x > opening.x && mid_x < opening.x + opening.width &&
              mid_y > opening.y && mid_y < opening.y + opening.height) {
            in_opening = true;
            break;
          }
        }
        if (in_opening) continue;
        sketchcad::FacadeBox box = full;
        if (horizontal) {
          if (side == 0) {
            box.x0 = opening_envelope.x0 + a;
            box.x1 = opening_envelope.x0 + b;
          } else {
            box.x0 = opening_envelope.x1 - b;
            box.x1 = opening_envelope.x1 - a;
          }
          box.y0 = wall.base_z + c;
          box.y1 = wall.base_z + d;
        } else {
          if (side == 1) {
            box.z0 = -(opening_envelope.y0 + b);
            box.z1 = -(opening_envelope.y0 + a);
          } else {
            box.z0 = -(opening_envelope.y1 - a);
            box.z1 = -(opening_envelope.y1 - b);
          }
          box.y0 = wall.base_z + c;
          box.y1 = wall.base_z + d;
        }
        if (box.x1 > box.x0 && box.y1 > box.y0 && box.z1 > box.z0)
          layout.boxes.push_back(box);
      }
    }
  }
  if (plan_facade_enabled_) {
    const sketchcad::FacadeLayout facade = plan_facade_layout();
    if (!facade.error.empty()) {
      layout.boxes.clear();
      layout.error = facade.error;
      return layout;
    }
    for (const sketchcad::FacadeBox& box : facade.boxes) {
      const int index = layer_index(box.kind);
      if (index < 0 || !facade_layer_visible_[static_cast<size_t>(index)])
        continue;
      layout.boxes.push_back(box);
    }
  }
  if (plan_slab_enabled_) {
    if (impl_->plan_levels.size() != 1) {
      layout.error = "plan_slab_requires_rectangular_plan";
      return layout;
    }
    PlanRectangle envelope;
    const sketchcad::HouseLevel& level = impl_->plan_levels.front();
    if (!rectangular_envelope(level, &envelope)) {
      layout.error = "plan_slab_requires_rectangular_plan";
      return layout;
    }
    const double half = level.wall_thickness / 2.0;
    sketchcad::FacadeBox slab;
    slab.kind = sketchcad::FacadeBoxKind::kSlab;
    slab.x0 = envelope.x0 - half;
    slab.x1 = envelope.x1 + half;
    slab.y0 = level.elevation - plan_slab_thickness_;
    slab.y1 = level.elevation;
    slab.z0 = -(envelope.y1 + half);
    slab.z1 = -(envelope.y0 - half);
    layout.boxes.push_back(slab);
  }
  if (plan_roof_enabled_ && plan_roof_type_ != QStringLiteral("gable")) {
    if (impl_->plan_levels.size() != 1) {
      layout.error = "plan_roof_requires_rectangular_plan";
      return layout;
    }
    PlanRectangle envelope;
    const sketchcad::HouseLevel& level = impl_->plan_levels.front();
    if (!plan_bounds_envelope(level, &envelope)) {
      layout.error = "plan_roof_requires_rectangular_plan";
      return layout;
    }
    envelope = plan_roof_rectangle(envelope);
    const double half = level.wall_thickness / 2.0;
    const double ex0 = envelope.x0 - half - plan_roof_overhang_;
    const double ex1 = envelope.x1 + half + plan_roof_overhang_;
    const double ey0 = envelope.y0 - half - plan_roof_overhang_;
    const double ey1 = envelope.y1 + half + plan_roof_overhang_;
    const double width = ex1 - ex0;
    const double depth = ey1 - ey0;
    const double eave = level.elevation + level.height;
    const double ridge = eave + plan_roof_height_;
    const double mid_x = (ex0 + ex1) / 2.0;
    const double mid_y = (ey0 + ey1) / 2.0;
    const std::array<double, 3> center{mid_x, mid_y,
                                       eave + plan_roof_height_ * 0.3};
    auto add_triangle = [&layout, &center](std::array<double, 3> a,
                                           std::array<double, 3> b,
                                           std::array<double, 3> c) {
      const std::array<double, 3> ab{b[0] - a[0], b[1] - a[1], b[2] - a[2]};
      const std::array<double, 3> ac{c[0] - a[0], c[1] - a[1], c[2] - a[2]};
      const std::array<double, 3> normal{
          ab[1] * ac[2] - ab[2] * ac[1],
          ab[2] * ac[0] - ab[0] * ac[2],
          ab[0] * ac[1] - ab[1] * ac[0]};
      const std::array<double, 3> centroid{(a[0] + b[0] + c[0]) / 3.0,
                                           (a[1] + b[1] + c[1]) / 3.0,
                                           (a[2] + b[2] + c[2]) / 3.0};
      const std::array<double, 3> outward{centroid[0] - center[0],
                                          centroid[1] - center[1],
                                          centroid[2] - center[2]};
      const double dot = normal[0] * outward[0] + normal[1] * outward[1] +
                         normal[2] * outward[2];
      if (dot < 0.0) std::swap(b, c);
      sketchcad::FacadeTriangle triangle;
      triangle.kind = sketchcad::FacadeBoxKind::kRoof;
      const std::array<std::array<double, 3>, 3> points{a, b, c};
      for (int i = 0; i < 3; ++i) {
        triangle.v[i][0] = points[i][0];
        triangle.v[i][1] = points[i][2];
        triangle.v[i][2] = -points[i][1];
      }
      layout.triangles.push_back(triangle);
    };
    auto add_quad = [&add_triangle](std::array<double, 3> a,
                                    std::array<double, 3> b,
                                    std::array<double, 3> c,
                                    std::array<double, 3> d) {
      add_triangle(a, b, c);
      add_triangle(a, c, d);
    };
    if (width >= depth) {
      const double ymid = (ey0 + ey1) / 2.0;
      const double x_left = ex0 + depth / 2.0;
      const double x_right = ex1 - depth / 2.0;
      if (x_right - x_left > 1e-6) {
        add_quad({ex0, ey0, eave}, {ex1, ey0, eave},
                 {x_right, ymid, ridge}, {x_left, ymid, ridge});
        add_quad({ex0, ey1, eave}, {ex1, ey1, eave},
                 {x_right, ymid, ridge}, {x_left, ymid, ridge});
        add_triangle({ex0, ey0, eave}, {ex0, ey1, eave},
                     {x_left, ymid, ridge});
        add_triangle({ex1, ey0, eave}, {ex1, ey1, eave},
                     {x_right, ymid, ridge});
      } else {
        add_triangle({ex0, ey0, eave}, {ex1, ey0, eave},
                     {mid_x, mid_y, ridge});
        add_triangle({ex0, ey1, eave}, {ex1, ey1, eave},
                     {mid_x, mid_y, ridge});
        add_triangle({ex0, ey0, eave}, {ex0, ey1, eave},
                     {mid_x, mid_y, ridge});
        add_triangle({ex1, ey0, eave}, {ex1, ey1, eave},
                     {mid_x, mid_y, ridge});
      }
    } else {
      const double y_left = ey0 + width / 2.0;
      const double y_right = ey1 - width / 2.0;
      if (y_right - y_left > 1e-6) {
        add_quad({ex0, ey0, eave}, {ex0, ey1, eave},
                 {mid_x, y_right, ridge}, {mid_x, y_left, ridge});
        add_quad({ex1, ey0, eave}, {ex1, ey1, eave},
                 {mid_x, y_right, ridge}, {mid_x, y_left, ridge});
        add_triangle({ex0, ey0, eave}, {ex1, ey0, eave},
                     {mid_x, y_left, ridge});
        add_triangle({ex0, ey1, eave}, {ex1, ey1, eave},
                     {mid_x, y_right, ridge});
      } else {
        add_triangle({ex0, ey0, eave}, {ex0, ey1, eave},
                     {mid_x, mid_y, ridge});
        add_triangle({ex1, ey0, eave}, {ex1, ey1, eave},
                     {mid_x, mid_y, ridge});
        add_triangle({ex0, ey0, eave}, {ex1, ey0, eave},
                     {mid_x, mid_y, ridge});
        add_triangle({ex0, ey1, eave}, {ex1, ey1, eave},
                     {mid_x, mid_y, ridge});
      }
    }
    auto add_roof_box = [&layout](double x0, double y0, double z0, double x1,
                                  double y1, double z1) {
      if (x1 <= x0 || y1 <= y0 || z1 <= z0) return;
      sketchcad::FacadeBox box;
      box.kind = sketchcad::FacadeBoxKind::kRoof;
      box.x0 = x0;
      box.x1 = x1;
      box.y0 = y0;
      box.y1 = y1;
      box.z0 = z0;
      box.z1 = z1;
      layout.boxes.push_back(box);
    };
    // Ridge cap along the actual ridge (or a small cap for a square plan).
    if (width >= depth) {
      const double ymid = (ey0 + ey1) / 2.0;
      const double x_left = ex0 + depth / 2.0;
      const double x_right = ex1 - depth / 2.0;
      if (x_right - x_left > 1e-6)
        add_roof_box(x_left, ridge - 50.0, -(ymid + 100.0), x_right,
                     ridge + 80.0, -(ymid - 100.0));
      else
        add_roof_box(mid_x - 100.0, ridge - 50.0, -(mid_y + 100.0),
                     mid_x + 100.0, ridge + 80.0, -(mid_y - 100.0));
    } else {
      const double y_left = ey0 + width / 2.0;
      const double y_right = ey1 - width / 2.0;
      if (y_right - y_left > 1e-6)
        add_roof_box(mid_x - 100.0, ridge - 50.0, -y_right, mid_x + 100.0,
                     ridge + 80.0, -y_left);
      else
        add_roof_box(mid_x - 100.0, ridge - 50.0, -(mid_y + 100.0),
                     mid_x + 100.0, ridge + 80.0, -(mid_y - 100.0));
    }
  }
  if (plan_roof_enabled_ && plan_roof_type_ == QStringLiteral("gable")) {
    if (impl_->plan_levels.size() != 1) {
      layout.error = "plan_roof_requires_rectangular_plan";
      return layout;
    }
    PlanRectangle envelope;
    const sketchcad::HouseLevel& level = impl_->plan_levels.front();
    if (!plan_bounds_envelope(level, &envelope)) {
      layout.error = "plan_roof_requires_rectangular_plan";
      return layout;
    }
    const double half = level.wall_thickness / 2.0;
    const double ex0 = envelope.x0 - half - plan_roof_overhang_;
    const double ex1 = envelope.x1 + half + plan_roof_overhang_;
    const double ey0 = envelope.y0 - half - plan_roof_overhang_;
    const double ey1 = envelope.y1 + half + plan_roof_overhang_;
    const double width = ex1 - ex0;
    const double depth = ey1 - ey0;
    const double eave = level.elevation + level.height;
    const double ridge = eave + plan_roof_height_;
    const double mid_x = (ex0 + ex1) / 2.0;
    const double mid_y = (ey0 + ey1) / 2.0;
    const std::array<double, 3> center{mid_x, mid_y, eave + plan_roof_height_ * 0.3};
    auto add_triangle = [&layout, &center](sketchcad::FacadeBoxKind kind,
                                           std::array<double, 3> a,
                                           std::array<double, 3> b,
                                           std::array<double, 3> c) {
      const std::array<double, 3> ab{b[0] - a[0], b[1] - a[1], b[2] - a[2]};
      const std::array<double, 3> ac{c[0] - a[0], c[1] - a[1], c[2] - a[2]};
      const std::array<double, 3> normal{
          ab[1] * ac[2] - ab[2] * ac[1],
          ab[2] * ac[0] - ab[0] * ac[2],
          ab[0] * ac[1] - ab[1] * ac[0]};
      const std::array<double, 3> centroid{(a[0] + b[0] + c[0]) / 3.0,
                                           (a[1] + b[1] + c[1]) / 3.0,
                                           (a[2] + b[2] + c[2]) / 3.0};
      const std::array<double, 3> outward{centroid[0] - center[0],
                                          centroid[1] - center[1],
                                          centroid[2] - center[2]};
      if (normal[0] * outward[0] + normal[1] * outward[1] +
              normal[2] * outward[2] < 0.0)
        std::swap(b, c);
      sketchcad::FacadeTriangle triangle;
      triangle.kind = kind;
      const std::array<std::array<double, 3>, 3> points{a, b, c};
      for (int i = 0; i < 3; ++i) {
        triangle.v[i][0] = points[i][0];
        triangle.v[i][1] = points[i][2];
        triangle.v[i][2] = -points[i][1];
      }
      layout.triangles.push_back(triangle);
    };
    auto add_quad = [&add_triangle](sketchcad::FacadeBoxKind kind,
                                    std::array<double, 3> a,
                                    std::array<double, 3> b,
                                    std::array<double, 3> c,
                                    std::array<double, 3> d) {
      add_triangle(kind, a, b, c);
      add_triangle(kind, a, c, d);
    };
    if (width >= depth) {
      add_quad(sketchcad::FacadeBoxKind::kRoof, {ex0, ey0, eave},
               {ex1, ey0, eave}, {ex1, mid_y, ridge}, {ex0, mid_y, ridge});
      add_quad(sketchcad::FacadeBoxKind::kRoof, {ex0, ey1, eave},
               {ex1, ey1, eave}, {ex1, mid_y, ridge}, {ex0, mid_y, ridge});
      add_triangle(sketchcad::FacadeBoxKind::kWall, {envelope.x0 - half, envelope.y0 - half, eave},
                   {envelope.x0 - half, envelope.y1 + half, eave},
                   {envelope.x0 - half, (envelope.y0 + envelope.y1) / 2.0, ridge});
      add_triangle(sketchcad::FacadeBoxKind::kWall, {envelope.x1 + half, envelope.y0 - half, eave},
                   {envelope.x1 + half, envelope.y1 + half, eave},
                   {envelope.x1 + half, (envelope.y0 + envelope.y1) / 2.0, ridge});
    } else {
      add_quad(sketchcad::FacadeBoxKind::kRoof, {ex0, ey0, eave},
               {ex0, ey1, eave}, {mid_x, ey1, ridge}, {mid_x, ey0, ridge});
      add_quad(sketchcad::FacadeBoxKind::kRoof, {ex1, ey0, eave},
               {ex1, ey1, eave}, {mid_x, ey1, ridge}, {mid_x, ey0, ridge});
      add_triangle(sketchcad::FacadeBoxKind::kWall, {envelope.x0 - half, envelope.y0 - half, eave},
                   {envelope.x1 + half, envelope.y0 - half, eave},
                   {(envelope.x0 + envelope.x1) / 2.0, envelope.y0 - half, ridge});
      add_triangle(sketchcad::FacadeBoxKind::kWall, {envelope.x0 - half, envelope.y1 + half, eave},
                   {envelope.x1 + half, envelope.y1 + half, eave},
                   {(envelope.x0 + envelope.x1) / 2.0, envelope.y1 + half, ridge});
    }
    auto add_roof_box = [&layout](double x0, double y0, double z0, double x1,
                                  double y1, double z1) {
      if (x1 <= x0 || y1 <= y0 || z1 <= z0) return;
      sketchcad::FacadeBox box;
      box.kind = sketchcad::FacadeBoxKind::kRoof;
      box.x0 = x0;
      box.x1 = x1;
      box.y0 = y0;
      box.y1 = y1;
      box.z0 = z0;
      box.z1 = z1;
      layout.boxes.push_back(box);
    };
    if (width >= depth) {
      add_roof_box(ex0, ridge - 50.0, -(mid_y + 100.0), ex1, ridge + 80.0,
                   -(mid_y - 100.0));
    } else {
      add_roof_box(mid_x - 100.0, ridge - 50.0, -ey1, mid_x + 100.0,
                   ridge + 80.0, -ey0);
    }
  }
  for (const sketchcad::FacadeBox& box : plan_roof_fascia_boxes())
    layout.boxes.push_back(box);
  if (plan_chimney_enabled_) {
    if (!plan_roof_enabled_ || impl_->plan_levels.size() != 1) {
      layout.error = "plan_chimney_requires_roof";
      return layout;
    }
    PlanRectangle chimney_envelope;
    const sketchcad::HouseLevel& level = impl_->plan_levels.front();
    if (!rectangular_envelope(level, &chimney_envelope)) {
      layout.error = "plan_chimney_requires_roof";
      return layout;
    }
    const double x0 = plan_chimney_x_ - plan_chimney_width_ / 2.0;
    const double x1 = plan_chimney_x_ + plan_chimney_width_ / 2.0;
    const double y0 = plan_chimney_y_ - plan_chimney_depth_ / 2.0;
    const double y1 = plan_chimney_y_ + plan_chimney_depth_ / 2.0;
    if (x0 < chimney_envelope.x0 || x1 > chimney_envelope.x1 ||
        y0 < chimney_envelope.y0 || y1 > chimney_envelope.y1) {
      layout.error = "plan_chimney_invalid";
      return layout;
    }
    const double eave = level.elevation + level.height;
    const double top = eave + plan_roof_height_ + plan_chimney_height_;
    auto add_chimney_box = [&layout](double xa, double ya, double za,
                                     double xb, double yb, double zb) {
      sketchcad::FacadeBox box;
      box.kind = sketchcad::FacadeBoxKind::kRoof;
      box.x0 = xa;
      box.x1 = xb;
      box.y0 = ya;
      box.y1 = yb;
      box.z0 = za;
      box.z1 = zb;
      layout.boxes.push_back(box);
    };
    add_chimney_box(x0, eave, -(y1), x1, top, -(y0));
    add_chimney_box(x0 - 40.0, top, -(y1 + 40.0), x1 + 40.0, top + 80.0,
                    -(y0 - 40.0));
  }
  if (plan_terrace_enabled_) {
    if (impl_->plan_levels.size() != 1) {
      layout.error = "ai_terrace_requires_floor";
      return layout;
    }
    PlanRectangle terrace_envelope;
    const sketchcad::HouseLevel& level = impl_->plan_levels.front();
    if (!rectangular_envelope(level, &terrace_envelope)) {
      layout.error = "ai_terrace_requires_floor";
      return layout;
    }
    const QString side = plan_terrace_side_;
    if (side != QStringLiteral("front") && side != QStringLiteral("right") &&
        side != QStringLiteral("back") && side != QStringLiteral("left")) {
      layout.error = "plan_terrace_invalid";
      return layout;
    }
    const double side_length =
        (side == QStringLiteral("front") || side == QStringLiteral("back"))
            ? (terrace_envelope.x1 - terrace_envelope.x0)
            : (terrace_envelope.y1 - terrace_envelope.y0);
    if (!(plan_terrace_width_ > 0.0) || !(plan_terrace_depth_ > 0.0) ||
        !(plan_terrace_height_ > 200.0) || plan_terrace_offset_ < 0.0 ||
        plan_terrace_offset_ + plan_terrace_width_ > side_length + 1e-6 ||
        plan_terrace_columns_ < 2 || plan_terrace_columns_ > 4) {
      layout.error = "plan_terrace_invalid";
      return layout;
    }
    if (plan_terrace_under_roof_ &&
        (!plan_roof_enabled_ || impl_->plan_levels.size() != 1 ||
         plan_roof_type_ != QStringLiteral("hip"))) {
      layout.error = "plan_terrace_under_roof_requires_hip";
      return layout;
    }
  }
  if (plan_accent_side_ != QStringLiteral("none")) {
    if (impl_->plan_levels.size() != 1) {
      layout.error = "plan_accent_requires_floor";
      return layout;
    }
    PlanRectangle accent_envelope;
    if (!rectangular_envelope(impl_->plan_levels.front(), &accent_envelope)) {
      layout.error = "plan_accent_requires_floor";
      return layout;
    }
    for (const sketchcad::FacadeBox& box : plan_accent_boxes())
      layout.boxes.push_back(box);
  }
  for (const sketchcad::FacadeBox& box : plan_terrace_detail_boxes())
    layout.boxes.push_back(box);
  if (plan_gutter_enabled_) {
    if (!plan_roof_enabled_ || impl_->plan_levels.size() != 1) {
      layout.error = "plan_gutter_requires_roof";
      return layout;
    }
    PlanRectangle gutter_envelope;
    if (!plan_bounds_envelope(impl_->plan_levels.front(), &gutter_envelope)) {
      layout.error = "plan_gutter_requires_roof";
      return layout;
    }
    for (const sketchcad::FacadeBox& box : plan_gutter_boxes())
      layout.boxes.push_back(box);
  }
  if (plan_plinth_enabled_) {
    if (impl_->plan_levels.size() != 1) {
      layout.error = "plan_plinth_requires_floor";
      return layout;
    }
    PlanRectangle plinth_envelope;
    if (!rectangular_envelope(impl_->plan_levels.front(), &plinth_envelope)) {
      layout.error = "plan_plinth_requires_floor";
      return layout;
    }
    for (const sketchcad::FacadeBox& box : plan_plinth_boxes())
      layout.boxes.push_back(box);
  }
  for (const sketchcad::FacadeBox& box : plan_opening_boxes())
    layout.boxes.push_back(box);
  return layout;
}

void HouseController::attach_view(QObject* view) {
  if (impl_->view) disconnect(impl_->view, nullptr, this, nullptr);
  impl_->view = qobject_cast<CadView*>(view);
  if (impl_->view) {
    connect(impl_->view, &CadView::changed, this,
            &HouseController::sync_camera_state);
    if (!view_preset_.isEmpty()) impl_->view->set_standard_view(view_preset_);
    sync_camera_state();
  }
  publish();
}

void HouseController::sync_camera_state() {
  if (!impl_ || !impl_->view) return;
  const CadCameraState camera = impl_->view->camera_state();
  if (!camera.valid) return;
  const bool was_ready = impl_->last_camera_state.valid;
  impl_->last_camera_state = camera;
  if (!was_ready) emit changed();
}

bool HouseController::render_camera_ready() const {
  return impl_ && impl_->last_camera_state.valid;
}

void HouseController::publish(bool fit_all) {
  if (!impl_->view) return;
  if (!impl_->geometry_ready) {
    impl_->view->show_colored_shape(TopoDS_Shape(), {});
    return;
  }
  BRep_Builder builder;
  TopoDS_Compound visible;
  builder.MakeCompound(visible);
  std::vector<CadColoredShape> visible_components;
  bool has_visible = false;
  for (size_t i = 0; i < impl_->components.size(); ++i) {
    const int index = layer_index(impl_->component_kinds[i]);
    const bool base_plan_element =
        impl_->plan_mode &&
        (impl_->component_kinds[i] == sketchcad::FacadeBoxKind::kWall ||
         impl_->component_kinds[i] == sketchcad::FacadeBoxKind::kRoof ||
         impl_->component_kinds[i] == sketchcad::FacadeBoxKind::kSlab ||
         impl_->component_kinds[i] == sketchcad::FacadeBoxKind::kWindowFrame ||
         impl_->component_kinds[i] == sketchcad::FacadeBoxKind::kGlass ||
         impl_->component_kinds[i] == sketchcad::FacadeBoxKind::kDoor ||
         impl_->component_kinds[i] == sketchcad::FacadeBoxKind::kPlinth ||
         impl_->component_kinds[i] == sketchcad::FacadeBoxKind::kGutter ||
         impl_->component_kinds[i] == sketchcad::FacadeBoxKind::kAccent);
    if (!base_plan_element &&
        (index < 0 || !facade_layer_visible_[static_cast<size_t>(index)]))
      continue;
    visible_components.push_back(impl_->components[i]);
    builder.Add(visible, impl_->components[i].shape);
    has_visible = true;
  }
  if (!has_visible) {
    impl_->view->show_colored_shape(TopoDS_Shape(), {});
    return;
  }
  impl_->view->show_colored_shape(visible, std::move(visible_components));
  if (fit_all) impl_->view->fit_all();
}

void HouseController::plan_ai(const QString& goal, const QString& image_path) {
  if (ai_running_) return;
  QString key = ai_settings_ ? ai_settings_->api_key() : QString();
  if (key.isEmpty() && ai_settings_) key = load_ai_key();
  if (key.isEmpty()) {
    ai_error_ = QStringLiteral(
        "AI key is not configured. Open settings to enter the key.");
    ai_status_ = QStringLiteral("Ключ не настроен");
    ai_text_.clear();
    emit changed();
    return;
  }
  const QString base_url =
      ai_settings_ && !ai_settings_->base_url().isEmpty()
          ? ai_settings_->base_url()
          : default_ai_base_url();
  const QString model = ai_settings_ && !ai_settings_->model().isEmpty()
                            ? ai_settings_->model()
                            : default_ai_model();
  ai_generation_++;
  ai_running_ = true;
  ai_error_.clear();
  ai_text_.clear();
  ai_backup_.reset();
  AiBackup backup;
  backup.plan_mode = impl_->plan_mode && !impl_->plan_levels.empty();
  if (backup.plan_mode) {
    const auto project = house_project();
    if (project) {
      backup.project = *project;
    } else {
      backup.plan_mode = false;
    }
  }
  backup.facade = params_;
  backup.shape = shape_;
  backup.house_width = house_width_;
  backup.house_depth = house_depth_;
  backup.openings = house_openings_;
  backup.active_wall = active_wall_;
  ai_backup_ = std::move(backup);
  ai_status_ = QStringLiteral("Анализирую фото…");
  emit changed();
  const QString reasoning =
      ai_settings_ ? ai_settings_->reasoning_effort()
                   : qEnvironmentVariable("AI_REASONING_EFFORT", "high");
  const int max_rounds = ai_settings_ ? ai_settings_->house_rounds() : 3;
  const int judge_samples = ai_settings_ ? ai_settings_->judge_samples() : 1;
  QMetaObject::invokeMethod(
      ai_worker_, "run", Qt::QueuedConnection, Q_ARG(QString, goal),
      Q_ARG(QString, image_path), Q_ARG(quint64, ai_generation_),
      Q_ARG(QString, base_url), Q_ARG(QString, model), Q_ARG(QString, key),
      Q_ARG(QString, reasoning), Q_ARG(int, max_rounds),
      Q_ARG(int, judge_samples));
}

void HouseController::cancel_ai() {
  if (!ai_running_) return;
  ai_generation_++;
  ai_running_ = false;
  restore_ai_backup();
  ai_backup_.reset();
  ai_status_ = QStringLiteral("AI отменён");
  emit changed();
}

void HouseController::ai_finished(quint64 generation, bool ok,
                                  const QString& error,
                                  const QString& arguments_json,
                                  const QString& declaration,
                                  const QString& text) {
  if (generation != ai_generation_) return;
  ai_running_ = false;
  ai_text_ = text;
  if (!ok) {
    restore_ai_backup();
    ai_backup_.reset();
    ai_error_ = error;
    ai_status_ = QStringLiteral("AI не смог предложить параметры");
    emit changed();
    return;
  }
  const bool applied =
      !declaration.trimmed().isEmpty()
          ? apply_ai_declaration(declaration, text)
          : apply_ai_plan(arguments_json, text);
  if (!applied) {
    restore_ai_backup();
    ai_backup_.reset();
    if (ai_error_.isEmpty())
      ai_error_ = QStringLiteral("ai_apply_failed");
    emit changed();
    return;
  }
  ai_backup_.reset();
}

void HouseController::restore_ai_backup() {
  if (!ai_backup_) return;
  if (ai_backup_->plan_mode) {
    set_house_project(ai_backup_->project, false);
    if (plan_loader_ && impl_->plan_mode && !impl_->plan_levels.empty()) {
      impl_->suppress_plan_refresh = true;
      plan_loader_(impl_->plan_levels[static_cast<std::size_t>(
                       impl_->active_plan_level)]
                       .plan);
      impl_->suppress_plan_refresh = false;
    }
    return;
  }
  if (impl_->plan_mode) clear_plan();
  apply_state(ai_backup_->facade, ai_backup_->shape,
              ai_backup_->house_width, ai_backup_->house_depth,
              ai_backup_->openings, ai_backup_->active_wall);
}

namespace {

void append_ai_plinth_object(std::vector<sketchcad::HouseLevel>& levels,
                              bool enabled, double height) {
  if (!enabled || levels.size() != 1 || !(height > 0.0)) return;
  sketchcad::HouseLevel& level = levels.front();
  PlanRectangle envelope;
  if (!rectangular_envelope(level, &envelope)) return;
  for (const sketchcad::HousePlanObject& object : level.objects) {
    if (object.type_id == "plinth") return;
  }
  sketchcad::HousePlanObject plinth;
  plinth.type_id = "plinth";
  plinth.wall = -1;
  plinth.x = (envelope.x0 + envelope.x1) / 2.0;
  plinth.y = (envelope.y0 + envelope.y1) / 2.0;
  plinth.width = envelope.x1 - envelope.x0 + level.wall_thickness;
  plinth.depth = envelope.y1 - envelope.y0 + level.wall_thickness;
  plinth.height = height;
  plinth.sill = -height;
  plinth.label = "Цоколь";
  level.objects.push_back(plinth);
}

void append_ai_gutter_objects(std::vector<sketchcad::HouseLevel>& levels,
                              bool enabled, double roof_overhang) {
  if (!enabled || levels.size() != 1 || roof_overhang < 0.0) return;
  sketchcad::HouseLevel& level = levels.front();
  PlanRectangle envelope;
  if (!rectangular_envelope(level, &envelope)) return;
  for (const sketchcad::HousePlanObject& object : level.objects) {
    if (object.type_id == "gutter") return;
  }
  const double thickness = level.wall_thickness;
  const double ex0 = envelope.x0 - thickness / 2.0 - roof_overhang;
  const double ex1 = envelope.x1 + thickness / 2.0 + roof_overhang;
  const double ey0 = envelope.y0 - thickness / 2.0 - roof_overhang;
  const double ey1 = envelope.y1 + thickness / 2.0 + roof_overhang;
  const double cx = (ex0 + ex1) / 2.0;
  const double cy = (ey0 + ey1) / 2.0;
  const double eave = level.elevation + level.height;
  auto add = [&level](const char* type, double x, double y, double width,
                      double depth, double height, double sill,
                      const char* label) {
    sketchcad::HousePlanObject object;
    object.type_id = type;
    object.wall = -1;
    object.x = x;
    object.y = y;
    object.width = width;
    object.depth = depth;
    object.height = height;
    object.sill = sill;
    object.label = label;
    level.objects.push_back(object);
  };
  add("gutter", cx, ey0 + 70.0, ex1 - ex0, 140.0, 100.0, eave,
      "Жёлоб фронт");
  add("gutter", cx, ey1 - 70.0, ex1 - ex0, 140.0, 100.0, eave,
      "Жёлоб тыл");
  add("gutter", ex0 + 70.0, cy, 140.0, ey1 - ey0, 100.0, eave,
      "Жёлоб слева");
  add("gutter", ex1 - 70.0, cy, 140.0, ey1 - ey0, 100.0, eave,
      "Жёлоб справа");
  for (const double x : {ex0 + 300.0, ex1 - 300.0}) {
    for (const double y : {ey0 + 300.0, ey1 - 300.0}) {
      add("downspout", x, y, 90.0, 90.0, eave, 0.0, "Труба");
      add("gutter_funnel", x, y, 300.0, 300.0, 200.0, eave - 200.0,
          "Воронка");
      add("downspout_elbow", x, y, 300.0, 300.0, 300.0, 0.0, "Отвод");
    }
  }
}

bool append_ai_explicit_objects(
    std::vector<sketchcad::HouseLevel>& levels,
    const std::vector<sketchcad::HousePlanObject>& objects) {
  if (objects.empty()) return true;
  if (levels.empty()) return false;
  for (const sketchcad::HousePlanObject& object : objects) {
    if (!sketchcad::valid_house_plan_object(object)) return false;
  }
  for (const sketchcad::HousePlanObject& object : objects)
    levels.front().objects.push_back(object);
  return true;
}

void append_ai_roof_object(std::vector<sketchcad::HouseLevel>& levels,
                           bool enabled, const std::string& roof_type,
                           double rise, double overhang) {
  if (!enabled || roof_type != "hip" || levels.size() != 1 || !(rise > 0.0) ||
      overhang < 0.0)
    return;
  sketchcad::HouseLevel& level = levels.front();
  PlanRectangle envelope;
  if (!rectangular_envelope(level, &envelope)) return;
  for (const sketchcad::HousePlanObject& object : level.objects) {
    if (object.type_id == "roof") return;
  }
  sketchcad::HousePlanObject roof;
  roof.type_id = "roof";
  roof.wall = -1;
  roof.x = (envelope.x0 + envelope.x1) / 2.0;
  roof.y = (envelope.y0 + envelope.y1) / 2.0;
  roof.width = envelope.x1 - envelope.x0 + level.wall_thickness + 2.0 * overhang;
  roof.depth = envelope.y1 - envelope.y0 + level.wall_thickness + 2.0 * overhang;
  roof.height = rise;
  roof.sill = level.elevation + level.height;
  roof.label = "Кровля";
  level.objects.push_back(roof);
}

}  // namespace

bool HouseController::apply_ai_declaration(const QString& declaration,
                                           const QString& text) {
  ai_text_ = text;
  const auto compiled =
      sketchcad::compile_house_declaration(declaration.toStdString());
  if (!compiled.ok) {
    ai_error_ = QString::fromStdString("ai_invalid_house_declaration: " +
                                       compiled.error);
    ai_status_ = QStringLiteral("AI вернул некорректную декларацию дома");
    emit changed();
    return false;
  }
  const std::string locked = locked_shell_error(
      impl_->component_root ? &*impl_->component_root : nullptr,
      compiled.house.component_root ? &*compiled.house.component_root : nullptr);
  if (!locked.empty()) {
    ai_error_ = QString::fromStdString(locked);
    ai_status_ = QStringLiteral("Подтверждённый контур изменён");
    emit changed();
    return false;
  }
  ai_error_.clear();
  set_house_project(compiled.house, false);
  if (!error_.isEmpty()) {
    ai_error_ = error_;
    ai_status_ = QStringLiteral("Не удалось применить декларацию дома");
    emit changed();
    return false;
  }
  if (plan_loader_ && !compiled.house.levels.empty()) {
    impl_->suppress_plan_refresh = true;
    plan_loader_(compiled.house.levels.front().plan);
    impl_->suppress_plan_refresh = false;
  }
  ai_status_ = QStringLiteral("Дом из декларации применён");
  emit ai_applied();
  emit changed();
  return true;
}

bool HouseController::apply_ai_plan(const QString& arguments_json,
                                    const QString& text) {
  ai_text_ = text;
  const sketchcad::HousePlanParse parsed =
      sketchcad::parse_house_plan(arguments_json.toStdString());
  if (!parsed.ok) {
    ai_error_ = QString::fromStdString(parsed.error);
    ai_status_ = QStringLiteral("AI вернул некорректные параметры");
    emit changed();
    return false;
  }
  ai_error_.clear();
  sketchcad::FacadeParams next = parsed.params;
  next.metal_profile = batten_type_ == QStringLiteral("nfs");
  if (parsed.has_roof_height &&
      (!std::isfinite(parsed.roof_height) || !(parsed.roof_height > 0.0))) {
    ai_error_ = QStringLiteral("ai_roof_invalid");
    ai_status_ = QStringLiteral("AI вернул некорректную высоту крыши");
    emit changed();
    return false;
  }
  if (parsed.has_roof_overhang &&
      (!std::isfinite(parsed.roof_overhang) || parsed.roof_overhang < 0.0)) {
    ai_error_ = QStringLiteral("ai_roof_invalid");
    ai_status_ = QStringLiteral("AI вернул некорректный свес крыши");
    emit changed();
    return false;
  }
  if (parsed.chimney) {
    const sketchcad::HouseChimneySpec& chimney = *parsed.chimney;
    if (!std::isfinite(chimney.x) || !std::isfinite(chimney.y) ||
        !std::isfinite(chimney.width) || !std::isfinite(chimney.depth) ||
        !std::isfinite(chimney.height) || !(chimney.width > 0.0) ||
        !(chimney.depth > 0.0) || !(chimney.height > 0.0)) {
      ai_error_ = QStringLiteral("ai_chimney_invalid");
      ai_status_ = QStringLiteral("AI вернул некорректную трубу");
      emit changed();
      return false;
    }
  }
  if (parsed.terrace) {
    const sketchcad::HouseTerraceSpec& terrace = *parsed.terrace;
    if ((terrace.side != "front" && terrace.side != "right" &&
         terrace.side != "back" && terrace.side != "left") ||
        !std::isfinite(terrace.offset) || !std::isfinite(terrace.width) ||
        !std::isfinite(terrace.depth) || !std::isfinite(terrace.height) ||
        terrace.offset < 0.0 || !(terrace.width > 0.0) ||
        !(terrace.depth > 0.0) || !(terrace.height > 0.0) ||
        terrace.columns < 2 || terrace.columns > 4 || terrace.steps < 0 ||
        terrace.steps > 3) {
      ai_error_ = QStringLiteral("ai_terrace_invalid");
      ai_status_ = QStringLiteral("AI вернул некорректную террасу");
      emit changed();
      return false;
    }
  }
  if ((parsed.has_wall_color &&
       !sketchcad::is_valid_hex_color(parsed.wall_color)) ||
      (parsed.has_roof_color &&
       !sketchcad::is_valid_hex_color(parsed.roof_color)) ||
      (parsed.has_panel_color &&
       !sketchcad::is_valid_hex_color(parsed.panel_color)) ||
      (parsed.has_trim_color &&
       !sketchcad::is_valid_hex_color(parsed.trim_color))) {
    ai_error_ = QStringLiteral("ai_color_invalid");
    ai_status_ = QStringLiteral("AI вернул некорректный цвет отделки");
    emit changed();
    return false;
  }
  if (parsed.has_wall_finish &&
      parsed.wall_finish != "panels" && parsed.wall_finish != "plaster" &&
      parsed.wall_finish != "brick" && parsed.wall_finish != "stone" &&
      parsed.wall_finish != "wood" && parsed.wall_finish != "siding") {
    ai_error_ = QStringLiteral("ai_finish_invalid");
    ai_status_ = QStringLiteral("AI вернул некорректную отделку стен");
    emit changed();
    return false;
  }
  if (parsed.has_assumptions) {
    if (parsed.assumptions.size() > 16) {
      ai_error_ = QStringLiteral("ai_assumptions_invalid");
      ai_status_ = QStringLiteral("AI вернул слишком много допущений");
      emit changed();
      return false;
    }
    for (const std::string& assumption : parsed.assumptions) {
      if (assumption.size() > 500) {
        ai_error_ = QStringLiteral("ai_assumptions_invalid");
        ai_status_ = QStringLiteral("AI вернул слишком длинное допущение");
        emit changed();
        return false;
      }
    }
  }
  if (parsed.has_roof_type && parsed.roof_type != "hip" &&
      parsed.roof_type != "gable") {
    ai_error_ = QStringLiteral("ai_roof_type_invalid");
    ai_status_ = QStringLiteral("AI вернул неизвестную форму крыши");
    emit changed();
    return false;
  }
  if (parsed.plinth) {
    const sketchcad::HousePlinthSpec& plinth = *parsed.plinth;
    if (!std::isfinite(plinth.height) || !std::isfinite(plinth.thickness) ||
        !(plinth.height > 0.0) || !(plinth.thickness > 0.0) ||
        !sketchcad::is_valid_hex_color(plinth.color)) {
      ai_error_ = QStringLiteral("ai_plinth_invalid");
      ai_status_ = QStringLiteral("AI вернул некорректный цоколь");
      emit changed();
      return false;
    }
  }
  if (parsed.accent) {
    const sketchcad::HouseAccentSpec& accent = *parsed.accent;
    if ((accent.side != "front" && accent.side != "right" &&
         accent.side != "back" && accent.side != "left") ||
        (accent.finish != "panels" && accent.finish != "plaster" &&
         accent.finish != "brick" && accent.finish != "stone" &&
         accent.finish != "wood" && accent.finish != "siding") ||
        !sketchcad::is_valid_hex_color(accent.color)) {
      ai_error_ = QStringLiteral("ai_accent_invalid");
      ai_status_ = QStringLiteral("AI вернул некорректный акцент стены");
      emit changed();
      return false;
    }
  }
  if (parsed.has_gutter && parsed.gutter &&
      (!parsed.has_roof_height || !parsed.has_roof_overhang)) {
    ai_error_ = QStringLiteral("ai_gutter_requires_roof");
    ai_status_ = QStringLiteral("Водостоки пока только для дома с крышей");
    emit changed();
    return false;
  }

  const bool house_requested = parsed.house_depth != 0.0 ||
                               parsed.floor_count != 0 ||
                               !parsed.floors.empty();
  if (!parsed.floors.empty()) {
    if (parsed.floors.size() > 10 || !(next.wall_thickness > 0.0)) {
      ai_error_ = QStringLiteral("ai_house_invalid_dimensions");
      ai_status_ = QStringLiteral("AI вернул некорректные габариты дома");
      emit changed();
      return false;
    }
    const double thickness = next.wall_thickness;
    const bool single_floor = parsed.floors.size() == 1;
    std::array<std::vector<sketchcad::FacadeOpening>, 4> ai_openings =
        parsed.house_openings;
    std::vector<sketchcad::HouseLevel> levels;
    levels.reserve(parsed.floors.size());
    double elevation = 0.0;
    double first_width = 0.0;
    double first_depth = 0.0;
    sketchcad::FacadeLayout first_layout;
    bool first_rectangular = false;
    bool any_non_rectangular = false;
    for (std::size_t i = 0; i < parsed.floors.size(); ++i) {
      const sketchcad::HouseFloorSpec& floor = parsed.floors[i];
      if (!(floor.height > 0.0) || !std::isfinite(floor.height)) {
        ai_error_ = QStringLiteral("ai_house_invalid_dimensions");
        ai_status_ = QStringLiteral("AI вернул некорректные габариты дома");
        emit changed();
        return false;
      }
      sketchcad::Sketch plan;
      double outer_width = floor.width;
      double outer_depth = floor.depth;
      bool rectangular = true;
      if (floor.walls.empty()) {
        if (!(floor.width > thickness) || !(floor.depth > thickness) ||
            !std::isfinite(floor.width) || !std::isfinite(floor.depth)) {
          ai_error_ = QStringLiteral("ai_house_invalid_dimensions");
          ai_status_ = QStringLiteral("AI вернул некорректные габариты дома");
          emit changed();
          return false;
        }
        plan = rectangle_plan(floor.width - thickness,
                              floor.depth - thickness);
      } else {
        plan = plan_from_wall_specs(floor.walls);
        if (plan.snapshot().entities.empty()) {
          ai_error_ = QStringLiteral("ai_house_walls_invalid");
          ai_status_ = QStringLiteral("AI вернул некорректные стены плана");
          emit changed();
          return false;
        }
        sketchcad::HouseLevel probe;
        probe.height = floor.height;
        probe.wall_thickness = thickness;
        probe.plan = plan;
        const sketchcad::HouseWalls walls =
            sketchcad::build_level_walls(probe);
        if (!walls.ok()) {
          ai_error_ = QStringLiteral("ai_house_walls_invalid");
          ai_status_ = QStringLiteral("AI вернул некорректные стены плана");
          emit changed();
          return false;
        }
        PlanRectangle envelope;
        rectangular = rectangular_envelope(probe, &envelope);
        if (rectangular) {
          outer_width = (envelope.x1 - envelope.x0) + thickness;
          outer_depth = (envelope.y1 - envelope.y0) + thickness;
        } else {
          const sketchcad::ProfileAnalysis profile =
              sketchcad::analyze_profiles(plan);
          if (!profile.ready_for_extrude()) {
            ai_error_ = QStringLiteral(
                "ai_house_walls_require_closed_profiles");
            ai_status_ = QStringLiteral(
                "AI-план должен быть замкнутым");
            emit changed();
            return false;
          }
          any_non_rectangular = true;
          double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
          for (const sketchcad::PlanWall& wall : walls.walls) {
            x0 = std::min({x0, wall.start.x, wall.end.x});
            x1 = std::max({x1, wall.start.x, wall.end.x});
            y0 = std::min({y0, wall.start.y, wall.end.y});
            y1 = std::max({y1, wall.start.y, wall.end.y});
          }
          outer_width = (x1 - x0) + thickness;
          outer_depth = (y1 - y0) + thickness;
        }
      }
      sketchcad::FacadeLayout layout;
      if (rectangular) {
        sketchcad::HouseParams house;
        house.width = outer_width;
        house.depth = outer_depth;
        house.wall_height = floor.height;
        house.wall_thickness = thickness;
        house.facade = next;
        house.facade.openings.clear();
        house.openings = ai_openings;
        layout = sketchcad::layout_house(house);
      } else {
        sketchcad::FacadeParams wall_params = next;
        wall_params.openings.clear();
        layout = sketchcad::layout_facade(wall_params);
      }
      if (!layout.error.empty()) {
        ai_error_ = QString::fromStdString(layout.error);
        ai_status_ = QStringLiteral("AI предложил дом, но проверка не пройдена");
        emit changed();
        return false;
      }
      if (i == 0) {
        first_layout = layout;
        first_width = outer_width;
        first_depth = outer_depth;
        first_rectangular = rectangular;
      }
      if (plan.snapshot().entities.empty()) {
        ai_error_ = QStringLiteral("ai_house_invalid_dimensions");
        emit changed();
        return false;
      }
      sketchcad::HouseLevel level;
      level.name = "Этаж " + std::to_string(i + 1);
      level.elevation = elevation;
      level.height = floor.height;
      level.wall_thickness = thickness;
      level.plan = plan;
      levels.push_back(std::move(level));
      elevation += floor.height;
    }
    if (any_non_rectangular) {
      for (auto& side : ai_openings) side.clear();
    }
    append_ai_plan_objects(levels, ai_openings);
    const sketchcad::HouseWalls walls = sketchcad::build_house_walls(levels);
    if (!walls.ok()) {
      ai_error_ = QString::fromStdString(walls.error);
      ai_status_ = QStringLiteral("AI предложил дом, но стены не построились");
      emit changed();
      return false;
    }
    if (plan_loader_) {
      impl_->suppress_plan_refresh = true;
      const bool loaded = plan_loader_(levels.front().plan);
      impl_->suppress_plan_refresh = false;
      if (!loaded) {
        ai_error_ = QStringLiteral("plan_load_failed");
        ai_status_ = QStringLiteral("Не удалось загрузить план AI в Эскиз");
        emit changed();
        return false;
      }
    }
    params_ = next;
    params_.openings.clear();
    shape_ = QStringLiteral("house");
    house_width_ = first_width;
    house_depth_ = first_depth;
    house_openings_ = ai_openings;
    active_wall_ = 0;
    layout_ = first_layout;
    const int floors = static_cast<int>(levels.size());
    plan_roof_enabled_ = single_floor && first_rectangular;
    plan_slab_enabled_ = single_floor && first_rectangular;
    if (parsed.chimney) {
      if (!(single_floor && first_rectangular)) {
        ai_error_ = QStringLiteral("ai_chimney_requires_roof");
        ai_status_ = QStringLiteral("Труба пока только для одноэтажной крыши");
        emit changed();
        return false;
      }
      PlanRectangle chimney_envelope;
      if (!rectangular_envelope(levels.front(), &chimney_envelope)) {
        ai_error_ = QStringLiteral("ai_chimney_requires_roof");
        ai_status_ = QStringLiteral("Труба пока только для одноэтажной крыши");
        emit changed();
        return false;
      }
      const sketchcad::HouseChimneySpec& chimney = *parsed.chimney;
      if (chimney.x - chimney.width / 2.0 < chimney_envelope.x0 ||
          chimney.x + chimney.width / 2.0 > chimney_envelope.x1 ||
          chimney.y - chimney.depth / 2.0 < chimney_envelope.y0 ||
          chimney.y + chimney.depth / 2.0 > chimney_envelope.y1) {
        ai_error_ = QStringLiteral("ai_chimney_invalid");
        ai_status_ = QStringLiteral("Труба вне контура дома");
        emit changed();
        return false;
      }
    }
    if (parsed.terrace) {
      if (!(single_floor && first_rectangular)) {
        ai_error_ = QStringLiteral("ai_terrace_requires_floor");
        ai_status_ = QStringLiteral("Терраса пока только для одноэтажного прямоугольного плана");
        emit changed();
        return false;
      }
      PlanRectangle terrace_envelope;
      if (!rectangular_envelope(levels.front(), &terrace_envelope)) {
        ai_error_ = QStringLiteral("ai_terrace_requires_floor");
        ai_status_ = QStringLiteral("Терраса пока только для одноэтажного прямоугольного плана");
        emit changed();
        return false;
      }
      const sketchcad::HouseTerraceSpec& terrace = *parsed.terrace;
      const double side_length =
          (terrace.side == "front" || terrace.side == "back")
              ? (terrace_envelope.x1 - terrace_envelope.x0)
              : (terrace_envelope.y1 - terrace_envelope.y0);
      if (terrace.offset + terrace.width > side_length + 1e-6) {
        ai_error_ = QStringLiteral("ai_terrace_invalid");
        ai_status_ = QStringLiteral("Терраса выходит за сторону дома");
        emit changed();
        return false;
      }
    }
    if (parsed.terrace && parsed.terrace->under_roof) {
      const bool gable = parsed.has_roof_type && parsed.roof_type == "gable";
      bool under_roof_ok = single_floor && !levels.empty() && !gable;
      PlanRectangle under_roof_envelope;
      if (under_roof_ok &&
          !rectangular_envelope(levels.front(), &under_roof_envelope))
        under_roof_ok = false;
      if (!under_roof_ok) {
        ai_error_ = QStringLiteral("ai_terrace_under_roof_requires_hip");
        ai_status_ = QStringLiteral("Крыльцо под общей крышей пока только для одноэтажного прямоугольного дома с вальмовой крышей");
        emit changed();
        return false;
      }
    }
    if (parsed.plinth) {
      bool plinth_ok = single_floor && !levels.empty();
      PlanRectangle plinth_envelope;
      if (plinth_ok && !rectangular_envelope(levels.front(), &plinth_envelope))
        plinth_ok = false;
      if (!plinth_ok) {
        ai_error_ = QStringLiteral("ai_plinth_requires_floor");
        ai_status_ = QStringLiteral("Цоколь пока только для одноэтажного прямоугольного плана");
        emit changed();
        return false;
      }
    }
    if (parsed.accent) {
      bool accent_ok = single_floor && !levels.empty();
      PlanRectangle accent_envelope;
      if (accent_ok && !rectangular_envelope(levels.front(), &accent_envelope))
        accent_ok = false;
      if (!accent_ok) {
        ai_error_ = QStringLiteral("ai_accent_requires_floor");
        ai_status_ = QStringLiteral("Акцент пока только для одноэтажного прямоугольного плана");
        emit changed();
        return false;
      }
    }
    if (parsed.has_gutter && parsed.gutter) {
      bool gutter_ok = single_floor && !levels.empty();
      PlanRectangle gutter_envelope;
      if (gutter_ok && !rectangular_envelope(levels.front(), &gutter_envelope))
        gutter_ok = false;
      if (!gutter_ok) {
        ai_error_ = QStringLiteral("ai_gutter_requires_roof");
        ai_status_ = QStringLiteral("Водостоки пока только для одноэтажного дома с крышей");
        emit changed();
        return false;
      }
    }
    if (single_floor && first_rectangular) {
      if (parsed.has_roof_height) plan_roof_height_ = parsed.roof_height;
      if (parsed.has_roof_overhang) plan_roof_overhang_ = parsed.roof_overhang;
    }
    plan_chimney_enabled_ = parsed.chimney.has_value();
    if (parsed.chimney) {
      plan_chimney_x_ = parsed.chimney->x;
      plan_chimney_y_ = parsed.chimney->y;
      plan_chimney_width_ = parsed.chimney->width;
      plan_chimney_depth_ = parsed.chimney->depth;
      plan_chimney_height_ = parsed.chimney->height;
    }
    plan_terrace_enabled_ = parsed.terrace.has_value();
    if (parsed.terrace) {
      plan_terrace_side_ = QString::fromStdString(parsed.terrace->side);
      plan_terrace_offset_ = parsed.terrace->offset;
      plan_terrace_width_ = parsed.terrace->width;
      plan_terrace_depth_ = parsed.terrace->depth;
      plan_terrace_height_ = parsed.terrace->height;
      plan_terrace_columns_ = parsed.terrace->columns;
      plan_terrace_railing_ = parsed.terrace->railing;
      plan_terrace_steps_ = parsed.terrace->steps;
      plan_terrace_under_roof_ = parsed.terrace->under_roof;
    }
    if (parsed.has_wall_color)
      plan_wall_color_ = QString::fromStdString(parsed.wall_color);
    if (parsed.has_roof_color)
      plan_roof_color_ = QString::fromStdString(parsed.roof_color);
    if (parsed.has_panel_color)
      plan_panel_color_ = QString::fromStdString(parsed.panel_color);
    if (parsed.has_trim_color)
      plan_trim_color_ = QString::fromStdString(parsed.trim_color);
    if (!append_ai_explicit_objects(levels, parsed.plan_objects)) {
      ai_error_ = QStringLiteral("ai_plan_object_invalid");
      ai_status_ = QStringLiteral("AI вернул некорректный плановый объект");
      emit changed();
      return false;
    }
    impl_->plan_levels = std::move(levels);
    impl_->active_plan_level = 0;
    impl_->plan_mode = true;
    plan_facade_enabled_ = true;
    if (parsed.has_wall_finish) {
      plan_wall_finish_ = QString::fromStdString(parsed.wall_finish);
      plan_facade_enabled_ = plan_wall_finish_ == QStringLiteral("panels");
    }
    if (parsed.has_assumptions) {
      plan_assumptions_.clear();
      for (const std::string& assumption : parsed.assumptions) {
        const QString line =
            QString::fromStdString(assumption).trimmed();
        if (!line.isEmpty()) plan_assumptions_.append(line);
      }
    } else {
      plan_assumptions_ = QStringList{
          QStringLiteral("Скрытые стороны и недостающие размеры восстановлены "
                         "по видимой части фото и приняты условно.")};
    }
    if (parsed.has_roof_type)
      plan_roof_type_ = QString::fromStdString(parsed.roof_type);
    plan_plinth_enabled_ = parsed.plinth.has_value();
    if (parsed.plinth) {
      plan_plinth_height_ = parsed.plinth->height;
      plan_plinth_thickness_ = parsed.plinth->thickness;
      plan_plinth_color_ = QString::fromStdString(parsed.plinth->color);
    }
    plan_gutter_enabled_ = parsed.has_gutter && parsed.gutter;
    if (parsed.accent) {
      plan_accent_side_ = QString::fromStdString(parsed.accent->side);
      plan_accent_finish_ = QString::fromStdString(parsed.accent->finish);
      plan_accent_color_ = QString::fromStdString(parsed.accent->color);
    } else {
      plan_accent_side_ = QStringLiteral("none");
    }
    append_ai_roof_object(impl_->plan_levels, plan_roof_enabled_,
                          plan_roof_type_.toStdString(), plan_roof_height_,
                          plan_roof_overhang_);
    append_ai_plinth_object(impl_->plan_levels, plan_plinth_enabled_,
                            plan_plinth_height_);
    append_ai_gutter_objects(impl_->plan_levels,
                             plan_gutter_enabled_ && plan_roof_enabled_,
                             plan_roof_overhang_);
    preview_error_.clear();
    error_.clear();
    rebuild_geometry();
    publish();
    ai_status_ = QStringLiteral("AI построил дом: этажей %1").arg(floors);
    emit ai_applied();
    emit changed();
    return true;
  }
  if (house_requested) {
    if (!(parsed.house_depth > 0.0) || !std::isfinite(parsed.house_depth) ||
        parsed.floor_count < 0 || parsed.floor_count > 10) {
      ai_error_ = parsed.floor_count > 0 && !(parsed.house_depth > 0.0)
                      ? QStringLiteral("ai_house_depth_required")
                      : QStringLiteral("ai_house_invalid_dimensions");
      ai_status_ = QStringLiteral("AI вернул некорректные габариты дома");
      emit changed();
      return false;
    }
    const int floors = parsed.floor_count > 0 ? parsed.floor_count : 1;
    const bool single_floor = floors == 1;
    std::array<std::vector<sketchcad::FacadeOpening>, 4> ai_openings =
        parsed.house_openings;
    const double width = next.wall_width;
    const double depth = parsed.house_depth;
    const double height = next.wall_height;
    const double thickness = next.wall_thickness;
    const double footprint_width = width - thickness;
    const double footprint_depth = depth - thickness;
    if (!(footprint_width > 0.0) || !(footprint_depth > 0.0) ||
        !(thickness > 0.0) || !(height > 0.0)) {
      ai_error_ = QStringLiteral("ai_house_invalid_dimensions");
      ai_status_ = QStringLiteral("AI вернул некорректные габариты дома");
      emit changed();
      return false;
    }
    sketchcad::HouseParams house;
    house.width = width;
    house.depth = depth;
    house.wall_height = height;
    house.wall_thickness = thickness;
    house.facade = next;
    house.facade.openings.clear();
    house.openings = ai_openings;
    const sketchcad::FacadeLayout layout = sketchcad::layout_house(house);
    if (!layout.error.empty()) {
      ai_error_ = QString::fromStdString(layout.error);
      ai_status_ = QStringLiteral("AI предложил дом, но проверка не пройдена");
      emit changed();
      return false;
    }
    const sketchcad::Sketch base_plan = rectangle_plan(footprint_width, footprint_depth);
    if (base_plan.snapshot().entities.empty()) {
      ai_error_ = QStringLiteral("ai_house_invalid_dimensions");
      emit changed();
      return false;
    }
    std::vector<sketchcad::HouseLevel> levels;
    levels.reserve(static_cast<std::size_t>(floors));
    for (int i = 0; i < floors; ++i) {
      sketchcad::HouseLevel level;
      level.name = "Этаж " + std::to_string(i + 1);
      level.elevation = i * height;
      level.height = height;
      level.wall_thickness = thickness;
      level.plan = base_plan;
      levels.push_back(std::move(level));
    }
    append_ai_plan_objects(levels, ai_openings);
    const sketchcad::HouseWalls walls = sketchcad::build_house_walls(levels);
    if (!walls.ok()) {
      ai_error_ = QString::fromStdString(walls.error);
      ai_status_ = QStringLiteral("AI предложил дом, но стены не построились");
      emit changed();
      return false;
    }
    if (plan_loader_) {
      impl_->suppress_plan_refresh = true;
      const bool loaded = plan_loader_(levels.front().plan);
      impl_->suppress_plan_refresh = false;
      if (!loaded) {
        ai_error_ = QStringLiteral("plan_load_failed");
        ai_status_ = QStringLiteral("Не удалось загрузить план AI в Эскиз");
        emit changed();
        return false;
      }
    }
    params_ = next;
    params_.openings.clear();
    shape_ = QStringLiteral("house");
    house_width_ = width;
    house_depth_ = depth;
    house_openings_ = ai_openings;
    active_wall_ = 0;
    layout_ = layout;
    plan_roof_enabled_ = single_floor;
    plan_slab_enabled_ = single_floor;
    if (parsed.chimney) {
      if (!single_floor) {
        ai_error_ = QStringLiteral("ai_chimney_requires_roof");
        ai_status_ = QStringLiteral("Труба пока только для одноэтажной крыши");
        emit changed();
        return false;
      }
      PlanRectangle chimney_envelope;
      if (!rectangular_envelope(levels.front(), &chimney_envelope)) {
        ai_error_ = QStringLiteral("ai_chimney_requires_roof");
        ai_status_ = QStringLiteral("Труба пока только для одноэтажной крыши");
        emit changed();
        return false;
      }
      const sketchcad::HouseChimneySpec& chimney = *parsed.chimney;
      if (chimney.x - chimney.width / 2.0 < chimney_envelope.x0 ||
          chimney.x + chimney.width / 2.0 > chimney_envelope.x1 ||
          chimney.y - chimney.depth / 2.0 < chimney_envelope.y0 ||
          chimney.y + chimney.depth / 2.0 > chimney_envelope.y1) {
        ai_error_ = QStringLiteral("ai_chimney_invalid");
        ai_status_ = QStringLiteral("Труба вне контура дома");
        emit changed();
        return false;
      }
    }
    if (parsed.terrace) {
      if (!single_floor) {
        ai_error_ = QStringLiteral("ai_terrace_requires_floor");
        ai_status_ = QStringLiteral("Терраса пока только для одноэтажного прямоугольного плана");
        emit changed();
        return false;
      }
      PlanRectangle terrace_envelope;
      if (!rectangular_envelope(levels.front(), &terrace_envelope)) {
        ai_error_ = QStringLiteral("ai_terrace_requires_floor");
        ai_status_ = QStringLiteral("Терраса пока только для одноэтажного прямоугольного плана");
        emit changed();
        return false;
      }
      const sketchcad::HouseTerraceSpec& terrace = *parsed.terrace;
      const double side_length =
          (terrace.side == "front" || terrace.side == "back")
              ? (terrace_envelope.x1 - terrace_envelope.x0)
              : (terrace_envelope.y1 - terrace_envelope.y0);
      if (terrace.offset + terrace.width > side_length + 1e-6) {
        ai_error_ = QStringLiteral("ai_terrace_invalid");
        ai_status_ = QStringLiteral("Терраса выходит за сторону дома");
        emit changed();
        return false;
      }
    }
    if (parsed.terrace && parsed.terrace->under_roof) {
      const bool gable = parsed.has_roof_type && parsed.roof_type == "gable";
      bool under_roof_ok = single_floor && !levels.empty() && !gable;
      PlanRectangle under_roof_envelope;
      if (under_roof_ok &&
          !rectangular_envelope(levels.front(), &under_roof_envelope))
        under_roof_ok = false;
      if (!under_roof_ok) {
        ai_error_ = QStringLiteral("ai_terrace_under_roof_requires_hip");
        ai_status_ = QStringLiteral("Крыльцо под общей крышей пока только для одноэтажного прямоугольного дома с вальмовой крышей");
        emit changed();
        return false;
      }
    }
    if (parsed.plinth) {
      bool plinth_ok = single_floor && !levels.empty();
      PlanRectangle plinth_envelope;
      if (plinth_ok && !rectangular_envelope(levels.front(), &plinth_envelope))
        plinth_ok = false;
      if (!plinth_ok) {
        ai_error_ = QStringLiteral("ai_plinth_requires_floor");
        ai_status_ = QStringLiteral("Цоколь пока только для одноэтажного прямоугольного плана");
        emit changed();
        return false;
      }
    }
    if (parsed.accent) {
      bool accent_ok = single_floor && !levels.empty();
      PlanRectangle accent_envelope;
      if (accent_ok && !rectangular_envelope(levels.front(), &accent_envelope))
        accent_ok = false;
      if (!accent_ok) {
        ai_error_ = QStringLiteral("ai_accent_requires_floor");
        ai_status_ = QStringLiteral("Акцент пока только для одноэтажного прямоугольного плана");
        emit changed();
        return false;
      }
    }
    if (parsed.has_gutter && parsed.gutter) {
      bool gutter_ok = single_floor && !levels.empty();
      PlanRectangle gutter_envelope;
      if (gutter_ok && !rectangular_envelope(levels.front(), &gutter_envelope))
        gutter_ok = false;
      if (!gutter_ok) {
        ai_error_ = QStringLiteral("ai_gutter_requires_roof");
        ai_status_ = QStringLiteral("Водостоки пока только для одноэтажного дома с крышей");
        emit changed();
        return false;
      }
    }
    if (single_floor) {
      if (parsed.has_roof_height) plan_roof_height_ = parsed.roof_height;
      if (parsed.has_roof_overhang) plan_roof_overhang_ = parsed.roof_overhang;
    }
    plan_chimney_enabled_ = parsed.chimney.has_value();
    if (parsed.chimney) {
      plan_chimney_x_ = parsed.chimney->x;
      plan_chimney_y_ = parsed.chimney->y;
      plan_chimney_width_ = parsed.chimney->width;
      plan_chimney_depth_ = parsed.chimney->depth;
      plan_chimney_height_ = parsed.chimney->height;
    }
    plan_terrace_enabled_ = parsed.terrace.has_value();
    if (parsed.terrace) {
      plan_terrace_side_ = QString::fromStdString(parsed.terrace->side);
      plan_terrace_offset_ = parsed.terrace->offset;
      plan_terrace_width_ = parsed.terrace->width;
      plan_terrace_depth_ = parsed.terrace->depth;
      plan_terrace_height_ = parsed.terrace->height;
      plan_terrace_columns_ = parsed.terrace->columns;
      plan_terrace_railing_ = parsed.terrace->railing;
      plan_terrace_steps_ = parsed.terrace->steps;
      plan_terrace_under_roof_ = parsed.terrace->under_roof;
    }
    if (parsed.has_wall_color)
      plan_wall_color_ = QString::fromStdString(parsed.wall_color);
    if (parsed.has_roof_color)
      plan_roof_color_ = QString::fromStdString(parsed.roof_color);
    if (parsed.has_panel_color)
      plan_panel_color_ = QString::fromStdString(parsed.panel_color);
    if (parsed.has_trim_color)
      plan_trim_color_ = QString::fromStdString(parsed.trim_color);
    if (!append_ai_explicit_objects(levels, parsed.plan_objects)) {
      ai_error_ = QStringLiteral("ai_plan_object_invalid");
      ai_status_ = QStringLiteral("AI вернул некорректный плановый объект");
      emit changed();
      return false;
    }
    impl_->plan_levels = std::move(levels);
    impl_->active_plan_level = 0;
    impl_->plan_mode = true;
    plan_facade_enabled_ = true;
    if (parsed.has_wall_finish) {
      plan_wall_finish_ = QString::fromStdString(parsed.wall_finish);
      plan_facade_enabled_ = plan_wall_finish_ == QStringLiteral("panels");
    }
    if (parsed.has_assumptions) {
      plan_assumptions_.clear();
      for (const std::string& assumption : parsed.assumptions) {
        const QString line =
            QString::fromStdString(assumption).trimmed();
        if (!line.isEmpty()) plan_assumptions_.append(line);
      }
    } else {
      plan_assumptions_ = QStringList{
          QStringLiteral("Скрытые стороны и недостающие размеры восстановлены "
                         "по видимой части фото и приняты условно.")};
    }
    if (parsed.has_roof_type)
      plan_roof_type_ = QString::fromStdString(parsed.roof_type);
    plan_plinth_enabled_ = parsed.plinth.has_value();
    if (parsed.plinth) {
      plan_plinth_height_ = parsed.plinth->height;
      plan_plinth_thickness_ = parsed.plinth->thickness;
      plan_plinth_color_ = QString::fromStdString(parsed.plinth->color);
    }
    plan_gutter_enabled_ = parsed.has_gutter && parsed.gutter;
    if (parsed.accent) {
      plan_accent_side_ = QString::fromStdString(parsed.accent->side);
      plan_accent_finish_ = QString::fromStdString(parsed.accent->finish);
      plan_accent_color_ = QString::fromStdString(parsed.accent->color);
    } else {
      plan_accent_side_ = QStringLiteral("none");
    }
    append_ai_roof_object(impl_->plan_levels, plan_roof_enabled_,
                          plan_roof_type_.toStdString(), plan_roof_height_,
                          plan_roof_overhang_);
    append_ai_plinth_object(impl_->plan_levels, plan_plinth_enabled_,
                            plan_plinth_height_);
    append_ai_gutter_objects(impl_->plan_levels,
                             plan_gutter_enabled_ && plan_roof_enabled_,
                             plan_roof_overhang_);
    preview_error_.clear();
    error_.clear();
    rebuild_geometry();
    publish();
    ai_status_ = QStringLiteral("AI построил дом: этажей %1").arg(floors);
    emit ai_applied();
    emit changed();
    return true;
  }

  auto next_openings = house_openings_;
  if (shape_ == QStringLiteral("house")) {
    next_openings[active_wall_] = next.openings;
    next.openings.clear();
  }
  const bool ok =
      apply_state(next, shape_, house_width_, house_depth_, next_openings,
                  active_wall_);
  if (!ok) {
    ai_error_ = error_;
    ai_status_ = QStringLiteral("AI предложил параметры, но проверка не пройдена");
    emit changed();
    return false;
  }
  ai_status_ = QStringLiteral("Параметры фасада обновлены по AI");
  emit ai_applied();
  emit changed();
  return true;
}

bool HouseController::filament_available() const {
#ifdef SKETCHCAD_WITH_FILAMENT
  return true;
#else
  return false;
#endif
}

sketchcad::FacadeLayout HouseController::presentation_layout(
    const sketchcad::FacadeLayout& source) const {
  sketchcad::FacadeLayout result = source;
  result.boxes.clear();
  double wall_min_x = source.boxes.empty() ? 0.0 : source.boxes.front().x0;
  double wall_max_x = source.boxes.empty() ? 0.0 : source.boxes.front().x1;
  for (const sketchcad::FacadeBox& box : source.boxes) {
    if (box.kind != sketchcad::FacadeBoxKind::kWall) continue;
    wall_min_x = std::min(wall_min_x, box.x0);
    wall_max_x = std::max(wall_max_x, box.x1);
  }
  const bool house_layout =
      source.house_width > 0.0 && source.house_depth > 0.0;
  constexpr double kSheet = 1.2;
  constexpr double kBracketStep = 800.0;
  constexpr double kBracketHeight = 40.0;
  constexpr double kArmExtension = 40.0;
  auto inverse_wall = [&source, house_layout](sketchcad::FacadeBox box) {
    if (!house_layout || box.wall < 0 || box.wall > 3) return box;
    const double width = source.house_width;
    const double depth = source.house_depth;
    const double x0 = box.x0;
    const double x1 = box.x1;
    const double z0 = box.z0;
    const double z1 = box.z1;
    switch (box.wall) {
      case 0:
        box.z0 = z0 - depth;
        box.z1 = z1 - depth;
        break;
      case 1:
        box.x0 = depth - z1;
        box.x1 = depth - z0;
        box.z0 = x0 - width;
        box.z1 = x1 - width;
        break;
      case 2:
        box.x0 = width - x1;
        box.x1 = width - x0;
        box.z0 = -z1;
        box.z1 = -z0;
        break;
      case 3:
        box.x0 = z0;
        box.x1 = z1;
        box.z0 = -x1;
        box.z1 = -x0;
        break;
      default:
        break;
    }
    return box;
  };
  auto forward_wall = [&source, house_layout](sketchcad::FacadeBox box) {
    if (!house_layout || box.wall < 0 || box.wall > 3) return box;
    const double width = source.house_width;
    const double depth = source.house_depth;
    const double x0 = box.x0;
    const double x1 = box.x1;
    const double z0 = box.z0;
    const double z1 = box.z1;
    switch (box.wall) {
      case 0:
        box.z0 = depth + z0;
        box.z1 = depth + z1;
        break;
      case 1:
        box.x0 = width + z0;
        box.x1 = width + z1;
        box.z0 = depth - x1;
        box.z1 = depth - x0;
        break;
      case 2:
        box.x0 = width - x1;
        box.x1 = width - x0;
        box.z0 = -z1;
        box.z1 = -z0;
        break;
      case 3:
        box.x0 = -z1;
        box.x1 = -z0;
        box.z0 = x0;
        box.z1 = x1;
        break;
      default:
        break;
    }
    return box;
  };
  auto add_local = [&result, &forward_wall](sketchcad::FacadeBoxKind kind,
                                            double x0, double y0, double z0,
                                            double x1, double y1, double z1,
                                            int wall) {
    if (x1 - x0 <= 1e-6 || y1 - y0 <= 1e-6 || z1 - z0 <= 1e-6) return;
    sketchcad::FacadeBox box;
    box.kind = kind;
    box.wall = wall;
    box.x0 = x0;
    box.y0 = y0;
    box.z0 = z0;
    box.x1 = x1;
    box.y1 = y1;
    box.z1 = z1;
    result.boxes.push_back(forward_wall(box));
  };
  constexpr double kPanelSeam = 4.0;
  for (const sketchcad::FacadeBox& source_box : source.boxes) {
    if (source_box.kind == sketchcad::FacadeBoxKind::kPanel) {
      sketchcad::FacadeBox panel = source_box;
      if (panel.x1 - panel.x0 > 2.0 * kPanelSeam) {
        panel.x0 += kPanelSeam;
        panel.x1 -= kPanelSeam;
      }
      if (panel.y1 - panel.y0 > 2.0 * kPanelSeam) {
        panel.y0 += kPanelSeam;
        panel.y1 -= kPanelSeam;
      }
      result.boxes.push_back(panel);
      continue;
    }
    if (source_box.kind != sketchcad::FacadeBoxKind::kBatten ||
        batten_type_ != QStringLiteral("nfs")) {
      result.boxes.push_back(source_box);
      continue;
    }
    const bool wall_house =
        house_layout && source_box.wall >= 0 && source_box.wall <= 3;
    const int wall = wall_house ? source_box.wall : -1;
    const sketchcad::FacadeBox local =
        wall_house ? inverse_wall(source_box) : source_box;
    const double local_min_x = wall_house ? 0.0 : wall_min_x;
    const double local_max_x =
        wall_house
            ? ((wall == 0 || wall == 2) ? source.house_width
                                        : source.house_depth)
            : wall_max_x;
    // NFS G-profile: a thin front flange with two folded side webs.
    add_local(sketchcad::FacadeBoxKind::kProfile, local.x0, local.y0,
              local.z1 - kSheet, local.x1, local.y1, local.z1, wall);
    add_local(sketchcad::FacadeBoxKind::kProfile, local.x0, local.y0,
              local.z0, local.x0 + kSheet, local.y1, local.z1, wall);
    add_local(sketchcad::FacadeBoxKind::kProfile, local.x1 - kSheet, local.y0,
              local.z0, local.x1, local.y1, local.z1, wall);
    // Table 3 vertical NFS system with YAFASAD panels: 800 mm vertical step.
    for (double center = local.y0 + 100.0;
         center + kBracketHeight / 2.0 <= local.y1;
         center += kBracketStep) {
      const double y0 = center - kBracketHeight / 2.0;
      const double y1 = center + kBracketHeight / 2.0;
      const double left = std::max(local_min_x, local.x0 - kArmExtension);
      const double right = std::min(local_max_x, local.x1 + kArmExtension);
      add_local(sketchcad::FacadeBoxKind::kBracket, left, y0, 0.0, right, y1,
                2.0, wall);
      add_local(sketchcad::FacadeBoxKind::kBracket, left, y0, 2.0, local.x0,
                y1, local.z1 - kSheet, wall);
      add_local(sketchcad::FacadeBoxKind::kBracket, local.x1, y0, 2.0, right,
                y1, local.z1 - kSheet, wall);
      // POC rivets from the NFS figure: two 4 mm heads per bracket on the
      // profile face. The wall anchors are still not modeled separately.
      const double rivet_x = (local.x0 + local.x1) / 2.0;
      const double rivet_y0 = y0 + kBracketHeight / 4.0;
      const double rivet_y1 = y0 + kBracketHeight * 3.0 / 4.0;
      for (const double rivet_y : {rivet_y0, rivet_y1})
        add_local(sketchcad::FacadeBoxKind::kFastener, rivet_x - 2.0,
                  rivet_y - 2.0, local.z1, rivet_x + 2.0, rivet_y + 2.0,
                  local.z1 + 2.0, wall);
    }
  }
  return result;
}

bool HouseController::set_batten_type(const QString& type) {
  if (type != QStringLiteral("nfs") && type != QStringLiteral("wood"))
    return false;
  if (batten_type_ == type) return true;
  const QString old_type = batten_type_;
  const sketchcad::FacadeParams old_params = params_;
  batten_type_ = type;
  params_.metal_profile = type == QStringLiteral("nfs");
  if (type == QStringLiteral("nfs")) {
    params_.batten_width = 40.0;
    params_.batten_depth = 40.0;
    params_.max_batten_step = 350.0;
  } else {
    params_.batten_width = 45.0;
    params_.batten_depth = 45.0;
    params_.max_batten_step = 400.0;
  }
  const bool ok = apply_state(params_, shape_, house_width_, house_depth_,
                              house_openings_, active_wall_);
  if (!ok) {
    batten_type_ = old_type;
    params_ = old_params;
    return false;
  }
  return true;
}

#ifdef SKETCHCAD_WITH_FILAMENT
bool HouseController::preset_filament_camera(
    SketchcadFilamentCamera* camera) const {
  if (!camera) return false;
  const bool front_view = view_preset_ == QStringLiteral("front");
  const bool back_view = view_preset_ == QStringLiteral("back");
  const bool elevation_view = front_view || back_view;
  const bool photo_view = view_preset_ == QStringLiteral("photo_left");
  if (!elevation_view && view_preset_ != QStringLiteral("iso") &&
      view_preset_ != QStringLiteral("iso_left") && !photo_view)
    return false;
  const QVariantMap bounds = viewer_bounds();
  if (bounds.isEmpty()) return false;
  const double min_x = bounds.value(QStringLiteral("min_x")).toDouble();
  const double max_x = bounds.value(QStringLiteral("max_x")).toDouble();
  const double min_y = bounds.value(QStringLiteral("min_y")).toDouble();
  const double max_y = bounds.value(QStringLiteral("max_y")).toDouble();
  const double min_z = bounds.value(QStringLiteral("min_z")).toDouble();
  const double max_z = bounds.value(QStringLiteral("max_z")).toDouble();
  if (!(std::isfinite(min_x) && std::isfinite(max_x) &&
        std::isfinite(min_y) && std::isfinite(max_y) &&
        std::isfinite(min_z) && std::isfinite(max_z)))
    return false;
  const double fx0 = min_x;
  const double fx1 = max_x;
  const double fy0 = min_z;
  const double fy1 = max_z;
  const double fz0 = -max_y;
  const double fz1 = -min_y;
  const double cx = (fx0 + fx1) / 2.0;
  const double cy = (fy0 + fy1) / 2.0;
  const double cz = (fz0 + fz1) / 2.0;
  const double radius = std::max(
      1.0, std::sqrt((fx1 - fx0) * (fx1 - fx0) +
                     (fy1 - fy0) * (fy1 - fy0) +
                     (fz1 - fz0) * (fz1 - fz0)) /
               2.0);
  const double pi = 3.14159265358979323846;
  const double azimuth =
      ((view_preset_ == QStringLiteral("iso_left") || photo_view) ? -35.0
                                                                  : 35.0) *
      pi / 180.0;
  const double elevation = (elevation_view ? 0.0 : 8.0) * pi / 180.0;
  double dx = elevation_view ? 0.0 : std::sin(azimuth) * std::cos(elevation);
  const double dy = std::sin(elevation);
  double dz = elevation_view ? (front_view ? 1.0 : -1.0)
                             : std::cos(azimuth) * std::cos(elevation);
  const double fov = 35.0;
  double distance =
      (elevation_view
           ? radius * 3.0
           : radius / std::sin(fov * pi / 180.0 / 2.0) *
                 (photo_view ? 0.80 : 1.15));
  const double aspect =
      render_height_ > 0
          ? static_cast<double>(render_width_) / render_height_
          : 16.0 / 9.0;
  const double ortho_height =
      std::max((fy1 - fy0) * 1.2, (fx1 - fx0) * 1.1 / std::max(0.1, aspect));
  double eye_x = cx + dx * distance;
  double eye_y = cy + dy * distance;
  double eye_z = cz + dz * distance;
  double center_y = cy;
  if (photo_view) {
    // Eye-level photo framing: the camera sits 1.6 m above the ground plane
    // and looks slightly up at the house instead of down from a drone view.
    const double horizontal =
        radius / std::sin(fov * pi / 180.0 / 2.0) * 0.80;
    eye_x = cx + std::sin(azimuth) * horizontal;
    eye_z = cz + std::cos(azimuth) * horizontal;
    eye_y = fy0 + 1600.0;
    center_y = fy0 + 2200.0;
    distance = std::sqrt(horizontal * horizontal + 600.0 * 600.0);
  }
  camera->orthographic = elevation_view ? 1 : 0;
  camera->eye[0] = eye_x;
  camera->eye[1] = eye_y;
  camera->eye[2] = eye_z;
  camera->center[0] = cx;
  camera->center[1] = center_y;
  camera->center[2] = cz;
  camera->up[0] = 0.0;
  camera->up[1] = 1.0;
  camera->up[2] = 0.0;
  camera->fov_y = fov;
  camera->ortho_height = elevation_view ? ortho_height : radius * 2.0;
  camera->near_plane = 0.1;
  camera->far_plane = distance + radius * 6.0;
  camera->background[0] = 0.875;
  camera->background[1] = 0.906;
  camera->background[2] = 0.933;
  return true;
}

bool HouseController::current_filament_camera(
    SketchcadFilamentCamera* camera) {
  if (!camera) return false;
  sync_camera_state();
  if (!impl_ || !impl_->last_camera_state.valid)
    return preset_filament_camera(camera);
  return to_filament_camera(impl_->last_camera_state, camera);
}
#endif

bool HouseController::set_render_size(int width, int height) {
  if (width < 320 || width > 4096 || height < 320 || height > 4096) {
    error_ = QStringLiteral("render_size_invalid");
    emit changed();
    return false;
  }
  if (render_width_ == width && render_height_ == height) return true;
  render_width_ = width;
  render_height_ = height;
  emit changed();
  return true;
}

bool HouseController::set_render_quality(int quality) {
  if (quality < 0 || quality > 2) {
    error_ = QStringLiteral("render_quality_invalid");
    emit changed();
    return false;
  }
  if (render_quality_ == quality) return true;
  render_quality_ = quality;
  emit changed();
  return true;
}

bool HouseController::set_render_mode(const QString& mode) {
  if (mode != QStringLiteral("filament") && mode != QStringLiteral("mitsuba")) {
    error_ = QStringLiteral("render_mode_invalid");
    emit changed();
    return false;
  }
  if (render_mode_ == mode) return true;
  render_mode_ = mode;
  emit changed();
  return true;
}

bool HouseController::set_render_samples(int samples) {
  if (samples < 1 || samples > 8192) {
    error_ = QStringLiteral("render_samples_invalid");
    emit changed();
    return false;
  }
  if (render_samples_ == samples) return true;
  render_samples_ = samples;
  emit changed();
  return true;
}

bool HouseController::export_render_scene(const QString& path,
                                           QString* error) {
  if (error) error->clear();
  const sketchcad::FacadeLayout layout =
      (impl_->plan_mode || impl_->component_mode)
          ? plan_render_layout()
          : presentation_layout(visible_layout());
  if (!layout.error.empty()) {
    if (error) *error = QString::fromStdString(layout.error);
    return false;
  }
  if (layout.boxes.empty() && layout.triangles.empty()) {
    if (error) *error = QStringLiteral("no visible geometry");
    return false;
  }
  QJsonArray boxes;
  for (const sketchcad::FacadeBox& box : layout.boxes) {
    QJsonObject item;
    item.insert(QStringLiteral("kind"), static_cast<int>(box.kind));
    item.insert(QStringLiteral("x0"), box.x0);
    item.insert(QStringLiteral("y0"), box.y0);
    item.insert(QStringLiteral("z0"), box.z0);
    item.insert(QStringLiteral("x1"), box.x1);
    item.insert(QStringLiteral("y1"), box.y1);
    item.insert(QStringLiteral("z1"), box.z1);
    boxes.append(item);
  }
  QJsonArray triangles;
  for (const sketchcad::FacadeTriangle& triangle : layout.triangles) {
    QJsonObject item;
    item.insert(QStringLiteral("kind"), static_cast<int>(triangle.kind));
    QJsonArray vertices;
    for (int vertex = 0; vertex < 3; ++vertex) {
      QJsonArray point;
      point.append(triangle.v[vertex][0]);
      point.append(triangle.v[vertex][1]);
      point.append(triangle.v[vertex][2]);
      vertices.append(point);
    }
    item.insert(QStringLiteral("v"), vertices);
    triangles.append(item);
  }
  constexpr int kKindCount = 18;
  static const char* const kKindNames[kKindCount] = {
      "wall", "batten", "framing", "panel", "corner", "j_profile",
      "drip_cap", "profile", "bracket", "roof", "slab", "fastener",
      "window_frame", "glass", "door", "plinth", "gutter", "accent"};
  QJsonArray kind_colors;
  QJsonArray kind_names;
  for (int kind = 0; kind < kKindCount; ++kind) {
    const QColor color =
        material_color(static_cast<sketchcad::FacadeBoxKind>(kind));
    kind_colors.append(static_cast<int>(color.rgb() & 0xffffff));
    kind_names.append(QString::fromLatin1(kKindNames[kind]));
  }
  double min_x = 1e300, min_y = 1e300, min_z = 1e300;
  double max_x = -1e300, max_y = -1e300, max_z = -1e300;
  auto include_point = [&](double x, double y, double z) {
    min_x = std::min(min_x, x);
    min_y = std::min(min_y, y);
    min_z = std::min(min_z, z);
    max_x = std::max(max_x, x);
    max_y = std::max(max_y, y);
    max_z = std::max(max_z, z);
  };
  for (const sketchcad::FacadeBox& box : layout.boxes) {
    include_point(box.x0, box.y0, box.z0);
    include_point(box.x1, box.y1, box.z1);
  }
  for (const sketchcad::FacadeTriangle& triangle : layout.triangles) {
    for (int vertex = 0; vertex < 3; ++vertex)
      include_point(triangle.v[vertex][0], triangle.v[vertex][1],
                    triangle.v[vertex][2]);
  }
  QJsonObject bounds;
  QJsonArray minimum{min_x, min_y, min_z};
  QJsonArray maximum{max_x, max_y, max_z};
  bounds.insert(QStringLiteral("min"), minimum);
  bounds.insert(QStringLiteral("max"), maximum);
  QJsonObject root;
  root.insert(QStringLiteral("format"),
              QStringLiteral("sketchcad-house-scene-v1"));
  root.insert(QStringLiteral("units"), QStringLiteral("mm"));
  root.insert(QStringLiteral("up"), QStringLiteral("y"));
  root.insert(QStringLiteral("boxes"), boxes);
  root.insert(QStringLiteral("triangles"), triangles);
  root.insert(QStringLiteral("kind_colors"), kind_colors);
  root.insert(QStringLiteral("kind_names"), kind_names);
  root.insert(QStringLiteral("wall_finish"), finish_code(plan_wall_finish_));
  root.insert(QStringLiteral("accent_finish"),
              finish_code(plan_accent_finish_));
  root.insert(QStringLiteral("view_preset"), view_preset_);
  root.insert(QStringLiteral("bounds"), bounds);
  root.insert(QStringLiteral("ground_y"), min_y - 1.0);
  if (!impl_->plan_walls.empty()) {
    QJsonArray footprint;
    for (const sketchcad::PlanWall& wall : impl_->plan_walls) {
      footprint.append(QJsonArray{wall.start.x, wall.start.y});
    }
    root.insert(QStringLiteral("footprint"), footprint);
  }
#ifdef SKETCHCAD_WITH_FILAMENT
  {
    SketchcadFilamentCamera camera{};
    if (current_filament_camera(&camera)) {
      QJsonObject camera_json;
      camera_json.insert(QStringLiteral("eye"),
                         QJsonArray{camera.eye[0], camera.eye[1], camera.eye[2]});
      camera_json.insert(QStringLiteral("target"),
                         QJsonArray{camera.center[0], camera.center[1],
                                    camera.center[2]});
      camera_json.insert(QStringLiteral("up"),
                         QJsonArray{camera.up[0], camera.up[1], camera.up[2]});
      camera_json.insert(QStringLiteral("fov_y"), camera.fov_y);
      camera_json.insert(QStringLiteral("orthographic"),
                         camera.orthographic != 0);
      root.insert(QStringLiteral("camera"), camera_json);
    }
  }
#endif
  QJsonArray materials;
  for (const sketchcad::HouseMaterial& material :
       sketchcad::house_materials()) {
    QJsonObject item;
    item.insert(QStringLiteral("id"), QString::fromStdString(material.id));
    item.insert(QStringLiteral("title"), QString::fromStdString(material.title));
    item.insert(QStringLiteral("category"),
                QString::fromStdString(material.category));
    item.insert(QStringLiteral("base_color"),
                QString::fromStdString(material.base_color));
    item.insert(QStringLiteral("albedo"), QString::fromStdString(material.albedo));
    item.insert(QStringLiteral("normal"), QString::fromStdString(material.normal));
    item.insert(QStringLiteral("roughness_map"),
                QString::fromStdString(material.roughness_map));
    item.insert(QStringLiteral("roughness_value"), material.roughness);
    item.insert(QStringLiteral("metallic"), material.metallic);
    item.insert(QStringLiteral("uv_scale"), material.uv_scale);
    item.insert(QStringLiteral("tint"),
                QJsonArray{material.tint[0], material.tint[1], material.tint[2]});
    item.insert(QStringLiteral("license"), QString::fromStdString(material.license));
    item.insert(QStringLiteral("source"), QString::fromStdString(material.source));
    materials.append(item);
  }
  QJsonArray kind_materials;
  for (int kind = 0; kind < kKindCount; ++kind) {
    const sketchcad::HouseMaterialSlot* slot =
        sketchcad::house_material_slot_for_kind(
            static_cast<sketchcad::FacadeBoxKind>(kind));
    if (!slot) {
      kind_materials.append(QJsonValue::Null);
      continue;
    }
    const auto assignment = plan_material_assignments_.find(slot->id);
    if (assignment == plan_material_assignments_.end())
      kind_materials.append(QJsonValue::Null);
    else
      kind_materials.append(QString::fromStdString(assignment->second));
  }
  root.insert(QStringLiteral("materials"), materials);
  root.insert(QStringLiteral("kind_materials"), kind_materials);
  if (plan_photo_brief_) {
    QJsonObject photo;
    photo.insert(QStringLiteral("sky"),
                 QString::fromStdString(plan_photo_brief_->sky));
    photo.insert(QStringLiteral("light"),
                 QString::fromStdString(plan_photo_brief_->light));
    photo.insert(QStringLiteral("grass"),
                 QString::fromStdString(plan_photo_brief_->grass));
    photo.insert(QStringLiteral("trees"), plan_photo_brief_->trees);
    photo.insert(QStringLiteral("fence"), plan_photo_brief_->fence);
    photo.insert(QStringLiteral("garden"), plan_photo_brief_->garden);
    photo.insert(QStringLiteral("environment"),
                 QString::fromStdString(plan_photo_brief_->environment));
    if (!plan_photo_brief_->objects.empty()) {
      QJsonArray objects;
      for (const sketchcad::HouseSceneObject& object :
           plan_photo_brief_->objects) {
        QJsonObject item;
        item.insert(QStringLiteral("kind"), QString::fromStdString(object.kind));
        item.insert(QStringLiteral("x"), object.x);
        item.insert(QStringLiteral("y"), object.y);
        item.insert(QStringLiteral("width"), object.width);
        item.insert(QStringLiteral("depth"), object.depth);
        item.insert(QStringLiteral("scale"), object.scale);
        item.insert(QStringLiteral("rotation"), object.rotation);
        objects.append(item);
      }
      photo.insert(QStringLiteral("objects"), objects);
    }
    root.insert(QStringLiteral("photo"), photo);
  }
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly)) {
    if (error) *error = QStringLiteral("cannot write render scene: ") + path;
    return false;
  }
  file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
  if (!file.commit()) {
    if (error) *error = QStringLiteral("cannot commit render scene: ") + path;
    return false;
  }
  return true;
}

bool HouseController::render_filament(const QString& path) {
#ifdef SKETCHCAD_WITH_FILAMENT
  filament_error_.clear();
  const sketchcad::FacadeLayout visible = impl_->plan_mode
      ? plan_render_layout()
      : presentation_layout(visible_layout());
  if (!visible.error.empty()) {
    filament_error_ = QString::fromStdString(visible.error);
    emit changed();
    return false;
  }
  if (visible.boxes.empty() && visible.triangles.empty()) {
    filament_error_ = QStringLiteral("no visible facade layers");
    emit changed();
    return false;
  }
  QString error;
  SketchcadFilamentCamera camera{};
  const bool has_camera = current_filament_camera(&camera);
  SketchcadFilamentColors colors{
      static_cast<unsigned int>(QColor(plan_wall_color_).rgb() & 0xffffff),
      static_cast<unsigned int>(QColor(plan_roof_color_).rgb() & 0xffffff),
      static_cast<unsigned int>(QColor(plan_panel_color_).rgb() & 0xffffff),
      finish_code(plan_wall_finish_),
      static_cast<unsigned int>(QColor(plan_plinth_color_).rgb() & 0xffffff),
      static_cast<unsigned int>(QColor(plan_accent_color_).rgb() & 0xffffff),
      finish_code(plan_accent_finish_),
      static_cast<unsigned int>(QColor(plan_trim_color_).rgb() & 0xffffff)};
  const QImage image = render_house_filament_image(
      visible, render_width_, render_height_, QString(), &error,
      has_camera ? &camera : nullptr, render_quality_, &colors);
  if (image.isNull()) {
    filament_error_ =
        error.isEmpty() ? QStringLiteral("filament render failed") : error;
    emit changed();
    return false;
  }
  if (!image.save(path)) {
    filament_error_ = QStringLiteral("image save failed: ") + path;
    emit changed();
    return false;
  }
  emit changed();
  return true;
#else
  Q_UNUSED(path);
  filament_error_ = QStringLiteral("filament is not built");
  emit changed();
  return false;
#endif
}

QVariantMap HouseController::viewer_bounds() const {
  QVariantMap bounds;
  if (impl_->plan_mode) {
    if (impl_->plan_walls.empty()) return bounds;
    double min_x = 1e300, min_y = 1e300, min_z = 1e300;
    double max_x = -1e300, max_y = -1e300, max_z = -1e300;
    for (const sketchcad::PlanWall& wall : impl_->plan_walls) {
      const double half = wall.thickness / 2.0;
      min_x = std::min({min_x, wall.start.x - half, wall.end.x - half});
      max_x = std::max({max_x, wall.start.x + half, wall.end.x + half});
      min_y = std::min({min_y, wall.start.y - half, wall.end.y - half});
      max_y = std::max({max_y, wall.start.y + half, wall.end.y + half});
      min_z = std::min(min_z, wall.base_z);
      max_z = std::max(max_z, wall.top_z);
    }
    bounds.insert(QStringLiteral("min_x"), min_x);
    bounds.insert(QStringLiteral("max_x"), max_x);
    bounds.insert(QStringLiteral("min_y"), min_y);
    bounds.insert(QStringLiteral("max_y"), max_y);
    if ((plan_roof_enabled_ || plan_slab_enabled_) &&
        impl_->plan_levels.size() == 1) {
      const sketchcad::HouseLevel& level = impl_->plan_levels.front();
      PlanRectangle envelope;
      if (rectangular_envelope(level, &envelope)) {
        const double wall_half = level.wall_thickness / 2.0;
        if (plan_slab_enabled_)
          min_z = std::min(min_z, level.elevation - plan_slab_thickness_);
        if (plan_roof_enabled_) {
          const PlanRectangle roof_bounds = plan_roof_rectangle(envelope);
          const double half = wall_half + plan_roof_overhang_;
          min_x = std::min(min_x, roof_bounds.x0 - half);
          max_x = std::max(max_x, roof_bounds.x1 + half);
          min_y = std::min(min_y, roof_bounds.y0 - half);
          max_y = std::max(max_y, roof_bounds.y1 + half);
          max_z = std::max(max_z,
                           level.elevation + level.height + plan_roof_height_);
        }
        if (plan_roof_enabled_ && plan_chimney_enabled_)
          max_z = std::max(max_z, level.elevation + level.height +
                                      plan_roof_height_ +
                                      plan_chimney_height_ + 80.0);
        if (plan_terrace_enabled_) {
          const double half = level.wall_thickness / 2.0;
          double tx0 = envelope.x0, tx1 = envelope.x1;
          double ty0 = envelope.y0, ty1 = envelope.y1;
          if (plan_terrace_side_ == QStringLiteral("front")) {
            tx0 = envelope.x0 + plan_terrace_offset_ - 300.0;
            tx1 = envelope.x0 + plan_terrace_offset_ + plan_terrace_width_ + 300.0;
            ty1 = envelope.y0 - half;
            ty0 = ty1 - plan_terrace_depth_ - 300.0;
          } else if (plan_terrace_side_ == QStringLiteral("right")) {
            ty0 = envelope.y0 + plan_terrace_offset_ - 300.0;
            ty1 = envelope.y0 + plan_terrace_offset_ + plan_terrace_width_ + 300.0;
            tx0 = envelope.x1 + half;
            tx1 = tx0 + plan_terrace_depth_ + 300.0;
          } else if (plan_terrace_side_ == QStringLiteral("back")) {
            tx1 = envelope.x1 - plan_terrace_offset_ + 300.0;
            tx0 = tx1 - plan_terrace_width_ - 600.0;
            ty0 = envelope.y1 + half;
            ty1 = ty0 + plan_terrace_depth_ + 300.0;
          } else {
            ty1 = envelope.y1 - plan_terrace_offset_ + 300.0;
            ty0 = ty1 - plan_terrace_width_ - 600.0;
            tx1 = envelope.x0 - half;
            tx0 = tx1 - plan_terrace_depth_ - 300.0;
          }
          min_x = std::min(min_x, tx0);
          max_x = std::max(max_x, tx1);
          min_y = std::min(min_y, ty0);
          max_y = std::max(max_y, ty1);
          max_z = std::max(max_z, level.elevation + plan_terrace_height_);
        }
      }
    }
    if (plan_roof_enabled_ && impl_->plan_levels.size() == 1) {
      const sketchcad::HouseLevel& level = impl_->plan_levels.front();
      PlanRectangle roof_bounds;
      if (plan_bounds_envelope(level, &roof_bounds)) {
        roof_bounds = plan_roof_rectangle(roof_bounds);
        const double half = level.wall_thickness / 2.0 + plan_roof_overhang_;
        min_x = std::min(min_x, roof_bounds.x0 - half);
        max_x = std::max(max_x, roof_bounds.x1 + half);
        min_y = std::min(min_y, roof_bounds.y0 - half);
        max_y = std::max(max_y, roof_bounds.y1 + half);
        max_z = std::max(max_z, level.elevation + level.height + plan_roof_height_);
      }
    }
    bounds.insert(QStringLiteral("min_z"), min_z);
    bounds.insert(QStringLiteral("max_z"), max_z);
    return bounds;
  }
  const sketchcad::FacadeLayout component_layout =
      impl_->component_mode ? plan_render_layout() : sketchcad::FacadeLayout{};
  const sketchcad::FacadeLayout& bounds_layout =
      impl_->component_mode ? component_layout : layout_;
  if (bounds_layout.boxes.empty() && bounds_layout.triangles.empty())
    return bounds;
  double min_x = 1e300, min_y = 1e300, min_z = 1e300;
  double max_x = -1e300, max_y = -1e300, max_z = -1e300;
  for (const sketchcad::FacadeBox& box : bounds_layout.boxes) {
    const DisplayBox display = to_z_up(box);
    min_x = std::min(min_x, display.x0);
    max_x = std::max(max_x, display.x1);
    min_y = std::min(min_y, display.y0);
    max_y = std::max(max_y, display.y1);
    min_z = std::min(min_z, display.z0);
    max_z = std::max(max_z, display.z1);
  }
  for (const sketchcad::FacadeTriangle& triangle :
       bounds_layout.triangles) {
    // House framing must not be dominated by paving slabs or schematic scene
    // placeholders; they remain visible in the render, but may fall outside.
    if (triangle.kind == sketchcad::FacadeBoxKind::kSlab ||
        triangle.kind == sketchcad::FacadeBoxKind::kAccent)
      continue;
    for (int i = 0; i < 3; ++i) {
      // Component triangles are Y-up like the renderer. The viewer bounds
      // are Z-up; map (x, y_up, z_out) -> (x, -z_out, y_up).
      const double x = triangle.v[i][0];
      const double y = -triangle.v[i][2];
      const double z = triangle.v[i][1];
      min_x = std::min(min_x, x);
      max_x = std::max(max_x, x);
      min_y = std::min(min_y, y);
      max_y = std::max(max_y, y);
      min_z = std::min(min_z, z);
      max_z = std::max(max_z, z);
    }
  }
  bounds.insert(QStringLiteral("min_x"), min_x);
  bounds.insert(QStringLiteral("max_x"), max_x);
  bounds.insert(QStringLiteral("min_y"), min_y);
  bounds.insert(QStringLiteral("max_y"), max_y);
  bounds.insert(QStringLiteral("min_z"), min_z);
  bounds.insert(QStringLiteral("max_z"), max_z);
  return bounds;
}

QVariantList HouseController::facade_layers() const {
  QVariantList layers;
  for (size_t i = 0; i < kFacadeLayerDefs.size(); ++i) {
    const FacadeLayerDef& def = kFacadeLayerDefs[i];
    QVariantMap layer;
    layer.insert(QStringLiteral("id"), QString::fromLatin1(def.id));
    layer.insert(QStringLiteral("title"), QString::fromUtf8(def.title));
    layer.insert(QStringLiteral("visible"), facade_layer_visible_[i]);
    layers.push_back(layer);
  }
  return layers;
}

bool HouseController::facade_visible() const {
  return std::any_of(facade_layer_visible_.begin(), facade_layer_visible_.end(),
                     [](bool visible) { return visible; });
}

bool HouseController::set_facade_layer_visible(const QString& id, bool visible) {
  for (size_t i = 0; i < kFacadeLayerDefs.size(); ++i) {
    if (id != QString::fromLatin1(kFacadeLayerDefs[i].id)) continue;
    if (facade_layer_visible_[i] == visible) return true;
    facade_layer_visible_[i] = visible;
    publish(false);
    emit changed();
    return true;
  }
  return false;
}

bool HouseController::set_facade_visible(bool visible) {
  facade_layer_visible_.fill(visible);
  publish(false);
  emit changed();
  return true;
}

sketchcad::FacadeLayout HouseController::visible_layout() const {
  sketchcad::FacadeLayout visible = layout_;
  visible.boxes.erase(
      std::remove_if(visible.boxes.begin(), visible.boxes.end(),
                     [this](const sketchcad::FacadeBox& box) {
                       const int index = layer_index(box.kind);
                       return index < 0 ||
                              !facade_layer_visible_[static_cast<size_t>(index)];
                     }),
      visible.boxes.end());
  return visible;
}

QString HouseController::render_photo_snapshot(const QString& scene_path) const {
  return render_photo_image(scene_path, 640, 360, 8);
}

QString HouseController::render_photo_image(const QString& scene_path, int width,
                                            int height, int samples,
                                            const QString& backend_choice) const {
  if (scene_path.isEmpty() || !QFileInfo::exists(scene_path)) return {};
  sketchcad::photo::PhotoRenderOptions options;
  options.width = width;
  options.height = height;
  options.samples = samples;
  options.seconds = 4.0;
  QString error;
  const auto backend =
      sketchcad::photo::make_photo_render_backend(&error, backend_choice);
  if (!backend) return {};
  return backend->render(scene_path, options, &error);
}

bool HouseController::render_preview(const QString& kind) {
  preview_error_.clear();
  if (impl_->plan_mode && kind != QStringLiteral("filament")) {
    preview_error_ = QStringLiteral("plan_render_not_supported");
    emit changed();
    return false;
  }
  if (!preview_path_.isEmpty()) {
    QFile::remove(preview_path_);
    preview_path_.clear();
  }
  preview_url_.clear();
  preview_image_ = QImage();

  QImage image;
  if (kind == QStringLiteral("elevation")) {
    image = render_elevation_image();
  } else if (kind == QStringLiteral("axonometric")) {
    image = render_axonometric_image();
  } else if (kind == QStringLiteral("filament")) {
#ifdef SKETCHCAD_WITH_FILAMENT
    if (!filament_available()) {
      preview_error_ = QStringLiteral("filament is not built");
    } else {
      const sketchcad::FacadeLayout layout =
          (impl_->plan_mode || impl_->component_mode)
              ? plan_render_layout()
              : presentation_layout(visible_layout());
      if (!layout.error.empty()) {
        preview_error_ = QString::fromStdString(layout.error);
      } else if (layout.boxes.empty() && layout.triangles.empty()) {
        preview_error_ = QStringLiteral("no visible facade layers");
      } else {
        QString error;
        SketchcadFilamentCamera camera{};
        const bool has_camera = current_filament_camera(&camera);
        SketchcadFilamentColors colors{
            static_cast<unsigned int>(
                material_color(sketchcad::FacadeBoxKind::kWall).rgb() & 0xffffff),
            static_cast<unsigned int>(
                material_color(sketchcad::FacadeBoxKind::kRoof).rgb() & 0xffffff),
            static_cast<unsigned int>(
                material_color(sketchcad::FacadeBoxKind::kPanel).rgb() & 0xffffff),
            finish_code(plan_wall_finish_),
            static_cast<unsigned int>(
                material_color(sketchcad::FacadeBoxKind::kPlinth).rgb() & 0xffffff),
            static_cast<unsigned int>(
                material_color(sketchcad::FacadeBoxKind::kAccent).rgb() & 0xffffff),
            finish_code(plan_accent_finish_),
            static_cast<unsigned int>(
                material_color(sketchcad::FacadeBoxKind::kGutter).rgb() & 0xffffff),
            static_cast<unsigned int>(
                material_color(sketchcad::FacadeBoxKind::kWindowFrame).rgb() & 0xffffff),
            static_cast<unsigned int>(
                material_color(sketchcad::FacadeBoxKind::kGlass).rgb() & 0xffffff),
            static_cast<unsigned int>(
                material_color(sketchcad::FacadeBoxKind::kDoor).rgb() & 0xffffff)};
        image = render_house_filament_image(
            layout, render_width_, render_height_, QString(), &error,
            has_camera ? &camera : nullptr, render_quality_, &colors);
        if (image.isNull()) {
          preview_error_ =
              error.isEmpty() ? QStringLiteral("filament render failed") : error;
        }
      }
    }
#else
    preview_error_ = QStringLiteral("filament is not built");
#endif
  } else {
    preview_error_ = QStringLiteral("unknown render kind");
  }
  if (image.isNull()) {
    if (preview_error_.isEmpty())
      preview_error_ = QStringLiteral("no valid facade layout");
    emit changed();
    return false;
  }
  ++preview_generation_;
  const QString path = QDir(QDir::tempPath())
                           .filePath(QStringLiteral("sketchcad-house-preview-%1.png")
                                         .arg(preview_generation_));
  if (!image.save(path)) {
    preview_error_ = QStringLiteral("preview save failed: ") + path;
    emit changed();
    return false;
  }
  preview_image_ = image;
  preview_path_ = path;
  preview_url_ = QUrl::fromLocalFile(path).toString();
  emit changed();
  return true;
}

QUrl HouseController::reference_photo_url() const {
  if (reference_photo_path_.isEmpty()) return QUrl();
  return QUrl::fromLocalFile(reference_photo_path_);
}

bool HouseController::set_reference_photo(const QString& path) {
  if (path.trimmed().isEmpty()) {
    clear_reference_photo();
    return true;
  }
  QString local = path;
  const QUrl url(path);
  if (url.isLocalFile()) local = url.toLocalFile();
  else if (!url.scheme().isEmpty() && url.scheme() != QStringLiteral("file"))
    local = QString();
  QImage image(local);
  if (local.isEmpty() || image.isNull() || image.width() < 1 ||
      image.height() < 1) {
    error_ = QStringLiteral("reference_photo_invalid");
    emit changed();
    return false;
  }
  if (reference_photo_path_ == local) {
    error_.clear();
    emit changed();
    return true;
  }
  reference_photo_path_ = local;
  error_.clear();
  emit changed();
  return true;
}

void HouseController::clear_reference_photo() {
  if (reference_photo_path_.isEmpty()) return;
  reference_photo_path_.clear();
  emit changed();
}

bool HouseController::save_reference_comparison(const QString& path) {
  if (reference_photo_path_.isEmpty()) {
    preview_error_ = QStringLiteral("reference_comparison_requires_reference");
    emit changed();
    return false;
  }
  if (preview_image_.isNull()) {
    preview_error_ = QStringLiteral("reference_comparison_requires_preview");
    emit changed();
    return false;
  }
  const QImage reference(reference_photo_path_);
  if (reference.isNull()) {
    preview_error_ = QStringLiteral("reference_photo_invalid");
    emit changed();
    return false;
  }
  QString local = path;
  if (local.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive))
    local = QUrl(local).toLocalFile();
  if (local.isEmpty()) {
    preview_error_ = QStringLiteral("empty save path");
    emit changed();
    return false;
  }
  QFileInfo info(local);
  if (info.suffix().isEmpty()) {
    local += QStringLiteral(".png");
  }
  constexpr int kHeight = 720;
  const QImage left = reference.scaledToHeight(kHeight, Qt::SmoothTransformation);
  const QImage right = preview_image_.scaledToHeight(kHeight, Qt::SmoothTransformation);
  if (left.isNull() || right.isNull()) {
    preview_error_ = QStringLiteral("reference_comparison_invalid");
    emit changed();
    return false;
  }
  constexpr int kGap = 16;
  QImage comparison(left.width() + right.width() + kGap, kHeight,
                    QImage::Format_RGB32);
  comparison.fill(QColor(QStringLiteral("#20262d")));
  QPainter painter(&comparison);
  painter.drawImage(0, 0, left);
  painter.drawImage(left.width() + kGap, 0, right);
  painter.end();
  if (!comparison.save(local)) {
    preview_error_ = QStringLiteral("reference_comparison_save_failed: ") + local;
    emit changed();
    return false;
  }
  preview_error_.clear();
  emit changed();
  return true;
}

bool HouseController::save_preview(const QString& path) {
  if (preview_image_.isNull()) {
    preview_error_ = QStringLiteral("no render preview");
    emit changed();
    return false;
  }
  QString local = path;
  if (local.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive))
    local = QUrl(local).toLocalFile();
  if (local.isEmpty()) {
    preview_error_ = QStringLiteral("empty save path");
    emit changed();
    return false;
  }
  QFileInfo info(local);
  if (info.suffix().isEmpty()) {
    local += QStringLiteral(".png");
    info.setFile(local);
  }
  if (!preview_image_.save(local)) {
    preview_error_ = QStringLiteral("image save failed: ") + local;
    emit changed();
    return false;
  }
  preview_error_.clear();
  emit changed();
  return true;
}

void HouseController::clear_preview() {
  if (!preview_path_.isEmpty()) {
    QFile::remove(preview_path_);
    preview_path_.clear();
  }
  preview_url_.clear();
  preview_error_.clear();
  preview_image_ = QImage();
  emit changed();
}

QImage HouseController::render_axonometric_image() const {
  if (impl_->plan_mode) return {};
  const sketchcad::FacadeLayout visible = presentation_layout(visible_layout());
  if (visible.boxes.empty()) return {};
  const int width = 1920;
  const int height = 1080;
  const int margin = 70;
  const double azimuth = 35.0 * 3.14159265358979323846 / 180.0;
  const double elevation = 20.0 * 3.14159265358979323846 / 180.0;
  const RenderVec view = normalized(
      {std::sin(azimuth) * std::cos(elevation), std::sin(elevation),
       std::cos(azimuth) * std::cos(elevation)});
  const RenderVec right = normalized(cross({0, 1, 0}, view));
  const RenderVec up = normalized(cross(view, right));
  double box_min_x = visible.boxes.front().x0;
  double box_max_x = visible.boxes.front().x1;
  double box_min_z = visible.boxes.front().z0;
  double box_max_z = visible.boxes.front().z1;
  for (const sketchcad::FacadeBox& box : visible.boxes) {
    box_min_x = std::min(box_min_x, box.x0);
    box_max_x = std::max(box_max_x, box.x1);
    box_min_z = std::min(box_min_z, box.z0);
    box_max_z = std::max(box_max_z, box.z1);
  }
  const std::array<RenderVec, 4> ground{
      RenderVec{box_min_x - 1000, 0, box_min_z - 1000},
      RenderVec{box_max_x + 1000, 0, box_min_z - 1000},
      RenderVec{box_max_x + 1000, 0, box_max_z + 1000},
      RenderVec{box_min_x - 1000, 0, box_max_z + 1000},
  };

  // Fit all box corners and the ground into the image.
  double min_x = 0, max_x = 0, min_y = 0, max_y = 0;
  bool first = true;
  auto include = [&](const RenderVec& point) {
    const double x = dot(point, right);
    const double y = dot(point, up);
    if (first) {
      min_x = max_x = x;
      min_y = max_y = y;
      first = false;
      return;
    }
    min_x = std::min(min_x, x);
    max_x = std::max(max_x, x);
    min_y = std::min(min_y, y);
    max_y = std::max(max_y, y);
  };
  for (const RenderVec& point : ground) include(point);
  for (const sketchcad::FacadeBox& box : visible.boxes) {
    for (double x : {box.x0, box.x1})
      for (double y : {box.y0, box.y1})
        for (double z : {box.z0, box.z1}) include({x, y, z});
  }
  const double span_x = max_x - min_x;
  const double span_y = max_y - min_y;
  if (span_x <= 1e-9 || span_y <= 1e-9) return {};
  const double scale = std::min((width - 2 * margin) / span_x,
                                (height - 2 * margin) / span_y);
  auto project = [&](const RenderVec& point) {
    const double x = dot(point, right);
    const double y = dot(point, up);
    return QPointF(margin + (x - min_x) * scale,
                   height - margin - (y - min_y) * scale);
  };

  QImage image(width, height, QImage::Format_RGB32);
  QPainter painter(&image);
  painter.setRenderHint(QPainter::Antialiasing, true);
  QLinearGradient gradient(0, 0, 0, height);
  gradient.setColorAt(0.0, QColor(QStringLiteral("#d6e5f5")));
  gradient.setColorAt(0.65, QColor(QStringLiteral("#eef4fa")));
  gradient.setColorAt(1.0, QColor(QStringLiteral("#f8fafc")));
  painter.fillRect(image.rect(), gradient);

  QPolygonF ground_polygon;
  for (const RenderVec& point : ground) ground_polygon << project(point);
  painter.setPen(Qt::NoPen);
  painter.setBrush(QColor(QStringLiteral("#c8d1db")));
  painter.drawPolygon(ground_polygon);

  std::vector<RenderFace> faces;
  for (const sketchcad::FacadeBox& box : visible.boxes) {
    const double x0 = box.x0, x1 = box.x1;
    const double y0 = box.y0, y1 = box.y1;
    const double z0 = box.z0, z1 = box.z1;
    const QColor color = material_color(box.kind);
    auto add_face = [&](std::array<RenderVec, 4> points,
                        const RenderVec& normal) {
      if (dot(normal, view) <= 1e-9) return;
      RenderFace face;
      face.points.assign(points.begin(), points.end());
      face.normal = normal;
      face.color = color;
      face.layer = render_layer(box.kind);
      RenderVec center;
      for (const RenderVec& point : points) {
        center.x += point.x / 4.0;
        center.y += point.y / 4.0;
        center.z += point.z / 4.0;
      }
      face.depth = dot(center, view);
      faces.push_back(std::move(face));
    };
    // Front (+Z), back (-Z), right (+X), left (-X), top (+Y), bottom (-Y).
    add_face({RenderVec{x0, y0, z1}, RenderVec{x1, y0, z1},
              RenderVec{x1, y1, z1}, RenderVec{x0, y1, z1}},
             {0, 0, 1});
    add_face({RenderVec{x1, y0, z0}, RenderVec{x0, y0, z0},
              RenderVec{x0, y1, z0}, RenderVec{x1, y1, z0}},
             {0, 0, -1});
    add_face({RenderVec{x1, y0, z0}, RenderVec{x1, y0, z1},
              RenderVec{x1, y1, z1}, RenderVec{x1, y1, z0}},
             {1, 0, 0});
    add_face({RenderVec{x0, y0, z1}, RenderVec{x0, y0, z0},
              RenderVec{x0, y1, z0}, RenderVec{x0, y1, z1}},
             {-1, 0, 0});
    add_face({RenderVec{x0, y1, z0}, RenderVec{x1, y1, z0},
              RenderVec{x1, y1, z1}, RenderVec{x0, y1, z1}},
             {0, 1, 0});
    add_face({RenderVec{x0, y0, z1}, RenderVec{x1, y0, z1},
              RenderVec{x1, y0, z0}, RenderVec{x0, y0, z0}},
             {0, -1, 0});
  }
  std::sort(faces.begin(), faces.end(),
            [](const RenderFace& a, const RenderFace& b) {
              if (a.layer != b.layer) return a.layer < b.layer;
              return a.depth < b.depth;
            });
  const RenderVec light = normalized({0.35, 1.0, 0.75});
  for (const RenderFace& face : faces) {
    const double lit = std::max(0.0, dot(face.normal, light));
    const double factor = 0.60 + 0.40 * lit;
    QPolygonF polygon;
    for (const RenderVec& point : face.points) polygon << project(point);
    painter.setBrush(shaded(face.color, factor));
    painter.setPen(QPen(shaded(face.color, factor * 0.78), 1.0));
    painter.drawPolygon(polygon);
  }
  painter.end();
  return image;
}

bool HouseController::render_axonometric(const QString& path) const {
  QString file = path;
  const QUrl url(path);
  if (url.isLocalFile()) file = url.toLocalFile();
  const QImage image = render_axonometric_image();
  if (image.isNull()) return false;
  return image.save(file, "PNG");
}

QImage HouseController::render_elevation_image() const {
  if (impl_->plan_mode) return {};
  sketchcad::FacadeLayout local;
  double wall_width = params_.wall_width;
  double wall_height = params_.wall_height;
  if (shape_ == QStringLiteral("house")) {
    sketchcad::HouseParams house;
    house.width = house_width_;
    house.depth = house_depth_;
    house.wall_height = params_.wall_height;
    house.wall_thickness = params_.wall_thickness;
    house.facade = params_;
    house.facade.openings.clear();
    house.openings = house_openings_;
    const sketchcad::FacadeParams wall = sketchcad::house_wall_params(
        house, static_cast<sketchcad::HouseWall>(active_wall_));
    wall_width = wall.wall_width;
    wall_height = wall.wall_height;
    local = sketchcad::layout_facade(wall);
  } else {
    local = layout_;
  }
  local.boxes.erase(
      std::remove_if(local.boxes.begin(), local.boxes.end(),
                     [this](const sketchcad::FacadeBox& box) {
                       const int index = layer_index(box.kind);
                       return index < 0 ||
                              !facade_layer_visible_[static_cast<size_t>(index)];
                     }),
      local.boxes.end());
  local = presentation_layout(local);
  if (local.boxes.empty() || !local.error.empty() || wall_width <= 0) return {};
  const int width = 1920;
  const int height = 1080;
  constexpr double margin = 40.0;
  const double scale =
      std::min((width - 2.0 * margin) / wall_width,
               (height - 2.0 * margin) / wall_height);
  const double content_width = wall_width * scale;
  const double content_height = wall_height * scale;
  const double x_origin = (width - content_width) / 2.0;
  const double y_origin = (height - content_height) / 2.0;
  QImage image(width, height, QImage::Format_RGB32);
  image.fill(QColor(QString::fromLatin1(kBackgroundColor)));
  QPainter painter(&image);
  painter.setRenderHint(QPainter::Antialiasing, false);
  for (const sketchcad::FacadeBox& box : local.boxes) {
    const QRectF rect(x_origin + box.x0 * scale,
                      y_origin + content_height - box.y1 * scale,
                      (box.x1 - box.x0) * scale, (box.y1 - box.y0) * scale);
    painter.fillRect(rect, material_color(box.kind));
    // Visible seams make the elevation read as rows of panels, corners and
    // trim instead of one flat beige rectangle.
    QColor border = QColor(QStringLiteral("#b9ae99"));
    if (box.kind == sketchcad::FacadeBoxKind::kWall)
      border = QColor(QStringLiteral("#7a8591"));
    else if (box.kind == sketchcad::FacadeBoxKind::kCorner ||
             box.kind == sketchcad::FacadeBoxKind::kJProfile)
      border = QColor(QStringLiteral("#cfc8bb"));
    else if (box.kind == sketchcad::FacadeBoxKind::kDripCap)
      border = QColor(QStringLiteral("#444b55"));
    else if (box.kind == sketchcad::FacadeBoxKind::kBatten ||
             box.kind == sketchcad::FacadeBoxKind::kFraming)
      border = QColor(QStringLiteral("#8f6a38"));
    painter.setPen(border);
    painter.drawRect(rect);
  }
  painter.end();
  return image;
}

bool HouseController::render_elevation(const QString& path) const {
  QString file = path;
  const QUrl url(path);
  if (url.isLocalFile()) file = url.toLocalFile();
  const QImage image = render_elevation_image();
  if (image.isNull()) return false;
  return image.save(file, "PNG");
}

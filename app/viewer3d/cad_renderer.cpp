#include "cad_view.h"

#include <QGuiApplication>
#include <QOpenGLContext>
#include <QCoreApplication>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QPointer>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>

#include <AIS_InteractiveContext.hxx>
#include <AIS_SelectionScheme.hxx>
#include <AIS_Shape.hxx>
#include <NCollection_Vec2.hxx>
#include <Aspect_DisplayConnection.hxx>
#include <Aspect_GridParams.hxx>
#include <Aspect_NeutralWindow.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBndLib.hxx>
#include <Bnd_Box.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <GeomAbs_CurveType.hxx>
#include <Geom_CylindricalSurface.hxx>
#include <Geom_Plane.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Vertex.hxx>
#include <gp_Cylinder.hxx>
#include <gp_Pln.hxx>
#include <gp_Vec.hxx>
#include <BRep_Tool.hxx>
#include <Graphic3d_CView.hxx>
#include <gp_Ax3.hxx>
#include <gp_Pnt.hxx>
#include <OpenGl_Caps.hxx>
#include <OpenGl_Context.hxx>
#include <OpenGl_FrameBuffer.hxx>
#include <OpenGl_GraphicDriver.hxx>
#include <Prs3d_Drawer.hxx>
#include <Standard_Failure.hxx>
#include <TopAbs.hxx>
#include <TopExp.hxx>
#include <TopoDS.hxx>
#include <V3d_View.hxx>
#include <V3d_Viewer.hxx>

#include "sketchcad/part_rebuild.h"
#include "sketchcad/sketch_frame.h"

#include <cmath>
#include <limits>
#include <utility>

// The isolated Linux spike uses the already-current GLX context owned by Qt.
// Avoid Xlib macros in Qt/OCCT headers; these functions are linked from libGL.
extern "C" void* glXGetCurrentContext();
extern "C" void* glXGetCurrentDisplay();
extern "C" unsigned long glXGetCurrentDrawable();

class CadRenderer final : public QQuickFramebufferObject::Renderer {
 public:
  ~CadRenderer() override {
    if (!view_.IsNull()) view_->View()->SetFBO({});
    if (!driver_.IsNull()) {
      const auto& gl = driver_->GetSharedContext();
      if (!gl.IsNull()) {
        gl->SetDefaultFrameBuffer({});
        if (!framebuffer_.IsNull()) framebuffer_->Release(gl.get());
      }
    }
    if (!view_.IsNull()) view_->Remove();
  }

  QOpenGLFramebufferObject* createFramebufferObject(const QSize& size) override {
    QOpenGLFramebufferObjectFormat format;
    format.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
    return new QOpenGLFramebufferObject(size, format);  // Owned by Qt.
  }

  void synchronize(QQuickFramebufferObject* item) override {
    auto* cad = static_cast<CadView*>(item);
    owner_ = cad;
    dpr_ = cad->window() ? cad->window()->effectiveDevicePixelRatio() : 1;
    native_window_ = cad->window() ? cad->window()->winId() : 0;
    if (revision_ != cad->revision_) {
      revision_ = cad->revision_;
      if (cad->external_shape_) shape_ = *cad->external_shape_;
      else if (cad->part_.result()) shape_ = cad->part_.result()->shape;
      shape_changed_ = true;
    }
    if (cad->background_dirty_) {
      cad->background_dirty_ = false;
      dark_background_ = cad->dark_;
      background_dirty_ = true;
    }
    if (grid_step_ != cad->grid_step_) {
      grid_step_ = cad->grid_step_;
      grid_dirty_ = true;
    }
    if (selection_revision_ != cad->selection_revision_) {
      selection_revision_ = cad->selection_revision_;
      selection_ = cad->selected_edges_;
      selection_dirty_ = true;
    }
    if (support_plane_revision_ != cad->support_plane_revision_) {
      support_plane_revision_ = cad->support_plane_revision_;
      support_planes_ = cad->support_planes_;
      selected_support_plane_ = cad->selected_support_plane_;
      support_planes_dirty_ = true;
    }
    commands_ = std::move(cad->commands_);
    cad->commands_.clear();
  }

  void render() override {
    QString error;
    try {
      if (view_.IsNull()) {
        // OCCT initialization queries the native window's back buffer, not
        // Qt's currently bound FBO (GL_BACK_LEFT is invalid for that FBO).
        QOpenGLContext::currentContext()->functions()->glBindFramebuffer(GL_FRAMEBUFFER, 0);
        initialize();
      }
      const auto size = framebufferObject()->size();
      const bool resized = window_->SetSize(size.width(), size.height());
      if (resized) view_->MustBeResized();
      auto* qt_gl = QOpenGLContext::currentContext()->functions();
      qt_gl->glBindFramebuffer(GL_FRAMEBUFFER, framebufferObject()->handle());
      const auto& gl = driver_->GetSharedContext();
      gl->FetchState();
      if (framebuffer_.IsNull()) framebuffer_ = new OpenGl_FrameBuffer();
      if (!framebuffer_->InitWrapper(gl))
        throw Standard_Failure("Cannot wrap Qt framebuffer");
      gl->SetDefaultFrameBuffer(framebuffer_);
      view_->View()->SetFBO(framebuffer_);
      if (background_dirty_) {
        background_dirty_ = false;
        view_->SetBackgroundColor(dark_background_
                                      ? Quantity_Color(.055, .075, .10, Quantity_TOC_RGB)
                                      : Quantity_Color(.875, .906, .933, Quantity_TOC_RGB));
      }
      if (grid_dirty_) {
        grid_dirty_ = false;
        apply_grid();
        if (owner_) owner_->grid_drawn_ = true;
      }
      if (shape_changed_) {
        clear_face_overlay();
        clear_support_plane_overlays();
        picked_face_.Nullify();
        context_->RemoveAll(false);
        overlays_.clear();
        object_.Nullify();
        if (!shape_.IsNull()) {
          BRepMesh_IncrementalMesh mesh(shape_, .01, false, .3, false);
          if (!mesh.IsDone()) throw Standard_Failure("Cannot mesh OCCT solid");
          object_ = new AIS_Shape(shape_);
          object_->SetColor(Quantity_Color(.36, .65, .92, Quantity_TOC_RGB));
          object_->Attributes()->SetFaceBoundaryDraw(true);
          object_->Attributes()->SetAutoTriangulation(false);
          context_->Display(object_, AIS_Shaded, 0, false);
          // Only edges are pickable in the part viewport; faces stay visible
          // but do not take the tap.
          context_->Deactivate(object_, 0);
          context_->Activate(object_, AIS_Shape::SelectionMode(TopAbs_EDGE));
          view_->FitAll(.1, false);
          view_->ZFitAll();
        }
        selection_dirty_ = true;
        support_planes_dirty_ = true;
        shape_changed_ = false;
      }
      if (selection_dirty_) {
        selection_dirty_ = false;
        apply_selection();
      }
      if (support_planes_dirty_) {
        support_planes_dirty_ = false;
        apply_support_planes();
      }
      if (resized && !shape_.IsNull()) {
        view_->FitAll(.1, false);
        view_->ZFitAll();
      }
      for (const auto& cmd : commands_) {
        using K = CadView::CommandKind;
        switch (cmd.kind) {
          case K::kFit: view_->FitAll(.1, false); view_->ZFitAll(); break;
          case K::kStartOrbit: view_->StartRotation(std::lround(cmd.x * dpr_), std::lround(cmd.y * dpr_)); break;
          case K::kOrbit: view_->Rotation(std::lround(cmd.x * dpr_), std::lround(cmd.y * dpr_)); break;
          case K::kPan: view_->Pan(std::lround(cmd.x * dpr_), -std::lround(cmd.y * dpr_)); break;
          case K::kZoom: view_->SetZoom(cmd.x); break;
          // Standard orientations (part-workflow.adoc): reset the projection,
          // then refit so the body stays fully framed.
          case K::kViewTop: view_->SetProj(V3d_Zpos); view_->FitAll(.1, false); view_->ZFitAll(); break;
          case K::kViewFront: view_->SetProj(V3d_Yneg); view_->FitAll(.1, false); view_->ZFitAll(); break;
          case K::kViewLeft: view_->SetProj(V3d_Xneg); view_->FitAll(.1, false); view_->ZFitAll(); break;
          case K::kViewRight: view_->SetProj(V3d_Xpos); view_->FitAll(.1, false); view_->ZFitAll(); break;
          case K::kViewIso: view_->SetProj(V3d_XposYnegZpos); view_->FitAll(.1, false); view_->ZFitAll(); break;
          case K::kViewFrontZ: view_->SetProj(V3d_Zneg, true); view_->FitAll(.1, false); view_->ZFitAll(); break;
          case K::kViewBackZ: view_->SetProj(V3d_Zpos, true); view_->FitAll(.1, false); view_->ZFitAll(); break;
          case K::kViewBackY: view_->SetProj(V3d_Ypos, true); view_->FitAll(.1, false); view_->ZFitAll(); break;
          case K::kViewLeftYUp: view_->SetProj(V3d_Xneg, true); view_->FitAll(.1, false); view_->ZFitAll(); break;
          case K::kViewRightYUp: view_->SetProj(V3d_Xpos, true); view_->FitAll(.1, false); view_->ZFitAll(); break;
          case K::kViewIsoYUp: view_->SetProj(V3d_XposYnegZpos, true); view_->FitAll(.1, false); view_->ZFitAll(); break;
          case K::kPick:
            pick_at(std::lround(cmd.x * dpr_), std::lround(cmd.y * dpr_));
            break;
          case K::kPickFace:
            pick_face_at(std::lround(cmd.x * dpr_),
                         std::lround(cmd.y * dpr_));
            break;
          case K::kClearFaceHighlight:
            clear_face_overlay();
            picked_face_.Nullify();
            break;
          case K::kPickSupportPlane:
            pick_support_plane_at(std::lround(cmd.x * dpr_),
                                  std::lround(cmd.y * dpr_));
            break;
          case K::kPickAssemblyReference:
            pick_assembly_reference_at(std::lround(cmd.x * dpr_),
                                       std::lround(cmd.y * dpr_),
                                       cmd.reference_mode);
            break;
          case K::kPickReference: {
            const auto edge = sketchcad::resolve_straight_edge(shape_, cmd.reference);
            if (!edge) {
              pick_detected_ = false;
              pick_reference_.reset();
              pick_ready_ = true;
              break;
            }
            TopoDS_Vertex first, last;
            TopExp::Vertices(TopoDS::Edge(*edge), first, last);
            const gp_Pnt a = BRep_Tool::Pnt(first), b = BRep_Tool::Pnt(last);
            int x = 0, y = 0;
            view_->Convert((a.X() + b.X()) / 2, (a.Y() + b.Y()) / 2,
                           (a.Z() + b.Z()) / 2, x, y);
            pick_at(x, y);
            break;
          }
        }
      }
      commands_.clear();
      view_->Redraw();
    } catch (const Standard_Failure& failure) {
      error = QString::fromUtf8(failure.what());
    }
    QQuickOpenGLUtils::resetOpenGLState();
    const auto owner = owner_;
    if (QCoreApplication::instance()) {
      QMetaObject::invokeMethod(QCoreApplication::instance(), [owner, error] {
        if (owner) owner->report_render(error);
      }, Qt::QueuedConnection);
      if (pick_ready_) {
        pick_ready_ = false;
        const bool detected = pick_detected_;
        if (pick_face_pending_) {
          pick_face_pending_ = false;
          const auto plane = pick_plane_;
          QMetaObject::invokeMethod(QCoreApplication::instance(),
                                    [owner, detected, plane] {
                                      if (owner)
                                        owner->report_face_pick(detected,
                                                                plane);
                                    },
                                    Qt::QueuedConnection);
        } else if (support_plane_pending_) {
          support_plane_pending_ = false;
          const QString id = picked_support_plane_;
          QMetaObject::invokeMethod(QCoreApplication::instance(),
                                    [owner, detected, id] {
                                      if (owner)
                                        owner->report_support_plane_pick(
                                            detected, id);
                                    },
                                    Qt::QueuedConnection);
        } else if (assembly_reference_pending_) {
          assembly_reference_pending_ = false;
          const auto reference = assembly_reference_;
          QMetaObject::invokeMethod(
              QCoreApplication::instance(),
              [owner, detected, reference] {
                if (owner)
                  owner->report_assembly_reference_pick(detected, reference);
              },
              Qt::QueuedConnection);
        } else {
          const auto reference = pick_reference_;
          QMetaObject::invokeMethod(QCoreApplication::instance(),
                                    [owner, detected, reference] {
                                      if (owner)
                                        owner->report_edge_pick(detected,
                                                                reference);
                                    },
                                    Qt::QueuedConnection);
        }
      }
    }
  }

 private:
  void pick_face_at(int x, int y) {
    clear_face_overlay();
    picked_face_.Nullify();
    pick_detected_ = false;
    pick_plane_.reset();
    pick_face_pending_ = true;
    if (shape_.IsNull()) {
      pick_ready_ = true;
      return;
    }
    // Faces must be the only active selection mode: with edges still active a
    // tap on a narrow rim (1 mm) near its boundary picks an edge, and face
    // picking reports "not planar" even though a planar face is under it.
    context_->Deactivate(object_, 0);
    context_->Deactivate(object_, AIS_Shape::SelectionMode(TopAbs_EDGE));
    context_->Activate(object_, AIS_Shape::SelectionMode(TopAbs_FACE));
    face_picking_ = true;
    pick_at(x, y);
    face_picking_ = false;
    context_->Deactivate(object_, AIS_Shape::SelectionMode(TopAbs_FACE));
    context_->Activate(object_, AIS_Shape::SelectionMode(TopAbs_EDGE));
    if (!picked_face_.IsNull() && pick_plane_) show_face_overlay();
  }

  void clear_face_overlay() {
    if (!face_overlay_.IsNull() && !context_.IsNull())
      context_->Remove(face_overlay_, false);
    face_overlay_.Nullify();
  }

  // The picked planar face is painted over the shaded body and stays visible
  // until the user confirms or cancels the sketch support selection.
  void show_face_overlay() {
    clear_face_overlay();
    if (picked_face_.IsNull() || context_.IsNull()) return;
    face_overlay_ = new AIS_Shape(picked_face_);
    face_overlay_->SetColor(Quantity_Color(1.0, .55, .15, Quantity_TOC_RGB));
    face_overlay_->SetTransparency(0.35);
    face_overlay_->Attributes()->SetFaceBoundaryDraw(true);
    context_->Display(face_overlay_, AIS_Shaded, 1, false);
  }

  std::optional<CadReferencePick> reference_from_shape(
      const TopoDS_Shape& detected, int mode, int x, int y) {
    if (detected.ShapeType() == TopAbs_VERTEX &&
        (mode == 0 || mode == 3)) {
      const gp_Pnt point = BRep_Tool::Pnt(TopoDS::Vertex(detected));
      return CadReferencePick{0, {point.X(), point.Y(), point.Z()},
                              {0, 0, 0}};
    }
    if (detected.ShapeType() == TopAbs_FACE) {
      const TopoDS_Face face = TopoDS::Face(detected);
      if (mode == 2 || mode == 3) {
        const auto plane = face_plane(face, x, y);
        if (plane)
          return CadReferencePick{
              2, {(*plane)[0], (*plane)[1], (*plane)[2]},
              {(*plane)[3], (*plane)[4], (*plane)[5]}};
      }
      if (mode == 1) {
        TopLoc_Location location;
        const Handle(Geom_Surface) surface = BRep_Tool::Surface(face, location);
        const Handle(Geom_CylindricalSurface) cylinder =
            Handle(Geom_CylindricalSurface)::DownCast(surface);
        if (cylinder.IsNull()) return std::nullopt;
        const gp_Cylinder geometry = cylinder->Cylinder();
        gp_Pnt point = geometry.Location();
        gp_Dir direction = geometry.Axis().Direction();
        const gp_Trsf transform = location.Transformation();
        point.Transform(transform);
        direction.Transform(transform);
        return CadReferencePick{1, {point.X(), point.Y(), point.Z()},
                                {direction.X(), direction.Y(),
                                 direction.Z()}};
      }
    }
    if (detected.ShapeType() == TopAbs_EDGE && mode == 1) {
      BRepAdaptor_Curve curve(TopoDS::Edge(detected));
      if (curve.GetType() != GeomAbs_Line) return std::nullopt;
      const gp_Pnt first = curve.Value(curve.FirstParameter());
      const gp_Pnt last = curve.Value(curve.LastParameter());
      gp_Vec direction(last.X() - first.X(), last.Y() - first.Y(),
                       last.Z() - first.Z());
      if (direction.Magnitude() <= 1e-12) return std::nullopt;
      direction.Normalize();
      return CadReferencePick{
          1,
          {(first.X() + last.X()) / 2.0, (first.Y() + last.Y()) / 2.0,
           (first.Z() + last.Z()) / 2.0},
          {direction.X(), direction.Y(), direction.Z()}};
    }
    return std::nullopt;
  }

  void pick_assembly_reference_at(int x, int y, int mode) {
    pick_detected_ = false;
    assembly_reference_.reset();
    assembly_reference_pending_ = true;
    assembly_reference_picking_ = true;
    assembly_reference_mode_ = mode;
    if (shape_.IsNull()) {
      pick_ready_ = true;
      assembly_reference_picking_ = false;
      return;
    }
    context_->Deactivate(object_, 0);
    context_->Deactivate(object_, AIS_Shape::SelectionMode(TopAbs_EDGE));
    context_->Deactivate(object_, AIS_Shape::SelectionMode(TopAbs_FACE));
    context_->Deactivate(object_, AIS_Shape::SelectionMode(TopAbs_VERTEX));
    if (mode == 0) {
      context_->Activate(object_, AIS_Shape::SelectionMode(TopAbs_VERTEX));
    } else if (mode == 1) {
      context_->Activate(object_, AIS_Shape::SelectionMode(TopAbs_FACE));
      context_->Activate(object_, AIS_Shape::SelectionMode(TopAbs_EDGE));
    } else if (mode == 2) {
      context_->Activate(object_, AIS_Shape::SelectionMode(TopAbs_FACE));
    } else {
      context_->Activate(object_, AIS_Shape::SelectionMode(TopAbs_FACE));
      context_->Activate(object_, AIS_Shape::SelectionMode(TopAbs_VERTEX));
    }
    pick_at(x, y);
    assembly_reference_picking_ = false;
    context_->Deactivate(object_, AIS_Shape::SelectionMode(TopAbs_FACE));
    context_->Deactivate(object_, AIS_Shape::SelectionMode(TopAbs_VERTEX));
    context_->Activate(object_, AIS_Shape::SelectionMode(TopAbs_EDGE));
  }

  TopoDS_Face support_plane_face(const std::array<double, 12>& corners) {
    BRepBuilderAPI_MakePolygon polygon;
    for (int index = 0; index < 4; ++index) {
      polygon.Add(gp_Pnt(corners[static_cast<std::size_t>(index * 3)],
                         corners[static_cast<std::size_t>(index * 3 + 1)],
                         corners[static_cast<std::size_t>(index * 3 + 2)]));
    }
    polygon.Close();
    if (!polygon.IsDone())
      throw Standard_Failure("Cannot build support plane polygon");
    BRepBuilderAPI_MakeFace face(polygon.Wire(), true);
    if (!face.IsDone())
      throw Standard_Failure("Cannot build support plane face");
    return face.Face();
  }

  void clear_support_plane_overlays() {
    if (!context_.IsNull())
      for (const auto& overlay : support_plane_overlays_)
        context_->Remove(overlay, false);
    support_plane_overlays_.clear();
  }

  void apply_support_planes() {
    clear_support_plane_overlays();
    if (context_.IsNull()) return;
    for (const auto& plane : support_planes_) {
      try {
        const bool selected = plane.id == selected_support_plane_;
        Handle(AIS_Shape) overlay = new AIS_Shape(support_plane_face(plane.corners));
        overlay->SetColor(
            selected ? Quantity_Color(1.0, .35, .05, Quantity_TOC_RGB)
                     : Quantity_Color(.10, .75, .60, Quantity_TOC_RGB));
        overlay->SetWidth(selected ? 2.0 : 1.2);
        // A wireframe plane never hides the body or its holes, and remains
        // legible even where transparency is unsupported by the GL backend.
        context_->Display(overlay, AIS_WireFrame, selected ? 1 : 0, false);
        support_plane_overlays_.push_back(overlay);
      } catch (const Standard_Failure&) {
        // A malformed optional overlay must not take down the whole viewer.
      }
    }
  }

  void pick_support_plane_at(int x, int y) {
    support_plane_pending_ = true;
    pick_ready_ = true;
    pick_detected_ = false;
    picked_support_plane_.clear();
    if (support_planes_.empty()) return;
    double px = 0, py = 0, pz = 0, dx = 0, dy = 0, dz = 0;
    view_->ConvertWithProj(x, y, px, py, pz, dx, dy, dz);
    const gp_Pnt ray_origin(px, py, pz);
    const gp_Vec ray(dx, dy, dz);
    double best_distance = std::numeric_limits<double>::infinity();
    for (const auto& plane : support_planes_) {
      const auto point = [&](int index) {
        return gp_Pnt(plane.corners[static_cast<std::size_t>(index * 3)],
                      plane.corners[static_cast<std::size_t>(index * 3 + 1)],
                      plane.corners[static_cast<std::size_t>(index * 3 + 2)]);
      };
      const gp_Pnt corner = point(0);
      const gp_Vec u(corner, point(1));
      const gp_Vec v(corner, point(3));
      const double u2 = u.SquareMagnitude();
      const double v2 = v.SquareMagnitude();
      if (!(u2 > 1e-12) || !(v2 > 1e-12)) continue;
      gp_Vec normal = u.Crossed(v);
      if (!(normal.Magnitude() > 1e-9)) continue;
      normal.Normalize();
      const double denominator = ray.Dot(normal);
      if (std::abs(denominator) < 1e-9) continue;
      const double distance =
          gp_Vec(ray_origin, corner).Dot(normal) / denominator;
      if (distance <= 1e-9 || distance >= best_distance) continue;
      const gp_Pnt hit = ray_origin.Translated(ray * distance);
      const gp_Vec relative(corner, hit);
      const double across = relative.Dot(u) / u2;
      const double along = relative.Dot(v) / v2;
      if (across < -1e-4 || across > 1.0 + 1e-4 || along < -1e-4 ||
          along > 1.0 + 1e-4)
        continue;
      best_distance = distance;
      picked_support_plane_ = plane.id;
    }
    if (!picked_support_plane_.isEmpty()) pick_detected_ = true;
  }

  // World plane of a planar face: origin at the face bounding-box centre and a
  // deterministic canonical frame. The tap point is deliberately not the
  // origin, so selecting the same face twice gives the same sketch frame.
  std::optional<std::array<double, 9>> face_plane(const TopoDS_Face& face,
                                                  int x, int y) {
    (void)x;
    (void)y;
    TopLoc_Location location;
    const Handle(Geom_Surface) surface = BRep_Tool::Surface(face, location);
    const Handle(Geom_Plane) geom_plane = Handle(Geom_Plane)::DownCast(surface);
    if (geom_plane.IsNull()) return std::nullopt;
    const gp_Pln plane =
        geom_plane->Pln().Transformed(location.Transformation());
    gp_Dir normal = plane.Axis().Direction();
    if (face.Orientation() == TopAbs_REVERSED) normal.Reverse();
    Bnd_Box box;
    BRepBndLib::AddOptimal(face, box, false, false);
    if (box.IsVoid()) return std::nullopt;
    double xmin = 0, ymin = 0, zmin = 0, xmax = 0, ymax = 0, zmax = 0;
    box.Get(xmin, ymin, zmin, xmax, ymax, zmax);
    const sketchcad::WorldPoint centre{(xmin + xmax) / 2.0,
                                       (ymin + ymax) / 2.0,
                                       (zmin + zmax) / 2.0};
    const auto frame = sketchcad::canonical_plane_frame(
        centre, {normal.X(), normal.Y(), normal.Z()});
    if (!frame) return std::nullopt;
    return std::array<double, 9>{
        frame->origin[0], frame->origin[1], frame->origin[2],
        frame->normal[0], frame->normal[1], frame->normal[2],
        frame->u[0], frame->u[1], frame->u[2]};
  }

  // Edge picking uses the OCCT selector, so occlusion and pixel tolerance come
  // from the same view that draws the body. Detected sub-shapes are converted
  // to the durable normalized references used by fillet_edges.
  void pick_at(int x, int y) {
    pick_detected_ = false;
    pick_reference_.reset();
    if (shape_.IsNull()) {
      pick_ready_ = true;
      return;
    }
    // Select() runs the same OCCT selector used for interactive picking and
    // returns the located sub-shape. The selection is cleared immediately: the
    // durable selection lives in PartController, not in the OCCT context.
    context_->SelectPoint(NCollection_Vec2<int>(x, y), view_,
                          AIS_SelectionScheme_Replace);
    context_->InitSelected();
    if (context_->HasSelectedShape()) {
      pick_detected_ = true;
      const TopoDS_Shape detected = context_->SelectedShape();
      if (face_picking_) {
        if (detected.ShapeType() == TopAbs_FACE) {
          const TopoDS_Face face = TopoDS::Face(detected);
          pick_plane_ = face_plane(face, x, y);
          if (pick_plane_) picked_face_ = face;
        }
      } else if (assembly_reference_picking_) {
        assembly_reference_ = reference_from_shape(
            detected, assembly_reference_mode_, x, y);
      } else if (detected.ShapeType() == TopAbs_EDGE) {
        pick_reference_ = sketchcad::describe_straight_edge(shape_, detected);
      }
    }
    context_->ClearSelected(false);
    pick_ready_ = true;
  }

  void apply_selection() {
    for (const auto& overlay : overlays_) context_->Remove(overlay, false);
    overlays_.clear();
    if (shape_.IsNull()) return;
    for (const auto& reference : selection_) {
      const auto edge = sketchcad::resolve_straight_edge(shape_, reference);
      if (!edge) continue;
      Handle(AIS_Shape) overlay = new AIS_Shape(*edge);
      overlay->SetColor(Quantity_Color(1.0, .55, .15, Quantity_TOC_RGB));
      overlay->SetDisplayMode(AIS_WireFrame);
      overlay->SetWidth(3);
      context_->Display(overlay, AIS_WireFrame, -1, false);
      overlays_.push_back(overlay);
    }
  }

  // Ground grid on the sketch XY plane (part-workflow.adoc): the sketch grid
  // step in mm, an accent line every 5 cells, origin axes, themed colors.
  // Background mode keeps it behind the solid; a small negative Z offset
  // avoids z-fighting with the body's bottom face.
  void apply_grid() {
    Aspect_GridParams params;
    params.SetScale(1.0 / grid_step_);
    params.SetAccentScaleX(1.0 / (5.0 * grid_step_));
    params.SetAccentScaleY(1.0 / (5.0 * grid_step_));
    params.SetColor(dark_background_
                        ? Quantity_Color(.137, .184, .227, Quantity_TOC_RGB)
                        : Quantity_Color(.788, .831, .871, Quantity_TOC_RGB));
    params.SetAccentColor(dark_background_
                              ? Quantity_Color(.20, .27, .34, Quantity_TOC_RGB)
                              : Quantity_Color(.62, .70, .77, Quantity_TOC_RGB));
    params.SetIsBackground(true);
    params.SetZOffset(-.01);
    view_->GridDisplay(params, gp_Ax3());
  }

  void initialize() {
    Handle(Aspect_DisplayConnection) display;
    Aspect_RenderingContext native_context = nullptr;
    if (glXGetCurrentContext() && glXGetCurrentDisplay()) {
      // X11/GLX: reuse the context Qt already made current.
      display = new Aspect_DisplayConnection(
          static_cast<Aspect_XDisplay*>(glXGetCurrentDisplay()));
      native_context = glXGetCurrentContext();
    } else {
#if QT_CONFIG(egl)
      // Wayland and X11/EGL: Qt owns an EGL context; hand it to OCCT instead
      // of demanding a GLX display.
      auto* current = QOpenGLContext::currentContext();
      auto* egl = current
                      ? current->nativeInterface<QNativeInterface::QEGLContext>()
                      : nullptr;
      if (!egl)
        throw Standard_Failure(
            "This desktop spike requires an OpenGL GLX or EGL context");
      if (!driver_.IsNull()) driver_.Nullify();
      driver_ = new OpenGl_GraphicDriver(display, false);
      if (!driver_->InitEglContext(egl->display(), egl->nativeContext(),
                                   egl->config()))
        throw Standard_Failure("OCCT could not initialise the EGL context");
      native_context = egl->nativeContext();
#else
      throw Standard_Failure(
          "This desktop spike was built without EGL or GLX support");
#endif
    }
    if (driver_.IsNull()) {
      driver_ = new OpenGl_GraphicDriver(display, false);
    }
    driver_->ChangeOptions().buffersNoSwap = true;
    driver_->ChangeOptions().useSystemBuffer = false;
    Handle(V3d_Viewer) viewer = new V3d_Viewer(driver_);
    viewer->SetDefaultLights();
    viewer->SetLightOn();
    context_ = new AIS_InteractiveContext(viewer);
    view_ = viewer->CreateView();
    view_->SetImmediateUpdate(false);
    window_ = new Aspect_NeutralWindow();
    window_->SetNativeHandle(native_window_);
    window_->SetSize(framebufferObject()->width(), framebufferObject()->height());
    window_->SetVirtual(true);
    view_->SetWindow(window_, native_context);
    view_->SetBackgroundColor(Quantity_Color(.055, .075, .10, Quantity_TOC_RGB));
    view_->SetProj(V3d_XposYnegZpos);
  }

  QPointer<CadView> owner_;
  Handle(OpenGl_GraphicDriver) driver_;
  Handle(AIS_InteractiveContext) context_;
  Handle(V3d_View) view_;
  Handle(Aspect_NeutralWindow) window_;
  Handle(OpenGl_FrameBuffer) framebuffer_;
  Handle(AIS_Shape) object_;
  std::vector<Handle(AIS_Shape)> overlays_;
  std::vector<Handle(AIS_Shape)> support_plane_overlays_;
  std::vector<CadView::SupportPlaneOverlay> support_planes_;
  QString selected_support_plane_;
  int support_plane_revision_ = -1;
  bool support_planes_dirty_ = false;
  TopoDS_Shape shape_;
  std::vector<CadView::Command> commands_;
  double dpr_ = 1;
  int revision_ = -1;
  bool shape_changed_ = false;
  bool background_dirty_ = false;
  bool dark_background_ = true;
  double grid_step_ = 2;
  bool grid_dirty_ = true;
  WId native_window_ = 0;
  std::vector<sketchcad::EdgeReference> selection_;
  int selection_revision_ = -1;
  bool selection_dirty_ = false;
  bool pick_ready_ = false;
  bool pick_detected_ = false;
  bool pick_face_pending_ = false;
  bool support_plane_pending_ = false;
  QString picked_support_plane_;
  bool face_picking_ = false;
  bool assembly_reference_pending_ = false;
  bool assembly_reference_picking_ = false;
  int assembly_reference_mode_ = 0;
  std::optional<sketchcad::EdgeReference> pick_reference_;
  std::optional<std::array<double, 9>> pick_plane_;
  TopoDS_Shape picked_face_;
  Handle(AIS_Shape) face_overlay_;
  std::optional<CadReferencePick> assembly_reference_;
};

QQuickFramebufferObject::Renderer* CadView::createRenderer() const {
  return new CadRenderer();  // Owned by Qt on the render thread.
}

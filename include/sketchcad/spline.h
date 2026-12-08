#pragma once

#include <vector>

#include "sketchcad/sketch.h"

namespace sketchcad {

// Chordal (sagitta) tolerance for turning a spline into profile segments. The
// extruded B-rep uses the same chords, so the solid and the sketch agree.
inline constexpr double kSplineChordTolerance = 0.01;
// Upper bound on generated chords per spline. Pathological curves raise the
// tolerance instead of overloading profile analysis with thousands of edges.
inline constexpr std::size_t kSplineMaxChords = 512;

struct CubicBezier {
  Position p0{0, 0};
  Position p1{0, 0};
  Position p2{0, 0};
  Position p3{0, 0};
  bool operator==(const CubicBezier&) const = default;
};

// Cubic Bezier pieces of the Catmull-Rom interpolation through the spline's
// fit points (periodic when closed).
std::vector<CubicBezier> spline_segments(const Sketch& sketch,
                                         const SketchSpline& spline);

Position bezier_point(const CubicBezier& bezier, double t);

// Points along one Bezier piece; the first point is omitted because the caller
// already has it, and p3 is always the final point.
std::vector<Position> tessellate_bezier(const CubicBezier& bezier,
                                        double tolerance);

// Chordal approximation of the whole spline. Starts at the first fit point and,
// for a closed spline, ends at the same position.
std::vector<Position> tessellate_spline(
    const Sketch& sketch, const SketchSpline& spline,
    double tolerance = kSplineChordTolerance);

}  // namespace sketchcad

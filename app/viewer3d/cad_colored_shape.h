#pragma once

#include <QColor>
#include <TopoDS_Shape.hxx>

// A placed component shape with the color used by the assembly viewport.
// Uncolored components are omitted and keep the viewport default color.
struct CadColoredShape {
  TopoDS_Shape shape;
  QColor color;
};

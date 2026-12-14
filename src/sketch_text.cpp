#include "sketchcad/sketch_text.h"

#include <array>
#include <cctype>
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace sketchcad {
namespace {

using Glyph = std::array<std::string_view, 7>;
using CellGrid = std::array<std::array<bool, 5>, 7>;
using GridPoint = std::pair<int, int>;
using GridLoop = std::vector<GridPoint>;

const std::map<char, Glyph>& glyphs() {
  static const std::map<char, Glyph> font = {
      {'A', {"01110", "10001", "10001", "11111", "10001", "10001", "10001"}},
      {'B', {"11110", "10001", "10001", "11110", "10001", "10001", "11110"}},
      {'C', {"01111", "10000", "10000", "10000", "10000", "10000", "01111"}},
      {'D', {"11110", "10001", "10001", "10001", "10001", "10001", "11110"}},
      {'E', {"11111", "10000", "10000", "11110", "10000", "10000", "11111"}},
      {'F', {"11111", "10000", "10000", "11110", "10000", "10000", "10000"}},
      {'G', {"01111", "10000", "10000", "10111", "10001", "10001", "01111"}},
      {'H', {"10001", "10001", "10001", "11111", "10001", "10001", "10001"}},
      {'I', {"11111", "00100", "00100", "00100", "00100", "00100", "11111"}},
      {'J', {"00111", "00010", "00010", "00010", "10010", "10010", "01100"}},
      {'K', {"10001", "10010", "10100", "11000", "10100", "10010", "10001"}},
      {'L', {"10000", "10000", "10000", "10000", "10000", "10000", "11111"}},
      {'M', {"10001", "11011", "10101", "10101", "10001", "10001", "10001"}},
      {'N', {"10001", "11001", "10101", "10011", "10001", "10001", "10001"}},
      {'O', {"01110", "10001", "10001", "10001", "10001", "10001", "01110"}},
      {'P', {"11110", "10001", "10001", "11110", "10000", "10000", "10000"}},
      {'Q', {"01110", "10001", "10001", "10001", "10101", "10010", "01101"}},
      {'R', {"11110", "10001", "10001", "11110", "10100", "10010", "10001"}},
      {'S', {"01111", "10000", "10000", "01110", "00001", "00001", "11110"}},
      {'T', {"11111", "00100", "00100", "00100", "00100", "00100", "00100"}},
      {'U', {"10001", "10001", "10001", "10001", "10001", "10001", "01110"}},
      {'V', {"10001", "10001", "10001", "10001", "10001", "01010", "00100"}},
      {'W', {"10001", "10001", "10001", "10101", "10101", "10101", "01010"}},
      {'X', {"10001", "10001", "01010", "00100", "01010", "10001", "10001"}},
      {'Y', {"10001", "10001", "01010", "00100", "00100", "00100", "00100"}},
      {'Z', {"11111", "00001", "00010", "00100", "01000", "10000", "11111"}},
      {'-', {"00000", "00000", "00000", "11111", "00000", "00000", "00000"}},
      {' ', {"00000", "00000", "00000", "00000", "00000", "00000", "00000"}},
  };
  return font;
}

// Filled pixel cells are converted to solid contours. Two cells that only
// touch at a corner (the usual 5x7 bitmap connection, for example A's top bar
// and side strokes) are joined by a shared edge, so the glyph becomes one
// connected solid instead of separate bars. Internal cell seams disappear.
CellGrid connected_cells(const Glyph& glyph) {
  CellGrid filled{};
  for (int row = 0; row < 7; ++row)
    for (int column = 0; column < 5; ++column)
      filled[row][column] = glyph[row][column] == '1';
  bool changed = true;
  while (changed) {
    changed = false;
    CellGrid add{};
    const int steps[2] = {-1, 1};
    for (int row = 0; row < 6; ++row) {
      for (int column = 0; column < 5; ++column) {
        if (!filled[row][column]) continue;
        for (const int step : steps) {
          const int next_column = column + step;
          if (next_column < 0 || next_column >= 5) continue;
          if (!filled[row + 1][next_column]) continue;
          if (filled[row][next_column] || filled[row + 1][column]) continue;
          add[row + 1][column] = true;
        }
      }
    }
    for (int row = 0; row < 7; ++row)
      for (int column = 0; column < 5; ++column)
        if (add[row][column] && !filled[row][column]) {
          filled[row][column] = true;
          changed = true;
        }
  }
  return filled;
}

std::optional<std::vector<GridLoop>> cell_loops(const CellGrid& filled) {
  std::map<GridPoint, GridPoint> next;
  const auto add_edge = [&](GridPoint from, GridPoint to) {
    return next.emplace(from, to).second;
  };
  for (int row = 0; row < 7; ++row) {
    for (int column = 0; column < 5; ++column) {
      if (!filled[row][column]) continue;
      const int bottom = 6 - row;
      // Edges are directed with the filled area on their left, so outer
      // contours are counter-clockwise and counters clockwise.
      if ((row == 6 || !filled[row + 1][column]) &&
          !add_edge({column, bottom}, {column + 1, bottom}))
        return std::nullopt;
      if ((row == 0 || !filled[row - 1][column]) &&
          !add_edge({column + 1, bottom + 1}, {column, bottom + 1}))
        return std::nullopt;
      if ((column == 0 || !filled[row][column - 1]) &&
          !add_edge({column, bottom + 1}, {column, bottom}))
        return std::nullopt;
      if ((column == 4 || !filled[row][column + 1]) &&
          !add_edge({column + 1, bottom}, {column + 1, bottom + 1}))
        return std::nullopt;
    }
  }
  std::vector<GridLoop> loops;
  while (!next.empty()) {
    const GridPoint start = next.begin()->first;
    GridPoint current = start;
    GridLoop loop;
    do {
      loop.push_back(current);
      const auto found = next.find(current);
      if (found == next.end()) return std::nullopt;
      current = found->second;
      next.erase(found);
      if (loop.size() > 1000) return std::nullopt;
    } while (current != start);
    GridLoop simplified;
    const std::size_t count = loop.size();
    for (std::size_t index = 0; index < count; ++index) {
      const GridPoint& previous = loop[(index + count - 1) % count];
      const GridPoint& point = loop[index];
      const GridPoint& following = loop[(index + 1) % count];
      if ((previous.first == point.first &&
           point.first == following.first) ||
          (previous.second == point.second &&
           point.second == following.second))
        continue;
      simplified.push_back(point);
    }
    if (simplified.size() < 4) return std::nullopt;
    loops.push_back(std::move(simplified));
  }
  return loops;
}

}  // namespace

std::optional<Sketch> make_text_sketch(std::string_view text, double height) {
  if (!std::isfinite(height) || height <= 0 || text.empty() || text.size() > 64)
    return std::nullopt;
  std::string upper;
  upper.reserve(text.size());
  for (const unsigned char token : text)
    upper.push_back(static_cast<char>(std::toupper(token)));
  const auto& font = glyphs();
  const double cell = height / 7.0;
  const double spaced = 6.0;
  const double total_width = (static_cast<double>(upper.size()) * 5.0 +
                              (static_cast<double>(upper.size()) - 1.0)) *
                             cell;
  const double left = -total_width / 2.0;
  Sketch sketch;
  bool any = false;
  for (std::size_t glyph_index = 0; glyph_index < upper.size(); ++glyph_index) {
    const auto found = font.find(upper[glyph_index]);
    if (found == font.end()) continue;
    const auto loops = cell_loops(connected_cells(found->second));
    if (!loops) return std::nullopt;
    for (const auto& loop : *loops) {
      std::vector<Position> positions;
      positions.reserve(loop.size());
      for (const auto& [column, row] : loop) {
        positions.push_back(
            {left + (static_cast<double>(glyph_index) * spaced +
                     static_cast<double>(column)) *
                        cell,
             (static_cast<double>(row) - 3.5) * cell});
      }
      if (!sketch.create_polyline(positions, true)) return std::nullopt;
      any = true;
    }
  }
  if (!any) return std::nullopt;
  return sketch;
}

}  // namespace sketchcad

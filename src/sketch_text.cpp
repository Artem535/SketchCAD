#include "sketchcad/sketch_text.h"

#include <array>
#include <cctype>
#include <cmath>
#include <map>
#include <string>
#include <vector>

namespace sketchcad {
namespace {

using Glyph = std::array<std::string_view, 7>;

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
    const auto& rows = found->second;
    const double glyph_x = left + static_cast<double>(glyph_index) * spaced * cell;
    for (int row = 0; row < 7; ++row) {
      int column = 0;
      while (column < 5) {
        if (rows[row][static_cast<std::size_t>(column)] == '0') {
          ++column;
          continue;
        }
        const int start = column;
        while (column < 5 &&
               rows[row][static_cast<std::size_t>(column)] == '1')
          ++column;
        const double gap = cell * 0.08;
        const double y = (3.0 - static_cast<double>(row)) * cell - cell / 2.0;
        if (!sketch.create_rectangle(
                {glyph_x + start * cell + gap / 2.0, y + gap / 2.0},
                (column - start) * cell - gap, cell - gap))
          return std::nullopt;
        any = true;
      }
    }
  }
  if (!any) return std::nullopt;
  return sketch;
}

}  // namespace sketchcad

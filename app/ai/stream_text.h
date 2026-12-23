#pragma once

#include <QString>

// Appends one streamed model delta to the visible text. Reasoning is kept
// first and marked once, matching the house/part chat controllers.
inline void append_ai_stream_delta(QString* text, const QString& content,
                                   const QString& reasoning) {
  if (!text) return;
  if (!reasoning.isEmpty()) {
    if (text->isEmpty()) *text = QStringLiteral("[reasoning]\n");
    *text += reasoning;
  }
  *text += content;
}

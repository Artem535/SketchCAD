#pragma once

#include <QNetworkAccessManager>

#include "sketchcad/openai_provider.h"

// Blocking Qt Network transport for the desktop CLI smoke. Call it from a
// worker thread before using it in the UI; the provider itself stays Qt-free.
class QtHttpTransport final : public sketchcad::HttpTransport {
 public:
  explicit QtHttpTransport(int timeout_ms = 300000);

  sketchcad::HttpResponse post(
      const std::string& url,
      const std::map<std::string, std::string>& headers,
      const std::string& body) override;
  sketchcad::HttpResponse post_with_stream(
      const std::string& url,
      const std::map<std::string, std::string>& headers,
      const std::string& body,
      const std::function<void(const std::string&)>& on_data) override;

 private:
  QNetworkAccessManager manager_;
  int timeout_ms_;
};

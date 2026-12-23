#pragma once

#include <functional>
#include <map>
#include <string>

#include "sketchcad/ai_provider.h"

namespace sketchcad {

struct HttpResponse {
  int status = 0;
  std::string body;
  std::string error;
};

// Narrow transport boundary so the provider stays Qt-free and testable with a
// fake. The real Qt transport adds the timeout and network stack.
class HttpTransport {
 public:
  virtual ~HttpTransport() = default;
  virtual HttpResponse post(
      const std::string& url,
      const std::map<std::string, std::string>& headers,
      const std::string& body) = 0;
  // Streaming variant: on_data receives raw chunks as they arrive. The default
  // falls back to post(), so fake transports stay simple.
  virtual HttpResponse post_with_stream(
      const std::string& url,
      const std::map<std::string, std::string>& headers,
      const std::string& body,
      const std::function<void(const std::string&)>& on_data) {
    (void)on_data;
    return post(url, headers, body);
  }
};

struct OpenAiCompatibleConfig {
  std::string api_key;
  std::string model;
  std::string base_url;
  // Forwarded as reasoning_effort (low/high/max); empty, "off" and "none"
  // disable it.
  std::string reasoning_effort;
  // SSE streaming: keeps the request alive for long reasoning/tool runs.
  bool stream = false;
};

class OpenAiCompatibleProvider final : public AiProvider {
 public:
  OpenAiCompatibleProvider(OpenAiCompatibleConfig config, HttpTransport& transport);
  ProviderResponse complete(const ProviderRequest& request) override;

 private:
  OpenAiCompatibleConfig config_;
  HttpTransport& transport_;
};

}  // namespace sketchcad

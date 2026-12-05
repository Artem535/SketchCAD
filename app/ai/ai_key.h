#pragma once

#include <QString>

// Shared local configuration for the CLI and the desktop controller. The key is
// never written to project files, QML properties or logs.
QString load_ai_key(const QString& explicit_file = {});
QString default_ai_base_url();
QString default_ai_model();

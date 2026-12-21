#pragma once

class PluginRegistry;

// Registers the built-in "Дом" workspace plugin. Only linked into builds with
// the OCCT 3D backend.
void register_house_plugin(PluginRegistry& registry);

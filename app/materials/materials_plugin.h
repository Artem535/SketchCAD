#pragma once

class PluginRegistry;

// Registers the built-in "Материалы" workspace. It is a UI contribution;
// the material catalog itself lives in sketchcad_core (house_materials) and
// is consumed by MaterialsController and the renderers.
void register_materials_plugin(PluginRegistry& registry);

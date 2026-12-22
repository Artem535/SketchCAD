// C++ embedding smoke for the Mitsuba 3 photo backend.
//
// Loads a Mitsuba XML scene produced by tools/mitsuba/render_house_scene.py
// (--export-xml) and renders it through the Mitsuba C++ API. This is the
// prototype for replacing the external Python render process.

#include <mitsuba/core/bitmap.h>
#include <mitsuba/core/config.h>
#include <mitsuba/core/filesystem.h>
#include <mitsuba/core/fresolver.h>
#include <mitsuba/core/logger.h>
#include <mitsuba/core/parser.h>
#include <mitsuba/core/profiler.h>
#include <mitsuba/core/spectrum.h>
#include <mitsuba/core/thread.h>
#include <mitsuba/core/util.h>
#include <mitsuba/render/film.h>
#include <mitsuba/render/integrator.h>
#include <mitsuba/render/scene.h>
#include <mitsuba/render/sensor.h>

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace mitsuba;

template <typename Float, typename Spectrum>
static void scene_static_accel_initialization() {
  Scene<Float, Spectrum>::static_accel_initialization();
}

template <typename Float, typename Spectrum>
static void render_scene(Object* object, const fs::path& output) {
  auto* scene = dynamic_cast<Scene<Float, Spectrum>*>(object);
  if (!scene)
    throw std::runtime_error("root object is not a scene");
  if (scene->sensors().empty() || scene->integrator() == nullptr)
    throw std::runtime_error("scene has no sensor/integrator");
  auto* film = scene->sensors()[0]->film();
  scene->integrator()->render(scene, (uint32_t) 0, 0, 0, false, true);
  if (output.extension() == ".png") {
    ref<Bitmap> bitmap = film->bitmap();
    bitmap = bitmap->convert(Bitmap::PixelFormat::RGB, sj::Type::UInt8, true);
    bitmap->write(output);
  } else {
    film->write(output);
  }
  std::cout << "embedded mitsuba render: " << output << std::endl;
}

int main(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: mitsuba_embed scene.xml output.exr" << std::endl;
    return 2;
  }
  Thread::static_initialization();
  Logger::static_initialization();
  Bitmap::static_initialization();
  ref<FileResolver> resolver = file_resolver();
  resolver->append(util::library_path().parent_path());
  Profiler::static_initialization();
  color_management_static_initialization(false, false, false);
  try {
    MI_INVOKE_VARIANT("scalar_rgb", scene_static_accel_initialization);
    parser::ParserConfig config("scalar_rgb");
    parser::ParserState state = parser::parse_file(config, fs::path(argv[1]));
    parser::transform_all(config, state);
    std::vector<ref<Object>> objects = parser::instantiate(config, state);
    if (objects.size() != 1)
      throw std::runtime_error("scene expanded into multiple objects");
    render_scene<float, Color<float, 3>>(objects[0].get(), fs::path(argv[2]));
  } catch (const std::exception& e) {
    std::cerr << "mitsuba embed failed: " << e.what() << std::endl;
    return 1;
  }
  return 0;
}

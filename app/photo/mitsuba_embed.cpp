#include "photo/mitsuba_embed.h"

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

#ifdef SKETCHCAD_WITH_OIDN
#include <OpenImageDenoise/oidn.h>
#endif

#include <cstdint>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

namespace sketchcad::photo {
namespace {

using namespace mitsuba;

template <typename Float, typename Spectrum>
void scene_static_accel_initialization() {
  Scene<Float, Spectrum>::static_accel_initialization();
}

std::once_flag& initialization_flag() {
  static std::once_flag flag;
  return flag;
}

void initialize_mitsuba() {
  Thread::static_initialization();
  Logger::static_initialization();
  Bitmap::static_initialization();
  Profiler::static_initialization();
  color_management_static_initialization(false, false, false);
  ref<FileResolver> resolver = file_resolver();
  resolver->append(util::library_path().parent_path());
}

#ifdef SKETCHCAD_WITH_OIDN
ref<Bitmap> denoise_bitmap(ref<Bitmap> bitmap) {
  ref<Bitmap> linear =
      bitmap->convert(Bitmap::PixelFormat::RGB, sj::Type::Float32, false);
  if (!linear) return bitmap;
  OIDNDevice device = oidnNewDevice(OIDN_DEVICE_TYPE_CPU);
  if (!device) return bitmap;
  oidnCommitDevice(device);
  OIDNFilter filter = oidnNewFilter(device, "RT");
  if (!filter) {
    oidnReleaseDevice(device);
    return bitmap;
  }
  ref<Bitmap> denoised = new Bitmap(Bitmap::PixelFormat::RGB,
                                    sj::Type::Float32, linear->size());
  oidnSetFilterBool(filter, "hdr", true);
  oidnSetSharedFilterImage(filter, "color", linear->data(),
                           OIDN_FORMAT_FLOAT3, linear->width(),
                           linear->height(), 0, 0, 0);
  oidnSetSharedFilterImage(filter, "output", denoised->data(),
                           OIDN_FORMAT_FLOAT3, linear->width(),
                           linear->height(), 0, 0, 0);
  oidnCommitFilter(filter);
  oidnExecuteFilter(filter);
  oidnReleaseFilter(filter);
  oidnReleaseDevice(device);
  return denoised;
}
#endif

template <typename Float, typename Spectrum>
void render_scene(Object* object, const fs::path& output) {
  auto* scene = dynamic_cast<Scene<Float, Spectrum>*>(object);
  if (!scene) throw std::runtime_error("root object is not a scene");
  if (scene->sensors().empty() || scene->integrator() == nullptr)
    throw std::runtime_error("scene has no sensor/integrator");
  auto* film = scene->sensors()[0]->film();
  scene->integrator()->render(scene, (uint32_t) 0, 0, 0, false, true);
  if (output.extension() == ".png") {
    ref<Bitmap> bitmap = film->bitmap();
#ifdef SKETCHCAD_WITH_OIDN
    bitmap = denoise_bitmap(bitmap);
#endif
    bitmap = bitmap->convert(Bitmap::PixelFormat::RGB, sj::Type::UInt8, true);
    bitmap->write(output);
  } else {
    film->write(output);
  }
}

}  // namespace

bool render_mitsuba_xml(const QString& xml_path, const QString& output_path,
                        QString* error) {
  std::call_once(initialization_flag(), initialize_mitsuba);
  try {
    MI_INVOKE_VARIANT("scalar_rgb", scene_static_accel_initialization);
    parser::ParserConfig config("scalar_rgb");
    parser::ParserState state =
        parser::parse_file(config, fs::path(xml_path.toStdString()));
    parser::transform_all(config, state);
    std::vector<ref<Object>> objects = parser::instantiate(config, state);
    if (objects.size() != 1)
      throw std::runtime_error("scene expanded into multiple objects");
    render_scene<float, Color<float, 3>>(objects[0].get(),
                                         fs::path(output_path.toStdString()));
  } catch (const std::exception& exception) {
    if (error) *error = QString::fromStdString(exception.what());
    return false;
  }
  return true;
}

}  // namespace sketchcad::photo

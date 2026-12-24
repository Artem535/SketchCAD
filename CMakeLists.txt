cmake_minimum_required(VERSION 3.24)
project(SketchCAD VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Ceres CONFIG REQUIRED)
find_package(reflectcpp CONFIG REQUIRED)
add_library(sketchcad_core src/agent_coordinator.cpp src/ai_provider.cpp src/openai_provider.cpp src/model_builder.cpp src/part_definition.cpp src/part_project_io.cpp src/project_io.cpp src/recovery_io.cpp src/autosave_schedule.cpp src/parameters.cpp src/script_model.cpp src/document.cpp src/sketch.cpp src/spline.cpp src/image_trace.cpp src/ai_examples.cpp
            src/sketch_frame.cpp
            src/sketch_tool.cpp src/sketch_tool_chamfer.cpp src/sketch_view.cpp src/constraint_solver.cpp
            src/constraint_diagnostics.cpp src/drag.cpp
            src/dimension_layout.cpp src/sketch_edit.cpp src/sketch_chamfer.cpp src/sketch_fillet.cpp
            src/sketch_profile.cpp src/sketch_pattern.cpp src/sketch_import.cpp src/sketch_text.cpp src/sketch_fill.cpp src/gear_generator.cpp
            src/assembly_solver.cpp src/facade_layout.cpp src/house_plan.cpp src/house_levels.cpp src/house_project_io.cpp src/house_object_library.cpp
            src/house_declarative.cpp src/house_materials.cpp src/house_component.cpp src/house_shell_polygon.cpp
            src/house_geometry_audit.cpp)
target_include_directories(sketchcad_core PUBLIC include)
target_link_libraries(sketchcad_core PRIVATE Ceres::ceres reflectcpp::reflectcpp)
enable_testing()
find_package(GTest REQUIRED)
include(GoogleTest)
add_executable(house_object_assets tools/house_object_assets.cpp)
target_link_libraries(house_object_assets PRIVATE sketchcad_core)
add_executable(house_decl_compile tools/house_decl_compile.cpp)
target_link_libraries(house_decl_compile PRIVATE sketchcad_core)

add_executable(sketch_test tests/sketch_test.cpp)
target_link_libraries(sketch_test PRIVATE sketchcad_core GTest::gtest_main)
gtest_discover_tests(sketch_test)
add_executable(document_test tests/document_test.cpp)
target_link_libraries(document_test PRIVATE sketchcad_core GTest::gtest_main)
gtest_discover_tests(document_test)
foreach(name ai_provider_test openai_provider_test model_builder_test project_io_test recovery_io_test autosave_schedule_test sketch_view_test sketch_tool_test constraint_test dimension_test
  constraint_diagnostics_test sketch_frame_test
  constraint_solver_test drag_test dimension_layout_test sketch_edit_test sketch_fillet_test sketch_profile_test spline_test image_trace_test ai_examples_test parameters_test script_model_test sketch_pattern_test sketch_import_test sketch_text_test sketch_fill_test assembly_solver_test gear_generator_test facade_layout_test house_plan_test house_levels_test house_project_io_test house_object_library_test house_plan_object_test house_materials_test agent_coordinator_test house_plan_wings_test house_semantic_anchors_test house_geometry_audit_test house_decl_expressions_test house_component_test house_component_eval_test house_component_decl_test house_shell_polygon_test)
  add_executable(${name} tests/${name}.cpp)
  target_link_libraries(${name} PRIVATE sketchcad_core GTest::gtest_main)
  gtest_discover_tests(${name})
endforeach()

target_compile_definitions(house_object_library_test PRIVATE SKETCHCAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(house_materials_test PRIVATE SKETCHCAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(house_component_test PRIVATE SKETCHCAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(project_io_test PRIVATE PROJECT_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
target_compile_definitions(house_project_io_test PRIVATE SKETCHCAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(recovery_io_test PRIVATE RECOVERY_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")

option(SKETCHCAD_BUILD_MODELING "Build experimental OCCT modeling" OFF)
option(SKETCHCAD_BUILD_APP "Build Qt Quick app" ON)
option(SKETCHCAD_BUILD_3D_SPIKE "Build experimental Linux GLX viewer" OFF)
option(SKETCHCAD_BUILD_FILAMENT "Build optional Filament desktop house renderer" OFF)
option(SKETCHCAD_BUILD_BLENDER_SPIKE "Build optional Blender/Cycles house render spike" OFF)
option(SKETCHCAD_BUILD_MITSUBA_EMBED "Link Mitsuba 3 C++ into the house photo backend" OFF)
set(SKETCHCAD_BLENDER_EXECUTABLE "" CACHE FILEPATH "Blender executable for the optional Cycles spike")
set(SKETCHCAD_MITSUBA_SOURCE "" CACHE PATH "Mitsuba 3 source tree for the optional C++ embed backend")
set(SKETCHCAD_MITSUBA_BUILD "" CACHE PATH "Mitsuba 3 source build directory for the optional C++ embed backend")
set(SKETCHCAD_OIDN_LIBRARY "" CACHE FILEPATH "OpenImageDenoise shared library for the optional C++ embed backend")
set(SKETCHCAD_FILAMENT_ROOT "" CACHE PATH "Filament SDK root (filament-v1.82.0-linux)")
set(SKETCHCAD_FILAMENT_LIBCXX_INCLUDE_DIR "" CACHE PATH "Optional libc++ include directory")
set(SKETCHCAD_FILAMENT_LIBCXX_LIBRARY_DIR "" CACHE PATH "Optional libc++ library directory")
if(SKETCHCAD_BUILD_3D_SPIKE AND NOT SKETCHCAD_BUILD_MODELING)
 message(FATAL_ERROR "SKETCHCAD_BUILD_3D_SPIKE requires SKETCHCAD_BUILD_MODELING")
endif()
if(SKETCHCAD_BUILD_MODELING)
 add_subdirectory(src/modeling)
endif()

if(SKETCHCAD_BUILD_APP)
 find_package(Qt6 6.5 REQUIRED COMPONENTS Quick QuickControls2 QuickTest Test Network)
 set(CMAKE_AUTOMOC ON)
 find_package(Qt6Keychain CONFIG QUIET)
 set(_sketchcad_fetched_qtkeychain OFF)
 if(NOT TARGET Qt6Keychain::Qt6Keychain)
  include(FetchContent)
  set(BUILD_WITH_QT6 ON CACHE BOOL "Build QtKeychain with Qt6" FORCE)
  set(BUILD_TEST_APPLICATION OFF CACHE BOOL "Build QtKeychain test app" FORCE)
  set(BUILD_TRANSLATIONS OFF CACHE BOOL "Build QtKeychain translations" FORCE)
  set(BUILD_QTQUICK_DEMO OFF CACHE BOOL "Build QtKeychain demo" FORCE)
  set(_sketchcad_build_testing ${BUILD_TESTING})
  set(_sketchcad_automoc ${CMAKE_AUTOMOC})
  if(DEFINED BUILD_SHARED_LIBS)
    set(_sketchcad_shared_defined ON)
    set(_sketchcad_shared_saved ${BUILD_SHARED_LIBS})
  else()
    set(_sketchcad_shared_defined OFF)
  endif()
  set(BUILD_TESTING OFF CACHE BOOL "Disable fetched dependency tests" FORCE)
  set(CMAKE_AUTOMOC OFF)
  # QtKeychain's CMakeLists declares its own BUILD_SHARED_LIBS option; keep the
  # fetched dependency static so it does not change this project's libraries.
  set(BUILD_SHARED_LIBS OFF)
  FetchContent_Declare(qtkeychain
    GIT_REPOSITORY https://github.com/frankosterfeld/qtkeychain.git
    GIT_TAG 0.16.0
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(qtkeychain)
  set(_sketchcad_fetched_qtkeychain ON)
  if(NOT _sketchcad_shared_defined)
    unset(BUILD_SHARED_LIBS CACHE)
    unset(BUILD_SHARED_LIBS)
  elseif(_sketchcad_shared_saved)
    set(BUILD_SHARED_LIBS ${_sketchcad_shared_saved})
  endif()
  set(CMAKE_AUTOMOC ${_sketchcad_automoc})
  set(BUILD_TESTING ${_sketchcad_build_testing} CACHE BOOL "Build project tests" FORCE)
 endif()
 if(TARGET qt6keychain AND NOT TARGET Qt6Keychain::Qt6Keychain)
  add_library(Qt6Keychain::Qt6Keychain ALIAS qt6keychain)
 endif()
 if(_sketchcad_fetched_qtkeychain AND TARGET qt6keychain)
  # A project configured with -Werror must not make third-party warnings fatal.
  if(MSVC)
   target_compile_options(qt6keychain PRIVATE /WX-)
  else()
   target_compile_options(qt6keychain PRIVATE -Wno-error)
  endif()
 endif()
 add_library(sketchcad_settings app/ai/ai_key.cpp app/ai/ai_key.h
   app/ai/ai_settings.cpp app/ai/ai_settings.h
   app/ai/keychain_secret_store.cpp app/ai/keychain_secret_store.h)
 target_include_directories(sketchcad_settings PUBLIC app/ai)
 target_link_libraries(sketchcad_settings PUBLIC Qt6::Core Qt6Keychain::Qt6Keychain)
 add_executable(ai_settings_test tests/ai_settings_test.cpp)
 target_link_libraries(ai_settings_test PRIVATE sketchcad_settings Qt6::Test)
 add_test(NAME ai_settings_test COMMAND ai_settings_test)
 set_tests_properties(ai_settings_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
 set(SKETCHCAD_QML app/Main.qml app/SketchViewport.qml app/DimensionEditor.qml
   app/Inspector.qml app/Theme.qml app/Help.qml app/HelpPopup.qml app/RecoveryDialog.qml
   app/PartPane.qml app/AssemblyPane.qml app/DrawingPane.qml app/ScriptDialog.qml app/ScriptPreview.qml
  app/SettingsDialog.qml app/HousePane.qml app/HouseObjectParameters.qml
  app/RenderPane.qml app/AiChatPanel.qml app/ViewCube.qml app/MaterialsPane.qml)
 file(GLOB SKETCHCAD_ICONS CONFIGURE_DEPENDS app/icons/*.svg)
 add_library(sketchcad_controller app/project_session.cpp app/project_file.cpp app/recovery_store.cpp app/recovery_coordinator.cpp app/sketch_controller.cpp
  app/sketch_controller.h app/plugins/plugin_registry.cpp app/plugins/plugin_registry.h)
 target_include_directories(sketchcad_controller PUBLIC app)
 target_link_libraries(sketchcad_controller PUBLIC sketchcad_core Qt6::Core Qt6::Qml)
 add_executable(plugin_registry_test tests/plugin_registry_test.cpp)
 target_link_libraries(plugin_registry_test PRIVATE sketchcad_controller Qt6::Test)
 add_test(NAME plugin_registry_test COMMAND plugin_registry_test)
 add_executable(project_session_test tests/project_session_test.cpp)
 target_link_libraries(project_session_test PRIVATE sketchcad_controller Qt6::Test)
 add_test(NAME project_session_test COMMAND project_session_test)
 add_executable(recovery_helper tests/recovery_helper.cpp)
 target_link_libraries(recovery_helper PRIVATE sketchcad_controller)
 add_executable(recovery_store_test tests/recovery_store_test.cpp)
 target_link_libraries(recovery_store_test PRIVATE sketchcad_controller Qt6::Test)
 target_compile_definitions(recovery_store_test PRIVATE RECOVERY_HELPER="$<TARGET_FILE:recovery_helper>")
 add_dependencies(recovery_store_test recovery_helper)
 add_test(NAME recovery_store_test COMMAND recovery_store_test)
 add_executable(recovery_coordinator_test tests/recovery_coordinator_test.cpp)
 target_link_libraries(recovery_coordinator_test PRIVATE sketchcad_controller Qt6::Test)
 target_compile_definitions(recovery_coordinator_test PRIVATE RECOVERY_HELPER="$<TARGET_FILE:recovery_helper>")
 add_dependencies(recovery_coordinator_test recovery_helper)
 add_test(NAME recovery_coordinator_test COMMAND recovery_coordinator_test)
 add_executable(project_file_test tests/project_file_test.cpp)
 target_link_libraries(project_file_test PRIVATE sketchcad_controller Qt6::Test)
 add_test(NAME project_file_test COMMAND project_file_test)
 add_executable(sketch_controller_test tests/sketch_controller_test.cpp)
 target_link_libraries(sketch_controller_test PRIVATE sketchcad_controller
  Qt6::Test)
 add_test(NAME sketch_controller_test COMMAND sketch_controller_test)
 qt_add_executable(sketchcad app/main.cpp)
 target_link_libraries(sketchcad PRIVATE sketchcad_controller sketchcad_settings
  Qt6::Quick Qt6::QuickControls2)
 qt_add_resources(sketchcad "qml" PREFIX "/" BASE app
   FILES ${SKETCHCAD_QML} ${SKETCHCAD_ICONS})
 # Part mode: the OCCT pane loads only when the optional backend is linked in;
 # plain 2D builds keep the same Main.qml without the `part` context property.
 if(TARGET sketchcad_part)
  target_link_libraries(sketchcad PRIVATE sketchcad_part)
  target_compile_definitions(sketchcad PRIVATE SKETCHCAD_WITH_MODELING)
  add_library(sketchcad_house app/house/house_controller.cpp app/house/house_controller.h
    app/house/house_plugin.cpp app/house/house_plugin.h
    app/house/house_ai_worker.cpp app/house/house_ai_worker.h
    app/house/house_ai_plan.cpp app/house/house_ai_plan.h
    app/house/house_ai_reference.cpp app/house/house_ai_reference.h
    app/house/house_model_writer.cpp app/house/house_model_writer.h
    app/house/house_ai_agent.cpp app/house/house_ai_agent.h
    app/house/house_ai_judge.cpp app/house/house_ai_judge.h
    app/house/house_ai_review.cpp app/house/house_ai_review.h
    app/photo/photo_render_backend.cpp app/photo/photo_render_backend.h
    app/photo/photo_render_controller.cpp app/photo/photo_render_controller.h
    app/house/house_ai_types.h
    app/house/house_object_builder.cpp app/house/house_object_builder.h
    app/house/house_component_builder.cpp app/house/house_component_builder.h
    app/house/house_component_audit.cpp app/house/house_component_audit.h
    app/house/house_measurement.cpp app/house/house_measurement.h
    app/house/house_component_catalog.cpp app/house/house_component_catalog.h
    app/house/house_component_eval.cpp app/house/house_component_eval.h
    app/house/house_component_style.cpp app/house/house_component_style.h
    app/materials/materials_controller.cpp app/materials/materials_controller.h
    app/materials/materials_plugin.cpp app/materials/materials_plugin.h)
  target_include_directories(sketchcad_house PUBLIC app PRIVATE app/ai)
  target_compile_definitions(sketchcad_house PRIVATE SKETCHCAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(sketchcad_house PUBLIC sketchcad_part sketchcad_viewer3d
    sketchcad_modeling sketchcad_core Qt6::Gui Qt6::Quick)
  target_link_libraries(sketchcad PRIVATE sketchcad_house)
  target_compile_definitions(sketchcad PRIVATE SKETCHCAD_WITH_HOUSE)
  add_executable(house_ai_agent_test tests/house_ai_agent_test.cpp)
  target_link_libraries(house_ai_agent_test PRIVATE sketchcad_house Qt6::Test)
  add_test(NAME house_ai_agent_test COMMAND house_ai_agent_test)
  set_tests_properties(house_ai_agent_test PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen")
  add_executable(house_ai_plan_test tests/house_ai_plan_test.cpp)
  target_link_libraries(house_ai_plan_test PRIVATE sketchcad_house Qt6::Test)
  target_compile_definitions(house_ai_plan_test PRIVATE
   SKETCHCAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME house_ai_plan_test COMMAND house_ai_plan_test)
  set_tests_properties(house_ai_plan_test PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen")
  add_executable(house_controller_test tests/house_controller_test.cpp)
  target_link_libraries(house_controller_test PRIVATE sketchcad_house Qt6::Test)
  target_compile_definitions(house_controller_test PRIVATE
   SKETCHCAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME house_controller_test COMMAND house_controller_test)
  add_executable(photo_render_controller_test tests/photo_render_controller_test.cpp)
  target_link_libraries(photo_render_controller_test PRIVATE sketchcad_house
    Qt6::Test Qt6::Gui)
  target_compile_definitions(photo_render_controller_test PRIVATE
    SKETCHCAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME photo_render_controller_test COMMAND photo_render_controller_test)
  set_tests_properties(photo_render_controller_test PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen")
  add_executable(house_object_builder_test tests/house_object_builder_test.cpp)
  target_link_libraries(house_object_builder_test PRIVATE sketchcad_house GTest::gtest_main)
  target_compile_definitions(house_object_builder_test PRIVATE
   SKETCHCAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME house_object_builder_test COMMAND house_object_builder_test)
  add_executable(house_component_builder_test tests/house_component_builder_test.cpp)
  target_link_libraries(house_component_builder_test PRIVATE sketchcad_house GTest::gtest_main)
  target_compile_definitions(house_component_builder_test PRIVATE
   SKETCHCAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME house_component_builder_test COMMAND house_component_builder_test)
  add_executable(house_component_library_test tests/house_component_library_test.cpp)
  target_link_libraries(house_component_library_test PRIVATE sketchcad_house GTest::gtest_main)
  target_compile_definitions(house_component_library_test PRIVATE
   SKETCHCAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME house_component_library_test COMMAND house_component_library_test)
  add_executable(house_component_use_test tests/house_component_use_test.cpp)
  target_link_libraries(house_component_use_test PRIVATE sketchcad_house GTest::gtest_main)
  target_compile_definitions(house_component_use_test PRIVATE
   SKETCHCAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME house_component_use_test COMMAND house_component_use_test)
  add_executable(house_component_audit_test tests/house_component_audit_test.cpp)
  target_link_libraries(house_component_audit_test PRIVATE sketchcad_house GTest::gtest_main)
  target_compile_definitions(house_component_audit_test PRIVATE
   SKETCHCAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME house_component_audit_test COMMAND house_component_audit_test)
  set_tests_properties(house_controller_test PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen")
  add_executable(materials_qml_test tests/materials_qml_test.cpp)
  target_link_libraries(materials_qml_test PRIVATE sketchcad_house Qt6::Test
    Qt6::Qml Qt6::Quick)
  target_compile_definitions(materials_qml_test PRIVATE
    SKETCHCAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME materials_qml_test COMMAND materials_qml_test)
  set_tests_properties(materials_qml_test PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen")
  add_executable(house_qml_test tests/house_qml_test.cpp)
  target_link_libraries(house_qml_test PRIVATE sketchcad_house sketchcad_part
    sketchcad_controller sketchcad_viewer3d Qt6::Quick Qt6::QuickControls2 Qt6::Test)
  qt_add_resources(house_qml_test "house_test_qml" PREFIX "/" BASE app
    FILES ${SKETCHCAD_QML} ${SKETCHCAD_ICONS})
  add_test(NAME house_qml_test COMMAND house_qml_test)
  set_tests_properties(house_qml_test PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
 endif()
 add_library(sketchcad_ai_http app/ai/qt_http_transport.cpp app/ai/qt_http_transport.h)
 target_link_libraries(sketchcad_ai_http PUBLIC sketchcad_core Qt6::Network)
 if(TARGET sketchcad_house)
  target_link_libraries(sketchcad_house PUBLIC sketchcad_ai_http sketchcad_settings)
 endif()
 if(SKETCHCAD_BUILD_MITSUBA_EMBED)
  if(NOT TARGET sketchcad_house)
   message(FATAL_ERROR "SKETCHCAD_BUILD_MITSUBA_EMBED requires the house target (modeling build)")
  endif()
  if(NOT SKETCHCAD_MITSUBA_SOURCE OR NOT SKETCHCAD_MITSUBA_BUILD)
   message(FATAL_ERROR "SKETCHCAD_BUILD_MITSUBA_EMBED requires SKETCHCAD_MITSUBA_SOURCE and SKETCHCAD_MITSUBA_BUILD")
  endif()
  find_package(ZLIB REQUIRED)
  add_library(sketchcad_mitsuba_embed STATIC
    app/photo/mitsuba_embed.cpp app/photo/mitsuba_embed.h
    app/photo/mitsuba_scene.cpp app/photo/mitsuba_scene.h)
  target_compile_features(sketchcad_mitsuba_embed PRIVATE cxx_std_17)
  target_compile_definitions(sketchcad_mitsuba_embed PRIVATE MI_ENABLE_EMBREE=1 LITTLE_ENDIAN)
  target_include_directories(sketchcad_mitsuba_embed PRIVATE
   "${CMAKE_CURRENT_SOURCE_DIR}/app"
   "${CMAKE_CURRENT_SOURCE_DIR}/third_party/cgltf"
   "${SKETCHCAD_MITSUBA_SOURCE}/include"
   "${SKETCHCAD_MITSUBA_BUILD}/include"
   "${SKETCHCAD_MITSUBA_SOURCE}/ext/tinyformat"
   "${SKETCHCAD_MITSUBA_SOURCE}/ext/embree/include"
   "${SKETCHCAD_MITSUBA_SOURCE}/ext/nanobind/ext/robin_map/include"
   "${SKETCHCAD_MITSUBA_SOURCE}/ext/struct-jit/include"
   "${SKETCHCAD_MITSUBA_SOURCE}/ext/drjit/include"
   "${SKETCHCAD_MITSUBA_SOURCE}/ext/drjit/ext/drjit-core/include"
   "${SKETCHCAD_MITSUBA_SOURCE}/ext/drjit/ext/drjit-core/ext/lz4"
   "${SKETCHCAD_MITSUBA_SOURCE}/ext/drjit/ext/drjit-core/ext/nanothread/include")
  target_compile_options(sketchcad_mitsuba_embed PRIVATE
   -O3 -DNDEBUG -fPIE -fvisibility=default -march=native
   -Wall -Wextra -Wno-unused-local-typedefs -fno-math-errno
   -ffp-contract=fast -fno-trapping-math -mtls-dialect=gnu2
   -Wdouble-promotion -fno-strict-aliasing)
  set_target_properties(sketchcad_mitsuba_embed PROPERTIES POSITION_INDEPENDENT_CODE ON)
  target_link_libraries(sketchcad_mitsuba_embed PRIVATE
   Qt6::Core Qt6::Gui reflectcpp::reflectcpp
   "${SKETCHCAD_MITSUBA_BUILD}/libmitsuba.so"
   "${SKETCHCAD_MITSUBA_BUILD}/libpugixml.so"
   "${SKETCHCAD_MITSUBA_BUILD}/libpng-mitsuba.so"
   "${SKETCHCAD_MITSUBA_BUILD}/libjpeg-mitsuba.so"
   "${SKETCHCAD_MITSUBA_BUILD}/libIlmImf-mitsuba.so"
   "${SKETCHCAD_MITSUBA_BUILD}/libImath-mitsuba.so"
   "${SKETCHCAD_MITSUBA_BUILD}/libHalf-mitsuba.so"
   "${SKETCHCAD_MITSUBA_BUILD}/libIexMath-mitsuba.so"
   "${SKETCHCAD_MITSUBA_BUILD}/libIlmThread-mitsuba.so"
   "${SKETCHCAD_MITSUBA_BUILD}/libIex-mitsuba.so"
   "${SKETCHCAD_MITSUBA_BUILD}/libstruct-jit.so"
   "${SKETCHCAD_MITSUBA_BUILD}/ext/drjit/drjit/libdrjit-extra.so"
   "${SKETCHCAD_MITSUBA_BUILD}/ext/drjit/drjit/libdrjit-core.so"
   "${SKETCHCAD_MITSUBA_BUILD}/libnanothread.so"
   "${SKETCHCAD_MITSUBA_BUILD}/libembree3.so"
   ZLIB::ZLIB dl m)
  if(SKETCHCAD_OIDN_LIBRARY)
   if(NOT EXISTS "${SKETCHCAD_OIDN_LIBRARY}")
    message(FATAL_ERROR "SKETCHCAD_OIDN_LIBRARY does not exist: ${SKETCHCAD_OIDN_LIBRARY}")
   endif()
   target_compile_definitions(sketchcad_mitsuba_embed PRIVATE SKETCHCAD_WITH_OIDN=1)
   target_include_directories(sketchcad_mitsuba_embed PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/oidn")
   target_link_libraries(sketchcad_mitsuba_embed PRIVATE "${SKETCHCAD_OIDN_LIBRARY}")
   message(STATUS "Mitsuba C++ embed OIDN: ${SKETCHCAD_OIDN_LIBRARY}")
  endif()
  target_link_libraries(sketchcad_house PUBLIC sketchcad_mitsuba_embed)
  target_compile_definitions(sketchcad_house PUBLIC SKETCHCAD_WITH_MITSUBA_EMBED=1)
  message(STATUS "Mitsuba 3 C++ embed enabled: ${SKETCHCAD_MITSUBA_BUILD}")
  add_executable(mitsuba_embed_test tests/mitsuba_embed_test.cpp)
  target_link_libraries(mitsuba_embed_test PRIVATE sketchcad_house Qt6::Test)
  add_test(NAME mitsuba_embed_test COMMAND mitsuba_embed_test)
  set_tests_properties(mitsuba_embed_test PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen")
 endif()
 if(SKETCHCAD_BUILD_FILAMENT)
  if(NOT TARGET sketchcad_house)
   message(STATUS "SKETCHCAD_BUILD_FILAMENT requires the house target; Filament renderer skipped")
  else()
   if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "SKETCHCAD_BUILD_FILAMENT requires Clang for its libc++-isolated target")
   endif()
   if(NOT SKETCHCAD_FILAMENT_ROOT)
    message(FATAL_ERROR "SKETCHCAD_BUILD_FILAMENT requires SKETCHCAD_FILAMENT_ROOT")
   endif()
   set(_filament_include "${SKETCHCAD_FILAMENT_ROOT}/include")
   set(_filament_libdir "${SKETCHCAD_FILAMENT_ROOT}/lib/x86_64")
   if(NOT EXISTS "${_filament_include}/filament/Engine.h" OR
      NOT EXISTS "${_filament_libdir}/libfilament.a")
    message(FATAL_ERROR "SKETCHCAD_FILAMENT_ROOT does not contain the Filament Linux SDK: ${SKETCHCAD_FILAMENT_ROOT}")
   endif()
   if(NOT EXISTS "${SKETCHCAD_FILAMENT_ROOT}/bin/matc")
    message(FATAL_ERROR "Filament material compiler matc is missing from ${SKETCHCAD_FILAMENT_ROOT}/bin")
   endif()
   set(_libcxx_paths)
   if(SKETCHCAD_FILAMENT_LIBCXX_LIBRARY_DIR)
    list(APPEND _libcxx_paths "${SKETCHCAD_FILAMENT_LIBCXX_LIBRARY_DIR}")
   endif()
   find_library(SKETCHCAD_FILAMENT_LIBCXX_LIBRARY NAMES c++ PATHS ${_libcxx_paths})
   find_library(SKETCHCAD_FILAMENT_LIBCXXABI_LIBRARY NAMES c++abi PATHS ${_libcxx_paths})
   if(NOT SKETCHCAD_FILAMENT_LIBCXX_LIBRARY OR NOT SKETCHCAD_FILAMENT_LIBCXXABI_LIBRARY)
    message(FATAL_ERROR "libc++/libc++abi not found; pass SKETCHCAD_FILAMENT_LIBCXX_LIBRARY_DIR or install libc++ development files")
   endif()

   set(_filament_hdri "${CMAKE_CURRENT_SOURCE_DIR}/assets/hdri/kloofendal_48d_partly_cloudy_puresky_1k.hdr")
   set(_filament_hdri_dir "${CMAKE_CURRENT_BINARY_DIR}/assets/hdri")
   file(COPY "${_filament_hdri}" DESTINATION "${_filament_hdri_dir}")
   set(_filament_hdri_build "${_filament_hdri_dir}/kloofendal_48d_partly_cloudy_puresky_1k.hdr")
   set(_filament_material_src "${CMAKE_CURRENT_SOURCE_DIR}/assets/filament/house_surface.mat")
   set(_filament_material "${CMAKE_CURRENT_BINARY_DIR}/house_surface.filamat")
   add_custom_command(
    OUTPUT "${_filament_material}"
    COMMAND "${SKETCHCAD_FILAMENT_ROOT}/bin/matc" -a opengl -p desktop
            -o "${_filament_material}" "${_filament_material_src}"
    DEPENDS "${_filament_material_src}"
    COMMENT "Compiling Filament house material"
    VERBATIM)
   add_custom_target(sketchcad_house_filament_material DEPENDS "${_filament_material}")

   add_library(sketchcad_house_filament SHARED
    app/house/house_filament_renderer.cpp app/house/house_filament_abi.h)
   target_include_directories(sketchcad_house_filament PRIVATE
    app/house "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${_filament_include}" "${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb")
   target_compile_definitions(sketchcad_house_filament PRIVATE
    SKETCHCAD_FILAMENT_MATERIAL="${_filament_material}"
    SKETCHCAD_HDRI_PATH="${_filament_hdri_build}")
   add_dependencies(sketchcad_house_filament sketchcad_house_filament_material)
   if(SKETCHCAD_FILAMENT_LIBCXX_INCLUDE_DIR)
    target_compile_options(sketchcad_house_filament PRIVATE
     -nostdinc++ -isystem "${SKETCHCAD_FILAMENT_LIBCXX_INCLUDE_DIR}")
   else()
    target_compile_options(sketchcad_house_filament PRIVATE -stdlib=libc++)
   endif()
   target_link_options(sketchcad_house_filament PRIVATE -stdlib=libc++)
   if(SKETCHCAD_FILAMENT_LIBCXX_LIBRARY_DIR)
    target_link_options(sketchcad_house_filament PRIVATE
     "-L${SKETCHCAD_FILAMENT_LIBCXX_LIBRARY_DIR}"
     "-Wl,-rpath,${SKETCHCAD_FILAMENT_LIBCXX_LIBRARY_DIR}")
   endif()
   target_link_libraries(sketchcad_house_filament PRIVATE
    "${_filament_libdir}/libfilament-iblprefilter.a"
    "${_filament_libdir}/libfilament.a"
    "${_filament_libdir}/libbackend.a"
    "${_filament_libdir}/libfilaflat.a"
    "${_filament_libdir}/libfilabridge.a"
    "${_filament_libdir}/libutils.a"
    "${_filament_libdir}/libzstd.a"
    "${_filament_libdir}/libsmol-v.a"
    "${_filament_libdir}/libbluegl.a"
    "${_filament_libdir}/libbluevk.a"
    "${_filament_libdir}/libwebgpu_dawn.a"
    "${_filament_libdir}/libstb.a"
    "${SKETCHCAD_FILAMENT_LIBCXX_LIBRARY}"
    "${SKETCHCAD_FILAMENT_LIBCXXABI_LIBRARY}"
    EGL GL X11 xcb dl pthread)

   add_library(sketchcad_house_filament_image STATIC
    app/house/house_filament_image.cpp app/house/house_filament_image.h
    app/house/house_filament_abi.h)
   target_include_directories(sketchcad_house_filament_image PUBLIC app)
   target_compile_definitions(sketchcad_house_filament_image PRIVATE
    SKETCHCAD_HDRI_PATH="${_filament_hdri_build}")
   target_link_libraries(sketchcad_house_filament_image PUBLIC
    sketchcad_house_filament sketchcad_core Qt6::Gui)
   target_link_libraries(sketchcad_house PUBLIC sketchcad_house_filament_image)
   target_compile_definitions(sketchcad_house PRIVATE SKETCHCAD_WITH_FILAMENT)
   target_compile_definitions(sketchcad PRIVATE SKETCHCAD_WITH_FILAMENT)

   add_executable(house_filament_test tests/house_filament_test.cpp)
   target_link_libraries(house_filament_test PRIVATE
    sketchcad_house_filament_image sketchcad_house sketchcad_core
    Qt6::Test Qt6::Gui)
   target_compile_definitions(house_filament_test PRIVATE
    SKETCHCAD_TEST_OUTPUT_DIR="${CMAKE_CURRENT_BINARY_DIR}/filament"
    SKETCHCAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
   find_program(XVFB_RUN_EXECUTABLE xvfb-run)
   if(XVFB_RUN_EXECUTABLE)
    add_test(NAME house_filament_test COMMAND
     ${XVFB_RUN_EXECUTABLE} -a -s "-screen 0 1280x800x24 +extension GLX +render"
     $<TARGET_FILE:house_filament_test>)
    set_tests_properties(house_filament_test PROPERTIES
     ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1" TIMEOUT 180)
   else()
    message(STATUS "xvfb-run not found; house_filament_test built without a CTest entry")
   endif()
  endif()
 endif()
 if(SKETCHCAD_BUILD_BLENDER_SPIKE)
  if(NOT TARGET sketchcad_house)
   message(FATAL_ERROR "SKETCHCAD_BUILD_BLENDER_SPIKE requires the house target (modeling build)")
  endif()
  set(_blender_executable "${SKETCHCAD_BLENDER_EXECUTABLE}")
  if(NOT _blender_executable)
   find_program(_found_blender blender)
   set(_blender_executable "${_found_blender}")
  endif()
  if(NOT _blender_executable OR NOT EXISTS "${_blender_executable}")
   message(FATAL_ERROR "SKETCHCAD_BUILD_BLENDER_SPIKE needs SKETCHCAD_BLENDER_EXECUTABLE pointing to Blender")
  endif()
  message(STATUS "Blender/Cycles spike enabled: ${_blender_executable}")
  target_compile_definitions(sketchcad_house PRIVATE
   SKETCHCAD_BLENDER_EXECUTABLE="${_blender_executable}"
   SKETCHCAD_BLENDER_SCRIPT="${CMAKE_CURRENT_SOURCE_DIR}/tools/blender/render_house_scene.py")
  add_executable(house_blender_test tests/house_blender_test.cpp)
  target_link_libraries(house_blender_test PRIVATE sketchcad_house Qt6::Test Qt6::Gui)
  target_compile_definitions(house_blender_test PRIVATE
   SKETCHCAD_TEST_OUTPUT_DIR="${CMAKE_CURRENT_BINARY_DIR}/blender"
   SKETCHCAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
   SKETCHCAD_BLENDER_EXECUTABLE="${_blender_executable}"
   SKETCHCAD_BLENDER_SCRIPT="${CMAKE_CURRENT_SOURCE_DIR}/tools/blender/render_house_scene.py")
  add_test(NAME house_blender_test COMMAND house_blender_test)
  set_tests_properties(house_blender_test PROPERTIES TIMEOUT 900)
 endif()
 if(TARGET sketchcad_house)
  add_executable(house_component_eval tools/house_component_eval.cpp)
  target_link_libraries(house_component_eval PRIVATE sketchcad_house Qt6::Core)
  add_test(NAME house_component_eval_baseline
   COMMAND $<TARGET_FILE:house_component_eval>
    --measurements
    ${CMAKE_CURRENT_SOURCE_DIR}/examples/house-measurements/brown-cottage.json)
  set_tests_properties(house_component_eval_baseline PROPERTIES
   PASS_REGULAR_EXPRESSION "\"dimensions_match\": true")
  add_executable(house_ai_live tools/house_ai_live.cpp)
  target_include_directories(house_ai_live PRIVATE app/ai)
  target_link_libraries(house_ai_live PRIVATE sketchcad_house sketchcad_ai_http sketchcad_settings Qt6::Core Qt6::Gui)
  if(TARGET house_filament_test AND XVFB_RUN_EXECUTABLE)
   add_test(NAME house_ai_live_render_only_filament
    COMMAND ${XVFB_RUN_EXECUTABLE} -a -s "-screen 0 1280x800x24 +extension GLX +render"
     $<TARGET_FILE:house_ai_live>
     --render-only
     ${CMAKE_CURRENT_SOURCE_DIR}/examples/photo-house-gable-carport.house
     --outdir ${CMAKE_CURRENT_BINARY_DIR}/house-ai-live-render)
   set_tests_properties(house_ai_live_render_only_filament PROPERTIES
    ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1" TIMEOUT 180)
  endif()
 endif()
 add_executable(ai_smoke app/ai/main.cpp)
 target_link_libraries(ai_smoke PRIVATE sketchcad_ai_http)
 if(TARGET sketchcad_part)
  add_library(sketchcad_ai app/ai/ai_controller.cpp app/ai/ai_controller.h
    app/ai/reference_trace.cpp
    app/ai/reference_trace.h app/ai/part_snapshot.cpp
    app/ai/part_snapshot.h)
  target_include_directories(sketchcad_ai PUBLIC app/ai)
  target_link_libraries(sketchcad_ai PUBLIC sketchcad_ai_http sketchcad_part
    sketchcad_modeling sketchcad_settings Qt6::Gui)
  if(TARGET house_qml_test)
   target_link_libraries(house_qml_test PRIVATE sketchcad_ai)
  endif()
  target_link_libraries(sketchcad PRIVATE sketchcad_ai)
  add_executable(ai_controller_test tests/ai_controller_test.cpp)
  target_link_libraries(ai_controller_test PRIVATE sketchcad_ai Qt6::Test)
  add_test(NAME ai_controller_test COMMAND ai_controller_test)
  add_executable(reference_trace_test tests/reference_trace_test.cpp)
  target_link_libraries(reference_trace_test PRIVATE sketchcad_ai Qt6::Test)
  add_test(NAME reference_trace_test COMMAND reference_trace_test)
  set_tests_properties(reference_trace_test PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen")
  add_executable(part_snapshot_test tests/part_snapshot_test.cpp)
  target_link_libraries(part_snapshot_test PRIVATE sketchcad_ai Qt6::Test)
  add_test(NAME part_snapshot_test COMMAND part_snapshot_test)
  set_tests_properties(part_snapshot_test PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen")
 endif()
 if(TARGET sketchcad_ai AND TARGET sketchcad_house)
  add_library(sketchcad_coordinator app/ai/coordinator_controller.cpp
    app/ai/coordinator_controller.h app/ai/coordinator_worker.cpp
    app/ai/coordinator_worker.h)
  target_include_directories(sketchcad_coordinator PUBLIC app/ai)
  target_link_libraries(sketchcad_coordinator PUBLIC sketchcad_ai
    sketchcad_house Qt6::Gui)
  target_link_libraries(sketchcad PRIVATE sketchcad_coordinator)
  target_compile_definitions(sketchcad PRIVATE SKETCHCAD_WITH_COORDINATOR)
 endif()
 if(TARGET sketchcad_modeling)
  target_link_libraries(ai_smoke PRIVATE sketchcad_modeling)
  target_compile_definitions(ai_smoke PRIVATE SKETCHCAD_AI_MODELING)
 endif()
 add_executable(qml_test tests/qml_test.cpp)
 target_link_libraries(qml_test PRIVATE sketchcad_controller Qt6::Quick
  Qt6::QuickControls2 Qt6::QuickTest Qt6::Test)
 qt_add_resources(qml_test "test_qml" PREFIX "/" BASE app
  FILES ${SKETCHCAD_QML} ${SKETCHCAD_ICONS})
 if(TARGET sketchcad_part)
  add_executable(part_workflow_qml_test tests/part_workflow_qml_test.cpp)
  target_link_libraries(part_workflow_qml_test PRIVATE sketchcad_part sketchcad_ai
    Qt6::QuickControls2 Qt6::Test)
  qt_add_resources(part_workflow_qml_test "part_test_qml" PREFIX "/" BASE app
    FILES ${SKETCHCAD_QML} ${SKETCHCAD_ICONS})
  add_test(NAME part_workflow_qml_test COMMAND part_workflow_qml_test)
  set_tests_properties(part_workflow_qml_test PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
  add_executable(coordinator_qml_test tests/coordinator_qml_test.cpp)
  target_link_libraries(coordinator_qml_test PRIVATE sketchcad_part sketchcad_ai
    Qt6::QuickControls2 Qt6::Test)
  qt_add_resources(coordinator_qml_test "coordinator_test_qml" PREFIX "/" BASE app
    FILES ${SKETCHCAD_QML} ${SKETCHCAD_ICONS})
  add_test(NAME coordinator_qml_test COMMAND coordinator_qml_test)
  set_tests_properties(coordinator_qml_test PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
 endif()
 add_test(NAME qml_test COMMAND qml_test)
 set_tests_properties(qml_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 60)
 add_test(NAME qml_smoke COMMAND sketchcad --smoke --recovery-root ${CMAKE_CURRENT_BINARY_DIR}/smoke-recovery)
 set_tests_properties(qml_smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 15)
endif()

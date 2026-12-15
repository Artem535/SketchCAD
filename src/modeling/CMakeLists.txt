set(SKETCHCAD_OCCT_COMPONENTS FoundationClasses ModelingData ModelingAlgorithms)
 if(SKETCHCAD_BUILD_3D_SPIKE)
  list(APPEND SKETCHCAD_OCCT_COMPONENTS Visualization)
 endif()
 find_package(OpenCASCADE 8.0.0 EXACT REQUIRED COMPONENTS ${SKETCHCAD_OCCT_COMPONENTS})
 # STEP export lives in TKDESTEP (DataExchange). The vcpkg package ships the
 # library but not the OCAF targets that the DataExchange component would pull
 # in, so link the archive directly.
 find_library(TKDESTEP_LIBRARY NAMES TKDESTEP HINTS ${OpenCASCADE_LIBRARY_DIR} NO_DEFAULT_PATH)
 find_library(TKXSBASE_LIBRARY NAMES TKXSBase HINTS ${OpenCASCADE_LIBRARY_DIR} NO_DEFAULT_PATH)
 find_library(TKDESTL_LIBRARY NAMES TKDESTL HINTS ${OpenCASCADE_LIBRARY_DIR} NO_DEFAULT_PATH)
 add_library(sketchcad_modeling extrusion.cpp part_rebuild.cpp script_build.cpp three_mf.cpp assembly_geometry.cpp sketch_offset.cpp assembly_interference.cpp)
 target_include_directories(sketchcad_modeling PUBLIC ${PROJECT_SOURCE_DIR}/include)
 target_include_directories(sketchcad_modeling SYSTEM PUBLIC ${OpenCASCADE_INCLUDE_DIR})
 if(TKDESTEP_LIBRARY AND TKXSBASE_LIBRARY)
  target_compile_definitions(sketchcad_modeling PRIVATE SKETCHCAD_HAS_STEP=1)
endif()
target_link_libraries(sketchcad_modeling PUBLIC sketchcad_core
   ${TKDESTEP_LIBRARY} ${TKXSBASE_LIBRARY} ${TKDESTL_LIBRARY}
   TKernel TKMath TKG2d TKG3d TKGeomBase TKBRep TKGeomAlgo TKTopAlgo TKPrim TKBO
   TKBool TKFillet TKOffset TKMesh TKShHealing)
 add_executable(extrusion_test ${PROJECT_SOURCE_DIR}/tests/extrusion_test.cpp)
 target_link_libraries(extrusion_test PRIVATE sketchcad_modeling GTest::gtest_main)
 gtest_discover_tests(extrusion_test)
 add_executable(part_rebuild_test ${PROJECT_SOURCE_DIR}/tests/part_rebuild_test.cpp)
 target_link_libraries(part_rebuild_test PRIVATE sketchcad_modeling GTest::gtest_main)
 gtest_discover_tests(part_rebuild_test)
 add_executable(model_builder_geometry_test ${PROJECT_SOURCE_DIR}/tests/model_builder_geometry_test.cpp)
 target_link_libraries(model_builder_geometry_test PRIVATE sketchcad_modeling GTest::gtest_main)
 gtest_discover_tests(model_builder_geometry_test)
 add_executable(spline_geometry_test ${PROJECT_SOURCE_DIR}/tests/spline_geometry_test.cpp)
 target_link_libraries(spline_geometry_test PRIVATE sketchcad_modeling GTest::gtest_main)
 gtest_discover_tests(spline_geometry_test)
 add_executable(sketch_offset_test ${PROJECT_SOURCE_DIR}/tests/sketch_offset_test.cpp)
 target_link_libraries(sketch_offset_test PRIVATE sketchcad_modeling GTest::gtest_main)
 gtest_discover_tests(sketch_offset_test)
 add_executable(part_primitive_test ${PROJECT_SOURCE_DIR}/tests/part_primitive_test.cpp)
 target_link_libraries(part_primitive_test PRIVATE sketchcad_modeling GTest::gtest_main)
 gtest_discover_tests(part_primitive_test)
 add_executable(script_build_test ${PROJECT_SOURCE_DIR}/tests/script_build_test.cpp)
 target_link_libraries(script_build_test PRIVATE sketchcad_modeling GTest::gtest_main)
 gtest_discover_tests(script_build_test)
 add_executable(assembly_geometry_test ${PROJECT_SOURCE_DIR}/tests/assembly_geometry_test.cpp)
 target_link_libraries(assembly_geometry_test PRIVATE sketchcad_modeling GTest::gtest_main)
 gtest_discover_tests(assembly_geometry_test)
add_executable(ai_hidden_eval_test ${PROJECT_SOURCE_DIR}/tests/ai_hidden_eval_test.cpp)
target_link_libraries(ai_hidden_eval_test PRIVATE sketchcad_modeling GTest::gtest_main)
target_compile_definitions(ai_hidden_eval_test PRIVATE
  SKETCHCAD_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
gtest_discover_tests(ai_hidden_eval_test)
if(SKETCHCAD_BUILD_3D_SPIKE)
 if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  message(FATAL_ERROR "The experimental viewer currently requires Linux/X11 GLX")
 endif()
 find_package(Qt6 6.5 REQUIRED COMPONENTS Quick QuickControls2 OpenGL Test Concurrent)
 find_package(OpenGL REQUIRED)
 set(CMAKE_AUTOMOC ON)
 add_library(sketchcad_viewer3d ${PROJECT_SOURCE_DIR}/app/viewer3d/cad_view.cpp
   ${PROJECT_SOURCE_DIR}/app/viewer3d/cad_renderer.cpp ${PROJECT_SOURCE_DIR}/app/viewer3d/cad_view.h)
 target_include_directories(sketchcad_viewer3d PUBLIC ${PROJECT_SOURCE_DIR}/app/viewer3d)
 target_link_libraries(sketchcad_viewer3d PUBLIC sketchcad_modeling Qt6::Quick
   Qt6::OpenGL TKService TKV3d TKOpenGl TKMesh OpenGL::GL)
 # Keep bundled static fontconfig/freetype symbols private: system Qt must use
 # its own dynamic font stack, not interpose functions from OCCT dependencies.
 target_link_options(sketchcad_viewer3d INTERFACE "LINKER:--exclude-libs,ALL")
 qt_add_executable(sketchcad_3d ${PROJECT_SOURCE_DIR}/app/viewer3d/main.cpp)
 target_link_libraries(sketchcad_3d PRIVATE sketchcad_viewer3d Qt6::QuickControls2)
 qt_add_resources(sketchcad_3d "viewer3d" PREFIX "/viewer3d" BASE ${PROJECT_SOURCE_DIR}/app/viewer3d
   FILES ${PROJECT_SOURCE_DIR}/app/viewer3d/Viewer.qml)
 add_executable(viewer3d_test ${PROJECT_SOURCE_DIR}/tests/viewer3d_test.cpp)
 target_link_libraries(viewer3d_test PRIVATE sketchcad_viewer3d Qt6::Test)
 add_test(NAME viewer3d_test COMMAND viewer3d_test)
 set_tests_properties(viewer3d_test PROPERTIES ENVIRONMENT
   "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
 if(SKETCHCAD_BUILD_APP)
  add_library(sketchcad_part ${PROJECT_SOURCE_DIR}/app/viewer3d/part_controller.cpp
    ${PROJECT_SOURCE_DIR}/app/viewer3d/part_controller.h
    ${PROJECT_SOURCE_DIR}/app/viewer3d/font_outline.cpp
    ${PROJECT_SOURCE_DIR}/app/viewer3d/font_outline.h
    ${PROJECT_SOURCE_DIR}/app/viewer3d/image_regions.cpp
    ${PROJECT_SOURCE_DIR}/app/viewer3d/image_regions.h
    ${PROJECT_SOURCE_DIR}/app/viewer3d/part_assembly.cpp
    ${PROJECT_SOURCE_DIR}/app/viewer3d/drawing_image.cpp
    ${PROJECT_SOURCE_DIR}/app/viewer3d/drawing_image.h
    ${PROJECT_SOURCE_DIR}/app/script_controller.cpp
    ${PROJECT_SOURCE_DIR}/app/script_controller.h)
  target_link_libraries(sketchcad_part PUBLIC sketchcad_viewer3d sketchcad_controller Qt6::Concurrent)
  add_library(sketchcad_galaxy ${PROJECT_SOURCE_DIR}/app/galaxy_speaker.cpp
    ${PROJECT_SOURCE_DIR}/app/galaxy_speaker.h)
  target_include_directories(sketchcad_galaxy PUBLIC ${PROJECT_SOURCE_DIR}/app)
  target_link_libraries(sketchcad_galaxy PUBLIC sketchcad_part)
  add_executable(galaxy_speaker_builder ${PROJECT_SOURCE_DIR}/tools/galaxy_speaker_builder.cpp)
  target_link_libraries(galaxy_speaker_builder PRIVATE sketchcad_galaxy Qt6::Gui)
  target_compile_definitions(galaxy_speaker_builder PRIVATE
    SKETCHCAD_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
  add_executable(galaxy_speaker_test ${PROJECT_SOURCE_DIR}/tests/galaxy_speaker_test.cpp)
  target_link_libraries(galaxy_speaker_test PRIVATE sketchcad_galaxy Qt6::Test)
  target_compile_definitions(galaxy_speaker_test PRIVATE
    SKETCHCAD_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
  add_test(NAME galaxy_speaker_test COMMAND galaxy_speaker_test)
  # The standalone model generator is intentionally heavy (honeycomb and
  # wordmark booleans in OCCT). Raise the QtTest per-function watchdog so the
  # default five minutes does not abort geometry tests on slower builds.
  set_tests_properties(galaxy_speaker_test PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QTEST_FUNCTION_TIMEOUT=1800000")
  add_executable(part_controller_test ${PROJECT_SOURCE_DIR}/tests/part_controller_test.cpp)
  target_link_libraries(part_controller_test PRIVATE sketchcad_part Qt6::Test)
  add_test(NAME part_controller_test COMMAND part_controller_test)
  set_tests_properties(part_controller_test PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
  add_executable(drawing_image_test ${PROJECT_SOURCE_DIR}/tests/drawing_image_test.cpp)
  target_link_libraries(drawing_image_test PRIVATE sketchcad_part Qt6::Test)
  add_test(NAME drawing_image_test COMMAND drawing_image_test)
  set_tests_properties(drawing_image_test PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
  add_executable(script_controller_test ${PROJECT_SOURCE_DIR}/tests/script_controller_test.cpp)
  target_link_libraries(script_controller_test PRIVATE sketchcad_part Qt6::Test)
  add_test(NAME script_controller_test COMMAND script_controller_test)
  set_tests_properties(script_controller_test PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen")
 endif()
endif()

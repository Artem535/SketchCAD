cmake_minimum_required(VERSION 3.24)
project(SketchCAD VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Ceres CONFIG REQUIRED)
find_package(reflectcpp CONFIG REQUIRED)
add_library(sketchcad_core src/ai_provider.cpp src/openai_provider.cpp src/model_builder.cpp src/part_definition.cpp src/part_project_io.cpp src/project_io.cpp src/recovery_io.cpp src/autosave_schedule.cpp src/parameters.cpp src/script_model.cpp src/document.cpp src/sketch.cpp src/spline.cpp src/image_trace.cpp src/ai_examples.cpp
            src/sketch_frame.cpp
            src/sketch_tool.cpp src/sketch_tool_chamfer.cpp src/sketch_view.cpp src/constraint_solver.cpp
            src/constraint_diagnostics.cpp src/drag.cpp
            src/dimension_layout.cpp src/sketch_edit.cpp src/sketch_chamfer.cpp src/sketch_fillet.cpp
            src/sketch_profile.cpp src/sketch_pattern.cpp src/sketch_import.cpp src/sketch_text.cpp src/sketch_fill.cpp
            src/assembly_solver.cpp)
target_include_directories(sketchcad_core PUBLIC include)
target_link_libraries(sketchcad_core PRIVATE Ceres::ceres reflectcpp::reflectcpp)
enable_testing()
find_package(GTest REQUIRED)
include(GoogleTest)
add_executable(sketch_test tests/sketch_test.cpp)
target_link_libraries(sketch_test PRIVATE sketchcad_core GTest::gtest_main)
gtest_discover_tests(sketch_test)
add_executable(document_test tests/document_test.cpp)
target_link_libraries(document_test PRIVATE sketchcad_core GTest::gtest_main)
gtest_discover_tests(document_test)
foreach(name ai_provider_test openai_provider_test model_builder_test project_io_test recovery_io_test autosave_schedule_test sketch_view_test sketch_tool_test constraint_test dimension_test
  constraint_diagnostics_test sketch_frame_test
  constraint_solver_test drag_test dimension_layout_test sketch_edit_test sketch_fillet_test sketch_profile_test spline_test image_trace_test ai_examples_test parameters_test script_model_test sketch_pattern_test sketch_import_test sketch_text_test sketch_fill_test assembly_solver_test)
  add_executable(${name} tests/${name}.cpp)
  target_link_libraries(${name} PRIVATE sketchcad_core GTest::gtest_main)
  gtest_discover_tests(${name})
endforeach()

target_compile_definitions(project_io_test PRIVATE PROJECT_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
target_compile_definitions(recovery_io_test PRIVATE RECOVERY_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")

option(SKETCHCAD_BUILD_MODELING "Build experimental OCCT modeling" OFF)
option(SKETCHCAD_BUILD_APP "Build Qt Quick app" ON)
option(SKETCHCAD_BUILD_3D_SPIKE "Build experimental Linux GLX viewer" OFF)
if(SKETCHCAD_BUILD_3D_SPIKE AND NOT SKETCHCAD_BUILD_MODELING)
 message(FATAL_ERROR "SKETCHCAD_BUILD_3D_SPIKE requires SKETCHCAD_BUILD_MODELING")
endif()
if(SKETCHCAD_BUILD_MODELING)
 add_subdirectory(src/modeling)
endif()

if(SKETCHCAD_BUILD_APP)
 find_package(Qt6 6.5 REQUIRED COMPONENTS Quick QuickControls2 QuickTest Test Network)
 set(CMAKE_AUTOMOC ON)
 set(SKETCHCAD_QML app/Main.qml app/SketchViewport.qml app/DimensionEditor.qml
   app/Inspector.qml app/Theme.qml app/Help.qml app/HelpPopup.qml app/RecoveryDialog.qml
   app/PartPane.qml app/AssemblyPane.qml app/DrawingPane.qml app/ScriptDialog.qml app/ScriptPreview.qml)
 file(GLOB SKETCHCAD_ICONS CONFIGURE_DEPENDS app/icons/*.svg)
 add_library(sketchcad_controller app/project_session.cpp app/project_file.cpp app/recovery_store.cpp app/recovery_coordinator.cpp app/sketch_controller.cpp
  app/sketch_controller.h)
 target_include_directories(sketchcad_controller PUBLIC app)
 target_link_libraries(sketchcad_controller PUBLIC sketchcad_core Qt6::Core)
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
 target_link_libraries(sketchcad PRIVATE sketchcad_controller Qt6::Quick
  Qt6::QuickControls2)
 qt_add_resources(sketchcad "qml" PREFIX "/" BASE app
   FILES ${SKETCHCAD_QML} ${SKETCHCAD_ICONS})
 # Part mode: the OCCT pane loads only when the optional backend is linked in;
 # plain 2D builds keep the same Main.qml without the `part` context property.
 if(TARGET sketchcad_part)
  target_link_libraries(sketchcad PRIVATE sketchcad_part)
  target_compile_definitions(sketchcad PRIVATE SKETCHCAD_WITH_MODELING)
 endif()
 add_library(sketchcad_ai_http app/ai/qt_http_transport.cpp app/ai/qt_http_transport.h)
 target_link_libraries(sketchcad_ai_http PUBLIC sketchcad_core Qt6::Network)
 add_executable(ai_smoke app/ai/main.cpp)
 target_link_libraries(ai_smoke PRIVATE sketchcad_ai_http)
 if(TARGET sketchcad_part)
  add_library(sketchcad_ai app/ai/ai_controller.cpp app/ai/ai_controller.h
    app/ai/ai_key.cpp app/ai/ai_key.h app/ai/reference_trace.cpp
    app/ai/reference_trace.h app/ai/part_snapshot.cpp
    app/ai/part_snapshot.h)
  target_include_directories(sketchcad_ai PUBLIC app/ai)
  target_link_libraries(sketchcad_ai PUBLIC sketchcad_ai_http sketchcad_part
    sketchcad_modeling Qt6::Gui)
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
 endif()
 add_test(NAME qml_test COMMAND qml_test)
 set_tests_properties(qml_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 60)
 add_test(NAME qml_smoke COMMAND sketchcad --smoke --recovery-root ${CMAKE_CURRENT_BINARY_DIR}/smoke-recovery)
 set_tests_properties(qml_smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 15)
endif()

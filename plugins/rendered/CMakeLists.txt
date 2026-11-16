# The rendered plugin: eyes rendered by ray tracing a physical eye model (Le Grand's eye, a textured
# iris, lids and lashes, P1 to P4), with exact ground truth, for tests and validation
# (docs/spec/RENDERED-EYE-SPEC.md). No dependencies.
oi_add_plugin(rendered
  TITLE "Realistic synthetic eyes"
  DESCRIPTION "Le Grand's eye ray traced, with exact ground truth: to test tracking without a rig"
  GIVES rendered
  ENTRY plugin.cpp
  SOURCES rendered_eye.cpp
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}
  TESTS tests/test_rendered_eye.cpp tests/test_rendered_eyelids.cpp tests/test_eye_by_hand.cpp)

# Frames of the rendered eyes as image files, with their ground truth, and the renderer's speed. It
# calls the renderer directly, so it links the plugin's code (in the core already when plugins are
# built in).
add_executable(openiris2-render openiris2-render.cpp)
target_link_libraries(openiris2-render PRIVATE openiris::core openiris_warnings)
if(NOT OPENIRIS_BUILTIN_PLUGINS)
  target_link_libraries(openiris2-render PRIVATE oi_plugin_rendered)
endif()
target_include_directories(openiris2-render PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

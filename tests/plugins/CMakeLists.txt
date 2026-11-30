# Modules for the loader's tests (test_plugins.cpp): one built as it should be, one for another
# core, one for another plugin API, one whose output clashes with the first's, one that declares a family of the core's as
# another record, one named like a family. In their own folder, so no program loads them by itself. None
# when the plugins are built in: a static core can't share itself with a module.
if(OPENIRIS_BUILTIN_PLUGINS)
  return()
endif()
set(OI_TEST_PLUGINS_DIR ${CMAKE_CURRENT_BINARY_DIR}/modules PARENT_SCOPE)
foreach(_variant good wrongcore wrongapi clash family)
  add_library(openiris-test_${_variant} MODULE test_plugin.cpp)
  target_link_libraries(openiris-test_${_variant} PRIVATE openiris_core openiris_warnings)
  target_compile_definitions(openiris-test_${_variant} PRIVATE TEST_PLUGIN_NAME=test_${_variant})
  set_target_properties(openiris-test_${_variant} PROPERTIES
    PREFIX "" SUFFIX ${OPENIRIS2_MODULE_SUFFIX}
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/modules
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/modules)
endforeach()
# Two with outputs of their own (PLUGINS-SPEC 18.10): test_good defines test/score, test_clash the
# same ID with another field, so it must be refused. test_good brings a profile too (PLUGINS-SPEC
# 22.4). Made as a plugin's are (cmake/OpenIris2Plugin.cmake).
foreach(_variant good clash)
  openiris2_plugin_outputs(openiris-test_${_variant} test_${_variant} ${CMAKE_CURRENT_SOURCE_DIR}/outputs_${_variant} _defs)
  target_compile_definitions(openiris-test_${_variant} PRIVATE ${_defs} TEST_PLUGIN_OUTPUTS="test_${_variant}/outputs.hpp")
endforeach()
openiris2_plugin_profiles(openiris-test_good test_good ${CMAKE_CURRENT_SOURCE_DIR}/profiles_good _defs)
target_compile_definitions(openiris-test_good PRIVATE ${_defs})
target_compile_definitions(openiris-test_wrongcore PRIVATE OI_PLUGIN_CORE_ABI="0000000000000000")
target_compile_definitions(openiris-test_wrongapi PRIVATE OI_PLUGIN_BUILT_FOR_API=999)
target_compile_definitions(openiris-test_family PRIVATE TEST_PLUGIN_FAMILY_CLASH)
# One whose plugin is named like a family of the core's, `gaze` (its file is openiris-test_named): refused before it registers,
# since a setting's address leaves the core's `oi` out (PLUGINS-SPEC 25.3).
add_library(openiris-test_named MODULE test_plugin.cpp)
target_link_libraries(openiris-test_named PRIVATE openiris_core openiris_warnings)
target_compile_definitions(openiris-test_named PRIVATE TEST_PLUGIN_NAME=gaze)
set_target_properties(openiris-test_named PROPERTIES
  PREFIX "" SUFFIX ${OPENIRIS2_MODULE_SUFFIX}
  LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/modules
  RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/modules)
add_custom_target(openiris_test_plugins DEPENDS openiris-test_good openiris-test_wrongcore openiris-test_wrongapi
  openiris-test_clash openiris-test_family openiris-test_named)

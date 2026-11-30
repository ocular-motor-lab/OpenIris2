# Modules for the loader's tests (test_plugins.cpp): one built as it should be, one for another
# core, one for another plugin API, one whose output clashes with the first's, one that declares a family of the core's as
# another record, one named like a family, one named like the core, one that registers a component and is then refused, one
# with an output in a family nobody declared. In
# their own folder, so no program loads them by itself. None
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
# Two with outputs of their own (PLUGINS-SPEC 18.10): test_good defines test/test/score, test_clash the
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
# Three more for the names (PLUGINS-SPEC 25.7, tests/test_names.cpp), each a module file openiris-test_<variant> with its own
# definitions: one whose plugin is named like a family of the core's, `gaze`, and one named like the core, `oi` (both refused
# before they register: a setting's address leaves the core's `oi` out, 25.3); and one that registers its components and
# then one of a family nobody declared (refused in the middle: what it registered is taken out).
function(oi_test_names_module variant)
  add_library(openiris-test_${variant} MODULE test_plugin.cpp)
  target_link_libraries(openiris-test_${variant} PRIVATE openiris_core openiris_warnings)
  target_compile_definitions(openiris-test_${variant} PRIVATE ${ARGN})
  set_target_properties(openiris-test_${variant} PROPERTIES
    PREFIX "" SUFFIX ${OPENIRIS2_MODULE_SUFFIX}
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/modules
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/modules)
endfunction()
oi_test_names_module(named TEST_PLUGIN_NAME=gaze)
oi_test_names_module(core_name TEST_PLUGIN_NAME=oi)
oi_test_names_module(partial TEST_PLUGIN_NAME=test_partial TEST_PLUGIN_PARTIAL)
# And one with an output of its own in a family nobody declares (outputs_nofamily: test/no_such_family/score), which none of
# its components gives: refused when its outputs register, after its body, and what it registered is taken out.
oi_test_names_module(nofamily TEST_PLUGIN_NAME=test_nofamily)
openiris2_plugin_outputs(openiris-test_nofamily test_nofamily ${CMAKE_CURRENT_SOURCE_DIR}/outputs_nofamily _defs)
target_compile_definitions(openiris-test_nofamily PRIVATE ${_defs})
add_custom_target(openiris_test_plugins DEPENDS openiris-test_good openiris-test_wrongcore openiris-test_wrongapi
  openiris-test_clash openiris-test_family openiris-test_named openiris-test_core_name openiris-test_partial
  openiris-test_nofamily)

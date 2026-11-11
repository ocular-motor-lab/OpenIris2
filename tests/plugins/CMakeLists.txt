# Modules for the loader's tests (test_plugins.cpp): one built as it should be, one for another
# core, one for another plugin API, one whose output clashes with the first's. In their own folder, so no program loads them by itself. None
# when the plugins are built in: a static core can't share itself with a module.
if(OPENIRIS_BUILTIN_PLUGINS)
  return()
endif()
set(OI_TEST_PLUGINS_DIR ${CMAKE_CURRENT_BINARY_DIR}/modules PARENT_SCOPE)
foreach(_variant good wrongcore wrongapi clash)
  add_library(openiris-test_${_variant} MODULE test_plugin.cpp)
  target_link_libraries(openiris-test_${_variant} PRIVATE openiris_core openiris_warnings)
  target_compile_definitions(openiris-test_${_variant} PRIVATE TEST_PLUGIN_NAME=test_${_variant})
  set_target_properties(openiris-test_${_variant} PROPERTIES
    PREFIX "" SUFFIX ${OI_MODULE_SUFFIX}
    # $<0:> keeps multi-config generators (Visual Studio, Xcode) from adding a Release/ or Debug/
    # folder, where the tests wouldn't look.
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/modules$<0:>
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/modules$<0:>)
endforeach()
# Two with outputs of their own (PLUGINS-SPEC 18.10): test_good defines test/score, test_clash the
# same ID with another field, so it must be refused.
foreach(_variant good clash)
  set(_gen ${CMAKE_CURRENT_BINARY_DIR}/generated_${_variant})
  file(GLOB_RECURSE _defs CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/outputs_${_variant}/*.json)
  add_custom_command(
    OUTPUT ${_gen}/test_${_variant}/outputs.hpp ${_gen}/test_${_variant}_outputs.cpp
    COMMAND openiris_outputs_gen ${_gen}/test_${_variant}/outputs.hpp ${_gen}/test_${_variant}_outputs.cpp
            test_${_variant}/outputs.hpp oi_plugin_outputs_test_${_variant} --plugin
            ${CMAKE_CURRENT_SOURCE_DIR}/outputs_${_variant}
    DEPENDS openiris_outputs_gen ${_defs}
    VERBATIM)
  target_sources(openiris-test_${_variant} PRIVATE ${_gen}/test_${_variant}_outputs.cpp)
  target_include_directories(openiris-test_${_variant} PRIVATE ${_gen})
  target_compile_definitions(openiris-test_${_variant} PRIVATE OI_PLUGIN_OUTPUTS_FN=oi_plugin_outputs_test_${_variant}
    TEST_PLUGIN_OUTPUTS="test_${_variant}/outputs.hpp")
endforeach()
target_compile_definitions(openiris-test_wrongcore PRIVATE OI_PLUGIN_CORE_ABI="0000000000000000")
target_compile_definitions(openiris-test_wrongapi PRIVATE OI_PLUGIN_BUILT_FOR_API=999)
add_custom_target(openiris_test_plugins DEPENDS openiris-test_good openiris-test_wrongcore openiris-test_wrongapi
  openiris-test_clash)

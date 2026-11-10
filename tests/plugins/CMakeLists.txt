# Modules for the loader's tests (test_plugins.cpp): one built as it should be, one for another
# core, one for another plugin API. In their own folder, so no program loads them by itself. None
# when the plugins are built in: a static core can't share itself with a module.
if(OPENIRIS_BUILTIN_PLUGINS)
  return()
endif()
set(OI_TEST_PLUGINS_DIR ${CMAKE_CURRENT_BINARY_DIR}/modules PARENT_SCOPE)
foreach(_variant good wrongcore wrongapi)
  add_library(openiris-test_${_variant} MODULE test_plugin.cpp)
  target_link_libraries(openiris-test_${_variant} PRIVATE openiris_core openiris_warnings)
  target_compile_definitions(openiris-test_${_variant} PRIVATE TEST_PLUGIN_NAME=test_${_variant})
  set_target_properties(openiris-test_${_variant} PROPERTIES
    PREFIX "" SUFFIX ${OI_MODULE_SUFFIX}
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/modules
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/modules)
endforeach()
target_compile_definitions(openiris-test_wrongcore PRIVATE OI_PLUGIN_CORE_ABI="0000000000000000")
target_compile_definitions(openiris-test_wrongapi PRIVATE OI_PLUGIN_BUILT_FOR_API=999)
add_custom_target(openiris_test_plugins DEPENDS openiris-test_good openiris-test_wrongcore openiris-test_wrongapi)

# Plugins (PLUGINS-SPEC 17): each folder here is one plugin, with its sources, tests and README.
# By default each is a module, openiris-<name> in the build's bin/plugins, that every program loads
# when it starts; with OPENIRIS_BUILTIN_PLUGINS they're compiled into the core instead. Each can be
# left out (OPENIRIS_PLUGIN_<NAME>=OFF), and leaves itself out when its dependency isn't there.
#
#   oi_add_plugin(<name> TITLE <for people> DESCRIPTION <one line> GIVES <IDs…> [ON_AT_FIRST]
#                 ENTRY <file with OI_PLUGIN> SOURCES <files…>
#                 [LIBRARIES <targets…>] [INCLUDE_DIRECTORIES <dirs…>] [TESTS <test files…>])
#
# <name> is the plugin's name, as in OI_PLUGIN. TITLE, DESCRIPTION and GIVES (the IDs of what it
# registers: sources, stages, calibrations, analysis) are what the core knows of it without opening
# its module, so it can list one that's off (PLUGINS-SPEC 21); OI_PLUGIN_DESCRIPTION is the same
# line, for OI_PLUGIN. ON_AT_FIRST: on until someone turns it off; otherwise off until someone turns
# it on. SOURCES are its code, which its TESTS (compiled into openiris_tests) can use directly;
# ENTRY is the file with OI_PLUGIN. A folder `outputs` next
# to its CMakeLists.txt holds its own output definitions (PLUGINS-SPEC 18.10): they become C++
# types in <name>/outputs.hpp, and the module registers them when it loads.

# Where the modules go: next to the programs (bin/<config>/plugins with Visual Studio).
get_property(_oi_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(_oi_multi_config)
  set(OI_PLUGIN_OUTPUT_DIR ${CMAKE_BINARY_DIR}/bin/$<CONFIG>/plugins)
else()
  set(OI_PLUGIN_OUTPUT_DIR ${CMAKE_BINARY_DIR}/bin/plugins)
endif()

function(oi_add_plugin name)
  cmake_parse_arguments(P "ON_AT_FIRST" "ENTRY;TITLE;DESCRIPTION" "SOURCES;LIBRARIES;INCLUDE_DIRECTORIES;TESTS;GIVES"
                        ${ARGN})
  if(NOT P_TITLE OR NOT P_DESCRIPTION OR NOT P_GIVES)
    message(FATAL_ERROR "oi_add_plugin(${name}): give its TITLE, DESCRIPTION and GIVES")
  endif()
  if(P_UNPARSED_ARGUMENTS)
    # A semicolon in a quoted TITLE or DESCRIPTION splits it (CMake's lists): the rest lands here.
    message(FATAL_ERROR "oi_add_plugin(${name}): unexpected ${P_UNPARSED_ARGUMENTS} (no semicolons in TITLE or DESCRIPTION)")
  endif()
  set(lib oi_plugin_${name})
  # As C++ text: quotes and backslashes escaped.
  string(REPLACE "\\" "\\\\" _title "${P_TITLE}")
  string(REPLACE "\"" "\\\"" _title "${_title}")
  string(REPLACE "\\" "\\\\" _description "${P_DESCRIPTION}")
  string(REPLACE "\"" "\\\"" _description "${_description}")
  list(JOIN P_GIVES " " _gives)
  if(P_ON_AT_FIRST)
    set(_on true)
  else()
    set(_on false)
  endif()
  set_property(GLOBAL APPEND_STRING PROPERTY OI_SHIPPED_PLUGINS
               "      {\"${name}\", \"${_title}\", \"${_description}\", ${_on}, \"${_gives}\"},\n")
  if(OPENIRIS_BUILTIN_PLUGINS)
    # Into the core, with its entry point named after it (oi_plugin_register_<name>).
    add_library(${lib} OBJECT ${P_SOURCES} ${P_ENTRY})
    target_compile_definitions(${lib} PRIVATE OI_PLUGIN_BUILTIN "OI_PLUGIN_DESCRIPTION=\"${_description}\"")
    target_link_libraries(openiris_core PUBLIC ${lib})
    set_property(GLOBAL APPEND PROPERTY OI_BUILTIN_PLUGIN_NAMES ${name})
  else()
    add_library(${lib} OBJECT ${P_SOURCES})
    add_library(openiris-${name} MODULE ${P_ENTRY})
    target_compile_definitions(openiris-${name} PRIVATE "OI_PLUGIN_DESCRIPTION=\"${_description}\"")
    target_link_libraries(openiris-${name} PRIVATE ${lib} openiris_core openiris_warnings)
    set_target_properties(openiris-${name} PROPERTIES
      PREFIX "" SUFFIX ${OI_MODULE_SUFFIX}
      LIBRARY_OUTPUT_DIRECTORY ${OI_PLUGIN_OUTPUT_DIR}
      RUNTIME_OUTPUT_DIRECTORY ${OI_PLUGIN_OUTPUT_DIR})
    add_dependencies(openiris_plugins openiris-${name})
    set_property(GLOBAL APPEND PROPERTY OI_PLUGIN_OBJECT_LIBRARIES ${lib})
  endif()
  target_link_libraries(${lib} PUBLIC openiris_core_api ${P_LIBRARIES} PRIVATE openiris_warnings)
  target_include_directories(${lib} PUBLIC ${P_INCLUDE_DIRECTORIES})
  add_dependencies(${lib} openiris_generated)
  # Its own outputs: generated with it, registered when it loads (PLUGINS-SPEC 18.10).
  if(IS_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/outputs)
    set(_gen ${CMAKE_CURRENT_BINARY_DIR}/generated)
    file(GLOB_RECURSE _defs CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/outputs/*.json)
    add_custom_command(
      OUTPUT ${_gen}/${name}/outputs.hpp ${_gen}/${name}_outputs.cpp
      COMMAND openiris_outputs_gen ${_gen}/${name}/outputs.hpp ${_gen}/${name}_outputs.cpp
              ${name}/outputs.hpp oi_plugin_outputs_${name} --plugin ${CMAKE_CURRENT_SOURCE_DIR}/outputs
      DEPENDS openiris_outputs_gen ${_defs}
      COMMENT "Generating the ${name} plugin's output types"
      VERBATIM)
    target_sources(${lib} PRIVATE ${_gen}/${name}_outputs.cpp)
    target_include_directories(${lib} PUBLIC ${_gen})
    if(OPENIRIS_BUILTIN_PLUGINS)
      target_compile_definitions(${lib} PRIVATE OI_PLUGIN_OUTPUTS_FN=oi_plugin_outputs_${name})
    else()
      target_compile_definitions(openiris-${name} PRIVATE OI_PLUGIN_OUTPUTS_FN=oi_plugin_outputs_${name})
    endif()
  endif()
  foreach(t IN LISTS P_TESTS)
    set_property(GLOBAL APPEND PROPERTY OI_PLUGIN_TESTS ${CMAKE_CURRENT_SOURCE_DIR}/${t})
  endforeach()
  set_property(GLOBAL APPEND PROPERTY OI_PLUGIN_NAMES ${name})
endfunction()

# Each plugin, unless switched off.
foreach(_plugin dpi events mediapipe omlab rendered saccadejs sam spinnaker varjo)
  string(TOUPPER ${_plugin} _upper)
  option(OPENIRIS_PLUGIN_${_upper} "Build the ${_plugin} plugin (plugins/${_plugin})" ON)
  if(OPENIRIS_PLUGIN_${_upper})
    add_subdirectory(${_plugin})
  endif()
endforeach()

# The core's list of built-in plugins (empty when they're modules).
get_property(_names GLOBAL PROPERTY OI_BUILTIN_PLUGIN_NAMES)
set(_declarations "")
set(_entries "")
foreach(n IN LISTS _names)
  string(APPEND _declarations "extern \"C\" const OiPluginInfo* oi_plugin_info_${n}();\nextern \"C\" int oi_plugin_register_${n}(oi::PluginContext*);\n")
  string(APPEND _entries "      {&oi_plugin_info_${n}, &oi_plugin_register_${n}},\n")
endforeach()
list(LENGTH _names _count)
if(_count EQUAL 0)
  set(_body "  count = 0;\n  return nullptr;\n")
else()
  set(_body "  static const BuiltinPlugin list[] = {\n${_entries}  };\n  count = ${_count};\n  return list;\n")
endif()
# The plugins shipped: built from here with this core (PLUGINS-SPEC 21.1).
get_property(_shipped GLOBAL PROPERTY OI_SHIPPED_PLUGINS)
get_property(_shipped_names GLOBAL PROPERTY OI_PLUGIN_NAMES)
list(LENGTH _shipped_names _shipped_count)
if(_shipped_count EQUAL 0)
  set(_shipped_body "  count = 0;\n  return nullptr;\n")
else()
  set(_shipped_body "  static const ShippedPlugin list[] = {\n${_shipped}  };\n  count = ${_shipped_count};\n  return list;\n")
endif()
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/builtin_plugins.cpp CONTENT
"// Generated by plugins/CMakeLists.txt: the plugins built into the core (OPENIRIS_BUILTIN_PLUGINS),
// and the plugins shipped with it, as their oi_add_plugin describes them.
#include \"openiris/plugin.hpp\"

${_declarations}
namespace oi {
const BuiltinPlugin* builtin_plugins(int& count) {
${_body}}

const ShippedPlugin* shipped_plugins(int& count) {
${_shipped_body}}
}  // namespace oi
" @ONLY)
target_sources(openiris_core PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/builtin_plugins.cpp)

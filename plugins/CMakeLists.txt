# Plugins (PLUGINS-SPEC 17): each folder here is one plugin, with its sources, tests and README.
# By default each is a module, openiris-<name> in the build's bin/plugins, that every program loads
# when it starts; with OPENIRIS_BUILTIN_PLUGINS they're compiled into the core instead. Each can be
# left out (OPENIRIS_PLUGIN_<NAME>=OFF), and leaves itself out when its dependency isn't there.
#
#   oi_add_plugin(<name> TITLE <for people> DESCRIPTION <one line> GIVES <IDs…> [ON_AT_FIRST]
#                 ENTRY <file with OI_PLUGIN> SOURCES <files…>
#                 [LIBRARIES <targets…>] [INCLUDE_DIRECTORIES <dirs…>] [TESTS <test files…>])
#
# A shipped plugin is built as one outside OpenIris 2 is (openiris2_add_plugin,
# cmake/OpenIris2Plugin.cmake: its code, its module, its outputs/ and profiles/ folders), plus what
# only a shipped plugin has. TITLE, DESCRIPTION and GIVES (the IDs of what it registers: sources,
# stages, calibrations, analysis) are what the core knows of it without opening its module, so it
# can list one that's off (PLUGINS-SPEC 21); OI_PLUGIN_DESCRIPTION is the same line, for OI_PLUGIN.
# ON_AT_FIRST: on until someone turns it off; otherwise off until someone turns it on. Its TESTS
# are compiled into openiris_tests, which links its code (oi_plugin_<name>) to test it directly.

function(oi_add_plugin name)
  cmake_parse_arguments(P "ON_AT_FIRST" "ENTRY;TITLE;DESCRIPTION" "SOURCES;LIBRARIES;INCLUDE_DIRECTORIES;TESTS;GIVES"
                        ${ARGN})
  # GIVES may be empty: a plugin that brings only profiles gives no components (other_eyes).
  if(NOT P_TITLE OR NOT P_DESCRIPTION)
    message(FATAL_ERROR "oi_add_plugin(${name}): give its TITLE and DESCRIPTION")
  endif()
  if(P_UNPARSED_ARGUMENTS)
    # A semicolon in a quoted TITLE or DESCRIPTION splits it (CMake's lists): the rest lands here.
    message(FATAL_ERROR "oi_add_plugin(${name}): unexpected ${P_UNPARSED_ARGUMENTS} (no semicolons in TITLE or DESCRIPTION)")
  endif()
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
    openiris2_plugin_code(${name} BUILTIN ENTRY ${P_ENTRY} DESCRIPTION "${P_DESCRIPTION}" VERSION ${PROJECT_VERSION}
                          FOLDER ${CMAKE_CURRENT_SOURCE_DIR} SOURCES ${P_SOURCES} LIBRARIES ${P_LIBRARIES}
                          INCLUDE_DIRECTORIES ${P_INCLUDE_DIRECTORIES})
    target_link_libraries(openiris_core PUBLIC oi_plugin_${name})
    set_property(GLOBAL APPEND PROPERTY OI_BUILTIN_PLUGIN_NAMES ${name})
  else()
    openiris2_add_plugin(${name} ENTRY ${P_ENTRY} DESCRIPTION "${P_DESCRIPTION}" VERSION ${PROJECT_VERSION}
                         SOURCES ${P_SOURCES} LIBRARIES ${P_LIBRARIES} INCLUDE_DIRECTORIES ${P_INCLUDE_DIRECTORIES})
    add_dependencies(openiris_plugins openiris-${name})
    set_property(GLOBAL APPEND PROPERTY OI_PLUGIN_OBJECT_LIBRARIES oi_plugin_${name})
  endif()
  foreach(t IN LISTS P_TESTS)
    set_property(GLOBAL APPEND PROPERTY OI_PLUGIN_TESTS ${CMAKE_CURRENT_SOURCE_DIR}/${t})
  endforeach()
  set_property(GLOBAL APPEND PROPERTY OI_PLUGIN_NAMES ${name})
endfunction()

# Each plugin, unless switched off.
foreach(_plugin dpi events experimental eyelink omlab other_eyes sam smoothing spinnaker standard_cameras varjo webcam)
  string(TOUPPER ${_plugin} _upper)
  option(OPENIRIS_PLUGIN_${_upper} "Build the ${_plugin} plugin (plugins/${_plugin})" ON)
  if(OPENIRIS_PLUGIN_${_upper})
    add_subdirectory(${_plugin})
  endif()
endforeach()

# The build's plugins folder holds only the modules it builds now: a plugin left out, or no longer
# here, would otherwise still load from it, before a copy added on this computer (PLUGINS-SPEC 17.5).
get_property(_built GLOBAL PROPERTY OI_PLUGIN_NAMES)
string(REPLACE "$<CONFIG>" "*" _plugin_dirs "${OPENIRIS2_PLUGIN_OUTPUT_DIR}")
file(GLOB _modules "${_plugin_dirs}/openiris-*${OPENIRIS2_MODULE_SUFFIX}")
foreach(_module IN LISTS _modules)
  get_filename_component(_name ${_module} NAME_WE)
  string(REGEX REPLACE "^openiris-" "" _name ${_name})
  if(OPENIRIS_BUILTIN_PLUGINS OR NOT _name IN_LIST _built)
    message(STATUS "OpenIris 2: removing ${_module}, a module this build doesn't make")
    file(REMOVE ${_module})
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

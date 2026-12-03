# How a plugin is built (PLUGINS-SPEC 17, 22.2): the same recipe for the plugins shipped with
# OpenIris 2 (oi_add_plugin, plugins/CMakeLists.txt) and for plugins built outside it with the
# plugin SDK (find_package(OpenIris2), whose OpenIris2Config.cmake includes this file).
#
#   openiris2_add_plugin(<name> ENTRY <file with OI_PLUGIN> SOURCES <files…>
#                        [DESCRIPTION <one line>] [VERSION <its version>]
#                        [LIBRARIES <targets…>] [INCLUDE_DIRECTORIES <dirs…>])
#
# <name> is the plugin's name, as in OI_PLUGIN. It makes two targets:
#   oi_plugin_<name>   its code (SOURCES, and what its folders below make), which its tests link to
#                      test its pieces (a test that uses an output of a family the plugin declares
#                      loads the module first, or declares the family: an output registers only
#                      with its family declared, PLUGINS-SPEC 25.7);
#   openiris-<name>    the module (ENTRY, with that code), in OPENIRIS2_PLUGIN_OUTPUT_DIR.
# Two folders next to the CMakeLists.txt that calls it, if there:
#   outputs/   its own output definitions (PLUGINS-SPEC 18.10): C++ types in <name>/outputs.hpp,
#              registered when the module loads;
#   profiles/  its own profiles (PLUGINS-SPEC 22.4), one file each, as a user's saved profile:
#              put in the module, registered when it loads.
# In the ENTRY file, OI_PLUGIN_DESCRIPTION and OI_PLUGIN_VERSION are DESCRIPTION and VERSION (the
# project's version if none).
#
# What the file including this one sets: OPENIRIS2_CORE (the core library's target),
# OPENIRIS2_CORE_API (its headers alone, for code built into it), OPENIRIS2_OUTPUTS_GEN (the output
# generator's target), OPENIRIS2_MODULE_SUFFIX and OPENIRIS2_PLUGIN_OUTPUT_DIR; and, outside
# OpenIris 2, OPENIRIS2_INSTALL_PLUGINS_DIR, where `cmake --install` puts the module.

# Warnings, for OpenIris 2's own targets and the plugins'.
if(NOT TARGET openiris_warnings)
  add_library(openiris_warnings INTERFACE)
  if(MSVC)
    target_compile_options(openiris_warnings INTERFACE /W4 /permissive- /utf-8)
  else()
    target_compile_options(openiris_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wno-unused-parameter)
  endif()
endif()

# The C++ types of a folder of output definitions (PLUGINS-SPEC 18.10), compiled into <target>, in
# <name>/outputs.hpp below the target's include directories. Sets <definitions_var> to what the
# file with OI_PLUGIN needs to register them.
function(openiris2_plugin_outputs target name folder definitions_var)
  set(_gen ${CMAKE_CURRENT_BINARY_DIR}/generated_${name})
  file(GLOB_RECURSE _defs CONFIGURE_DEPENDS ${folder}/*.json)
  add_custom_command(
    OUTPUT ${_gen}/${name}/outputs.hpp ${_gen}/${name}_outputs.cpp
    COMMAND ${OPENIRIS2_OUTPUTS_GEN} ${_gen}/${name}/outputs.hpp ${_gen}/${name}_outputs.cpp
            ${name}/outputs.hpp oi_plugin_outputs_${name} --plugin ${folder}
    DEPENDS ${OPENIRIS2_OUTPUTS_GEN} ${_defs}
    COMMENT "Generating the ${name} plugin's output types"
    VERBATIM)
  target_sources(${target} PRIVATE ${_gen}/${name}_outputs.cpp)
  target_include_directories(${target} PUBLIC ${_gen})
  set(${definitions_var} OI_PLUGIN_OUTPUTS_FN=oi_plugin_outputs_${name} PARENT_SCOPE)
endfunction()

# A folder of profiles (PLUGINS-SPEC 22.4), joined into one JSON array and compiled into <target>
# as the function oi_plugin_profiles_<name>(). Sets <definitions_var> to what the file with
# OI_PLUGIN needs to register them. Made when CMake runs, which an edited profile makes it do.
function(openiris2_plugin_profiles target name folder definitions_var)
  file(GLOB _files CONFIGURE_DEPENDS ${folder}/*.json)
  list(SORT _files)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_files})
  # As bytes: a profile's text may hold anything.
  set(_hex "5b")  # [
  set(_first TRUE)
  foreach(f IN LISTS _files)
    file(READ "${f}" _content HEX)
    if(NOT _first)
      string(APPEND _hex "2c0a")  # ,\n
    endif()
    string(APPEND _hex "${_content}")
    set(_first FALSE)
  endforeach()
  string(APPEND _hex "5d0a00")  # ]\n and the end of the text
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
  set(_cpp ${CMAKE_CURRENT_BINARY_DIR}/generated_${name}/${name}_profiles.cpp)
  file(WRITE ${_cpp}.new
    "// Generated from ${folder} by openiris2_plugin_profiles (cmake/OpenIris2Plugin.cmake): the\n"
    "// ${name} plugin's profiles, as one JSON array (PLUGINS-SPEC 22.4).\n"
    "const char* oi_plugin_profiles_${name}();\n"
    "const char* oi_plugin_profiles_${name}() {\n"
    "  static const unsigned char text[] = {${_bytes}};\n"
    "  return reinterpret_cast<const char*>(text);\n"
    "}\n")
  file(COPY_FILE ${_cpp}.new ${_cpp} ONLY_IF_DIFFERENT)
  target_sources(${target} PRIVATE ${_cpp})
  set(${definitions_var} OI_PLUGIN_PROFILES_FN=oi_plugin_profiles_${name} PARENT_SCOPE)
endfunction()

# A plugin's code: the object library oi_plugin_<name>, with SOURCES and what its outputs/ and
# profiles/ folders make. BUILTIN: with the ENTRY too, for a core it's built into
# (OPENIRIS_BUILTIN_PLUGINS); otherwise the definitions the ENTRY needs are left in the target's
# property OPENIRIS2_ENTRY_DEFINITIONS, for the module.
function(openiris2_plugin_code name)
  cmake_parse_arguments(P "BUILTIN" "ENTRY;DESCRIPTION;VERSION;FOLDER" "SOURCES;LIBRARIES;INCLUDE_DIRECTORIES" ${ARGN})
  set(lib oi_plugin_${name})
  if(NOT P_VERSION)
    set(P_VERSION ${PROJECT_VERSION})
  endif()
  # As C++ text: quotes and backslashes escaped.
  string(REPLACE "\\" "\\\\" _description "${P_DESCRIPTION}")
  string(REPLACE "\"" "\\\"" _description "${_description}")
  set(_entry_definitions "OI_PLUGIN_DESCRIPTION=\"${_description}\"" "OI_PLUGIN_VERSION=\"${P_VERSION}\"")
  if(P_BUILTIN)
    add_library(${lib} OBJECT ${P_SOURCES} ${P_ENTRY})
    list(APPEND _entry_definitions OI_PLUGIN_BUILTIN)
  else()
    add_library(${lib} OBJECT ${P_SOURCES})
  endif()
  set_target_properties(${lib} PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_EXTENSIONS OFF
                                          CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
  target_link_libraries(${lib} PUBLIC ${OPENIRIS2_CORE_API} ${P_LIBRARIES} PRIVATE openiris_warnings)
  target_include_directories(${lib} PUBLIC ${P_INCLUDE_DIRECTORIES})
  if(TARGET openiris_generated)
    add_dependencies(${lib} openiris_generated)  # inside OpenIris 2: the core's generated headers first
  endif()
  if(IS_DIRECTORY ${P_FOLDER}/outputs)
    openiris2_plugin_outputs(${lib} ${name} ${P_FOLDER}/outputs _outputs)
    list(APPEND _entry_definitions ${_outputs})
  endif()
  if(IS_DIRECTORY ${P_FOLDER}/profiles)
    openiris2_plugin_profiles(${lib} ${name} ${P_FOLDER}/profiles _profiles)
    list(APPEND _entry_definitions ${_profiles})
  endif()
  if(P_BUILTIN)
    target_compile_definitions(${lib} PRIVATE ${_entry_definitions})
  else()
    set_property(TARGET ${lib} PROPERTY OPENIRIS2_ENTRY_DEFINITIONS ${_entry_definitions})
  endif()
endfunction()

function(openiris2_add_plugin name)
  cmake_parse_arguments(P "" "ENTRY;DESCRIPTION;VERSION" "SOURCES;LIBRARIES;INCLUDE_DIRECTORIES" ${ARGN})
  if(NOT P_ENTRY)
    message(FATAL_ERROR "openiris2_add_plugin(${name}): give its ENTRY, the file with OI_PLUGIN")
  endif()
  if(P_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "openiris2_add_plugin(${name}): unexpected ${P_UNPARSED_ARGUMENTS}")
  endif()
  openiris2_plugin_code(${name} ENTRY ${P_ENTRY} DESCRIPTION "${P_DESCRIPTION}" VERSION "${P_VERSION}"
                        FOLDER ${CMAKE_CURRENT_SOURCE_DIR} SOURCES ${P_SOURCES} LIBRARIES ${P_LIBRARIES}
                        INCLUDE_DIRECTORIES ${P_INCLUDE_DIRECTORIES})
  set(module openiris-${name})
  add_library(${module} MODULE ${P_ENTRY})
  get_property(_entry_definitions TARGET oi_plugin_${name} PROPERTY OPENIRIS2_ENTRY_DEFINITIONS)
  target_compile_definitions(${module} PRIVATE ${_entry_definitions})
  target_link_libraries(${module} PRIVATE oi_plugin_${name} ${OPENIRIS2_CORE} openiris_warnings)
  set_target_properties(${module} PROPERTIES
    PREFIX "" SUFFIX ${OPENIRIS2_MODULE_SUFFIX}  # what the loader looks for: openiris-<name>
    CXX_EXTENSIONS OFF CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON
    LIBRARY_OUTPUT_DIRECTORY ${OPENIRIS2_PLUGIN_OUTPUT_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${OPENIRIS2_PLUGIN_OUTPUT_DIR})
  # Outside OpenIris 2: `cmake --install` puts it, and its model files, in the user's plugins
  # folder (PLUGINS-SPEC 22.3). It finds the core through the program that loads it, and its own
  # dependencies next to it (PLUGINS-SPEC 17.5), the same built as installed: installing copies the
  # file as it is, so nothing rewrites it and breaks its signature on macOS.
  if(OPENIRIS2_INSTALL_PLUGINS_DIR)
    if(APPLE)
      set_target_properties(${module} PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "@loader_path")
    elseif(UNIX)
      set_target_properties(${module} PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "$ORIGIN")
    endif()
    install(TARGETS ${module} LIBRARY DESTINATION "${OPENIRIS2_INSTALL_PLUGINS_DIR}"
                              RUNTIME DESTINATION "${OPENIRIS2_INSTALL_PLUGINS_DIR}")
    if(IS_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/models)
      # Its models folder, next to the module where it is built and where it is installed: the one lookup
      # for models finds it in each plugins folder (PLUGINS-SPEC 17.6), so OPENIRIS_PLUGINS is enough.
      add_custom_command(TARGET ${module} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/models $<TARGET_FILE_DIR:${module}>/models)
      install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/models/ DESTINATION "${OPENIRIS2_INSTALL_PLUGINS_DIR}/models")
    endif()
  endif()
endfunction()

# The plugin SDK (PLUGINS-SPEC 22.2): what a project outside OpenIris 2 needs to build a plugin for
# this build of it, as a tree that can be moved: no path of this computer, this build or the source
# is in it. It is the install component OpenIris2_sdk:
#   cmake --install build --component OpenIris2_sdk --prefix DIR    the SDK, in DIR
#   cmake --build build --target sdk_package                        the same, zipped (in build)
# Layout (the same on every platform; Windows puts the DLLs in bin):
#   include/openiris         the interface's headers, with the three generated ones
#   include/engine/openiris  the engine's headers, for a program that runs the engine (not in the fingerprint) (outputs.hpp, core_abi.h, build_id.h)
#   include/nlohmann         the JSON library the headers use
#   include/onnxruntime      ONNX Runtime's headers, when this build has it
#   lib/                     the core (libopeniris_core, openiris_core.lib) and ONNX Runtime, to link
#   bin/openiris_outputs_gen the generator of a plugin's output types
#   lib/cmake/OpenIris2      the package: OpenIris2Config.cmake (cmake/OpenIris2Config.cmake.in), its version
#                            file, and the recipe (cmake/OpenIris2Plugin.cmake)
#   share/openiris2/example  the example plugin (tests/kit/example), to copy
#   share/openiris2/licenses OpenIris 2's license and the notices of what the SDK carries
# The core in it is to link against: a plugin finds the core, and ONNX Runtime, through the program that
# loads it, which must be the same build (PLUGINS-SPEC 17.4). None when the plugins are built into the
# core: a static core can't share itself with a module.
if(OPENIRIS_BUILTIN_PLUGINS)
  return()
endif()
include(CMakePackageConfigHelpers)

set(_oi_sdk_component OpenIris2_sdk)

# The headers a plugin compiles against: the interface's (src/core/include/interface, D576), the generated ones and the
# JSON library's; and the engine's, for a program that runs the engine, a lab's check of its plugin (include/engine).
# The core's own headers (src/core/include/internal) are not carried: a plugin cannot include them.
install(DIRECTORY ${PROJECT_SOURCE_DIR}/src/core/include/interface/openiris DESTINATION include
        COMPONENT ${_oi_sdk_component} FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h")
install(DIRECTORY ${PROJECT_SOURCE_DIR}/src/core/include/engine/openiris DESTINATION include/engine
        COMPONENT ${_oi_sdk_component} FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h")
install(DIRECTORY ${OPENIRIS2_GENERATED_DIR}/openiris DESTINATION include
        COMPONENT ${_oi_sdk_component} FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h")
install(DIRECTORY ${nlohmann_json_SOURCE_DIR}/include/nlohmann DESTINATION include COMPONENT ${_oi_sdk_component})

# The core, as it is in the build (a plain copy: it is linked against, and the program's own copy runs).
if(WIN32)
  install(FILES $<TARGET_FILE:openiris_core> DESTINATION bin COMPONENT ${_oi_sdk_component})
  install(FILES $<TARGET_LINKER_FILE:openiris_core> DESTINATION lib COMPONENT ${_oi_sdk_component})
else()
  install(FILES $<TARGET_FILE:openiris_core> DESTINATION lib COMPONENT ${_oi_sdk_component})
endif()
install(TARGETS openiris_outputs_gen RUNTIME DESTINATION bin COMPONENT ${_oi_sdk_component})

# ONNX Runtime, the copy the program runs models with (PLUGINS-SPEC 16.1): a plugin's own copy would be a second one in the process.
set(OPENIRIS2_SDK_ONNXRUNTIME OFF)
set(OPENIRIS2_SDK_ONNXRUNTIME_LIBRARY "")
set(OPENIRIS2_SDK_ONNXRUNTIME_IMPLIB "")
if(OPENIRIS_HAVE_ONNXRUNTIME AND TARGET onnxruntime::onnxruntime)
  set(OPENIRIS2_SDK_ONNXRUNTIME ON)
  install(DIRECTORY ${onnxruntime_SOURCE_DIR}/include/ DESTINATION include/onnxruntime COMPONENT ${_oi_sdk_component})
  if(WIN32)
    set(OPENIRIS2_SDK_ONNXRUNTIME_LIBRARY bin/onnxruntime.dll)
    set(OPENIRIS2_SDK_ONNXRUNTIME_IMPLIB lib/onnxruntime.lib)
    install(FILES ${onnxruntime_SOURCE_DIR}/lib/onnxruntime.dll DESTINATION bin COMPONENT ${_oi_sdk_component})
    install(FILES ${onnxruntime_SOURCE_DIR}/lib/onnxruntime.lib DESTINATION lib COMPONENT ${_oi_sdk_component})
  elseif(APPLE)
    # The copy a program loads is found by the name inside the library (its install name, @rpath/libonnxruntime.1.dylib):
    # the SDK's copy has that name, so a plugin's check that runs it finds it, and the link records it.
    execute_process(COMMAND /usr/bin/otool -D ${onnxruntime_SOURCE_DIR}/lib/libonnxruntime.dylib
                    OUTPUT_VARIABLE _oi_ort_id OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE _oi_ort_rc)
    string(REGEX MATCH "@rpath/([^\n]+)$" _oi_ort_id_match "${_oi_ort_id}")
    if(NOT _oi_ort_rc EQUAL 0 OR NOT CMAKE_MATCH_1)
      message(FATAL_ERROR "the SDK can't tell what ONNX Runtime's library calls itself: otool -D says '${_oi_ort_id}'")
    endif()
    set(OPENIRIS2_SDK_ONNXRUNTIME_LIBRARY lib/${CMAKE_MATCH_1})
    install(FILES ${onnxruntime_SOURCE_DIR}/lib/libonnxruntime.dylib DESTINATION lib RENAME ${CMAKE_MATCH_1}
            COMPONENT ${_oi_sdk_component})
  else()
    # The library has its versions' names, which the link records (its SONAME): the chain, as it is.
    set(OPENIRIS2_SDK_ONNXRUNTIME_LIBRARY lib/libonnxruntime.so)
    install(IMPORTED_RUNTIME_ARTIFACTS onnxruntime::onnxruntime LIBRARY DESTINATION lib COMPONENT ${_oi_sdk_component})
  endif()
endif()

# The package: the config (relocatable), its version file, and the recipe it includes.
string(REGEX MATCH "^[0-9]+" _oi_sdk_compiler_major "${CMAKE_CXX_COMPILER_VERSION}")
configure_file(${PROJECT_SOURCE_DIR}/cmake/OpenIris2Config.cmake.in ${CMAKE_BINARY_DIR}/sdk/OpenIris2Config.cmake @ONLY)
write_basic_package_version_file(${CMAKE_BINARY_DIR}/sdk/OpenIris2ConfigVersion.cmake
  VERSION ${PROJECT_VERSION} COMPATIBILITY SameMinorVersion)
install(FILES ${CMAKE_BINARY_DIR}/sdk/OpenIris2Config.cmake ${CMAKE_BINARY_DIR}/sdk/OpenIris2ConfigVersion.cmake
              ${PROJECT_SOURCE_DIR}/cmake/OpenIris2Plugin.cmake
        DESTINATION lib/cmake/OpenIris2 COMPONENT ${_oi_sdk_component})

# The example plugin, and the licenses.
install(DIRECTORY ${PROJECT_SOURCE_DIR}/tests/kit/example/ DESTINATION share/openiris2/example COMPONENT ${_oi_sdk_component})
install(FILES ${PROJECT_SOURCE_DIR}/LICENSE DESTINATION share/openiris2/licenses/openiris2 COMPONENT ${_oi_sdk_component})
install(FILES ${nlohmann_json_SOURCE_DIR}/LICENSE.MIT DESTINATION share/openiris2/licenses/nlohmann_json COMPONENT ${_oi_sdk_component})
if(OPENIRIS2_SDK_ONNXRUNTIME)
  install(FILES ${onnxruntime_SOURCE_DIR}/LICENSE ${onnxruntime_SOURCE_DIR}/ThirdPartyNotices.txt
          DESTINATION share/openiris2/licenses/onnxruntime COMPONENT ${_oi_sdk_component})
endif()

# `sdk_package`: the SDK in an archive, OpenIris2-sdk-<version>-<platform>.zip (.tar.gz on Linux), with its SHA-256.
if(APPLE)
  set(_oi_sdk_platform "macOS-${CMAKE_SYSTEM_PROCESSOR}")
  if(CMAKE_OSX_ARCHITECTURES)
    list(GET CMAKE_OSX_ARCHITECTURES 0 _oi_sdk_platform_arch)
    set(_oi_sdk_platform "macOS-${_oi_sdk_platform_arch}")
  endif()
elseif(WIN32)
  set(_oi_sdk_platform "windows-x64")
else()
  set(_oi_sdk_platform "linux-${CMAKE_SYSTEM_PROCESSOR}")
endif()
set(_oi_sdk_name "OpenIris2-sdk-${PROJECT_VERSION}-${_oi_sdk_platform}")
add_custom_target(sdk_package
  COMMAND ${CMAKE_COMMAND} -DBUILD=${CMAKE_BINARY_DIR} -DNAME=${_oi_sdk_name} -DCONFIG=$<CONFIG>
          -DWINDOWS=$<BOOL:${WIN32}> -DLINUX=$<AND:$<BOOL:${UNIX}>,$<NOT:$<BOOL:${APPLE}>>>
          -P ${PROJECT_SOURCE_DIR}/cmake/SdkArchive.cmake
  COMMENT "The SDK as ${_oi_sdk_name}"
  VERBATIM)
add_dependencies(sdk_package openiris_core openiris_outputs_gen openiris_generated)

# A copy of OpenIris 2 that runs on another computer without building it (docs/building.md,
# "Packages"): the app, its plugin modules (PLUGINS-SPEC 17), the libraries they use (the core,
# OpenCV, ONNX Runtime, ...), the learned models, and the third-party licenses.
#   cmake --install build --component OpenIris2 --prefix DIR    the copy, in DIR
#   cmake --build build --target package                        the same, zipped (in build)
# (Only the OpenIris2 component: the downloaded dependencies have install rules of their own, for
# their headers and static libraries, which don't belong in the package.)
# Layout:
#   macOS:   OpenIris2.app, with the plugins in Contents/PlugIns, the libraries in
#            Contents/Frameworks, and the models and licenses in Contents/Resources
#            (cmake/BundleMacApp.cmake)
#   Windows: openiris2.exe with its DLLs next to it (the plugins' too), plugins/, models/, licenses/
#   Linux:   bin/openiris2, lib/ (except the distribution's own libraries), lib/openiris2/plugins,
#            share/openiris2/models
# The app finds its plugins and models relative to itself (plugin_folders(), model_folders(),
# openiris/app_folders.hpp), and then the user's plugins folder, where plugins can be added to an
# installed copy. The command-line tools aren't included.
if(NOT TARGET openiris2)
  return()  # the app isn't built (OPENIRIS_BUILD_APP=OFF)
endif()

# Teledyne's Spinnaker SDK is proprietary. Its license agreement (the 2018 text, sections 3 and 4)
# allows copying it only for backups, and passing its libraries on only to an equipment
# manufacturer, in its own product: .dll and .so files, for FLIR cameras only, with FLIR's notices,
# and forbidding anyone further to pass them on. So packages leave it out, and each computer with
# FLIR cameras installs the SDK. The spinnaker plugin is in the package all the same: without the
# SDK it doesn't load, and the log and About OpenIris 2 say why.
option(OPENIRIS_BUNDLE_SPINNAKER
  "Copy the Spinnaker SDK's libraries into packages (only if its license agreement allows it for you)" OFF)
set(_oi_spinnaker "")
if(OPENIRIS_PLUGIN_SPINNAKER AND SPINNAKER_INCLUDE_DIR AND SPINNAKER_LIBRARY)
  set(_oi_spinnaker "${SPINNAKER_LIBRARY}")
endif()

# Varjo's Native SDK (Windows) is Varjo's too, and its terms weren't checked here: packages leave its
# VarjoLib.dll out, and the varjo plugin, which needs it, doesn't load without it (the log says
# why); put the DLL from the SDK next to openiris2.exe. OPENIRIS_BUNDLE_VARJO copies it in.
option(OPENIRIS_BUNDLE_VARJO
  "Copy Varjo's VarjoLib.dll into packages (only if the Varjo SDK's terms allow passing it on)" OFF)
set(_oi_varjo_bin "")
if(TARGET openiris-varjo AND VARJO_LIBRARY AND VARJO_INCLUDE_DIR)
  get_filename_component(_oi_varjo_bin "${VARJO_INCLUDE_DIR}" DIRECTORY)  # <sdk>/include → <sdk>/bin
  set(_oi_varjo_bin "${_oi_varjo_bin}/bin")
endif()

# The plugin modules (none when they're built into the core, OPENIRIS_BUILTIN_PLUGINS).
get_property(_oi_plugin_names GLOBAL PROPERTY OI_PLUGIN_NAMES)
set(_oi_modules "")
foreach(_n IN LISTS _oi_plugin_names)
  if(TARGET openiris-${_n})
    list(APPEND _oi_modules openiris-${_n})
  endif()
endforeach()
# The core, when it's a shared library (not with OPENIRIS_BUILTIN_PLUGINS).
get_target_property(_oi_core_type openiris_core TYPE)

# Folders holding the DLLs/shared libraries of the imported libraries the app and the plugins link
# (Windows and Linux: where the dependency scan looks), and the core's.
set(_oi_lib_dirs "$<TARGET_FILE_DIR:openiris_core>")
foreach(_t IN LISTS OpenCV_LIBS ITEMS opencv_dnn opencv_calib3d onnxruntime::onnxruntime)
  if(TARGET ${_t})
    foreach(_p IMPORTED_LOCATION_RELEASE IMPORTED_LOCATION_RELWITHDEBINFO IMPORTED_LOCATION_NOCONFIG IMPORTED_LOCATION)
      get_target_property(_loc ${_t} ${_p})
      if(_loc)
        get_filename_component(_d "${_loc}" DIRECTORY)
        list(APPEND _oi_lib_dirs "${_d}")
        break()
      endif()
    endforeach()
  endif()
endforeach()
list(REMOVE_DUPLICATES _oi_lib_dirs)

if(APPLE)
  set(_oi_models_dest OpenIris2.app/Contents/Resources/models)
  set(_oi_populations_dest OpenIris2.app/Contents/Resources/populations)
  set(_oi_licenses_dest OpenIris2.app/Contents/Resources/licenses)
  set_target_properties(openiris2 PROPERTIES INSTALL_RPATH "@executable_path/../Frameworks")
  install(TARGETS openiris2 BUNDLE DESTINATION . COMPONENT OpenIris2)
  if(_oi_modules)
    set_target_properties(${_oi_modules} PROPERTIES INSTALL_RPATH "@loader_path/../Frameworks")
    install(TARGETS ${_oi_modules} LIBRARY DESTINATION OpenIris2.app/Contents/PlugIns COMPONENT OpenIris2)
  endif()
  # The core and every other library: copied into Contents/Frameworks by BundleMacApp.cmake (below).
elseif(WIN32)
  set(_oi_models_dest models)
  set(_oi_populations_dest populations)
  set(_oi_licenses_dest licenses)
  set(_oi_exclude "^api-ms-" "^ext-ms-")
  if(_oi_spinnaker AND NOT OPENIRIS_BUNDLE_SPINNAKER)
    list(APPEND _oi_exclude "^[Ss]pinnaker")
  elseif(_oi_spinnaker)
    # The SDK's DLLs: <sdk>/bin64/vs2015, next to <sdk>/lib64/vs2015 with the .lib.
    get_filename_component(_d "${_oi_spinnaker}" DIRECTORY)
    string(REPLACE "/lib64/" "/bin64/" _d "${_d}")
    list(APPEND _oi_lib_dirs "${_d}")
  endif()
  if(_oi_varjo_bin AND NOT OPENIRIS_BUNDLE_VARJO)
    list(APPEND _oi_exclude "^[Vv][Aa][Rr][Jj][Oo][Ll][Ii][Bb]")
  elseif(_oi_varjo_bin)
    list(APPEND _oi_lib_dirs "${_oi_varjo_bin}")
  endif()
  install(TARGETS openiris2 RUNTIME_DEPENDENCY_SET openiris_runtime RUNTIME DESTINATION . COMPONENT OpenIris2)
  if(_oi_core_type STREQUAL "SHARED_LIBRARY")
    # The DLL next to the program; its import library (.lib) is for building plugins, not running.
    install(TARGETS openiris_core RUNTIME_DEPENDENCY_SET openiris_runtime
      RUNTIME DESTINATION . COMPONENT OpenIris2
      ARCHIVE DESTINATION lib COMPONENT OpenIris2_development)
  endif()
  if(_oi_modules)
    # The plugins' own DLLs (ONNX Runtime, OpenCV's dnn) go next to the program, which the loader
    # searches too (plugin_loader.cpp).
    install(TARGETS ${_oi_modules} RUNTIME_DEPENDENCY_SET openiris_runtime LIBRARY DESTINATION plugins COMPONENT OpenIris2)
  endif()
  install(RUNTIME_DEPENDENCY_SET openiris_runtime DESTINATION . COMPONENT OpenIris2
    PRE_EXCLUDE_REGEXES ${_oi_exclude}
    POST_EXCLUDE_REGEXES ".*[/\\\\][Ss][Yy][Ss][Tt][Ee][Mm]32[/\\\\].*"
    DIRECTORIES ${_oi_lib_dirs})
  # OpenCV reads videos through FFmpeg in a plugin DLL that it loads by name (not linked).
  foreach(_d IN LISTS _oi_lib_dirs)
    file(GLOB _ffmpeg "${_d}/opencv_videoio_ffmpeg*.dll")
    if(_ffmpeg)
      install(FILES ${_ffmpeg} DESTINATION . COMPONENT OpenIris2)
    endif()
  endforeach()
  # The Visual C++ runtime, next to the program (Microsoft allows this for its redistributable).
  set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
  set(CMAKE_INSTALL_SYSTEM_RUNTIME_COMPONENT OpenIris2)
  include(InstallRequiredSystemLibraries)
else()
  set(_oi_models_dest share/openiris2/models)
  set(_oi_populations_dest share/openiris2/populations)
  set(_oi_licenses_dest share/openiris2/licenses)
  # The libraries in ../lib. DT_RPATH (not RUNPATH): the libraries' own dependencies are found
  # there too.
  set_target_properties(openiris2 PROPERTIES INSTALL_RPATH "$ORIGIN/../lib")
  target_link_options(openiris2 PRIVATE "LINKER:--disable-new-dtags")
  set(_oi_exclude
    "^ld-linux" "^linux-vdso" "^libc\\.so" "^libm\\.so" "^libdl\\.so" "^libpthread\\.so" "^librt\\.so"
    "^libstdc\\+\\+\\.so" "^libgcc_s\\.so" "^libGL" "^libOpenGL" "^libEGL" "^libX" "^libxcb" "^libwayland" "^libdrm")
  if(_oi_spinnaker AND NOT OPENIRIS_BUNDLE_SPINNAKER)
    list(APPEND _oi_exclude "^libSpinnaker")
  elseif(_oi_spinnaker)
    get_filename_component(_d "${_oi_spinnaker}" DIRECTORY)
    list(APPEND _oi_lib_dirs "${_d}")
  endif()
  install(TARGETS openiris2 RUNTIME_DEPENDENCY_SET openiris_runtime RUNTIME DESTINATION bin COMPONENT OpenIris2)
  if(_oi_core_type STREQUAL "SHARED_LIBRARY")
    set_target_properties(openiris_core PROPERTIES INSTALL_RPATH "$ORIGIN")
    install(TARGETS openiris_core RUNTIME_DEPENDENCY_SET openiris_runtime LIBRARY DESTINATION lib COMPONENT OpenIris2)
  endif()
  if(_oi_modules)
    # lib/openiris2/plugins -> lib.
    set_target_properties(${_oi_modules} PROPERTIES INSTALL_RPATH "$ORIGIN/../..")
    foreach(_m IN LISTS _oi_modules)
      target_link_options(${_m} PRIVATE "LINKER:--disable-new-dtags")
    endforeach()
    install(TARGETS ${_oi_modules} RUNTIME_DEPENDENCY_SET openiris_runtime
      LIBRARY DESTINATION lib/openiris2/plugins COMPONENT OpenIris2)
  endif()
  # The distribution's own libraries (/usr/lib, from apt) aren't copied: the other computer
  # installs the same packages.
  install(RUNTIME_DEPENDENCY_SET openiris_runtime DESTINATION lib COMPONENT OpenIris2
    PRE_EXCLUDE_REGEXES ${_oi_exclude}
    POST_EXCLUDE_REGEXES "^/lib/" "^/lib64/" "^/usr/lib/" "^/usr/lib64/"
    DIRECTORIES ${_oi_lib_dirs})
endif()

# The learned models (each folder with its README and license).
install(DIRECTORY ${PROJECT_SOURCE_DIR}/models/ DESTINATION ${_oi_models_dest} COMPONENT OpenIris2)

# The eye model database (populations/*.json).
install(DIRECTORY ${PROJECT_SOURCE_DIR}/populations/ DESTINATION ${_oi_populations_dest} COMPONENT OpenIris2)

# Third-party licenses: of the libraries compiled into the app, and of those shipped with it.
function(oi_install_license name)
  foreach(_f IN LISTS ARGN)
    if(IS_DIRECTORY "${_f}")
      install(DIRECTORY "${_f}/" DESTINATION ${_oi_licenses_dest}/${name} COMPONENT OpenIris2)
    elseif(EXISTS "${_f}")
      install(FILES "${_f}" DESTINATION ${_oi_licenses_dest}/${name} COMPONENT OpenIris2)
    endif()
  endforeach()
endfunction()
# OpenIris 2's own license: the AGPL-3.0's text (README, "License"; docs/decisions/554).
oi_install_license(openiris2 ${PROJECT_SOURCE_DIR}/LICENSE)
oi_install_license(nlohmann_json ${nlohmann_json_SOURCE_DIR}/LICENSE.MIT)
oi_install_license(zstd ${zstd_SOURCE_DIR}/LICENSE)
oi_install_license(asio ${asio_SOURCE_DIR}/asio/LICENSE_1_0.txt)
oi_install_license(glfw ${glfw_SOURCE_DIR}/LICENSE.md)
oi_install_license(imgui ${imgui_SOURCE_DIR}/LICENSE.txt)
oi_install_license(implot ${implot_SOURCE_DIR}/LICENSE)
# The fonts compiled into the app (Dear ImGui ships them without their licenses).
oi_install_license(fonts ${PROJECT_SOURCE_DIR}/src/app/licenses/Roboto-LICENSE.txt
  ${PROJECT_SOURCE_DIR}/src/app/licenses/Cousine-OFL.txt)
if(TARGET nfd)
  oi_install_license(nativefiledialog-extended ${nfd_SOURCE_DIR}/LICENSE)
endif()
if(OpenCV_FOUND AND OpenCV_INSTALL_PATH)
  oi_install_license(opencv ${OpenCV_INSTALL_PATH}/LICENSE ${OpenCV_INSTALL_PATH}/share/licenses/opencv4)
endif()
if(TARGET onnxruntime::onnxruntime AND onnxruntime_SOURCE_DIR)
  oi_install_license(onnxruntime ${onnxruntime_SOURCE_DIR}/LICENSE ${onnxruntime_SOURCE_DIR}/ThirdPartyNotices.txt)
endif()
if(_oi_spinnaker AND OPENIRIS_BUNDLE_SPINNAKER)
  # FLIR's notices go with its libraries (agreement, section 4(d)): the SDK's licenses folder, where
  # the installers put it (checked on macOS only).
  oi_install_license(spinnaker "${OPENIRIS_SPINNAKER_DIR}/licenses" /Applications/Spinnaker/licenses
    /opt/spinnaker/licenses "C:/Program Files/Teledyne/Spinnaker/licenses" "C:/Program Files/FLIR Systems/Spinnaker/licenses")
endif()

if(APPLE)
  # Last, once everything is in the bundle: its libraries, then the signature.
  set(_oi_arch "${CMAKE_SYSTEM_PROCESSOR}")
  if(CMAKE_OSX_ARCHITECTURES)
    list(GET CMAKE_OSX_ARCHITECTURES 0 _oi_arch)
  endif()
  set(_oi_module_files "")
  foreach(_m IN LISTS _oi_modules)
    list(APPEND _oi_module_files "$<TARGET_FILE:${_m}>")
  endforeach()
  install(CODE "
    set(OI_APP \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/OpenIris2.app\")
    set(OI_BUILT_EXE \"$<TARGET_FILE:openiris2>\")
    set(OI_BUILT_MODULES \"${_oi_module_files}\")
    set(OI_ARCH \"${_oi_arch}\")
    set(OI_BUNDLE_SPINNAKER ${OPENIRIS_BUNDLE_SPINNAKER})
    set(OI_SPINNAKER_LIBRARY \"${_oi_spinnaker}\")
    set(OI_DEPLOYMENT_TARGET \"${CMAKE_OSX_DEPLOYMENT_TARGET}\")
    include(\"${CMAKE_CURRENT_LIST_DIR}/BundleMacApp.cmake\")
  " COMPONENT OpenIris2)
endif()

# `package`: the same, zipped.
if(APPLE)
  set(_oi_platform "macOS-${_oi_arch}")
elseif(WIN32)
  set(_oi_platform "windows-x64")
else()
  set(_oi_platform "linux-${CMAKE_SYSTEM_PROCESSOR}")
endif()
set(CPACK_PACKAGE_NAME OpenIris2)
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_FILE_NAME "OpenIris2-${PROJECT_VERSION}-${_oi_platform}")
set(CPACK_GENERATOR ZIP)
if(UNIX AND NOT APPLE)
  set(CPACK_GENERATOR TGZ)
endif()
set(CPACK_PACKAGE_CHECKSUM SHA256)
set(CPACK_INSTALL_CMAKE_PROJECTS "${CMAKE_BINARY_DIR};OpenIris2;OpenIris2;/")  # only our component
include(CPack)

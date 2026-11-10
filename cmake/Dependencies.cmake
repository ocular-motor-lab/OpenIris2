# Third-party dependencies, fetched at configure time (source archives, pinned by SHA-256) so a fresh checkout builds on Windows,
# Linux and macOS without a package manager. OpenCV is the exception: it's large, so it's found on
# the system (Homebrew, vcpkg, apt, or a local build passed with -DOpenCV_DIR=...) and is optional.

include(FetchContent)
set(FETCHCONTENT_QUIET ON)

# The archives, with their hashes, are listed once in cmake/deps.txt.
set(OPENIRIS_DEPS_CACHE "${CMAKE_SOURCE_DIR}/.deps-cache" CACHE PATH
    "Folder of pre-downloaded dependency archives (scripts/fetch-deps.sh)")
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/deps.txt" _oi_deps REGEX "^[^#].*\\|")
foreach(_line IN LISTS _oi_deps)
  string(REPLACE "|" ";" _parts "${_line}")
  list(GET _parts 0 _name)
  list(GET _parts 1 _url)
  list(GET _parts 2 _hash)
  if(EXISTS "${OPENIRIS_DEPS_CACHE}/${_name}.tar.gz")
    set(_url "${OPENIRIS_DEPS_CACHE}/${_name}.tar.gz")
  endif()
  set(OI_URL_${_name} "${_url}")
  set(OI_HASH_${_name} "SHA256=${_hash}")
endforeach()

# JSON: sidecars, settings profiles, command parameters.
FetchContent_Declare(nlohmann_json
  URL ${OI_URL_nlohmann_json}
  URL_HASH ${OI_HASH_nlohmann_json}
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(JSON_BuildTests OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(nlohmann_json)

# zstd: fast lossless compression of each recorded frame.
FetchContent_Declare(zstd
  URL ${OI_URL_zstd}
  URL_HASH ${OI_HASH_zstd}
  SOURCE_SUBDIR build/cmake
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(ZSTD_BUILD_PROGRAMS OFF CACHE INTERNAL "")
set(ZSTD_BUILD_SHARED OFF CACHE INTERNAL "")
set(ZSTD_BUILD_STATIC ON CACHE INTERNAL "")
set(ZSTD_BUILD_TESTS OFF CACHE INTERNAL "")
set(ZSTD_LEGACY_SUPPORT OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(zstd)
add_library(openiris_zstd INTERFACE)
target_link_libraries(openiris_zstd INTERFACE libzstd_static)
target_include_directories(openiris_zstd INTERFACE "${zstd_SOURCE_DIR}/lib")

# Asio (standalone, header-only): networking for the remote API.
FetchContent_Declare(asio
  URL ${OI_URL_asio}
  URL_HASH ${OI_HASH_asio}
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(asio)  # no CMakeLists.txt in the archive: just downloads it
add_library(openiris_asio INTERFACE)
target_include_directories(openiris_asio SYSTEM INTERFACE "${asio_SOURCE_DIR}/asio/include")
target_compile_definitions(openiris_asio INTERFACE ASIO_STANDALONE ASIO_NO_DEPRECATED)
if(WIN32)
  target_compile_definitions(openiris_asio INTERFACE _WIN32_WINNT=0x0A00)
  target_link_libraries(openiris_asio INTERFACE ws2_32 mswsock)
endif()

if(OPENIRIS_WITH_LSL)
  # liblsl: Lab Streaming Layer, to synchronize with EEG and other devices.
  FetchContent_Declare(liblsl
    URL ${OI_URL_liblsl}
    URL_HASH ${OI_HASH_liblsl}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  # Static. liblsl bundles its own (older) Asio, so it's only linked into openiris2-lsl, which
  # doesn't use ours: in one program, the two collided.
  set(LSL_BUILD_STATIC ON CACHE INTERNAL "")
  set(LSL_BUILD_EXAMPLES OFF CACHE INTERNAL "")
  set(LSL_UNITTESTS OFF CACHE INTERNAL "")
  set(LSL_TOOLS OFF CACHE INTERNAL "")
  FetchContent_MakeAvailable(liblsl)
  # liblsl's bundled Asio uses std::result_of, removed in C++20: build its targets as C++17.
  foreach(t lsl lslobj)
    if(TARGET ${t})
      set_target_properties(${t} PROPERTIES CXX_STANDARD 17 CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
    endif()
  endforeach()
endif()

if(OPENIRIS_BUILD_APP)
  # GLFW: windows and input for the user interface.
  FetchContent_Declare(glfw
    URL ${OI_URL_glfw}
    URL_HASH ${OI_HASH_glfw}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  set(GLFW_BUILD_DOCS OFF CACHE INTERNAL "")
  set(GLFW_BUILD_TESTS OFF CACHE INTERNAL "")
  set(GLFW_BUILD_EXAMPLES OFF CACHE INTERNAL "")
  set(GLFW_INSTALL OFF CACHE INTERNAL "")
  set(GLFW_BUILD_WAYLAND OFF CACHE INTERNAL "")  # X11 on Linux: fewer system packages needed
  FetchContent_MakeAvailable(glfw)

  # Dear ImGui and ImPlot: the user interface. Neither ships a CMake build, so we compile them.
  FetchContent_Declare(imgui
    URL ${OI_URL_imgui}
    URL_HASH ${OI_HASH_imgui}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_Declare(implot
    URL ${OI_URL_implot}
    URL_HASH ${OI_HASH_implot}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(imgui implot)

  find_package(OpenGL REQUIRED)

  add_library(openiris_imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/imgui_demo.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
    ${implot_SOURCE_DIR}/implot.cpp
    ${implot_SOURCE_DIR}/implot_items.cpp)
  target_include_directories(openiris_imgui PUBLIC
    ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends ${implot_SOURCE_DIR})
  target_link_libraries(openiris_imgui PUBLIC glfw OpenGL::GL)
  # Archives keep their files' old timestamps, so after switching to another version the build tool
  # would think the old objects are current. The hashes in the flags force a rebuild, of everything
  # that includes their headers too (PUBLIC).
  string(REPLACE "SHA256=" "" _imgui_hash "${OI_HASH_imgui}")
  string(REPLACE "SHA256=" "" _implot_hash "${OI_HASH_implot}")
  target_compile_definitions(openiris_imgui PUBLIC OI_IMGUI_ARCHIVE=${_imgui_hash} OI_IMPLOT_ARCHIVE=${_implot_hash})
  if(APPLE)
    target_compile_definitions(openiris_imgui PUBLIC GL_SILENCE_DEPRECATION)
  endif()
endif()

if(OPENIRIS_BUILD_TESTS)
  FetchContent_Declare(Catch2
    URL ${OI_URL_Catch2}
    URL_HASH ${OI_HASH_Catch2}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(Catch2)
endif()

if(OPENIRIS_WITH_OPENCV)
  find_package(OpenCV QUIET COMPONENTS core imgproc imgcodecs videoio)
  if(OpenCV_FOUND)
    message(STATUS "OpenIris 2: OpenCV ${OpenCV_VERSION} found, video file sources enabled")
    if(TARGET opencv_dnn AND TARGET opencv_calib3d)
      message(STATUS "OpenIris 2: OpenCV dnn and calib3d found, face tracking (webcams) enabled")
    else()
      message(STATUS "OpenIris 2: OpenCV without dnn or calib3d, face tracking (webcams) disabled")
    endif()
  else()
    message(STATUS "OpenIris 2: OpenCV not found, video file sources disabled")
  endif()
endif()

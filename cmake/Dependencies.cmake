# Third-party dependencies, fetched at configure time so a fresh checkout builds on Windows,
# Linux and macOS without a package manager. OpenCV is the exception: it's large, so it's found on
# the system (Homebrew, vcpkg, apt, or a local build passed with -DOpenCV_DIR=...) and is optional.

include(FetchContent)
set(FETCHCONTENT_QUIET ON)

# JSON: sidecars, settings profiles, command parameters.
FetchContent_Declare(nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(JSON_BuildTests OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(nlohmann_json)

# zstd: fast lossless compression of each recorded frame.
FetchContent_Declare(zstd
  URL https://github.com/facebook/zstd/releases/download/v1.5.6/zstd-1.5.6.tar.gz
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

if(OPENIRIS_BUILD_APP)
  # GLFW: windows and input for the user interface.
  FetchContent_Declare(glfw
    URL https://github.com/glfw/glfw/releases/download/3.4/glfw-3.4.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  set(GLFW_BUILD_DOCS OFF CACHE INTERNAL "")
  set(GLFW_BUILD_TESTS OFF CACHE INTERNAL "")
  set(GLFW_BUILD_EXAMPLES OFF CACHE INTERNAL "")
  set(GLFW_INSTALL OFF CACHE INTERNAL "")
  set(GLFW_BUILD_WAYLAND OFF CACHE INTERNAL "")  # X11 on Linux: fewer system packages needed
  FetchContent_MakeAvailable(glfw)

  # Dear ImGui and ImPlot: the user interface. Neither ships a CMake build, so we compile them.
  FetchContent_Declare(imgui
    URL https://github.com/ocornut/imgui/archive/refs/tags/v1.91.5.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_Declare(implot
    URL https://github.com/epezent/implot/archive/refs/tags/v0.16.tar.gz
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
  if(APPLE)
    target_compile_definitions(openiris_imgui PUBLIC GL_SILENCE_DEPRECATION)
  endif()
endif()

if(OPENIRIS_BUILD_TESTS)
  FetchContent_Declare(Catch2
    URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.7.1.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(Catch2)
endif()

if(OPENIRIS_WITH_OPENCV)
  find_package(OpenCV QUIET COMPONENTS core imgproc videoio)
  if(OpenCV_FOUND)
    message(STATUS "OpenIris 2: OpenCV ${OpenCV_VERSION} found, video file sources enabled")
  else()
    message(STATUS "OpenIris 2: OpenCV not found, video file sources disabled")
  endif()
endif()

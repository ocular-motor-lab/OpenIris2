# Third-party dependencies, fetched at configure time (source archives, pinned by SHA-256) so a fresh checkout builds on Windows,
# Linux and macOS without a package manager. OpenCV is the exception: it's large, so it's found on
# the system (Homebrew, vcpkg, apt, or a local build passed with -DOpenCV_DIR=...) and is optional.

include(FetchContent)
set(FETCHCONTENT_QUIET ON)

# JSON: sidecars, settings profiles, command parameters.
FetchContent_Declare(nlohmann_json
  URL https://github.com/nlohmann/json/archive/refs/tags/v3.11.3.tar.gz
  URL_HASH SHA256=0d8ef5af7f9794e3263480193c491549b2ba6cc74bb018906202ada498a79406
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(JSON_BuildTests OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(nlohmann_json)

# zstd: fast lossless compression of each recorded frame.
FetchContent_Declare(zstd
  URL https://github.com/facebook/zstd/archive/refs/tags/v1.5.6.tar.gz
  URL_HASH SHA256=30f35f71c1203369dc979ecde0400ffea93c27391bfd2ac5a9715d2173d92ff7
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
  URL https://github.com/chriskohlhoff/asio/archive/refs/tags/asio-1-30-2.tar.gz
  URL_HASH SHA256=755bd7f85a4b269c67ae0ea254907c078d408cce8e1a352ad2ed664d233780e8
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
    URL https://github.com/sccn/liblsl/archive/refs/tags/v1.16.2.tar.gz
    URL_HASH SHA256=923aa4c81c0fef651c325e3c27aa5b96771540ca2a0933d1b327db27c6dac839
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
    URL https://github.com/glfw/glfw/archive/refs/tags/3.4.tar.gz
    URL_HASH SHA256=c038d34200234d071fae9345bc455e4a8f2f544ab60150765d7704e08f3dac01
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
    URL_HASH SHA256=2aa2d169c569368439e5d5667e0796d09ca5cc6432965ce082e516937d7db254
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_Declare(implot
    URL https://github.com/epezent/implot/archive/refs/tags/v0.16.tar.gz
    URL_HASH SHA256=961df327d8a756304d1b0a67316eebdb1111d13d559f0d3415114ec0eb30abd1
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
    URL_HASH SHA256=c991b247a1a0d7bb9c39aa35faf0fe9e19764213f28ffba3109388e62ee0269c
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

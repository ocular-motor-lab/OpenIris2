add_executable(openiris2-bench bench.cpp)
target_link_libraries(openiris2-bench PRIVATE openiris::core openiris_warnings)

add_executable(openiris2-process process.cpp)
target_link_libraries(openiris2-process PRIVATE openiris::core openiris_warnings)

add_executable(openiris2-serve serve.cpp)
target_link_libraries(openiris2-serve PRIVATE openiris::core openiris::remote openiris_warnings)

# Frames of the rendered eyes as image files, with their ground truth, and the renderer's speed; and
# the eye model's figure for the documentation (--eye-model-figure).
add_executable(openiris2-render render.cpp eye_figure.cpp)
target_link_libraries(openiris2-render PRIVATE openiris::core openiris_warnings)

add_executable(openiris2-convert convert.cpp)
target_link_libraries(openiris2-convert PRIVATE openiris::core openiris_warnings)

add_executable(openiris2-latency latency.cpp)
target_link_libraries(openiris2-latency PRIVATE openiris::core openiris_warnings)

# What P1 and P4 can tell about an eye's optics (the experiment on DPI's physical calibration).
add_executable(openiris2-dpi-optics dpi_optics.cpp)
target_link_libraries(openiris2-dpi-optics PRIVATE openiris::core openiris_warnings)

if(OPENIRIS_WITH_LSL)
  # Links only liblsl, the C shared-memory reader and a JSON parser: not the engine, whose Asio
  # collides with liblsl's.
  add_library(openiris_lsl_bridge STATIC lsl_bridge.cpp)
  target_link_libraries(openiris_lsl_bridge PUBLIC lsl nlohmann_json::nlohmann_json)
  if(WIN32)
    target_link_libraries(openiris_lsl_bridge PUBLIC ws2_32)
  endif()
  add_executable(openiris2-lsl lsl.cpp)
  target_link_libraries(openiris2-lsl PRIVATE openiris_lsl_bridge)
endif()

add_executable(openiris2-webcam webcam.cpp)
target_link_libraries(openiris2-webcam PRIVATE openiris::core openiris_warnings)

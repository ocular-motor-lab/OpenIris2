# Fonts: Roboto and Cousine ship with Dear ImGui (misc/fonts, Apache 2.0). They're compiled into
# the app as byte arrays, so it has no files to find at run time.
function(oi_embed_file input output symbol)
  if(NOT EXISTS "${output}" OR "${input}" IS_NEWER_THAN "${output}")
    file(READ "${input}" hex HEX)
    string(LENGTH "${hex}" hex_length)
    math(EXPR size "${hex_length} / 2")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
    file(WRITE "${output}"
      "// Generated from ${input}\n#pragma once\n"
      "static const unsigned char ${symbol}[] = {${bytes}};\n"
      "static const unsigned int ${symbol}_size = ${size};\n")
  endif()
endfunction()

set(OI_FONT_DIR ${CMAKE_CURRENT_BINARY_DIR}/fonts)
oi_embed_file(${imgui_SOURCE_DIR}/misc/fonts/Roboto-Medium.ttf ${OI_FONT_DIR}/roboto_medium.h roboto_medium_ttf)
oi_embed_file(${imgui_SOURCE_DIR}/misc/fonts/Cousine-Regular.ttf ${OI_FONT_DIR}/cousine_regular.h cousine_regular_ttf)

# The output definitions (docs/outputs/**/*.json, PLUGINS-SPEC 10), for the in-app plugin help: joined
# into one JSON array at configure time and compiled in, so the app needs no files at run time.
file(GLOB_RECURSE OI_OUTPUT_DEFINITIONS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/docs/outputs/*.json)
list(SORT OI_OUTPUT_DEFINITIONS)
set(_oi_defs "[")
set(_oi_first TRUE)
foreach(_f IN LISTS OI_OUTPUT_DEFINITIONS)
  file(READ "${_f}" _content)
  if(NOT _oi_first)
    string(APPEND _oi_defs ",\n")
  endif()
  string(APPEND _oi_defs "${_content}")
  set(_oi_first FALSE)
endforeach()
string(APPEND _oi_defs "]\n")
set(_oi_defs_file ${CMAKE_CURRENT_BINARY_DIR}/output_definitions.json)
file(WRITE ${_oi_defs_file}.new "${_oi_defs}")
file(COPY_FILE ${_oi_defs_file}.new ${_oi_defs_file} ONLY_IF_DIFFERENT)
oi_embed_file(${_oi_defs_file} ${OI_FONT_DIR}/output_definitions.h output_definitions_json)

add_executable(openiris2 main.cpp ui_kit.cpp)
target_include_directories(openiris2 PRIVATE ${OI_FONT_DIR})
target_link_libraries(openiris2 PRIVATE openiris::core openiris::remote openiris_imgui)
if(APPLE)
  target_link_libraries(openiris2 PRIVATE "-framework Cocoa" "-framework IOKit")
endif()

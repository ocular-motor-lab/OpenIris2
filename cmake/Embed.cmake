# Files compiled in as byte arrays, so programs need no files at run time (fonts, the output
# definitions).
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

# The output definition files of some folders (PLUGINS-SPEC 10), joined into one JSON array at
# configure time and embedded as `symbol` in `output` (a header).
function(oi_embed_output_definitions output symbol)
  set(files)
  foreach(dir IN LISTS ARGN)
    file(GLOB_RECURSE _defs CONFIGURE_DEPENDS ${dir}/*.json)
    list(APPEND files ${_defs})
  endforeach()
  list(SORT files)
  # Read here, when CMake configures: an edited definition configures again (the glob above only
  # sees files added or removed), so the embedded copy never lags the files.
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${files})
  set(joined "[")
  set(first TRUE)
  foreach(f IN LISTS files)
    file(READ "${f}" content)
    if(NOT first)
      string(APPEND joined ",\n")
    endif()
    string(APPEND joined "${content}")
    set(first FALSE)
  endforeach()
  string(APPEND joined "]\n")
  get_filename_component(dir "${output}" DIRECTORY)
  set(json_file ${dir}/${symbol}.json)
  file(WRITE ${json_file}.new "${joined}")
  file(COPY_FILE ${json_file}.new ${json_file} ONLY_IF_DIFFERENT)
  oi_embed_file(${json_file} ${output} ${symbol})
endfunction()

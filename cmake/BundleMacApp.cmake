# Makes an installed OpenIris2.app self-contained; run by `cmake --install` (cmake/Package.cmake).
#   - Copies every library the program loads, other than macOS's own, into Contents/Frameworks, and
#     the libraries those load, and so on.
#   - Points the program and the copies at each other through @rpath, which is only
#     @executable_path/../Frameworks (and @loader_path for the libraries): nothing refers to this
#     computer's folders any more.
#   - Sets the oldest macOS the app says it runs on to the newest that any of its parts needs.
#   - Signs it all again, ad hoc: changing a library breaks its signature, and Apple silicon Macs
#     don't run unsigned code.
# The Spinnaker SDK's library stays where the SDK installs it (it's linked weakly, so the app runs
# without it), unless OI_BUNDLE_SPINNAKER.
#
# Inputs: OI_APP (the installed .app), OI_BUILT_EXE (the program in the build, whose search paths
# find the libraries), OI_ARCH (arm64 or x86_64), OI_BUNDLE_SPINNAKER, OI_SPINNAKER_LIBRARY (empty
# without the SDK), OI_DEPLOYMENT_TARGET (CMAKE_OSX_DEPLOYMENT_TARGET, may be empty).
cmake_minimum_required(VERSION 3.24)

get_filename_component(_exe_name "${OI_BUILT_EXE}" NAME)
get_filename_component(_built_exe_dir "${OI_BUILT_EXE}" DIRECTORY)
set(_exe "${OI_APP}/Contents/MacOS/${_exe_name}")
set(_frameworks "${OI_APP}/Contents/Frameworks")
set(_spinnaker_real "")
set(_spinnaker_dir "")
if(OI_SPINNAKER_LIBRARY)
  file(REAL_PATH "${OI_SPINNAKER_LIBRARY}" _spinnaker_real)
  get_filename_component(_spinnaker_dir "${OI_SPINNAKER_LIBRARY}" DIRECTORY)
endif()

# Apple's tools, not other copies earlier in PATH (Anaconda has its own otool and install_name_tool).
foreach(_tool otool install_name_tool)
  execute_process(COMMAND /usr/bin/xcrun --find ${_tool} OUTPUT_VARIABLE _p OUTPUT_STRIP_TRAILING_WHITESPACE
                  RESULT_VARIABLE _r ERROR_QUIET)
  if(NOT _r EQUAL 0 OR NOT EXISTS "${_p}")
    set(_p /usr/bin/${_tool})
  endif()
  set(_${_tool} "${_p}")
endforeach()

function(oi_run out)
  execute_process(COMMAND ${ARGN} OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE r)
  if(NOT r EQUAL 0)
    string(JOIN " " cmd ${ARGN})
    message(FATAL_ERROR "${cmd}\n${e}")
  endif()
  set(${out} "${o}" PARENT_SCOPE)
endfunction()

# What a binary's load commands say: the libraries it loads (<prefix>_LIBS, as written, and
# <prefix>_WEAK, those it can do without), where it looks for @rpath ones (<prefix>_RPATHS), and the
# oldest macOS it runs on (<prefix>_MINOS).
function(oi_read_macho bin prefix)
  oi_run(text ${_otool} -arch ${OI_ARCH} -l "${bin}")
  string(REPLACE ";" "\\;" text "${text}")
  string(REPLACE "\n" ";" lines "${text}")
  set(cmd "")
  set(libs "")
  set(weak "")
  set(rpaths "")
  set(minos "")
  foreach(line IN LISTS lines)
    if(line MATCHES "^ *cmd (LC_[A-Z_]+)")
      set(cmd "${CMAKE_MATCH_1}")
    elseif(cmd MATCHES "^LC_(LOAD|LOAD_WEAK|REEXPORT|LOAD_UPWARD|LAZY_LOAD)_DYLIB$")
      if(line MATCHES "^ *name (.+) \\(offset [0-9]+\\)")
        list(APPEND libs "${CMAKE_MATCH_1}")
        if(cmd STREQUAL "LC_LOAD_WEAK_DYLIB")
          list(APPEND weak "${CMAKE_MATCH_1}")
        endif()
      endif()
    elseif(cmd STREQUAL "LC_RPATH")
      if(line MATCHES "^ *path (.+) \\(offset [0-9]+\\)")
        list(APPEND rpaths "${CMAKE_MATCH_1}")
      endif()
    elseif(cmd STREQUAL "LC_BUILD_VERSION")
      if(line MATCHES "^ *minos ([0-9.]+)")
        set(minos "${CMAKE_MATCH_1}")
      endif()
    elseif(cmd STREQUAL "LC_VERSION_MIN_MACOSX")
      if(line MATCHES "^ *version ([0-9.]+)")
        set(minos "${CMAKE_MATCH_1}")
      endif()
    endif()
  endforeach()
  list(REMOVE_DUPLICATES rpaths)
  set(${prefix}_LIBS "${libs}" PARENT_SCOPE)
  set(${prefix}_WEAK "${weak}" PARENT_SCOPE)
  set(${prefix}_RPATHS "${rpaths}" PARENT_SCOPE)
  set(${prefix}_MINOS "${minos}" PARENT_SCOPE)
endfunction()

# Where a reference (@rpath/..., @loader_path/..., or a full path) leads from `loader`, which
# searches `rpaths` (already expanded); empty if nowhere.
function(oi_resolve ref loader rpaths out)
  set(${out} "" PARENT_SCOPE)
  get_filename_component(loader_dir "${loader}" DIRECTORY)
  set(tries "")
  if(ref MATCHES "^@rpath/(.+)")
    foreach(rp IN LISTS rpaths)
      list(APPEND tries "${rp}/${CMAKE_MATCH_1}")
    endforeach()
  elseif(ref MATCHES "^@loader_path/(.+)")
    list(APPEND tries "${loader_dir}/${CMAKE_MATCH_1}")
  elseif(ref MATCHES "^@executable_path/(.+)")
    list(APPEND tries "${_built_exe_dir}/${CMAKE_MATCH_1}")
  else()
    list(APPEND tries "${ref}")
  endif()
  foreach(t IN LISTS tries)
    if(EXISTS "${t}" AND NOT IS_DIRECTORY "${t}")
      set(${out} "${t}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
endfunction()

# Finds, from the binary `bin` (in its original place), every library to copy: records each one's
# file name in the global OI_BUNDLED and its source in OI_SOURCE_OF_<name>. `inherited` are the
# search paths of the binaries that loaded it (dyld searches those too).
function(oi_collect bin inherited)
  oi_read_macho("${bin}" m)
  get_filename_component(dir "${bin}" DIRECTORY)
  set(rpaths "")
  foreach(rp IN LISTS m_RPATHS)
    string(REPLACE "@loader_path" "${dir}" rp "${rp}")
    string(REPLACE "@executable_path" "${_built_exe_dir}" rp "${rp}")
    list(APPEND rpaths "${rp}")
  endforeach()
  list(APPEND rpaths ${inherited})
  foreach(ref IN LISTS m_LIBS)
    if(ref MATCHES "^/(usr/lib|System)/")
      continue()  # macOS's own
    endif()
    oi_resolve("${ref}" "${bin}" "${rpaths}" path)
    if(path STREQUAL "")
      if(ref IN_LIST m_WEAK)
        continue()
      endif()
      message(FATAL_ERROR "${bin} loads ${ref}, which isn't found on this computer")
    endif()
    file(REAL_PATH "${path}" real)
    if(real STREQUAL _spinnaker_real AND NOT OI_BUNDLE_SPINNAKER)
      continue()  # left to the Spinnaker SDK on the other computer
    endif()
    get_filename_component(name "${ref}" NAME)
    get_property(source GLOBAL PROPERTY "OI_SOURCE_OF_${name}")
    if(source)
      if(NOT source STREQUAL real)
        message(FATAL_ERROR "two different libraries are named ${name}: ${source} and ${real}")
      endif()
      continue()
    endif()
    set_property(GLOBAL PROPERTY "OI_SOURCE_OF_${name}" "${real}")
    set_property(GLOBAL APPEND PROPERTY OI_BUNDLED "${name}")
    oi_collect("${real}" "${rpaths}")
  endforeach()
endfunction()

if(NOT EXISTS "${_exe}")
  message(FATAL_ERROR "${_exe} isn't there: install the app first")
endif()

# 1. Which libraries, and copy them (anew each time, so none is left over from an older install).
oi_collect("${OI_BUILT_EXE}" "")
get_property(_bundled GLOBAL PROPERTY OI_BUNDLED)
file(REMOVE_RECURSE "${_frameworks}")
file(MAKE_DIRECTORY "${_frameworks}")
foreach(name IN LISTS _bundled)
  get_property(source GLOBAL PROPERTY "OI_SOURCE_OF_${name}")
  message(STATUS "Bundling: ${name} (from ${source})")
  # A universal library (Intel and Apple silicon) is kept for this app's processor only.
  oi_run(archs /usr/bin/lipo -archs "${source}")
  string(STRIP "${archs}" archs)
  if(archs MATCHES " ")
    oi_run(out /usr/bin/lipo -thin ${OI_ARCH} "${source}" -output "${_frameworks}/${name}")
  else()
    file(COPY_FILE "${source}" "${_frameworks}/${name}")
  endif()
  file(CHMOD "${_frameworks}/${name}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
       GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
  # Homebrew keeps a library's license in Cellar/<name>/<version>: it goes along (libusb's LGPL, for
  # one, asks for it).
  if(source MATCHES "^(.*/Cellar/([^/]+)/[^/]+)/lib/")
    set(keg "${CMAKE_MATCH_1}")
    set(formula "${CMAKE_MATCH_2}")
    file(GLOB licenses "${keg}/COPYING*" "${keg}/LICENSE*")
    if(licenses)
      file(COPY ${licenses} DESTINATION "${OI_APP}/Contents/Resources/licenses/${formula}")
    endif()
  endif()
endforeach()

# 2. Point everything at the copies, and forget this computer's folders.
set(_binaries "${_exe}")
foreach(name IN LISTS _bundled)
  list(APPEND _binaries "${_frameworks}/${name}")
endforeach()
set(_minos "0")
set(_minos_from "")
foreach(bin IN LISTS _binaries)
  oi_read_macho("${bin}" m)
  set(args "")
  if(NOT bin STREQUAL _exe)
    get_filename_component(name "${bin}" NAME)
    list(APPEND args -id "@rpath/${name}")
  endif()
  foreach(ref IN LISTS m_LIBS)
    get_filename_component(name "${ref}" NAME)
    if(name IN_LIST _bundled AND NOT ref STREQUAL "@rpath/${name}")
      list(APPEND args -change "${ref}" "@rpath/${name}")
    endif()
  endforeach()
  foreach(rp IN LISTS m_RPATHS)
    list(APPEND args -delete_rpath "${rp}")
  endforeach()
  if(args)
    oi_run(out ${_install_name_tool} ${args} "${bin}")
  endif()
  # Added after the deletions, which make room for them.
  if(bin STREQUAL _exe)
    set(args -add_rpath "@executable_path/../Frameworks")
    if(_spinnaker_dir AND NOT OI_BUNDLE_SPINNAKER)
      # libSpinnaker finds its GenApi libraries through the program's search paths.
      list(APPEND args -add_rpath "${_spinnaker_dir}")
    endif()
  else()
    set(args -add_rpath "@loader_path")
  endif()
  oi_run(out ${_install_name_tool} ${args} "${bin}")
  if(m_MINOS VERSION_GREATER _minos)
    set(_minos "${m_MINOS}")
    set(_minos_from "")
  endif()
  if(m_MINOS VERSION_EQUAL _minos)
    get_filename_component(name "${bin}" NAME)
    list(APPEND _minos_from "${name}")
  endif()
endforeach()

# 3. The oldest macOS it runs on: what the newest part needs (else macOS would open it on an older
# system, where it would fail to start without saying why).
set(_plist "${OI_APP}/Contents/Info.plist")
execute_process(COMMAND /usr/bin/plutil -extract LSMinimumSystemVersion raw "${_plist}"
                OUTPUT_VARIABLE _plist_min OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE _r)
if(NOT _r EQUAL 0)
  set(_plist_min "0")
endif()
if(_minos VERSION_GREATER _plist_min)
  oi_run(out /usr/bin/plutil -replace LSMinimumSystemVersion -string "${_minos}" "${_plist}")
endif()
string(JOIN ", " _minos_from ${_minos_from})
message(STATUS "OpenIris2.app runs on macOS ${_minos} or later (set by ${_minos_from})")
if(OI_DEPLOYMENT_TARGET AND _minos VERSION_GREATER OI_DEPLOYMENT_TARGET)
  message(WARNING "OpenIris2.app was meant for macOS ${OI_DEPLOYMENT_TARGET} (CMAKE_OSX_DEPLOYMENT_TARGET), "
                  "but ${_minos_from} need macOS ${_minos}: build them for ${OI_DEPLOYMENT_TARGET} too "
                  "(docs/building.md, \"Packages\").")
endif()

# 4. Sign again: each library, then the app (which seals everything in it).
# codesign refuses files with Finder's extended attributes, and in a folder that iCloud Drive syncs
# (Desktop & Documents) macOS keeps adding them to new files: clear them just before, and try again
# if they came back in the meantime.
function(oi_codesign)
  foreach(attempt RANGE 1 10)
    execute_process(COMMAND /usr/bin/xattr -cr "${OI_APP}")
    execute_process(COMMAND /usr/bin/codesign ${ARGN} RESULT_VARIABLE r ERROR_VARIABLE e)
    if(r EQUAL 0)
      return()
    elseif(NOT e MATCHES "detritus")
      break()
    endif()
  endforeach()
  string(JOIN " " cmd ${ARGN})
  message(FATAL_ERROR "codesign ${cmd}\n${e}")
endfunction()
foreach(name IN LISTS _bundled)
  oi_codesign(--force --sign - "${_frameworks}/${name}")
endforeach()
oi_codesign(--force --sign - "${OI_APP}")
# (Not --strict: that also refuses the attributes, which aren't part of the signature and aren't
# zipped, but may be back already.)
oi_codesign(--verify --deep "${OI_APP}")
list(LENGTH _bundled _n)
message(STATUS "OpenIris2.app: ${_n} libraries bundled, signed (ad hoc)")

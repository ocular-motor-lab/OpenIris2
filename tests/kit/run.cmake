# The SDK's test (PLUGINS-SPEC 22.2), run by CTest: installs the SDK of the build being tested,
# moves it, configures and builds tests/kit, a plugin outside OpenIris 2's build, against the moved
# copy, and runs its check, which loads the module and tracks with it.
# -D: SOURCE (tests/kit), BUILD (its build folder), FROM (OpenIris 2's build folder), REPO (its source),
#     SDK (where the SDK is installed), GENERATOR, PLATFORM, MAKE_PROGRAM, CXX (the compiler: the core's), CONFIG.
file(REMOVE_RECURSE ${SDK} ${SDK}-moved ${BUILD})
execute_process(COMMAND ${CMAKE_COMMAND} --install ${FROM} --config ${CONFIG} --component OpenIris2_sdk --prefix ${SDK}
                RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "the SDK didn't install from ${FROM}")
endif()

# Nothing of this computer is in the SDK's package: not the source, not the build.
file(GLOB_RECURSE _package_files ${SDK}/lib/cmake/*)
foreach(_f IN LISTS _package_files)
  file(READ ${_f} _text)
  foreach(_path ${REPO} ${FROM})
    string(FIND "${_text}" "${_path}" _at)
    if(NOT _at EQUAL -1)
      message(FATAL_ERROR "${_f} names ${_path}: the SDK can't be moved")
    endif()
  endforeach()
endforeach()

# Moved: the original is gone, so nothing may point back at it.
file(RENAME ${SDK} ${SDK}-moved)
set(_args -S ${SOURCE} -B ${BUILD} -G ${GENERATOR} -DCMAKE_PREFIX_PATH=${SDK}-moved -DCMAKE_CXX_COMPILER=${CXX})
if(PLATFORM)
  list(APPEND _args -A ${PLATFORM})
endif()
if(MAKE_PROGRAM)
  list(APPEND _args -DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM})
endif()
if(CONFIG)
  list(APPEND _args -DCMAKE_BUILD_TYPE=${CONFIG})
endif()
execute_process(COMMAND ${CMAKE_COMMAND} ${_args} RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "the example plugin didn't configure with the SDK in ${SDK}-moved")
endif()
execute_process(COMMAND ${CMAKE_COMMAND} --build ${BUILD} --config ${CONFIG} RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "the example plugin didn't build")
endif()
set(_check ${BUILD}/bin/kit_check)
if(CMAKE_HOST_WIN32)
  string(APPEND _check .exe)
endif()
execute_process(COMMAND ${_check} RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "the example plugin built, but its check failed")
endif()
file(REMOVE_RECURSE ${SDK}-moved)

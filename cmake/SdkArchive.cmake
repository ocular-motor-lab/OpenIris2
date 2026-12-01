# Makes the SDK's archive (cmake/Sdk.cmake, the target sdk_package): installs the component
# OpenIris2_sdk into a folder named NAME and packs that folder, so it unpacks into one folder.
#   cmake -DBUILD=<build folder> -DNAME=<archive name> -DCONFIG=<configuration> -DWINDOWS=0|1 -DLINUX=0|1
#         -P SdkArchive.cmake
# The archive is BUILD/NAME.zip (BUILD/NAME.tar.gz on Linux) and BUILD/NAME.<ext>.sha256 holds its SHA-256.
set(_stage ${BUILD}/sdk-stage)
file(REMOVE_RECURSE ${_stage})
execute_process(COMMAND ${CMAKE_COMMAND} --install ${BUILD} --config ${CONFIG} --component OpenIris2_sdk
                        --prefix ${_stage}/${NAME} RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "installing the SDK into ${_stage}/${NAME} failed")
endif()
if(LINUX)
  set(_archive ${NAME}.tar.gz)
  set(_pack czf)
  set(_format)
else()
  set(_archive ${NAME}.zip)
  set(_pack cf)
  set(_format --format=zip)
endif()
file(REMOVE ${BUILD}/${_archive})
execute_process(COMMAND ${CMAKE_COMMAND} -E tar ${_pack} ${BUILD}/${_archive} ${_format} ${NAME}
                WORKING_DIRECTORY ${_stage} RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "packing ${_archive} failed")
endif()
file(SHA256 ${BUILD}/${_archive} _hash)
file(WRITE ${BUILD}/${_archive}.sha256 "${_hash}  ${_archive}\n")
file(REMOVE_RECURSE ${_stage})
file(SIZE ${BUILD}/${_archive} _size)
message(STATUS "OpenIris 2: ${BUILD}/${_archive} (${_size} bytes), SHA-256 ${_hash}")

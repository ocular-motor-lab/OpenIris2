add_library(openiris_remote STATIC engine.cpp interfaces.cpp remote.cpp shm.cpp)
add_library(openiris::remote ALIAS openiris_remote)
target_include_directories(openiris_remote PUBLIC include)
target_link_libraries(openiris_remote PUBLIC openiris::core PRIVATE openiris_asio openiris_zstd openiris_warnings)


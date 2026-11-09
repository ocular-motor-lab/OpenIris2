add_library(openiris_remote STATIC src/engine.cpp src/remote.cpp src/shm.cpp)
add_library(openiris::remote ALIAS openiris_remote)
target_include_directories(openiris_remote PUBLIC include)
target_link_libraries(openiris_remote PUBLIC openiris::core PRIVATE openiris_asio openiris_zstd openiris_warnings)

target_compile_definitions(openiris_remote PRIVATE OPENIRIS_VERSION="${PROJECT_VERSION}")

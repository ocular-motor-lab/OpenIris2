add_executable(openiris2-bench bench.cpp)
target_link_libraries(openiris2-bench PRIVATE openiris::core openiris_warnings)

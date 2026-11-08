add_executable(openiris2-bench bench.cpp)
target_link_libraries(openiris2-bench PRIVATE openiris::core openiris_warnings)

add_executable(openiris2-process process.cpp)
target_link_libraries(openiris2-process PRIVATE openiris::core openiris_warnings)

add_executable(openiris2-serve serve.cpp)
target_link_libraries(openiris2-serve PRIVATE openiris::core openiris::remote openiris_warnings)

add_executable(openiris2-latency latency.cpp)
target_link_libraries(openiris2-latency PRIVATE openiris::core openiris_warnings)

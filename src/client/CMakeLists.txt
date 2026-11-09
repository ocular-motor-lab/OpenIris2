# What an interface talks to (ENGINE-SPEC 6): an engine in this process, or (later) elsewhere.
add_library(openiris_client STATIC src/client.cpp src/local_client.cpp)
add_library(openiris::client ALIAS openiris_client)
target_include_directories(openiris_client PUBLIC include)
target_link_libraries(openiris_client PUBLIC openiris::core openiris::remote PRIVATE openiris_warnings)

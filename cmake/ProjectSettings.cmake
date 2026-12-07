include_guard(GLOBAL)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

add_library(dns_resolver_build_options INTERFACE)
add_library(dns_resolver::build_options
    ALIAS dns_resolver_build_options
)

target_compile_options(dns_resolver_build_options INTERFACE
    "$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/MP>"
    "$<$<COMPILE_LANG_AND_ID:CXX,GNU>:-Wall;-Wextra;-Wpedantic>"
)

add_library(dns_resolver_cxx_version INTERFACE)
add_library(dns_resolver::cxx_version
    ALIAS dns_resolver_cxx_version
)

target_compile_features(dns_resolver_cxx_version
    INTERFACE cxx_std_20
)
cmake_minimum_required(VERSION 3.24)

project(DNSResolver VERSION 0.1.0 LANGUAGES CXX)

include(CMakePrintHelpers)

cmake_print_variables(
    CMAKE_MODULE_PATH
    CMAKE_PREFIX_PATH
    CMAKE_INSTALL_PREFIX
)

include(cmake/ProjectSettings.cmake)
include(cmake/Dependencies.cmake)

include(CTest)

if(BUILD_TESTING)
    include(cmake/Testing.cmake)
endif()

find_package(Threads REQUIRED)

add_subdirectory(src)

if(BUILD_TESTING)
    add_subdirectory(test)
endif()

# Separate consumer test project for the installed ili2db CMake package
# (06-implementation-phases.md phase 0 exit criterion: an empty consumer must
# be able to find the package).
#
# The installed package can resolve iox-cpp and ilic through CMake package
# metadata. This test still provisions the pinned source dependencies when it
# runs without a vcpkg toolchain, preserving the source-consumer fallback:
#   ilic-fork via iox-cpp (IOX_ENABLE_ILIC + IOX_FETCH_ILIC/IOX_ILIC_SOURCE_DIR)
#   iox-cpp via FetchContent or IOX_SOURCE_DIR
#
# The pins are passed in by cmake/run_consumer_test.cmake so they can never
# drift from the ili2db-cpp source baseline.

cmake_minimum_required(VERSION 3.20)

project(ili2db_installed_consumer LANGUAGES CXX)

option(ILI2DB_CONSUMER_USE_INSTALLED_DEPS
    "Resolve ilic and iox through installed CMake packages"
    OFF
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Fixed output location: the driver script runs the binary after the build.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

if(ILI2DB_CONSUMER_USE_INSTALLED_DEPS)
    find_package(ilic CONFIG REQUIRED)
    find_package(iox CONFIG REQUIRED)
else()
    include(FetchContent)

    if(NOT DEFINED ILI2DB_CONSUMER_IOX_GIT_TAG)
        message(FATAL_ERROR "ILI2DB_CONSUMER_IOX_GIT_TAG not provided by the driver")
    endif()
    if(NOT DEFINED ILI2DB_CONSUMER_ILIC_GIT_TAG)
        message(FATAL_ERROR "ILI2DB_CONSUMER_ILIC_GIT_TAG not provided by the driver")
    endif()

    # iox registers its whole test tree when BUILD_TESTING is ON, even as an
    # embedded subdirectory.
    set(BUILD_TESTING OFF CACHE BOOL "" FORCE)

    set(IOX_ENABLE_ILIC ON CACHE BOOL "" FORCE)
    set(IOX_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(IOX_BUILD_TOOLS OFF CACHE BOOL "" FORCE)

    # Note: DEFINED guards are required — CMake evaluates undefined variables in
    # if(<var> STREQUAL "") as literal strings, which would wrongly select this
    # branch.
    if(DEFINED ILI2DB_CONSUMER_ILIC_SOURCE_DIR AND
       DEFINED ILI2DB_CONSUMER_IOX_SOURCE_DIR AND
       NOT ILI2DB_CONSUMER_ILIC_SOURCE_DIR STREQUAL "" AND
       NOT ILI2DB_CONSUMER_IOX_SOURCE_DIR STREQUAL "")
        set(IOX_ILIC_SOURCE_DIR "${ILI2DB_CONSUMER_ILIC_SOURCE_DIR}" CACHE PATH "" FORCE)
        add_subdirectory("${ILI2DB_CONSUMER_IOX_SOURCE_DIR}"
            "${CMAKE_BINARY_DIR}/deps/iox"
            EXCLUDE_FROM_ALL)
    else()
        set(IOX_FETCH_ILIC ON CACHE BOOL "" FORCE)
        set(IOX_ILIC_GIT_TAG "${ILI2DB_CONSUMER_ILIC_GIT_TAG}" CACHE STRING "" FORCE)
        FetchContent_Declare(iox
            GIT_REPOSITORY "https://github.com/edigonzales/iox-cpp.git"
            GIT_TAG "${ILI2DB_CONSUMER_IOX_GIT_TAG}"
        )
        FetchContent_MakeAvailable(iox)
    endif()
endif()

find_package(ili2db CONFIG REQUIRED)

if(NOT TARGET ili2db::core)
    message(FATAL_ERROR "installed package does not provide ili2db::core")
endif()
if(NOT TARGET ili2db::model)
    message(FATAL_ERROR "installed package does not provide ili2db::model")
endif()
if(NOT TARGET ili2db::mapping)
    message(FATAL_ERROR "installed package does not provide ili2db::mapping")
endif()
foreach(required_target
    ili2db::schema
    ili2db::db
    ili2db::metadata
    ili2db::iox-core
    ili2db::geometry
    ili2db::transfer
)
    if(NOT TARGET ${required_target})
        message(FATAL_ERROR "installed package does not provide ${required_target}")
    endif()
endforeach()

add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE
    ili2db::core
    ili2db::model   # also exercises the transitive ilic::core dependency
)

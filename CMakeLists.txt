cmake_minimum_required(VERSION 3.16)
project(opal-controller VERSION 1.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
find_package(Threads REQUIRED)
enable_testing()

# --- inner layers: standard library only, always buildable ------------------
add_library(opalctl_core STATIC core/src/core.cpp core/src/focus.cpp core/src/flash_package.cpp)
target_include_directories(opalctl_core PUBLIC core/include)
target_compile_options(opalctl_core PRIVATE -Wall -Wextra)

add_library(opalctl_app STATIC app/src/session_runner.cpp app/src/service.cpp app/src/autofocus.cpp)
target_include_directories(opalctl_app PUBLIC app/include ports/include)
target_link_libraries(opalctl_app PUBLIC opalctl_core)
target_compile_options(opalctl_app PRIVATE -Wall -Wextra)

add_executable(test_core tests/test_core.cpp)
target_link_libraries(test_core PRIVATE opalctl_app)
add_test(NAME core COMMAND test_core)
add_test(NAME architecture COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_architecture.sh)

# --- adapters and the binary: need the pinned host library ------------------
# The camera's firmware speaks depthai-shared at commit d4200a6; the host
# library must be depthai-core 2.15.1 built against exactly that revision
# (docs/knowledge-base/05-host-protocol.md). deps/build.sh produces it.
set(OPALCTL_DEPTHAI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps/src/depthai-core/build"
    CACHE PATH "build dir of the pinned depthai-core (from deps/build.sh)")

find_package(depthai CONFIG QUIET PATHS "${OPALCTL_DEPTHAI_DIR}" NO_DEFAULT_PATH)
if(depthai_FOUND)
    find_package(ZLIB REQUIRED)
    add_library(opalctl_adapters STATIC adapters/src/depthai_camera.cpp adapters/src/system.cpp adapters/src/flash_files.cpp)
    target_include_directories(opalctl_adapters PUBLIC adapters/include ports/include)
    target_link_libraries(opalctl_adapters PUBLIC opalctl_core PRIVATE depthai::core usb-1.0 ZLIB::ZLIB Threads::Threads)

    add_executable(opalctl cmd/opalctl.cpp)
    target_compile_definitions(opalctl PRIVATE OPALCTL_VERSION="${PROJECT_VERSION}")
    target_link_libraries(opalctl PRIVATE opalctl_app opalctl_adapters)
else()
    message(WARNING "pinned depthai-core not found in ${OPALCTL_DEPTHAI_DIR}: "
                    "building core, app and tests only. Run deps/build.sh for the opalctl binary.")
endif()

#############################################################################
#Copyright (c) 2021,
#
#Distributed under the terms of the BSD 3-Clause License.
#
#The full license is in the file LICENSE, distributed with this software.
#############################################################################

cmake_minimum_required(VERSION 3.24)
project(xeus-lua)
set(CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake;${CMAKE_MODULE_PATH}")

set(XEUS_LUA_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include)

# Versionning
# ===========

file(STRINGS "${XEUS_LUA_INCLUDE_DIR}/xeus-lua/xeus_lua_config.hpp" version_defines
     REGEX "#define XEUS_LUA_VERSION_(MAJOR|MINOR|PATCH)")
foreach (ver ${version_defines})
    if (ver MATCHES "#define XEUS_LUA_VERSION_(MAJOR|MINOR|PATCH) +([^ ]+)$")
        set(XEUS_LUA_VERSION_${CMAKE_MATCH_1} "${CMAKE_MATCH_2}" CACHE INTERNAL "")
    endif ()
endforeach ()
set(${PROJECT_NAME}_VERSION
    ${XEUS_LUA_VERSION_MAJOR}.${XEUS_LUA_VERSION_MINOR}.${XEUS_LUA_VERSION_PATCH})
message(STATUS "Building xeus-lua v${${PROJECT_NAME}_VERSION}")

include(GNUInstallDirs)

# Build options
# =============

option(XEUS_LUA_BUILD_STATIC "Build xeus-lua static library" OFF)
option(XEUS_LUA_BUILD_SHARED "Build xeus-lua shared library" ON)
option(XEUS_LUA_BUILD_EXECUTABLE "Build the xlua executable" ON)
option(XEUS_LUA_USE_LUAJIT "Use LuaJit" OFF)

if(EMSCRIPTEN)
    # the wasm kernel is a static xeus-lua linked into xlua.js / xlua.wasm
    set_property(GLOBAL PROPERTY TARGET_SUPPORTS_SHARED_LIBS TRUE)
    set(XEUS_LUA_BUILD_STATIC ON)
    set(XEUS_LUA_BUILD_SHARED OFF)
    set(XEUS_LUA_BUILD_EXECUTABLE OFF)
    # FindLua searches for libm, which emscripten has no file for
    set(LUA_MATH_LIBRARY "m" CACHE STRING "math library")
endif()

# Dependencies
# ============

set(xeus_REQUIRED_VERSION 6.2.0)
set(Lua_REQUIRED_VERSION 5.4.0)

find_package(xeus ${xeus_REQUIRED_VERSION} REQUIRED)

if(XEUS_LUA_USE_LUAJIT)
    find_package(LuaJIT REQUIRED)
    set(XEUS_LUA_LUA_LIBRARIES ${LUAJIT_LIBRARIES})
    set(XEUS_LUA_LUA_INCLUDE_DIR ${LUAJIT_INCLUDE_DIR})
    set(XEUS_LUA_KERNEL_DISPLAY_NAME "LuaJIT (XLua)")
    add_compile_definitions(XEUS_LUA_USE_LUAJIT SOL_LUAJIT=1)
else()
    find_package(Lua ${Lua_REQUIRED_VERSION} REQUIRED)
    set(XEUS_LUA_LUA_LIBRARIES ${LUA_LIBRARIES})
    set(XEUS_LUA_LUA_INCLUDE_DIR ${LUA_INCLUDE_DIR})
    set(XEUS_LUA_KERNEL_DISPLAY_NAME "Lua ${LUA_VERSION_STRING} (XLua)")
endif()

# Kernelspec
# ==========

configure_file (
    "${CMAKE_CURRENT_SOURCE_DIR}/share/jupyter/kernels/xlua/kernel.json.in"
    "${CMAKE_CURRENT_BINARY_DIR}/share/jupyter/kernels/xlua/kernel.json"
)

# Source files
# ============

set(XEUS_LUA_HEADERS
    include/xeus-lua/xeus_lua_config.hpp
    include/xeus-lua/xinterpreter.hpp
)

set(XEUS_LUA_SRC
    src/xinterpreter.cpp
    src/xextend.cpp
    src/xcomplete.cpp
    src/xio.cpp
    src/xdisplay.cpp
    src/xjson.cpp
    src/xtime.cpp
    src/xcomm.cpp
    src/xwidgets.cpp
)

# Targets
# =======

set(CMAKE_INSTALL_RPATH "${CMAKE_INSTALL_PREFIX}/lib;${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}")

if(NOT EMSCRIPTEN)
    find_package(Threads REQUIRED)
endif()

macro(xeus_lua_set_common_options target_name)
    target_compile_features(${target_name} PRIVATE cxx_std_17)
    if (MSVC)
        target_compile_options(${target_name} PUBLIC /wd4251 /wd4141)
        target_compile_options(${target_name} PUBLIC /wd4018 /wd4267 /wd4715 /wd4146 /wd4129)
    elseif (NOT EMSCRIPTEN)
        target_compile_options(${target_name} PUBLIC -Wunused-parameter -Wextra -Wreorder)
    endif ()

    if (APPLE)
        set_target_properties(${target_name} PROPERTIES MACOSX_RPATH ON)
    else ()
        set_target_properties(${target_name} PROPERTIES
            BUILD_WITH_INSTALL_RPATH 1
            SKIP_BUILD_RPATH FALSE
        )
    endif ()

    set_target_properties(${target_name} PROPERTIES INSTALL_RPATH_USE_LINK_PATH TRUE)
endmacro()

# Common macro for shared and static library xeus-lua
macro(xeus_lua_create_target target_name linkage output_name)
    add_library(${target_name} ${linkage} ${XEUS_LUA_SRC} ${XEUS_LUA_HEADERS})
    xeus_lua_set_common_options(${target_name})

    set_target_properties(${target_name} PROPERTIES
                          PUBLIC_HEADER "${XEUS_LUA_HEADERS}"
                          PREFIX ""
                          VERSION ${${PROJECT_NAME}_VERSION}
                          SOVERSION ${XEUS_LUA_VERSION_MAJOR}
                          POSITION_INDEPENDENT_CODE ON
                          OUTPUT_NAME "lib${output_name}")

    target_compile_definitions(${target_name} PUBLIC "XEUS_LUA_EXPORTS")

    target_include_directories(${target_name}
                               PUBLIC
                               ${XEUS_LUA_LUA_INCLUDE_DIR}
                               $<BUILD_INTERFACE:${XEUS_LUA_INCLUDE_DIR}>
                               $<INSTALL_INTERFACE:include>)

    target_link_libraries(${target_name}
        PUBLIC xeus
        PRIVATE ${XEUS_LUA_LUA_LIBRARIES})

    if (APPLE)
        target_link_libraries(${target_name} PRIVATE "-undefined dynamic_lookup")
    endif ()
    if (NOT EMSCRIPTEN)
        target_link_libraries(${target_name} PRIVATE Threads::Threads)
    endif ()
endmacro()

set(XEUS_LUA_TARGETS "")

if (XEUS_LUA_BUILD_SHARED)
    xeus_lua_create_target(xeus-lua SHARED xeus-lua)
    list(APPEND XEUS_LUA_TARGETS xeus-lua)
endif ()

if (XEUS_LUA_BUILD_STATIC)
    # On Windows, a static library should use a different output name
    # to avoid the conflict with the import library of a shared one.
    if (CMAKE_HOST_WIN32)
        xeus_lua_create_target(xeus-lua-static STATIC xeus-lua-static)
    else ()
        xeus_lua_create_target(xeus-lua-static STATIC xeus-lua)
    endif ()
    list(APPEND XEUS_LUA_TARGETS xeus-lua-static)
endif ()

# the library the kernel executable links against
if (XEUS_LUA_BUILD_SHARED)
    set(XEUS_LUA_KERNEL_LIBRARY xeus-lua)
else ()
    set(XEUS_LUA_KERNEL_LIBRARY xeus-lua-static)
endif ()

# native kernel
if (XEUS_LUA_BUILD_EXECUTABLE)
    find_package(xeus-zmq 4.0.0 REQUIRED)
    add_executable(xlua src/main.cpp)
    xeus_lua_set_common_options(xlua)
    target_link_libraries(xlua PRIVATE
        ${XEUS_LUA_KERNEL_LIBRARY} xeus-zmq Threads::Threads ${XEUS_LUA_LUA_LIBRARIES})
endif()

# wasm kernel
if(EMSCRIPTEN)
    include(WasmBuildOptions)
    find_package(xeus-lite REQUIRED)
    add_executable(xlua src/main_emscripten_kernel.cpp)
    target_compile_features(xlua PRIVATE cxx_std_17)
    target_link_libraries(xlua PRIVATE
        ${XEUS_LUA_KERNEL_LIBRARY} xeus-lite ${XEUS_LUA_LUA_LIBRARIES})
    xeus_wasm_compile_options(xlua)
    xeus_wasm_link_options(xlua "web,worker")
endif()

# Installation
# ============

# kernel + kernelspec
if(EMSCRIPTEN)
    install(FILES
            "$<TARGET_FILE_DIR:xlua>/xlua.wasm"
            "$<TARGET_FILE_DIR:xlua>/xlua.js"
            DESTINATION ${CMAKE_INSTALL_BINDIR})
elseif(XEUS_LUA_BUILD_EXECUTABLE)
    install(TARGETS xlua
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

if(XEUS_LUA_BUILD_EXECUTABLE OR EMSCRIPTEN)
    set(XJUPYTER_DATA_DIR "share/jupyter" CACHE STRING "Jupyter data directory")

    # XEXTRA_JUPYTER_DATA_DIR: optional extra path for the kernelspec
    foreach(data_dir ${XJUPYTER_DATA_DIR} ${XEXTRA_JUPYTER_DATA_DIR})
        install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/share/jupyter/kernels
                DESTINATION ${data_dir}
                PATTERN "*.in" EXCLUDE
                PATTERN "kernel.json" EXCLUDE)
        install(FILES ${CMAKE_CURRENT_BINARY_DIR}/share/jupyter/kernels/xlua/kernel.json
                DESTINATION ${data_dir}/kernels/xlua)
    endforeach()
endif ()

# libraries + cmake package
if(NOT EMSCRIPTEN)
    include(CMakePackageConfigHelpers)

    set(XEUS_LUA_CMAKECONFIG_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}" CACHE STRING "install path for xeus-luaConfig.cmake")

    install(TARGETS ${XEUS_LUA_TARGETS}
            EXPORT ${PROJECT_NAME}-targets
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
            LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
            PUBLIC_HEADER DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/xeus-lua)

    # Makes the project importable from the build directory
    export(EXPORT ${PROJECT_NAME}-targets
           FILE "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Targets.cmake")

    # Configure 'xeus-luaConfig.cmake' for a build tree
    set(XEUS_LUA_CONFIG_CODE "####### Expanded from \@XEUS_LUA_CONFIG_CODE\@ #######\n")
    set(XEUS_LUA_CONFIG_CODE "${XEUS_LUA_CONFIG_CODE}set(CMAKE_MODULE_PATH \"${CMAKE_CURRENT_SOURCE_DIR}/cmake;\${CMAKE_MODULE_PATH}\")\n")
    set(XEUS_LUA_CONFIG_CODE "${XEUS_LUA_CONFIG_CODE}##################################################")
    configure_package_config_file(${PROJECT_NAME}Config.cmake.in
                                  "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake"
                                  INSTALL_DESTINATION ${PROJECT_BINARY_DIR})

    # Configure 'xeus-luaConfig.cmake.in for an install tree
    set(XEUS_LUA_CONFIG_CODE "")
    configure_package_config_file(${PROJECT_NAME}Config.cmake.in
                                  "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/${PROJECT_NAME}Config.cmake"
                                  INSTALL_DESTINATION ${XEUS_LUA_CMAKECONFIG_INSTALL_DIR})

    write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake
                                     VERSION ${${PROJECT_NAME}_VERSION}
                                     COMPATIBILITY AnyNewerVersion)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/${PROJECT_NAME}Config.cmake
                  ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake
                  DESTINATION ${XEUS_LUA_CMAKECONFIG_INSTALL_DIR})

    install(EXPORT ${PROJECT_NAME}-targets
            FILE ${PROJECT_NAME}Targets.cmake
            DESTINATION ${XEUS_LUA_CMAKECONFIG_INSTALL_DIR})
endif ()

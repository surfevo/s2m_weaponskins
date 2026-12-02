cmake_minimum_required(VERSION 3.18)

if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(s2m_weaponskins CXX)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

    if (DEFINED ENV{SOURCE2MOD_SDK} AND EXISTS "$ENV{SOURCE2MOD_SDK}/CMakeLists.txt")
        file(TO_CMAKE_PATH "$ENV{SOURCE2MOD_SDK}" _s2m_sdk_dir)
        add_subdirectory("${_s2m_sdk_dir}" "${CMAKE_BINARY_DIR}/source2mod-sdk")
    elseif (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendor/source2mod-sdk/CMakeLists.txt")
        add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/vendor/source2mod-sdk" "${CMAKE_BINARY_DIR}/source2mod-sdk")
    else ()
        include(FetchContent)
        FetchContent_Declare(
            source2mod_sdk
            GIT_REPOSITORY https://github.com/Source2Mod/source2mod-sdk.git
            GIT_TAG main
            GIT_SHALLOW TRUE
        )
        FetchContent_MakeAvailable(source2mod_sdk)
    endif ()
endif()

add_source2mod_plugin(s2m_weaponskins
    src/plugin.cpp
    src/core/config_manager.cpp
    src/core/map_rules.cpp
    src/econ_catalog/econ_catalog.cpp
    src/inspect_codec/inspect_codec.cpp
    src/storage/storage_manager.cpp
    src/skin_applier/skin_applier.cpp
    src/studio_3d/studio_3d.cpp
    src/ui_controller/ui_controller.cpp
    src/public_api/public_api.cpp
)

if (EXISTS "${CMAKE_SOURCE_DIR}/s2m/CustomhudManager_s2m/public")
    set(_customhud_inc "${CMAKE_SOURCE_DIR}/s2m/CustomhudManager_s2m/public")
else()
    set(_customhud_inc "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
endif()

target_include_directories(s2m_weaponskins PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/public
    ${_customhud_inc}
)

if (MSVC)
    target_compile_options(s2m_weaponskins PRIVATE /utf-8)
    target_compile_definitions(s2m_weaponskins PRIVATE NOMINMAX)
endif()

# Standalone pure C++20 unit tests (no CS2 server required)
add_executable(s2m_weaponskins_tests
    tests/test_core.cpp
    src/core/map_rules.cpp
    src/econ_catalog/econ_catalog.cpp
    src/inspect_codec/inspect_codec.cpp
)

target_include_directories(s2m_weaponskins_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/public
)

if (MSVC)
    target_compile_options(s2m_weaponskins_tests PRIVATE /utf-8)
endif()

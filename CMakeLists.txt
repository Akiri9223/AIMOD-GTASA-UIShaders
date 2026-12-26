cmake_minimum_required(VERSION 3.20)

project(UIPBR LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(UIPBR_BUILD_ASI "Build the 32-bit UIShaders.asi plugin" ON)
option(UIPBR_BUILD_TESTS "Build the host-side unit tests" ON)

set(UIPBR_CORE_SOURCES
    src/common/StringUtil.cpp
    src/common/Log.cpp
    src/config/IniFile.cpp
    src/config/Config.cpp
    src/material/MaterialCatalog.cpp
    src/lighting/LightSelector.cpp
    src/environment/SphericalHarmonics.cpp
)

add_library(uipbr_core STATIC ${UIPBR_CORE_SOURCES})
target_include_directories(uipbr_core PUBLIC src)
target_compile_definitions(uipbr_core PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
if(MSVC)
    target_compile_options(uipbr_core PRIVATE /utf-8 /W3 /permissive-)
    set_property(TARGET uipbr_core PROPERTY MSVC_RUNTIME_LIBRARY
        "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

if(UIPBR_BUILD_TESTS)
    add_executable(UIPBRTests tests/TestMain.cpp)
    target_link_libraries(UIPBRTests PRIVATE uipbr_core)
    target_compile_definitions(UIPBRTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
    if(MSVC)
        target_compile_options(UIPBRTests PRIVATE /utf-8 /W3 /permissive-)
        set_property(TARGET UIPBRTests PROPERTY MSVC_RUNTIME_LIBRARY
            "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    set_target_properties(UIPBRTests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/build-tests"
        RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_CURRENT_SOURCE_DIR}/build-tests"
        RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_CURRENT_SOURCE_DIR}/build-tests"
    )
endif()

if(UIPBR_BUILD_ASI)
    set(PLUGIN_SDK_DIR "B:/plugin-sdk-master" CACHE PATH "plugin-sdk checkout")
    if(NOT EXISTS "${PLUGIN_SDK_DIR}/plugin_sa/plugin_sa.h")
        message(FATAL_ERROR "plugin-sdk not found at ${PLUGIN_SDK_DIR}")
    endif()
    set(PLUGIN_SDK_RELEASE_LIB
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/plugin-sdk-release/lib/Plugin.lib"
        CACHE FILEPATH "release Plugin-SDK static library")
    if(NOT EXISTS "${PLUGIN_SDK_RELEASE_LIB}")
        set(PLUGIN_SDK_RELEASE_LIB "${PLUGIN_SDK_DIR}/output/lib/Plugin.lib")
    endif()

    add_library(PluginSDKDebug STATIC IMPORTED)
    set_target_properties(PluginSDKDebug PROPERTIES
        IMPORTED_LOCATION "${PLUGIN_SDK_DIR}/output/lib/Plugin_d.lib")
    add_library(PluginSDKRelease STATIC IMPORTED)
    set_target_properties(PluginSDKRelease PROPERTIES
        IMPORTED_LOCATION "${PLUGIN_SDK_RELEASE_LIB}")

    set(UIPBR_ASI_SOURCES
        src/main.cpp
        src/plugin/Plugin.cpp
        src/ui/TxdRegistry.cpp
        src/ui/Im2DHook.cpp
        src/graphics/D3DContext.cpp
        src/graphics/TextureLoader.cpp
        src/render/PbrMaterial.cpp
        src/render/PbrRenderer.cpp
        src/lighting/GameLightCollector.cpp
        src/environment/EnvironmentManager.cpp
        src/runtime/TextureIdentity.cpp
        src/runtime/UiDetection.cpp
        "${PLUGIN_SDK_DIR}/safetyhook/safetyhook.cpp"
        "${PLUGIN_SDK_DIR}/safetyhook/Zydis.c"
    )

    add_library(UI_PBR SHARED ${UIPBR_ASI_SOURCES})
    target_link_libraries(UI_PBR PRIVATE uipbr_core)
    target_include_directories(UI_PBR PRIVATE
        src
        "${PLUGIN_SDK_DIR}/plugin_sa"
        "${PLUGIN_SDK_DIR}/plugin_sa/game_sa"
        "${PLUGIN_SDK_DIR}/plugin_sa/game_sa/enums"
        "${PLUGIN_SDK_DIR}/plugin_sa/game_sa/rw"
        "${PLUGIN_SDK_DIR}/shared"
        "${PLUGIN_SDK_DIR}/shared/game"
        "${PLUGIN_SDK_DIR}/safetyhook"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
    )
    target_compile_definitions(UI_PBR PRIVATE
        GTASA
        PLUGIN_SGV_10US
        RW
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _CRT_SECURE_NO_WARNINGS
    )
    target_link_libraries(UI_PBR PRIVATE
        $<$<CONFIG:Debug>:PluginSDKDebug>
        $<$<NOT:$<CONFIG:Debug>>:PluginSDKRelease>
        "${PLUGIN_SDK_DIR}/shared/dxsdk/d3d9.lib"
        "${PLUGIN_SDK_DIR}/shared/dxsdk/dxguid.lib"
        user32
    )
    if(MSVC)
        target_compile_options(UI_PBR PRIVATE /utf-8 /EHsc /W3 /permissive- /GS-)
        target_link_options(UI_PBR PRIVATE "/MAP:${CMAKE_CURRENT_SOURCE_DIR}/dist/UIShaders.map")
        set_property(TARGET UI_PBR PROPERTY MSVC_RUNTIME_LIBRARY
            "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    set_target_properties(UI_PBR PROPERTIES
        OUTPUT_NAME "UIShaders"
        PREFIX ""
        SUFFIX ".asi"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/dist"
        RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_CURRENT_SOURCE_DIR}/dist"
        RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_CURRENT_SOURCE_DIR}/dist"
    )
endif()

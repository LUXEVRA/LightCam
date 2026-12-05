cmake_minimum_required(VERSION 3.24)

project(LightCamDiagnostics
    VERSION 0.1.0
    DESCRIPTION "Standalone read-only hardware capability detection utility for LightCam"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(LIGHTCAM_DIAG_BUILD_TESTS "Build unit tests for LightCam.Diagnostics parsers and report writers" ON)

# Core platform-independent library (parsers, types, JSON/Markdown writers)
add_library(lightcam_diagnostics_core STATIC
    src/diagnostics_types.hpp
    src/adb_probe.hpp
    src/adb_probe.cpp
    src/report_writer.hpp
    src/report_writer.cpp
)

target_include_directories(lightcam_diagnostics_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

# Standalone CLI executable
add_executable(lightcam_diagnostics
    src/main.cpp
    src/win_system_probe.hpp
    src/win_system_probe.cpp
    src/win_gpu_d3d11_probe.hpp
    src/win_gpu_d3d11_probe.cpp
    src/win_mf_probe.hpp
    src/win_mf_probe.cpp
)

target_link_libraries(lightcam_diagnostics
    PRIVATE
        lightcam_diagnostics_core
)

if(MSVC)
    # Optimized for 4-core / 8 GB RAM dev machines (e.g. i3-9100F):
    # /MP2 caps concurrent cl.exe processes to prevent RAM exhaustion/swapping,
    # /Zc:__cplusplus enables standards-conforming __cplusplus macro,
    # /W4 enforces strict warnings without third-party dependency bloat.
    foreach(tgt IN ITEMS lightcam_diagnostics_core lightcam_diagnostics)
        target_compile_options(${tgt} PRIVATE
            /W4
            /permissive-
            /Zc:__cplusplus
            /utf-8
            /MP2
            $<$<CONFIG:Release>:/O2 /Gy /Gw>
        )
        target_compile_definitions(${tgt} PRIVATE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
            UNICODE
            _UNICODE
        )
    endforeach()

    target_link_options(lightcam_diagnostics PRIVATE
        $<$<CONFIG:Release>:/OPT:REF /OPT:ICF>
    )
else()
    foreach(tgt IN ITEMS lightcam_diagnostics_core lightcam_diagnostics)
        target_compile_options(${tgt} PRIVATE
            -Wall
            -Wextra
            -Wpedantic
            $<$<CONFIG:Release>:-O2>
        )
    endforeach()
endif()

if(WIN32)
    target_link_libraries(lightcam_diagnostics PRIVATE
        d3d11
        dxgi
        dxguid
        mfplat
        mfuuid
        ole32
        advapi32
    )
endif()

if(LIGHTCAM_DIAG_BUILD_TESTS)
    enable_testing()
    add_executable(test_diagnostics_parsers
        tests/test_diagnostics_parsers.cpp
    )
    target_link_libraries(test_diagnostics_parsers PRIVATE lightcam_diagnostics_core)
    target_include_directories(test_diagnostics_parsers PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/tests"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../tests"
    )
    if(MSVC)
        target_compile_options(test_diagnostics_parsers PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /MP2)
    else()
        target_compile_options(test_diagnostics_parsers PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME diagnostics_parsers COMMAND test_diagnostics_parsers)
endif()

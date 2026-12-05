cmake_minimum_required(VERSION 3.24)

project(LightCam
    VERSION 1.0.0
    DESCRIPTION "LightCam — Hardware-Aware Android-to-Windows High-Quality Screen Mirroring & Creator Platform"
    LANGUAGES CXX
)

set(LIGHTCAM_VERSION_STRING "1.0.0-rc2")
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(LIGHTCAM_BUILD_TESTS "Build LightCam unit & integration tests" ON)
option(LIGHTCAM_BUILD_DIAGNOSTICS "Build standalone LightCam.Diagnostics tool" ON)
option(LIGHTCAM_BUILD_QT_UI "Build Qt 6 Desktop GUI if Qt6 Widgets is available" ON)
option(LIGHTCAM_REQUIRE_QT_UI "Fail CMake configure if Qt6 Widgets is missing when LIGHTCAM_BUILD_QT_UI=ON" OFF)

find_package(Threads REQUIRED)

# 1. LightCam.Core (Zero circular dependencies — foundation layer)
add_library(LightCamCore STATIC
    src/core/capability_state.hpp
    src/core/quality_profile.hpp
    src/core/quality_profile.cpp
    src/core/hardware_capabilities.hpp
    src/core/session_state.hpp
    src/core/session_state.cpp
    src/core/telemetry.hpp
    src/core/telemetry.cpp
)
add_library(LightCam::Core ALIAS LightCamCore)
target_include_directories(LightCamCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

# 2. LightCam.MediaPipeline (Depends ONLY on LightCam::Core — circular dependency eliminated!)
add_library(LightCamMediaPipeline STATIC
    src/media/framing/packet_protocol.hpp
    src/media/framing/packet_protocol.cpp
    src/media/framing/stream_config.hpp
    src/media/framing/stream_config.cpp
    src/media/framing/control_protocol.hpp
    src/media/queues/spsc_ring_buffer.hpp
    src/media/queues/media_branch_queues.hpp
    src/media/queues/media_branch_queues.cpp
    src/media/decoder/video_decoder_interface.hpp
    src/media/decoder/win_mf_d3d11_decoder.hpp
    src/media/decoder/win_mf_d3d11_decoder.cpp
    src/media/renderer/video_renderer_interface.hpp
    src/media/renderer/win_d3d11_renderer.hpp
    src/media/renderer/win_d3d11_renderer.cpp
    src/media/audio/audio_pipeline.hpp
    src/media/audio/win_wasapi_playback.hpp
    src/media/audio/win_wasapi_playback.cpp
    src/media/telemetry/pipeline_telemetry.hpp
)
add_library(LightCam::MediaPipeline ALIAS LightCamMediaPipeline)
target_link_libraries(LightCamMediaPipeline PUBLIC LightCam::Core Threads::Threads)
if(WIN32)
    target_link_libraries(LightCamMediaPipeline PUBLIC
        d3d11 dxgi dxguid d3dcompiler mfplat mfuuid ole32
    )
    target_compile_definitions(LightCamMediaPipeline PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
endif()

# 3. LightCam.IntelligentQualityEngine
add_library(LightCamIntelligentQualityEngine STATIC
    src/quality_engine/quality_classifier.hpp
    src/quality_engine/quality_classifier.cpp
    src/quality_engine/diagnostics_importer.hpp
    src/quality_engine/diagnostics_importer.cpp
    src/quality_engine/quality_engine.hpp
    src/quality_engine/quality_engine.cpp
    src/quality_engine/abr_controller.hpp
    src/quality_engine/abr_controller.cpp
    src/quality_engine/runtime_pipeline_bridge.hpp
    src/quality_engine/runtime_pipeline_bridge.cpp
)
add_library(LightCam::IntelligentQualityEngine ALIAS LightCamIntelligentQualityEngine)
target_link_libraries(LightCamIntelligentQualityEngine PUBLIC LightCam::Core LightCam::MediaPipeline)

# 4. LightCam.Transport
add_library(LightCamTransport STATIC
    src/transport/transport_interfaces.hpp
    src/transport/adb_transport.hpp
    src/transport/adb_transport.cpp
    src/transport/platform_adb_backend.hpp
    src/transport/platform_adb_backend.cpp
    src/transport/wireless_transport.hpp
    src/transport/wireless_transport.cpp
    src/transport/lan_discovery.hpp
    src/transport/lan_discovery.cpp
    src/transport/network_quality_estimator.hpp
    src/transport/network_quality_estimator.cpp
)
add_library(LightCam::Transport ALIAS LightCamTransport)
target_link_libraries(LightCamTransport PUBLIC LightCam::MediaPipeline LightCam::IntelligentQualityEngine)
if(WIN32)
    target_link_libraries(LightCamTransport PUBLIC ws2_32)
    target_compile_definitions(LightCamTransport PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
endif()

# 5. LightCam.Recording (Real Native MKV Passthrough Muxer + Coordinator + IntegrityMonitor)
add_library(LightCamRecording STATIC
    src/recording/recording_types.hpp
    src/recording/recording_coordinator.hpp
    src/recording/recording_coordinator.cpp
    src/recording/mkv_passthrough_muxer.hpp
    src/recording/mkv_passthrough_muxer.cpp
)
add_library(LightCam::Recording ALIAS LightCamRecording)
target_link_libraries(LightCamRecording PUBLIC LightCam::MediaPipeline)

# 6. LightCam.OBS & Creator Tools
add_library(LightCamObs STATIC
    src/obs/obs_creator_tools.hpp
    src/obs/obs_creator_tools.cpp
)
add_library(LightCam::OBS ALIAS LightCamObs)
target_link_libraries(LightCamObs PUBLIC LightCam::Core LightCam::Recording)

# 7. LightCam.Integration & Desktop Controller
add_library(LightCamIntegration STATIC
    src/integration/android_windows_session.hpp
    src/integration/android_windows_session.cpp
    src/desktop/app_controller.hpp
    src/desktop/app_controller.cpp
)
add_library(LightCam::Integration ALIAS LightCamIntegration)
target_link_libraries(LightCamIntegration PUBLIC
    LightCam::Transport LightCam::Recording LightCam::OBS LightCam::IntelligentQualityEngine
)

foreach(tgt IN ITEMS LightCamCore LightCamMediaPipeline LightCamIntelligentQualityEngine LightCamTransport LightCamRecording LightCamObs LightCamIntegration)
    if(MSVC)
        target_compile_options(${tgt} PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /MP2)
    else()
        target_compile_options(${tgt} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()

# 8. Qt 6 Desktop Application (enforced when LIGHTCAM_REQUIRE_QT_UI=ON in CI)
if(LIGHTCAM_BUILD_QT_UI)
    find_package(Qt6 COMPONENTS Widgets QUIET)
    if(Qt6_FOUND)
        set(CMAKE_AUTOMOC ON)
        set(LIGHTCAM_DESKTOP_SOURCES
            src/desktop/qt_ui/MainWindow.hpp
            src/desktop/qt_ui/MainWindow.cpp
            src/desktop/qt_ui/main_desktop.cpp
        )
        if(WIN32)
            list(APPEND LIGHTCAM_DESKTOP_SOURCES src/desktop/qt_ui/LightCamDesktop.rc)
        endif()
        add_executable(LightCamDesktop ${LIGHTCAM_DESKTOP_SOURCES})
        target_link_libraries(LightCamDesktop PRIVATE LightCam::Integration Qt6::Widgets)
        if(MSVC)
            target_compile_options(LightCamDesktop PRIVATE /W4 /Zc:__cplusplus /utf-8 /MP2)
        endif()
    elseif(LIGHTCAM_REQUIRE_QT_UI)
        message(FATAL_ERROR "LIGHTCAM_REQUIRE_QT_UI=ON, but Qt6 Widgets was not found. Install Qt 6 Widgets or pass Qt6_DIR/CMAKE_PREFIX_PATH.")
    endif()
endif()

if(LIGHTCAM_BUILD_TESTS)
    enable_testing()

    add_executable(test_core_and_quality_engine tests/quality_engine/test_core_and_quality_engine.cpp)
    target_link_libraries(test_core_and_quality_engine PRIVATE LightCam::IntelligentQualityEngine)

    add_executable(test_media_pipeline tests/media/test_media_pipeline.cpp)
    target_link_libraries(test_media_pipeline PRIVATE LightCam::MediaPipeline)

    add_executable(test_transport_and_recording tests/milestone4/test_transport_and_recording.cpp)
    target_link_libraries(test_transport_and_recording PRIVATE LightCam::Transport LightCam::Recording)

    add_executable(test_video_pipeline_m5 tests/milestone5/test_video_pipeline_m5.cpp)
    target_link_libraries(test_video_pipeline_m5 PRIVATE LightCam::IntelligentQualityEngine LightCam::Transport LightCam::Recording)

    add_executable(test_milestone6_integration tests/milestone6/test_milestone6_integration.cpp)
    target_link_libraries(test_milestone6_integration PRIVATE LightCam::Integration)

    add_executable(test_lcmp_golden_vectors tests/milestone6/test_lcmp_golden_vectors.cpp)
    target_link_libraries(test_lcmp_golden_vectors PRIVATE LightCam::MediaPipeline)

    add_executable(test_release_candidate tests/rc/test_release_candidate.cpp)
    target_link_libraries(test_release_candidate PRIVATE LightCam::Integration)

    set(ALL_TEST_TARGETS
        test_core_and_quality_engine test_media_pipeline test_transport_and_recording
        test_video_pipeline_m5 test_milestone6_integration test_lcmp_golden_vectors test_release_candidate
    )

    if(WIN32)
        add_executable(test_windows_d3d11_mf tests/milestone5/test_windows_d3d11_mf.cpp)
        target_link_libraries(test_windows_d3d11_mf PRIVATE LightCam::MediaPipeline)
        list(APPEND ALL_TEST_TARGETS test_windows_d3d11_mf)
        add_test(NAME windows_d3d11_mf COMMAND test_windows_d3d11_mf)
    endif()

    foreach(test_tgt IN LISTS ALL_TEST_TARGETS)
        target_include_directories(${test_tgt} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
        if(MSVC)
            target_compile_options(${test_tgt} PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /MP2)
        else()
            target_compile_options(${test_tgt} PRIVATE -Wall -Wextra -Wpedantic)
        endif()
    endforeach()

    add_test(NAME core_and_quality_engine COMMAND test_core_and_quality_engine)
    add_test(NAME media_pipeline COMMAND test_media_pipeline)
    add_test(NAME transport_and_recording COMMAND test_transport_and_recording)
    add_test(NAME video_pipeline_m5 COMMAND test_video_pipeline_m5)
    add_test(NAME milestone6_integration COMMAND test_milestone6_integration)
    add_test(NAME lcmp_golden_vectors COMMAND test_lcmp_golden_vectors)
    add_test(NAME release_candidate COMMAND test_release_candidate)
endif()

if(LIGHTCAM_BUILD_DIAGNOSTICS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/LightCam.Diagnostics/CMakeLists.txt")
    add_subdirectory(tools/LightCam.Diagnostics)
endif()

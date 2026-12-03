cmake_minimum_required(VERSION 3.25)
project(KaraokeMic VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
endif()

# Protocollo condiviso con il modulo NDK (design N4): header-only, nessuna copia.
add_library(karaoke_protocol INTERFACE)
target_include_directories(karaoke_protocol INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/../protocol/include)

find_package(imgui CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(GTest CONFIG REQUIRED)

# speexdsp non fornisce un config CMake: si cercano header e libreria.
find_path(SPEEXDSP_INCLUDE_DIR speex/speex_resampler.h REQUIRED)
find_library(SPEEXDSP_LIBRARY NAMES speexdsp libspeexdsp REQUIRED)
add_library(speexdsp::speexdsp UNKNOWN IMPORTED)
set_target_properties(speexdsp::speexdsp PROPERTIES
    IMPORTED_LOCATION ${SPEEXDSP_LIBRARY}
    INTERFACE_INCLUDE_DIRECTORIES ${SPEEXDSP_INCLUDE_DIR})

include(cmake/rnnoise.cmake)

# Logica dell'app, separata dall'eseguibile per poterla testare.
add_library(karaoke_core STATIC
    src/net/session_manager.cpp
    src/net/udp_socket.cpp
    src/net/network_server.cpp
    src/audio/concealer.cpp
    src/audio/phone_channel.cpp
    src/audio/mixer.cpp
    src/output/format_converter.cpp
    src/output/wasapi_output.cpp
    src/output/device_directory.cpp
    src/output/output_manager.cpp
    src/util/log.cpp
    src/config/settings.cpp
    src/net/network_info.cpp
    src/ui/phone_roster.cpp)
target_include_directories(karaoke_core PUBLIC src)
target_link_libraries(karaoke_core PUBLIC karaoke_protocol ws2_32 iphlpapi ole32 shell32 avrt
    nlohmann_json::nlohmann_json speexdsp::speexdsp rnnoise::rnnoise)

# Finestra: Win32 + DirectX 11 + Dear ImGui.
add_executable(karaoke_mic WIN32 src/main.cpp src/ui/app.cpp)
target_link_libraries(karaoke_mic PRIVATE karaoke_core imgui::imgui d3d11 dxgi d3dcompiler)

# Telefono simulato (task 6): libreria per i test di integrazione e strumento a riga di comando.
add_library(karaoke_sim STATIC tools/sim/phone_simulator.cpp)
target_include_directories(karaoke_sim PUBLIC tools/sim)
target_link_libraries(karaoke_sim PUBLIC karaoke_core)

add_executable(phone_sim tools/sim/main.cpp)
target_link_libraries(phone_sim PRIVATE karaoke_sim winmm)

# App PC senza finestra, per provare l'uscita audio (gruppo 7) con il simulatore.
add_executable(karaoke_console tools/console/main.cpp)
target_link_libraries(karaoke_console PRIVATE karaoke_core)

enable_testing()
add_executable(karaoke_tests
    tests/smoke_test.cpp
    tests/protocol_test.cpp
    tests/session_manager_test.cpp
    tests/udp_socket_test.cpp
    tests/frame_router_test.cpp
    tests/audio_test.cpp
    tests/simulator_test.cpp
    tests/output_test.cpp
    tests/control_panel_test.cpp
    tests/client_session_test.cpp)
target_link_libraries(karaoke_tests PRIVATE karaoke_core karaoke_sim speexdsp::speexdsp rnnoise::rnnoise GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(karaoke_tests)

# Integrazione (task 6.2): rete + catena audio + uscita fittizia su file + telefoni simulati, a
# tempo reale. Etichetta "integration": `ctest -L integration` per lanciare solo questi.
add_executable(karaoke_integration_tests tests/integration_test.cpp)
target_link_libraries(karaoke_integration_tests PRIVATE karaoke_sim winmm GTest::gtest_main)
gtest_discover_tests(karaoke_integration_tests PROPERTIES LABELS integration)

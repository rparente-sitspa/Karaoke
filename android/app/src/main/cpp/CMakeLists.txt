cmake_minimum_required(VERSION 3.22.1)
project(karaokemic_native LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Header di protocollo condiviso con il PC (design N4): percorso relativo, nessuna copia.
set(KARAOKE_PROTOCOL_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../../../../protocol/include)

find_package(oboe REQUIRED CONFIG)

add_library(karaokemic SHARED native-lib.cpp mic_engine.cpp)
target_include_directories(karaokemic PRIVATE ${KARAOKE_PROTOCOL_DIR})
target_link_libraries(karaokemic PRIVATE oboe::oboe android log)

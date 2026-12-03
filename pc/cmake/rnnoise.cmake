# RNNoise 0.2 compilato dai sorgenti: la porta vcpkg non supporta Windows.
# Il tarball di rilascio include già i pesi del modello (rnnoise_data.c).
include(FetchContent)

FetchContent_Declare(rnnoise_src
    URL https://github.com/xiph/rnnoise/releases/download/v0.2/rnnoise-0.2.tar.gz
    URL_HASH SHA256=90fce4b00b9ff24c08dbfe31b82ffd43bae383d85c5535676d28b0a2b11c0d37
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(rnnoise_src)

set(_rn ${rnnoise_src_SOURCE_DIR}/src)
add_library(rnnoise STATIC
    ${_rn}/denoise.c
    ${_rn}/celt_lpc.c
    ${_rn}/kiss_fft.c
    ${_rn}/nnet.c
    ${_rn}/nnet_default.c
    ${_rn}/parse_lpcnet_weights.c
    ${_rn}/pitch.c
    ${_rn}/rnn.c
    ${_rn}/rnnoise_data.c
    ${_rn}/rnnoise_tables.c)
target_include_directories(rnnoise
    PUBLIC ${rnnoise_src_SOURCE_DIR}/include
    PRIVATE ${_rn})
# MSVC su x64 non definisce __SSE2__ anche se SSE2 è sempre disponibile; senza, RNNoise
# ripiega su un percorso generico che include un header assente dal tarball.
target_compile_definitions(rnnoise PRIVATE _USE_MATH_DEFINES $<$<C_COMPILER_ID:MSVC>:__SSE2__>)
if(MSVC)
    # Codice di terze parti: niente warning del progetto.
    target_compile_options(rnnoise PRIVATE /W0)
endif()
add_library(rnnoise::rnnoise ALIAS rnnoise)

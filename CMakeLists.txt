cmake_minimum_required(VERSION 3.25)
project(Framewright VERSION 0.0.1 LANGUAGES CXX RC)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Framewright targets 64-bit Windows only.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
option(FRAMEWRIGHT_BUILD_TESTS "Build the test suite" ON)

# Dependencies come from third_party/ (scripts/setup-deps.ps1) unless pointed elsewhere.
option(FRAMEWRIGHT_ASAN "Build with AddressSanitizer" OFF)

set(FFMPEG_ROOT "${CMAKE_SOURCE_DIR}/third_party/ffmpeg" CACHE PATH "FFmpeg shared build with include/, lib/ and bin/")
if(NOT DEFINED Qt6_DIR AND EXISTS "${CMAKE_SOURCE_DIR}/third_party/qt/lib/cmake/Qt6")
    list(PREPEND CMAKE_PREFIX_PATH "${CMAKE_SOURCE_DIR}/third_party/qt")
endif()
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets Svg Sql)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")
find_package(FFmpeg REQUIRED)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

add_library(fw_options INTERFACE)
target_include_directories(fw_options INTERFACE src)
target_compile_definitions(fw_options INTERFACE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN QT_NO_CAST_TO_ASCII
    FRAMEWRIGHT_VERSION="${PROJECT_VERSION}")
if(MSVC)
    target_compile_options(fw_options INTERFACE /W4 /permissive- /utf-8 /MP
        /wd4702  # unreachable code: reported inside Qt headers at /O2
        /wd4458) # parameters named like members (id, path) are deliberate in the value types
endif()

if(FRAMEWRIGHT_ASAN)
    target_compile_options(fw_options INTERFACE /fsanitize=address)
    target_compile_definitions(fw_options INTERFACE _DISABLE_VECTOR_ANNOTATION _DISABLE_STRING_ANNOTATION) # Qt is not built with ASan
    target_link_options(fw_options INTERFACE /INCREMENTAL:NO)
endif()

# Model, edit operations, storage. No UI, no media libraries.
add_library(fw_core STATIC
    src/core/Autosave.cpp src/core/Autosave.h
    src/core/Captions.cpp src/core/Captions.h
    src/core/Effects.cpp src/core/Effects.h
    src/core/Filters.cpp src/core/Filters.h
    src/core/EditorSession.cpp src/core/EditorSession.h
    src/core/Keyframes.cpp src/core/Keyframes.h
    src/core/LibraryStore.cpp src/core/LibraryStore.h
    src/core/Log.cpp src/core/Log.h
    src/core/Model.cpp src/core/Model.h
    src/core/ProjectFile.cpp src/core/ProjectFile.h
    src/core/Types.cpp src/core/Types.h
    src/timeline/EditOps.cpp src/timeline/EditOps.h
    src/timeline/Silence.cpp src/timeline/Silence.h
    src/timeline/Templates.cpp src/timeline/Templates.h)
target_link_libraries(fw_core PUBLIC fw_options Qt6::Core Qt6::Gui Qt6::Sql)

# Built-in music and sound effects, synthesized on first use.
add_library(fw_sounds STATIC
    src/sounds/Effects.cpp src/sounds/Music.cpp src/sounds/Recipes.h
    src/sounds/SoundLibrary.cpp src/sounds/SoundLibrary.h
    src/sounds/Synth.cpp src/sounds/Synth.h)
target_link_libraries(fw_sounds PUBLIC fw_core)

# Built-in stickers, drawn on first use.
add_library(fw_stickers STATIC
    src/stickers/Artwork.cpp src/stickers/Artwork.h
    src/stickers/StickerLibrary.cpp src/stickers/StickerLibrary.h)
target_link_libraries(fw_stickers PUBLIC fw_core Qt6::Svg)

# FFmpeg wrapper.
add_library(fw_media STATIC
    src/media/AudioDecoder.cpp src/media/AudioDecoder.h
    src/media/Ffmpeg.cpp src/media/Ffmpeg.h
    src/media/FrameConvert.cpp src/media/FrameConvert.h
    src/media/MediaProbe.cpp src/media/MediaProbe.h
    src/media/MediaService.cpp src/media/MediaService.h
    src/media/NoiseReducer.cpp src/media/NoiseReducer.h
    src/media/ProxyService.cpp src/media/ProxyService.h
    src/media/TimeStretch.cpp src/media/TimeStretch.h
    src/media/VideoDecoder.cpp src/media/VideoDecoder.h)
target_link_libraries(fw_media PUBLIC fw_core FFmpeg::FFmpeg)

# Direct3D compositor, audio mixer, playback and export.
add_library(fw_engine STATIC
    src/render/AudioMixer.cpp src/render/AudioMixer.h
    src/render/CaptionPreviews.cpp src/render/CaptionPreviews.h
    src/render/ClipLayout.cpp src/render/ClipLayout.h
    src/render/ColorTable.cpp src/render/ColorTable.h
    src/render/Compositor.cpp src/render/Compositor.h
    src/render/TransitionPreviews.cpp src/render/TransitionPreviews.h
    src/render/D3D.cpp src/render/D3D.h
    src/render/EffectPreviews.cpp src/render/EffectPreviews.h
    src/render/EffectShaders.h src/render/MoreEffectShaders.h
    src/render/Equalizer.cpp src/render/Equalizer.h
    src/render/Shaders.h
    src/render/SourceCache.cpp src/render/SourceCache.h
    src/render/TemplatePreviews.cpp src/render/TemplatePreviews.h
    src/preview/AudioInput.cpp src/preview/AudioInput.h
    src/preview/AudioOutput.cpp src/preview/AudioOutput.h
    src/preview/PlaybackEngine.cpp src/preview/PlaybackEngine.h
    src/preview/SoundPlayer.cpp src/preview/SoundPlayer.h
    src/preview/VoiceRecorder.cpp src/preview/VoiceRecorder.h
    src/speech/SpeechRecognizer.cpp src/speech/SpeechRecognizer.h
    src/export/Exporter.cpp src/export/Exporter.h)
target_link_libraries(fw_engine PUBLIC fw_media d3d11 dxgi d3dcompiler ole32 avrt)

if(EXISTS "${CMAKE_SOURCE_DIR}/src/ui/CMakeLists.txt")
    add_subdirectory(src/ui)
endif()

if(FRAMEWRIGHT_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

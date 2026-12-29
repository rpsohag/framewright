# Finds a shared FFmpeg build under FFMPEG_ROOT and defines FFmpeg::FFmpeg.
# FFMPEG_DLLS lists the runtime libraries to ship next to the executable.
set(_components avformat avcodec swscale swresample avutil)
find_path(FFMPEG_INCLUDE_DIR libavcodec/avcodec.h PATHS "${FFMPEG_ROOT}/include" NO_DEFAULT_PATH)
set(_required FFMPEG_INCLUDE_DIR)
set(_libs)
foreach(c IN LISTS _components)
    find_library(FFMPEG_${c}_LIBRARY NAMES ${c} PATHS "${FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/bin" NO_DEFAULT_PATH)
    list(APPEND _required FFMPEG_${c}_LIBRARY)
    list(APPEND _libs "${FFMPEG_${c}_LIBRARY}")
endforeach()
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(FFmpeg REQUIRED_VARS ${_required}
    REASON_FAILURE_MESSAGE "Run scripts/setup-deps.ps1, or set FFMPEG_ROOT to a shared FFmpeg 8 build.")
if(FFmpeg_FOUND)
    set(FFMPEG_DLLS)
    foreach(c IN LISTS _components)
        file(GLOB _dll "${FFMPEG_ROOT}/bin/${c}-*.dll")
        list(APPEND FFMPEG_DLLS ${_dll})
    endforeach()
    if(NOT TARGET FFmpeg::FFmpeg)
        add_library(FFmpeg::FFmpeg INTERFACE IMPORTED)
        set_target_properties(FFmpeg::FFmpeg PROPERTIES
            INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIR}"
            INTERFACE_LINK_LIBRARIES "${_libs}")
    endif()
endif()
mark_as_advanced(FFMPEG_INCLUDE_DIR)

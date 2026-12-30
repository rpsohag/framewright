find_package(Qt6 REQUIRED COMPONENTS Test)

function(fw_test name)
    cmake_parse_arguments(T "MEDIA" "" "LIBS" ${ARGN})
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE ${T_LIBS} Qt6::Test)
    # A windowed program prints nothing that ctest can show, so the details go to a file.
    add_test(NAME ${name} COMMAND ${name} -o ${CMAKE_BINARY_DIR}/testdata/${name}.txt,txt)
    # The DLLs are found in place, and tests never touch the real profile.
    set_tests_properties(${name} PROPERTIES
        TIMEOUT 120
        ENVIRONMENT "FRAMEWRIGHT_DATA_DIR=${CMAKE_BINARY_DIR}/testdata/profile-${name};FRAMEWRIGHT_TEST_MEDIA=${CMAKE_BINARY_DIR}/testdata/media;QT_PLUGIN_PATH=${QT6_INSTALL_PREFIX}/plugins"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${FFMPEG_ROOT}/bin;PATH=path_list_prepend:${QT6_INSTALL_PREFIX}/bin")
    if(T_MEDIA)
        set_tests_properties(${name} PROPERTIES FIXTURES_REQUIRED media)
    endif()
endfunction()

# Small synthetic clips with known content, made with the ffmpeg.exe that comes with the dependency download.
add_test(NAME make_test_media COMMAND ${CMAKE_COMMAND} -DFFMPEG=${FFMPEG_ROOT}/bin/ffmpeg.exe -DOUT=${CMAKE_BINARY_DIR}/testdata/media
    -P ${CMAKE_CURRENT_SOURCE_DIR}/make_media.cmake)
set_tests_properties(make_test_media PROPERTIES FIXTURES_SETUP media TIMEOUT 120)

fw_test(test_core LIBS fw_core)
fw_test(test_sounds LIBS fw_sounds fw_media)
fw_test(test_stickers LIBS fw_stickers)
fw_test(test_media MEDIA LIBS fw_media)
fw_test(test_engine MEDIA LIBS fw_engine)
fw_test(test_captions LIBS fw_engine)
fw_test(test_effects MEDIA LIBS fw_engine)
fw_test(test_templates LIBS fw_engine fw_sounds fw_stickers)
fw_test(test_export MEDIA LIBS fw_engine)
if(TARGET fw_ui)
    fw_test(test_ui MEDIA LIBS fw_ui)
    add_executable(fake_whisper fake_whisper.cpp)
    add_dependencies(test_ui fake_whisper)
    target_compile_definitions(test_ui PRIVATE FAKE_WHISPER="$<TARGET_FILE:fake_whisper>")
endif()

# Not a test: takes pictures of the window for checking the design by eye.
if(TARGET fw_ui)
    add_executable(screenshots EXCLUDE_FROM_ALL screenshots.cpp)
    target_link_libraries(screenshots PRIVATE fw_ui Qt6::Test)
endif()

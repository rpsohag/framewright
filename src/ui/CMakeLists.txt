add_library(fw_ui STATIC
    AudioPage.cpp AudioPage.h
    CaptionPage.cpp CaptionPage.h
    CategoryPage.cpp CategoryPage.h
    Controller.cpp Controller.h
    EffectPage.cpp EffectPage.h
    ExportDialog.cpp ExportDialog.h
    FilterPage.cpp FilterPage.h
    FlowBox.h
    Inspector.cpp Inspector.h
    MainWindow.cpp MainWindow.h
    MediaBin.cpp MediaBin.h
    PlayerWindow.cpp PlayerWindow.h
    PresetTile.h
    PreviewPanel.cpp PreviewPanel.h
    StickerPage.cpp StickerPage.h
    SidePanel.cpp SidePanel.h
    SilenceDialog.cpp SilenceDialog.h
    SpeechDialog.cpp SpeechDialog.h
    TemplateDialog.cpp TemplateDialog.h
    TemplatePage.cpp TemplatePage.h
    Theme.cpp Theme.h
    TimelinePanel.cpp TimelinePanel.h
    TimelineView.cpp TimelineView.h
    VoiceDialog.cpp VoiceDialog.h
    Widgets.cpp Widgets.h
    ${CMAKE_SOURCE_DIR}/resources/theme.qrc)
set_target_properties(fw_ui PROPERTIES AUTORCC ON)
target_link_libraries(fw_ui PUBLIC fw_engine fw_sounds fw_stickers Qt6::Widgets Qt6::Svg dwmapi)

add_executable(Framewright WIN32 main.cpp
    ${CMAKE_SOURCE_DIR}/resources/framewright.rc ${CMAKE_SOURCE_DIR}/resources/framewright.manifest)
target_link_libraries(Framewright PRIVATE fw_ui)

# Put Qt and FFmpeg next to the executable so it runs from the build folder and can be zipped as is.
add_custom_command(TARGET Framewright POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${FFMPEG_DLLS} "$<TARGET_FILE_DIR:Framewright>"
    COMMAND "${QT6_INSTALL_PREFIX}/bin/windeployqt.exe" --no-translations --no-system-d3d-compiler --no-opengl-sw --no-compiler-runtime --verbose 0
        --skip-plugin-types tls,networkinformation,generic
        --exclude-plugins qsqlmimer,qsqlodbc,qsqlpsql,qsqloci,qsqlibase
        "$<TARGET_FILE:Framewright>"
    COMMENT "Deploying runtime libraries" VERBATIM)

# ---------------------------------------------------------------------------
# coreliquid_core - the protocol, the daemon client and the profiles.
# No widgets here, so it stays unit-testable without a display.
# ---------------------------------------------------------------------------
add_library(coreliquid_core STATIC
        core/Autostart.cpp
        core/Autostart.h
        core/BuiltinCurves.cpp
        core/BuiltinCurves.h
        core/Curve.cpp
        core/Curve.h
        core/Diagnostics.cpp
        core/Diagnostics.h
        core/DriverClient.cpp
        core/DriverClient.h
        core/DriverState.cpp
        core/DriverState.h
        core/Problems.cpp
        core/Problems.h
        core/ProfileController.cpp
        core/ProfileController.h
        core/ProfileDrafts.cpp
        core/ProfileDrafts.h
        core/ProfileStore.cpp
        core/ProfileStore.h
        core/Protocol.cpp
        core/Protocol.h
        core/Readings.cpp
        core/Readings.h
        core/ServiceControl.cpp
        core/ServiceControl.h
        core/Session.cpp
        core/Session.h
        core/SingleInstance.cpp
        core/SingleInstance.h)

target_include_directories(coreliquid_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(coreliquid_core
        PUBLIC Qt6::Core Qt6::Network Qt6::DBus
        PRIVATE coreliquid_warnings)

# ---------------------------------------------------------------------------
# coreliquid_widgets - the windows, separate from main() so tests can use them
# ---------------------------------------------------------------------------
add_library(coreliquid_widgets STATIC
        ui/ActiveNote.cpp
        ui/ActiveNote.h
        ui/CurveChart.cpp
        ui/CurveChart.h
        ui/CurveEditor.cpp
        ui/CurveEditor.h
        ui/ElidedLabel.cpp
        ui/ElidedLabel.h
        ui/ErrorBanner.cpp
        ui/ErrorBanner.h
        ui/Glyph.cpp
        ui/Glyph.h
        ui/MainWindow.cpp
        ui/MainWindow.h
        ui/Outcomes.cpp
        ui/Outcomes.h
        ui/PaintedIcon.cpp
        ui/PaintedIcon.h
        ui/ProblemArea.cpp
        ui/ProblemArea.h
        ui/ProfileActions.cpp
        ui/ProfileActions.h
        ui/ProfileList.cpp
        ui/ProfileList.h
        ui/ProfilePage.cpp
        ui/ProfilePage.h
        ui/QuitController.cpp
        ui/QuitController.h
        ui/SettingsButton.cpp
        ui/SettingsButton.h
        ui/StatusStrip.cpp
        ui/StatusStrip.h
        ui/Theme.cpp
        ui/Theme.h
        ui/TrayController.cpp
        ui/TrayController.h
        ui/TrayIcon.cpp
        ui/TrayIcon.h)

target_compile_definitions(coreliquid_widgets PRIVATE QT_NO_CAST_FROM_ASCII)
target_link_libraries(coreliquid_widgets
        PUBLIC coreliquid_core Qt6::Widgets
        PRIVATE coreliquid_warnings)

# ---------------------------------------------------------------------------
# coreliquid-ui - the application
# ---------------------------------------------------------------------------
qt_add_executable(coreliquid-ui
        main.cpp
        ${CMAKE_SOURCE_DIR}/resources/coreliquid.qrc)

target_compile_definitions(coreliquid-ui PRIVATE
        CORELIQUID_UI_VERSION="${PROJECT_VERSION}"
        QT_NO_CAST_FROM_ASCII
        $<$<NOT:$<CONFIG:Debug>>:QT_NO_DEBUG_OUTPUT>)

target_link_libraries(coreliquid-ui PRIVATE
        coreliquid_widgets
        coreliquid_warnings)

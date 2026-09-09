# ---------------------------------------------------------------------------
# coreliquid_core - protocol vocabulary and (later) the daemon client.
# No widgets here, so it stays unit-testable without a display.
# ---------------------------------------------------------------------------
add_library(coreliquid_core STATIC
        core/Protocol.cpp
        core/Protocol.h)

target_include_directories(coreliquid_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(coreliquid_core
        PUBLIC Qt6::Core Qt6::Network
        PRIVATE coreliquid_warnings)

# ---------------------------------------------------------------------------
# coreliquid-ui - the application
# ---------------------------------------------------------------------------
qt_add_executable(coreliquid-ui
        main.cpp
        ui/MainWindow.cpp
        ui/MainWindow.h
        ${CMAKE_SOURCE_DIR}/resources/coreliquid.qrc)

target_compile_definitions(coreliquid-ui PRIVATE
        CORELIQUID_UI_VERSION="${PROJECT_VERSION}"
        QT_NO_CAST_FROM_ASCII
        $<$<NOT:$<CONFIG:Debug>>:QT_NO_DEBUG_OUTPUT>)

target_link_libraries(coreliquid-ui PRIVATE
        coreliquid_core
        Qt6::Widgets
        coreliquid_warnings)

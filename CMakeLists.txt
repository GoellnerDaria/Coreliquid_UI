cmake_minimum_required(VERSION 3.21)

project(Coreliquid_UI
        VERSION 0.1.0
        DESCRIPTION "Qt 6 front-end for the coreliquid_driver daemon"
        LANGUAGES CXX)

# ---------------------------------------------------------------------------
# Global settings
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

option(CORELIQUID_BUILD_TESTS "Build the unit tests" ON)
option(CORELIQUID_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

# Applied to our own targets only, never to Qt's.
add_library(coreliquid_warnings INTERFACE)
target_compile_options(coreliquid_warnings INTERFACE
        $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall;-Wextra;-Wpedantic;-Wshadow;-Wnon-virtual-dtor>
        $<$<AND:$<BOOL:${CORELIQUID_WARNINGS_AS_ERRORS}>,$<CXX_COMPILER_ID:GNU,Clang>>:-Werror>)

# ---------------------------------------------------------------------------
# Qt
# ---------------------------------------------------------------------------
# Network       -> QLocalSocket, the transport to /run/coreliquid/control.sock
# Widgets       -> the UI itself, and QSystemTrayIcon
# DBus          -> asking systemd to start or restart the driver service
# Test          -> the unit tests (optional)
# LinguistTools -> translations (optional, no .ts files yet)
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets Network DBus)
find_package(Qt6 6.5 QUIET OPTIONAL_COMPONENTS Test LinguistTools)

qt_standard_project_setup()          # AUTOMOC / AUTOUIC / AUTORCC + sane defaults

add_subdirectory(src)

if(CORELIQUID_BUILD_TESTS AND TARGET Qt6::Test)
    enable_testing()
    add_subdirectory(tests)
elseif(CORELIQUID_BUILD_TESTS)
    message(WARNING "Qt6::Test not found - tests disabled (install qt6-base's test module)")
endif()

# ---------------------------------------------------------------------------
# Install
# ---------------------------------------------------------------------------
include(GNUInstallDirs)
install(TARGETS coreliquid-ui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES resources/coreliquid-ui.desktop
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/applications)
install(FILES resources/icons/coreliquid.svg
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/scalable/apps)

message(STATUS "Coreliquid_UI ${PROJECT_VERSION} | Qt ${Qt6_VERSION} | build ${CMAKE_BUILD_TYPE} | tests ${CORELIQUID_BUILD_TESTS}")

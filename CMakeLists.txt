cmake_minimum_required(VERSION 3.20)
project(vidpump VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTKMM REQUIRED gtkmm-4.0)
find_package(spdlog REQUIRED)

# ── vidpump_model -- the GTK-free layer (the two-layer seam) ──────────────────
# No gtkmm on this library's link line, BY DESIGN: a stray UI include under
# model/ fails to compile, so the seam is enforced by the build graph and the
# model stays headless-testable. (docs/two-layer-seam.md.)
add_library(vidpump_model STATIC
    src/model/Media.cpp       # ffprobe JSON -> MediaInfo -> the verdict
    src/model/Pump.cpp        # output naming, the ffmpeg command, progress
    src/model/Queue.cpp       # the list of videos + its undoable verbs (s002)
    src/model/Settings.cpp    # the recipe's knobs + where files go, JSON (s003)
    src/model/Look.cpp        # the look stone: page states, the sidebar as data
    src/model/Shortcuts.cpp   # the shortcut registry (one list, two consumers)
)
target_include_directories(vidpump_model PUBLIC include)
target_include_directories(vidpump_model PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party)

# ── Headless selftest -- exercises the model with no display, no ffmpeg ───────
add_executable(vidpump_selftest src/selftest.cpp)
target_link_libraries(vidpump_selftest PRIVATE vidpump_model)
target_compile_definitions(vidpump_selftest PRIVATE
    VIDPUMP_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

# ── App resources (gresource) ──────────────────────────────────────────────────
# glib-compile-resources embeds resources/vidpump.gresource.xml into a C source;
# App registers it and points the icon theme at the bundle, so the logo and
# hero emblems resolve out of the binary. (docs/resources-and-dialog-lifetime.md)
find_program(GLIB_COMPILE_RESOURCES glib-compile-resources REQUIRED)
set(VIDPUMP_GRESOURCE_XML "${CMAKE_CURRENT_SOURCE_DIR}/resources/vidpump.gresource.xml")
set(VIDPUMP_RESOURCES_C   "${CMAKE_CURRENT_BINARY_DIR}/vidpump-resources.c")
file(GLOB VIDPUMP_RESOURCE_FILES
     "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/scalable/apps/*.svg"
     "${CMAKE_CURRENT_SOURCE_DIR}/resources/*.css")
add_custom_command(
    OUTPUT  "${VIDPUMP_RESOURCES_C}"
    COMMAND "${GLIB_COMPILE_RESOURCES}"
            --target "${VIDPUMP_RESOURCES_C}"
            --generate-source
            --c-name vidpump_resources
            vidpump.gresource.xml
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/resources"
    DEPENDS "${VIDPUMP_GRESOURCE_XML}" ${VIDPUMP_RESOURCE_FILES}
    COMMENT "Compiling gresource bundle (vidpump-resources.c)"
    VERBATIM)

# ── vidpump -- the GTK app ──────────────────────────────────────────────────────
# The Shell is a SPLIT CLASS across TUs by category (the index is include/Shell.hpp).
add_executable(vidpump
    ${VIDPUMP_RESOURCES_C}
    src/main.cpp
    src/App.cpp
    src/Appearance.cpp
    src/Look.cpp
    src/Shell.cpp
    src/Shell_zones.cpp
    src/Shell_bindings.cpp
    src/Shell_handlers.cpp
    src/Shell_helpers.cpp
    src/Shell_paint.cpp       # s002: the queue's rows, the cards, progress, results
    src/Runner.cpp            # runs ffprobe / ffmpeg off the main loop (Gio::Subprocess)
    src/AboutWindow.cpp
    src/ShortcutsDialog.cpp
    src/Registry.cpp
    src/Log.cpp
)
target_include_directories(vidpump PRIVATE include ${GTKMM_INCLUDE_DIRS})
target_link_libraries(vidpump     PRIVATE ${GTKMM_LIBRARIES} vidpump_model spdlog::spdlog)
target_link_directories(vidpump   PRIVATE ${GTKMM_LIBRARY_DIRS})
target_compile_options(vidpump    PRIVATE ${GTKMM_CFLAGS_OTHER})

cmake_minimum_required(VERSION 3.21)
project(nox-alarm LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 REQUIRED COMPONENTS Core Widgets)
find_program(RUSTC rustc REQUIRED)
get_target_property(QMAKE_EXECUTABLE Qt6::qmake IMPORTED_LOCATION)
execute_process(COMMAND "${QMAKE_EXECUTABLE}" -query QT_HOST_BINS
    OUTPUT_VARIABLE QT_HOST_BINS OUTPUT_STRIP_TRAILING_WHITESPACE)
find_program(LRELEASE_EXECUTABLE NAMES lrelease HINTS "${QT_HOST_BINS}" REQUIRED)

if(NOT NOX_VERSION)
    execute_process(
        COMMAND git describe --tags --abbrev=0
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE NOX_VERSION
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
endif()
if(NOT NOX_VERSION)
    set(NOX_VERSION "unknown")
endif()

if(WIN32)
    set(RUST_LIB "${CMAKE_CURRENT_BINARY_DIR}/xwis.lib")
else()
    set(RUST_LIB "${CMAKE_CURRENT_BINARY_DIR}/libxwis.a")
endif()
add_custom_command(
    OUTPUT "${RUST_LIB}"
    COMMAND "${RUSTC}" --edition 2021 -O --crate-type staticlib
            "${CMAKE_CURRENT_SOURCE_DIR}/xwis.rs" -o "${RUST_LIB}"
    DEPENDS xwis.rs
    VERBATIM
)
add_custom_target(xwis-build DEPENDS "${RUST_LIB}")
add_library(xwis STATIC IMPORTED GLOBAL)
set_target_properties(xwis PROPERTIES IMPORTED_LOCATION "${RUST_LIB}")
add_dependencies(xwis xwis-build)

qt_add_executable(nox-alarm main.cpp preferences.h monitor.h)
qt_add_resources(nox-alarm defaults PREFIX "/" FILES defaults.ini)
target_compile_definitions(nox-alarm PRIVATE NOX_CMAKE NOX_VERSION="${NOX_VERSION}")
target_link_libraries(nox-alarm PRIVATE Qt6::Widgets xwis)
if(WIN32)
    find_package(Qt6 REQUIRED COMPONENTS Multimedia)
    set_target_properties(nox-alarm PROPERTIES WIN32_EXECUTABLE TRUE)
    target_compile_options(nox-alarm PRIVATE /utf-8)
    target_link_libraries(nox-alarm PRIVATE Qt6::Multimedia ws2_32 userenv bcrypt ntdll advapi32)
    qt_add_resources(nox-alarm updater PREFIX "/" FILES update-windows.ps1)
else()
    target_link_libraries(nox-alarm PRIVATE ${CMAKE_DL_LIBS} pthread)
endif()
foreach(lang ru ko)
    set(qm "${CMAKE_CURRENT_BINARY_DIR}/${lang}.qm")
    add_custom_command(
        OUTPUT "${qm}"
        COMMAND "${LRELEASE_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/translations/noxalarm_${lang}.ts"
                -qm "${qm}"
        DEPENDS "translations/noxalarm_${lang}.ts"
        VERBATIM
    )
    set_source_files_properties("${qm}" PROPERTIES QT_RESOURCE_ALIAS "${lang}.qm")
    list(APPEND QM_FILES "${qm}")
endforeach()
qt_add_resources(nox-alarm translations PREFIX "/i18n" FILES ${QM_FILES})

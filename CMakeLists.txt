cmake_minimum_required(VERSION 3.16)
project(FprintMacroPad VERSION 0.1 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Qml Quick DBus)
find_package(KF6Kirigami REQUIRED)
find_package(KF6I18n REQUIRED)
find_package(KF6CoreAddons REQUIRED)

qt_standard_project_setup(REQUIRES 6.5)

qt_add_executable(fprint-macro-pad
    src/main.cpp
    src/ActionConfig.h
    src/ActionConfig.cpp
    src/InputInjector.h
    src/InputInjector.cpp
    src/FingerprintService.h
    src/FingerprintService.cpp
)

qt_add_qml_module(fprint-macro-pad
    URI FprintMacroPad
    VERSION 1.0
    QML_FILES
        qml/Main.qml
)

target_link_libraries(fprint-macro-pad PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::DBus
    KF6::Kirigami
    KF6::I18n
    KF6::I18nQml
    KF6::CoreAddons
)

# Direct libfprint daemon (no fprintd): polls fp_device_identify() for the
# matched template and injects through /dev/uinput itself. Optional: only
# built when libfprint-2 development files are present.
find_package(PkgConfig)
if(PkgConfig_FOUND)
    pkg_check_modules(LIBFPRINT libfprint-2)
    pkg_check_modules(JSONGLIB json-glib-1.0)
    if(LIBFPRINT_FOUND AND JSONGLIB_FOUND)
        add_executable(fprint-macro-direct daemon/fprint-macro-direct.c)
        target_include_directories(fprint-macro-direct PRIVATE
            ${LIBFPRINT_INCLUDE_DIRS} ${JSONGLIB_INCLUDE_DIRS})
        target_link_directories(fprint-macro-direct PRIVATE
            ${LIBFPRINT_LIBRARY_DIRS} ${JSONGLIB_LIBRARY_DIRS})
        target_link_libraries(fprint-macro-direct PRIVATE
            ${LIBFPRINT_LIBRARIES} ${JSONGLIB_LIBRARIES})
        target_compile_options(fprint-macro-direct PRIVATE
            ${LIBFPRINT_CFLAGS_OTHER} ${JSONGLIB_CFLAGS_OTHER})
    else()
        message(STATUS "libfprint-2/json-glib not found: skipping fprint-macro-direct")
    endif()
endif()

include(GNUInstallDirs)
install(TARGETS fprint-macro-pad fprint-macro-direct
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

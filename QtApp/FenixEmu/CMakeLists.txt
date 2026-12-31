cmake_minimum_required(VERSION 3.19)
project(FenixEmu LANGUAGES CXX)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets)

qt_standard_project_setup()

# FTDI access: D2XX on Windows (loaded at run time, nothing to link),
# libftdi everywhere else.
if(WIN32)
    set(FTDI_BACKEND ftdibackend_d2xx.cpp)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LIBFTDI REQUIRED IMPORTED_TARGET libftdi1>=1.5 libusb-1.0)
    set(FTDI_BACKEND ftdibackend_libftdi.cpp)
endif()

qt_add_executable(FenixEmu
    WIN32 MACOSX_BUNDLE
    main.cpp
    mainwindow.cpp
    mainwindow.h
    mainwindow.ui
    byteeditwidgets.cpp
    byteeditwidgets.h
    framewidget.cpp
    framewidget.h
    xr25capture.cpp
    xr25capture.h
    xr25protocol.h
    ft232.cpp
    ft232.h
    ftdibackend.h
    ${FTDI_BACKEND}
)

# The generated ui_mainwindow.h includes framewidget.h
target_include_directories(FenixEmu PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(FenixEmu
    PRIVATE
        Qt::Core
        Qt::Widgets
)
if(WIN32)
    target_link_libraries(FenixEmu PRIVATE winmm) # timeBeginPeriod()
else()
    target_link_libraries(FenixEmu PRIVATE PkgConfig::LIBFTDI)
endif()

install(TARGETS FenixEmu
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

qt_generate_deploy_app_script(
    TARGET FenixEmu
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
install(SCRIPT ${deploy_script})

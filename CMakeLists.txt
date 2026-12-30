cmake_minimum_required(VERSION 3.21)
project(BlueNoiseDetector VERSION 0.1.0 LANGUAGES CXX)

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Bluetooth Concurrent)
qt_standard_project_setup()
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
qt_add_executable(BlueNoiseDetector WIN32
    main.cpp icons.qrc
    devicescandialog.h imudialog.h spectrumframe.h spectrumplot.h
    radio.h radio.cpp
    measurements.h measurements.cpp
    mainwindow.ui mainwindow.h mainwindow.cpp
    analysisdialog.ui analysisdialog.h analysisdialog.cpp
    levelplot.h levelplot.cpp
)
if(WIN32)
    target_sources(BlueNoiseDetector PRIVATE appicon.rc)
    set_property(SOURCE appicon.rc PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/BlueNoiseDetector.ico")
endif()
target_compile_definitions(BlueNoiseDetector PRIVATE BN_VERSION="${PROJECT_VERSION}")
target_compile_features(BlueNoiseDetector PRIVATE cxx_std_17)
target_link_libraries(BlueNoiseDetector PRIVATE Qt6::Widgets Qt6::Bluetooth Qt6::Concurrent)
if(MSVC)
    target_compile_options(BlueNoiseDetector PRIVATE /utf-8)
endif()
if(WIN32 AND MINGW)
    message(WARNING "Select the MSVC desktop kit for Windows BLE support.")
endif()

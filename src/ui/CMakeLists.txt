cmake_minimum_required(VERSION 3.28)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(CameraCalibrationUiDemo LANGUAGES CXX)
    set(CAMCALIB_CORE_EXAMPLES OFF)
    set(CAMCALIB_BUILD_DEMO ON)
    add_subdirectory(../core core EXCLUDE_FROM_ALL)
endif()

find_package(Qt6 6.8.3 EXACT REQUIRED COMPONENTS Widgets)

if(NOT TARGET calibration_controller_contract)
    add_library(calibration_controller_contract ../contracts/ControllerContract.hpp)
    set_target_properties(calibration_controller_contract PROPERTIES AUTOMOC ON)
    target_link_libraries(calibration_controller_contract PUBLIC calibration_contracts Qt6::Core)
endif()

add_library(calibration_ui MainWindow.cpp ImageViewer.cpp)
target_include_directories(calibration_ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(calibration_ui PUBLIC calibration_controller_contract Qt6::Widgets)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    add_executable(camera_calibration_ui_demo WIN32 DemoMain.cpp)
    target_link_libraries(camera_calibration_ui_demo PRIVATE calibration_ui calibration_mock)
endif()

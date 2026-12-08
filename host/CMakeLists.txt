cmake_minimum_required(VERSION 3.16)

# 唯一构建入口：RK3568 / Linux AArch64。不要新增 .pro 或独立 toolchain 文件。
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_CXX_COMPILER "/usr/bin/aarch64-linux-gnu-g++" CACHE FILEPATH "RK3568 C++ compiler")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(BMS_QT_ROOT "$ENV{HOME}/CROSS_COMPILE/Qt-5.12.9-arm64" CACHE PATH "ARM64 Qt installation")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES BMS_QT_ROOT)
if(NOT CMAKE_MAKE_PROGRAM AND CMAKE_GENERATOR MATCHES "Makefiles")
    find_program(BMS_HOST_MAKE NAMES make gmake PATHS /usr/bin NO_CMAKE_FIND_ROOT_PATH REQUIRED)
    set(CMAKE_MAKE_PROGRAM "${BMS_HOST_MAKE}" CACHE FILEPATH "Host make executable")
endif()

project(BmsHostUi VERSION 0.2.0 LANGUAGES CXX)
execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -dumpmachine
                OUTPUT_VARIABLE BMS_COMPILER_TARGET OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT BMS_COMPILER_TARGET MATCHES "^aarch64")
    message(FATAL_ERROR "This project targets RK3568 only. Select an AArch64 compiler.")
endif()
set(BMS_QT_CONFIG_DIR "${BMS_QT_ROOT}/lib/cmake/Qt5")
if(EXISTS "${BMS_QT_ROOT}/lib/aarch64-linux-gnu/cmake/Qt5/Qt5Config.cmake")
    # RK3568 Debian 原生 Qt 的多架构目录；交叉 SDK 仍沿用 lib/cmake。
    set(BMS_QT_CONFIG_DIR "${BMS_QT_ROOT}/lib/aarch64-linux-gnu/cmake/Qt5")
endif()
if(NOT EXISTS "${BMS_QT_CONFIG_DIR}/Qt5Config.cmake")
    message(FATAL_ERROR "Set BMS_QT_ROOT to the ARM64 Qt installation.")
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC_SEARCH_PATHS "${CMAKE_CURRENT_SOURCE_DIR}/forms")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
list(PREPEND CMAKE_PREFIX_PATH "${BMS_QT_ROOT}")
if(QT_QMAKE_EXECUTABLE OR CMAKE_C_COMPILER)
    message(STATUS "Using the configured RK3568 Qt Creator kit")
endif()
find_package(Qt5 5.12 REQUIRED COMPONENTS Widgets PATHS "${BMS_QT_CONFIG_DIR}" NO_DEFAULT_PATH)

set(BMS_VIEW_SOURCES
    forms/main_window.ui resources/ui.qrc
    src/main_window.cpp src/main_window.h src/presentation_types.h
    src/widgets/view_helpers.cpp src/widgets/view_helpers.h
    src/widgets/trend_plot.cpp src/widgets/trend_plot.h
    src/pages/overview_page.cpp src/pages/overview_page.h
    src/pages/trends_page.cpp src/pages/trends_page.h
    src/pages/health_page.cpp src/pages/health_page.h
    src/pages/alarms_page.cpp src/pages/alarms_page.h
    src/pages/settings_page.cpp src/pages/settings_page.h)

# 默认仅一个应用目标。页面控制器不再单独生成静态库。
set(BMS_BACKEND_SOURCES
    src/backend/gauge_protocol.cpp src/backend/gauge_protocol.h
    src/backend/control_protocol.cpp src/backend/control_protocol.h
    src/backend/can_transport.cpp src/backend/can_transport.h
    src/backend/can_protocol.cpp src/backend/can_protocol.h
    src/backend/bms_backend.cpp src/backend/bms_backend.h
    src/backend/application_controller.cpp src/backend/application_controller.h)
add_executable(bms_host_ui src/main.cpp src/preview_data.cpp src/preview_data.h
    ${BMS_VIEW_SOURCES} ${BMS_BACKEND_SOURCES})
target_include_directories(bms_host_ui PRIVATE src)
target_link_libraries(bms_host_ui PRIVATE Qt5::Widgets)
target_compile_options(bms_host_ui PRIVATE -Wall -Wextra -Wpedantic)
install(TARGETS bms_host_ui RUNTIME DESTINATION bin)

# 可选 RK3568 测试，仍在本文件维护，正常开发不生成第二个目标。
option(BMS_BUILD_TESTS "Build RK3568 UI interaction tests" OFF)
if(BMS_BUILD_TESTS)
    enable_testing()
    find_package(Qt5 REQUIRED COMPONENTS Test)
    add_executable(bms_ui_tests tests/test_ui.cpp ${BMS_VIEW_SOURCES})
    target_include_directories(bms_ui_tests PRIVATE src)
    target_link_libraries(bms_ui_tests PRIVATE Qt5::Widgets Qt5::Test)
    add_test(NAME bms_ui_tests COMMAND bms_ui_tests -platform offscreen)
    add_executable(bms_can_integration_tests tests/test_can_integration.cpp
        ${BMS_VIEW_SOURCES} ${BMS_BACKEND_SOURCES})
    target_include_directories(bms_can_integration_tests PRIVATE src)
    target_link_libraries(bms_can_integration_tests PRIVATE Qt5::Widgets Qt5::Test)
    add_test(NAME bms_can_integration_tests COMMAND bms_can_integration_tests -platform offscreen)
endif()

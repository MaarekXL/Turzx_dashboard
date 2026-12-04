cmake_minimum_required(VERSION 3.21)
project(TurzxDashboard VERSION 1.0.0 LANGUAGES C CXX)

include(CTest)
include(GNUInstallDirs)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets SerialPort)
qt_standard_project_setup()

add_library(turzx_protocol STATIC desktop/reva.c)
target_include_directories(turzx_protocol PUBLIC desktop)
set_target_properties(turzx_protocol PROPERTIES AUTOMOC OFF AUTOUIC OFF)

qt_add_executable(turzx-dashboard
    desktop/main.cpp
    desktop/display.cpp desktop/display.h
    desktop/themes.cpp desktop/themes.h
    desktop/sensors.cpp desktop/sensors.h
    desktop/window.cpp desktop/window.h)
set_target_properties(turzx-dashboard PROPERTIES WIN32_EXECUTABLE ON)
target_link_libraries(turzx-dashboard PRIVATE turzx_protocol Qt6::Widgets Qt6::SerialPort)
if(MSVC)
    target_compile_options(turzx-dashboard PRIVATE /utf-8)
endif()
if(WIN32)
    target_compile_definitions(turzx-dashboard PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
        _WIN32_WINNT=0x0601)
    target_link_libraries(turzx-dashboard PRIVATE iphlpapi PowrProf advapi32)
    add_custom_command(TARGET turzx-dashboard POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/desktop/windows/read-lhm.ps1" "$<TARGET_FILE_DIR:turzx-dashboard>"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/external/LibreHardwareMonitor"
            "$<TARGET_FILE_DIR:turzx-dashboard>/LibreHardwareMonitor")
endif()

qt_add_resources(turzx-dashboard dashboard_assets
    PREFIX "/"
    BASE desktop/assets
    FILES desktop/assets/turzx.svg
          desktop/assets/cyber.json
          desktop/assets/apollo.json
          desktop/assets/demon.json)

install(TARGETS turzx-dashboard RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(WIN32)
    qt_generate_deploy_app_script(TARGET turzx-dashboard OUTPUT_SCRIPT deploy_script NO_TRANSLATIONS)
    install(SCRIPT ${deploy_script})
    install(FILES desktop/windows/read-lhm.ps1 DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(DIRECTORY external/LibreHardwareMonitor/ DESTINATION ${CMAKE_INSTALL_BINDIR}/LibreHardwareMonitor
        FILES_MATCHING PATTERN "*.dll" PATTERN "LICENSE")
else()
    install(FILES desktop/linux/io.github.maarekxl.TurzxDashboard.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES desktop/assets/turzx.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
        RENAME io.github.maarekxl.TurzxDashboard.svg)
endif()
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/turzx-dashboard)
install(FILES desktop/README.md DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/turzx-dashboard)

if(BUILD_TESTING)
    add_executable(reva-test desktop/tests/reva_test.c)
    target_link_libraries(reva-test PRIVATE turzx_protocol)
    set_target_properties(reva-test PROPERTIES AUTOMOC OFF AUTOUIC OFF)
    add_test(NAME rev-a-protocol COMMAND reva-test)
    add_test(NAME desktop-smoke COMMAND turzx-dashboard --self-test)
    set_tests_properties(desktop-smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_package(Python3 QUIET COMPONENTS Interpreter)
        if(Python3_Interpreter_FOUND)
            add_executable(serial-test-driver desktop/tests/serial_driver.cpp desktop/display.cpp desktop/display.h)
            target_link_libraries(serial-test-driver PRIVATE turzx_protocol Qt6::Gui Qt6::SerialPort)
            add_test(NAME linux-serial-integration COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/desktop/tests/serial_integration.py $<TARGET_FILE:serial-test-driver>)
            set_tests_properties(linux-serial-integration PROPERTIES TIMEOUT 25)
        endif()
    endif()
endif()

cmake_minimum_required(VERSION 3.21)
project(TurzxDashboard VERSION 1.3.0 LANGUAGES C CXX)

include(CTest)
include(GNUInstallDirs)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets SerialPort LinguistTools)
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
target_compile_definitions(turzx-dashboard PRIVATE TURZX_APP_VERSION="${PROJECT_VERSION}")
qt_add_translations(turzx-dashboard TS_FILES desktop/i18n/turzx_fr.ts RESOURCE_PREFIX "/i18n")
if(MSVC)
    target_compile_options(turzx-dashboard PRIVATE /utf-8)
endif()
if(WIN32)
    target_sources(turzx-dashboard PRIVATE desktop/windows/app.rc desktop/windows/elevation.h)
    target_include_directories(turzx-dashboard PRIVATE desktop/assets)
    target_compile_definitions(turzx-dashboard PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
        _WIN32_WINNT=0x0601)
    target_link_libraries(turzx-dashboard PRIVATE iphlpapi PowrProf advapi32 shell32)
    set(lhm_dir "${CMAKE_CURRENT_SOURCE_DIR}/external/LibreHardwareMonitor")
    find_program(turzx_csc NAMES csc.exe
        HINTS "$ENV{WINDIR}/Microsoft.NET/Framework64/v4.0.30319")
    if(turzx_csc)
        set(sensor_helper "${CMAKE_CURRENT_BINARY_DIR}/turzx-sensors.exe")
        file(TO_NATIVE_PATH "${sensor_helper}" sensor_helper_native)
        file(TO_NATIVE_PATH "${lhm_dir}/LibreHardwareMonitorLib.dll" lhm_library_native)
        file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/desktop/windows/SensorBridge.cs" sensor_source_native)
        add_custom_command(OUTPUT "${sensor_helper}"
            COMMAND "${turzx_csc}" /nologo /target:exe /optimize+ /platform:anycpu
                /reference:System.Web.Extensions.dll
                "/reference:${lhm_library_native}" "/out:${sensor_helper_native}" "${sensor_source_native}"
            DEPENDS desktop/windows/SensorBridge.cs "${lhm_dir}/LibreHardwareMonitorLib.dll"
            VERBATIM)
        add_custom_target(turzx-sensors ALL
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${lhm_dir}" "$<TARGET_FILE_DIR:turzx-dashboard>/LibreHardwareMonitor"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${sensor_helper}" "$<TARGET_FILE_DIR:turzx-dashboard>/LibreHardwareMonitor"
            DEPENDS "${sensor_helper}"
            VERBATIM)
        add_dependencies(turzx-dashboard turzx-sensors)
    endif()
endif()

qt_add_resources(turzx-dashboard dashboard_assets
    PREFIX "/"
    BASE desktop/assets
    FILES desktop/assets/turzx.svg
          desktop/assets/cyber.json
          desktop/assets/apollo.json
          desktop/assets/demon.json
          desktop/assets/theme-example.json)

install(TARGETS turzx-dashboard RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(WIN32)
    if(MSVC)
        set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION "${CMAKE_INSTALL_BINDIR}")
        include(InstallRequiredSystemLibraries)
    endif()
    qt_generate_deploy_app_script(TARGET turzx-dashboard OUTPUT_SCRIPT deploy_script
        NO_TRANSLATIONS NO_COMPILER_RUNTIME)
    install(SCRIPT ${deploy_script})
    find_file(qtbase_fr NAMES qtbase_fr.qm PATHS "${Qt6_DIR}/../../../translations" NO_DEFAULT_PATH)
    if(qtbase_fr)
        install(FILES "${qtbase_fr}" DESTINATION translations)
    endif()
    if(turzx_csc)
        install(FILES "${sensor_helper}" DESTINATION ${CMAKE_INSTALL_BINDIR}/LibreHardwareMonitor)
        install(DIRECTORY "${lhm_dir}/" DESTINATION ${CMAKE_INSTALL_BINDIR}/LibreHardwareMonitor
            FILES_MATCHING PATTERN "*.dll" PATTERN "LICENSE")
    endif()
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
    add_test(NAME desktop-smoke COMMAND turzx-dashboard --self-test --language en --expect-language en)
    add_test(NAME desktop-french COMMAND turzx-dashboard --self-test --language fr --expect-language fr)
    set_tests_properties(desktop-smoke desktop-french PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
    if(WIN32 AND turzx_csc)
        add_test(NAME windows-sensor-bridge COMMAND "$<TARGET_FILE_DIR:turzx-dashboard>/LibreHardwareMonitor/turzx-sensors.exe" --self-test)
        set_tests_properties(windows-sensor-bridge PROPERTIES TIMEOUT 15)
    endif()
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

cmake_minimum_required(VERSION 3.25)
project(canopen-io-tool VERSION 0.1.0 LANGUAGES C RC)

set(CMAKE_C_STANDARD 11)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

include_directories(${CMAKE_SOURCE_DIR}/include)

set(SOURCES
    src/main.c
    src/ui_util.c
    src/monitor_tab.c
    src/od_tab.c
    src/upgrade_tab.c
    src/fw_image.c
    src/fw_upgrade.c
    src/pcan_loader.c
    src/canopen_master.c
    src/sdo_client.c
)

if(WIN32)
    list(APPEND SOURCES resources/resource.rc)
endif()

add_executable(${PROJECT_NAME} WIN32 ${SOURCES})

target_compile_definitions(${PROJECT_NAME} PRIVATE
    UNICODE
    _UNICODE
    _CRT_SECURE_NO_WARNINGS
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    comctl32
    comdlg32
    gdi32
)

if(MINGW)
    target_compile_options(${PROJECT_NAME} PRIVATE -Os -municode -finput-charset=UTF-8 -fexec-charset=GBK)
    target_link_options(${PROJECT_NAME} PRIVATE -mwindows -municode -static-libgcc -s)
elseif(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /utf-8 /W4)
    target_link_options(${PROJECT_NAME} PRIVATE /SUBSYSTEM:WINDOWS)
endif()

target_compile_definitions(${PROJECT_NAME} PRIVATE
    APP_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    APP_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    APP_VERSION_PATCH=${PROJECT_VERSION_PATCH}
)

# 协议自测控制台程序 (真机 bring-up 用): 复用协议三模块, 无 UI
option(CANOPEN_IO_TOOL_SELFTEST "Build canopen-io-selftest console tool" OFF)
if(CANOPEN_IO_TOOL_SELFTEST)
    add_executable(canopen-io-selftest
        tools/sdo_selftest.c
        src/pcan_loader.c
        src/canopen_master.c
        src/sdo_client.c
        src/fw_image.c
    )
    target_compile_definitions(canopen-io-selftest PRIVATE _CRT_SECURE_NO_WARNINGS)
    if(MSVC)
        target_compile_options(canopen-io-selftest PRIVATE /utf-8 /W4)
    endif()
endif()

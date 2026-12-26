cmake_minimum_required(VERSION 3.16)
project(ds4bt2usb C ASM RC)

set(CMAKE_C_STANDARD 11)

foreach(PROXY winmm version dinput8 dsound winhttp xinput1_3 xinput1_4)
    add_library(${PROXY} SHARED
        dllmain.c
        hooks.c
        xinput_bridge.c
        stick_fix.c
        stick_filter.c
        report_clock.c
        ds4_protocol.c
        proxies/${PROXY}_proxy.c
        proxies/${PROXY}_stubs.S
        proxies/${PROXY}.def
    )
    target_compile_definitions(${PROXY} PRIVATE DS4_PROXY_NAME="${PROXY}.dll")
    if(PROXY MATCHES "^xinput")
        target_compile_definitions(${PROXY} PRIVATE DS4_XI=${PROXY})
    endif()
    target_link_libraries(${PROXY} PRIVATE setupapi kernel32 user32)
    set_target_properties(${PROXY} PROPERTIES OUTPUT_NAME "${PROXY}" PREFIX "")
endforeach()

add_executable(test_protocol
    test_protocol.c
    ds4_protocol.c
)

add_executable(ds4bt2usb-setup
    setup.c
    setup_gui.c
    setup_sticks.c
    game_detect.c
    ds4_protocol.c
    pad_reader.c
    report_clock.c
    stick_report.c
    stick_analysis.c
    stick_filter.c
    setup.rc
)
target_link_libraries(ds4bt2usb-setup PRIVATE comctl32 comdlg32 shell32 advapi32 user32 gdi32 hid setupapi)

add_executable(test_detect
    test_detect.c
    game_detect.c
)

add_executable(test_stick_filter
    test_stick_filter.c
    stick_filter.c
    stick_analysis.c
)

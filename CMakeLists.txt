cmake_minimum_required(VERSION 3.16)
project(ds4bt2usb C ASM)

set(CMAKE_C_STANDARD 11)

foreach(PROXY winmm version dinput8 dsound winhttp xinput1_3 xinput1_4)
    add_library(${PROXY} SHARED
        dllmain.c
        hooks.c
        xinput_bridge.c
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

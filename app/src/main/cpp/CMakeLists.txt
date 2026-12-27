cmake_minimum_required(VERSION 3.22.1)
project("phantom")

add_library(guard SHARED
    guard.cpp
    memfd_loader.cpp
)
add_library(hwui_ext SHARED agent.cpp ue.cpp safe_mem.cpp dumper.cpp stealth_hooks.cpp gl_overlay.cpp)
...
target_link_libraries(hwui_ext ${log-lib} dl EGL GLESv2)

target_include_directories(guard PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(hwui_ext PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

find_library(log-lib log)
target_link_libraries(guard ${log-lib} dl)
target_link_libraries(hwui_ext ${log-lib} dl)

target_compile_options(guard PRIVATE -O2 -flto -fvisibility=hidden)
target_compile_options(hwui_ext PRIVATE -O2 -flto -fvisibility=hidden)

# 16KB page size for Android 15/16
target_link_options(guard PRIVATE
    -Wl,--strip-all
    -Wl,-z,max-page-size=16384
    -Wl,-z,common-page-size=16384
)
target_link_options(hwui_ext PRIVATE
    -Wl,--strip-all
    -Wl,-z,max-page-size=16384
    -Wl,-z,common-page-size=16384
)

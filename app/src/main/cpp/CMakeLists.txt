# language: CMake, file: app/src/main/cpp/CMakeLists.txt
cmake_minimum_required(VERSION 3.22.1)
project("phantom" CXX)

add_library(guard SHARED
    guard.cpp
    memfd_loader.cpp
)

add_library(hwui_ext SHARED
    agent.cpp
    ue.cpp
    safe_mem.cpp
    dumper.cpp
    stealth_hooks.cpp
)

target_include_directories(guard PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(hwui_ext PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# AGENT_KEY — pass from CI via -DAGENT_KEY=0x...  (optional; memfd_loader has fallback)
if (DEFINED AGENT_KEY AND NOT "${AGENT_KEY}" STREQUAL "")
    target_compile_definitions(guard PRIVATE AGENT_KEY=${AGENT_KEY})
endif()

find_library(log-lib log)
target_link_libraries(guard ${log-lib} dl)
target_link_libraries(hwui_ext ${log-lib} dl)

target_compile_options(guard PRIVATE -O2 -flto -fvisibility=hidden)
target_compile_options(hwui_ext PRIVATE -O2 -flto -fvisibility=hidden)

# 16KB page size compatibility for Android 15/16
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

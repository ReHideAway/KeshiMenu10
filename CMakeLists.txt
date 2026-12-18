cmake_minimum_required(VERSION 3.20)
project(KeshiMenu10 VERSION 1.1.0 LANGUAGES C CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "KeshiMenu10 requires a 64-bit (x64) build.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

add_library(yyjson STATIC
    src/third_party/yyjson/yyjson.c
)
target_include_directories(yyjson PUBLIC src/third_party/yyjson)
target_compile_definitions(yyjson PUBLIC YYJSON_DISABLE_WRITER=1)

add_library(keshimenu10_common STATIC
    src/common/blocklist.cpp
)
target_include_directories(keshimenu10_common PUBLIC src/common)
target_link_libraries(keshimenu10_common PUBLIC yyjson)

add_library(KeshiMenu10Hook SHARED
    src/hook/hook.cpp
    src/hook/KeshiMenu10Hook.def
    src/hook/KeshiMenu10Hook.rc
)
target_link_libraries(KeshiMenu10Hook PRIVATE
    keshimenu10_common
    user32
)

add_executable(KeshiMenu10 WIN32
    src/app/main.cpp
    src/app/KeshiMenu10.rc
)
target_link_libraries(KeshiMenu10 PRIVATE
    KeshiMenu10Hook
    user32
    shell32
    ole32
)

add_executable(KeshiMenu10Inspector
    src/inspector/main.cpp
    src/inspector/KeshiMenu10Inspector.rc
)
target_link_libraries(KeshiMenu10Inspector PRIVATE
    user32
)

add_executable(KeshiMenu10InspectorGUI WIN32
    src/inspector_gui/main.cpp
    src/inspector_gui/KeshiMenu10InspectorGUI.rc
)
target_link_libraries(KeshiMenu10InspectorGUI PRIVATE
    user32
    gdi32
    comctl32
    uxtheme
)

add_executable(test_blocklist
    src/tests/test_blocklist.cpp
)
target_link_libraries(test_blocklist PRIVATE
    keshimenu10_common
)

if(MSVC)
    foreach(target IN ITEMS keshimenu10_common KeshiMenu10Hook KeshiMenu10 KeshiMenu10Inspector KeshiMenu10InspectorGUI test_blocklist)
        target_compile_options(${target} PRIVATE /W4 /utf-8 /guard:cf)
    endforeach()

    foreach(target IN ITEMS KeshiMenu10 KeshiMenu10Inspector KeshiMenu10InspectorGUI)
        target_link_options(${target} PRIVATE
            /DYNAMICBASE
            /HIGHENTROPYVA
            /NXCOMPAT
            /GUARD:CF
            /CETCOMPAT
            /MANIFEST:NO
        )
    endforeach()

    foreach(target IN ITEMS KeshiMenu10Hook test_blocklist)
        target_link_options(${target} PRIVATE
            /DYNAMICBASE
            /HIGHENTROPYVA
            /NXCOMPAT
            /GUARD:CF
            /CETCOMPAT
        )
    endforeach()
endif()

enable_testing()
add_test(NAME test_blocklist COMMAND test_blocklist)

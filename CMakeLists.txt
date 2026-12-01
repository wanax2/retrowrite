cmake_minimum_required(VERSION 3.16)
project(RetroWrite LANGUAGES C CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# every .cpp under src (see docs/ARCHITECTURE.md); headers are included by bare name
file(GLOB_RECURSE RW_SOURCES CONFIGURE_DEPENDS src/core/*.cpp src/shell/*.cpp src/render/*.cpp src/apps/*.cpp)
file(GLOB_RECURSE RW_HEADERS CONFIGURE_DEPENDS src/*.h)
set(RW_INCLUDES src)
foreach(h ${RW_HEADERS})
    get_filename_component(d ${h} DIRECTORY)
    list(APPEND RW_INCLUDES ${d})
endforeach()
list(REMOVE_DUPLICATES RW_INCLUDES)

add_executable(RetroWrite WIN32 ${RW_SOURCES} src/third_party/miniz.c res/retrowrite.rc)
# Amber Pro (the Ami Pro / Word Pro / DeScribe 5 looks) rides inside the exe when res/amberpro.zip is there
if(EXISTS ${CMAKE_SOURCE_DIR}/res/amberpro.zip)
    set_source_files_properties(res/retrowrite.rc PROPERTIES COMPILE_DEFINITIONS RW_AMBERPRO)
endif()
target_include_directories(RetroWrite PRIVATE ${RW_INCLUDES})

target_compile_definitions(RetroWrite PRIVATE UNICODE _UNICODE _WIN32_WINNT=0x0A00 _CRT_SECURE_NO_WARNINGS)
target_link_libraries(RetroWrite PRIVATE ole32 uuid advapi32 comdlg32 shell32 winspool gdi32 user32 msimg32 ws2_32 crypt32 version)

if(MSVC)
    # the .rc already embeds a manifest
    target_link_options(RetroWrite PRIVATE /MANIFEST:NO)
    target_compile_options(RetroWrite PRIVATE /utf-8)
    set_property(TARGET RetroWrite PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
    target_compile_options(RetroWrite PRIVATE -municode)
    target_link_options(RetroWrite PRIVATE -municode -static -static-libgcc -static-libstdc++)
endif()

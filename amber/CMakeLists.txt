cmake_minimum_required(VERSION 3.19)
project(AmberPro VERSION 2.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

option(AMBER_BUILD_TESTS "Build the headless self-test" OFF)

find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets PrintSupport)

# Everything except main() goes into a static library so the self-test can link it too.
add_library(amber_core STATIC
    src/StyleSheet.cpp
    src/DocEdit.cpp
    src/Ruler.cpp
    src/DocWindow.cpp
    src/FileFormats.cpp
    src/Docx.cpp
    src/Zip.cpp
    src/Printing.cpp
    src/MailMerge.cpp
    src/Dialogs.cpp
    src/Icons.cpp
    src/MainWindow.cpp
    src/MainWindowClassic.cpp
    src/MainWindowLotus.cpp
    src/InfoBox.cpp
    src/PageOverview.cpp
    src/Speller.cpp
    src/Spelling.cpp
    src/Fields.cpp
    src/Drawing.cpp
    src/MainWindowTools.cpp
)
target_include_directories(amber_core PUBLIC src)
target_compile_definitions(amber_core PRIVATE AMBER_DICT_FALLBACK="${CMAKE_CURRENT_SOURCE_DIR}/dict")
target_link_libraries(amber_core PUBLIC Qt6::Widgets Qt6::PrintSupport)

set(APP_SOURCES src/main.cpp)
if(WIN32)
    list(APPEND APP_SOURCES src/app.rc)
endif()
add_executable(AmberPro WIN32 ${APP_SOURCES})
target_link_libraries(AmberPro PRIVATE amber_core)

if(MSVC)
    target_compile_options(amber_core PRIVATE /W3 /utf-8)
    target_compile_options(AmberPro PRIVATE /utf-8)
else()
    target_compile_options(amber_core PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

if(AMBER_BUILD_TESTS)
    add_executable(amber_selftest tests/selftest.cpp)
    target_link_libraries(amber_selftest PRIVATE amber_core)
    if(MSVC)
        target_compile_options(amber_selftest PRIVATE /utf-8)
    endif()
endif()

# the spelling dictionary and thesaurus live in a "dict" folder next to the program
add_custom_command(TARGET AmberPro POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/dict $<TARGET_FILE_DIR:AmberPro>/dict)

install(TARGETS AmberPro RUNTIME DESTINATION .)
install(DIRECTORY dict DESTINATION . PATTERN "*.py" EXCLUDE)

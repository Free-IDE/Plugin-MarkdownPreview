cmake_minimum_required(VERSION 3.24)
project(FreeIDEMarkdownPreview VERSION 0.3.1 LANGUAGES C CXX)

option(MARKDOWN_PREVIEW_TESTS "Build standalone native preview tests" OFF)
set(HUXERUI_HOME "$ENV{HUXERUI_HOME}" CACHE PATH "Matching HuxerUI SDK")
set(FREEIDE_PLUGIN_SDK "$ENV{FREEIDE_PLUGIN_SDK}" CACHE PATH "FreeIDE-plugin-sdk export for this target")
foreach (file IN ITEMS PluginKit.cmake freeide_editor_provider.h freeide_contract_identity.h cpp-abi.txt LICENSE-Lib-PluginKit.txt)
    if (NOT EXISTS "${FREEIDE_PLUGIN_SDK}/${file}")
        message(FATAL_ERROR "Set FREEIDE_PLUGIN_SDK to a desktop SDK export containing ${file}")
    endif ()
endforeach ()
if (MARKDOWN_PREVIEW_TESTS)
    find_package(HuxerUI CONFIG REQUIRED COMPONENTS shared testing HINTS "${HUXERUI_HOME}")
elseif (CMAKE_SYSTEM_NAME MATCHES "^(Linux|Darwin)$" OR (WIN32 AND MSVC AND CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "x64"))
    find_package(HuxerUI CONFIG REQUIRED COMPONENTS shared HINTS "${HUXERUI_HOME}")
else ()
    message(FATAL_ERROR "Distribution requires Linux, macOS or Windows x64 MSVC. For native tests set MARKDOWN_PREVIEW_TESTS=ON.")
endif ()
include("${FREEIDE_PLUGIN_SDK}/PluginKit.cmake")

include(FetchContent)
FetchContent_Declare(md4c
    URL https://codeload.github.com/mity/md4c/tar.gz/refs/tags/release-0.5.2
    URL_HASH SHA256=55d0111d48fb11883aaee91465e642b8b640775a4d6993c2d0e7a8092758ef21
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR skip-upstream-tools)
FetchContent_MakeAvailable(md4c)
# Build only the parser. No HTML renderer, browser, or network dependencies.
add_library(markdown_blocks STATIC blocks.cpp "${md4c_SOURCE_DIR}/src/md4c.c")
target_include_directories(markdown_blocks PRIVATE "${md4c_SOURCE_DIR}/src")
target_compile_features(markdown_blocks PUBLIC cxx_std_20)
set_target_properties(markdown_blocks PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(freeide-markdown-preview MODULE plugin.cpp preview.cpp)
target_link_libraries(freeide-markdown-preview PRIVATE markdown_blocks)
hpk_add_plugin(freeide-markdown-preview MANIFEST plugin.json.in)
set_target_properties(freeide-markdown-preview PROPERTIES SKIP_BUILD_RPATH ON)
file(STRINGS "${FREEIDE_PLUGIN_SDK}/cpp-abi.txt" abi LIMIT_COUNT 1)
target_compile_definitions(freeide-markdown-preview PRIVATE "FREEIDE_EXPECTED_PLUGIN_ABI=\"${abi}\"")
if (MSVC)
    target_compile_options(freeide-markdown-preview PRIVATE /utf-8)
    target_compile_options(markdown_blocks PRIVATE /utf-8)
endif ()
get_target_property(package_directory freeide-markdown-preview HPK_PACKAGE_DIRECTORY)
add_custom_target(markdown-notices
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${package_directory}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${md4c_SOURCE_DIR}/LICENSE.md" "${package_directory}/LICENSE-md4c.md"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${FREEIDE_PLUGIN_SDK}/LICENSE-Lib-PluginKit.txt" "${package_directory}"
    VERBATIM)
add_dependencies(freeide-markdown-preview-package markdown-notices)

if (MARKDOWN_PREVIEW_TESTS)
    enable_testing()
    add_executable(markdown_preview_tests tests.cpp preview.cpp)
    target_include_directories(markdown_preview_tests PRIVATE "${FREEIDE_PLUGIN_SDK}")
    target_link_libraries(markdown_preview_tests PRIVATE markdown_blocks HuxerUI::testing HuxerUI::huxerui)
    add_test(NAME markdown.preview COMMAND markdown_preview_tests)
endif ()

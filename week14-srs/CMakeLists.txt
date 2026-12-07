cmake_minimum_required(VERSION 3.20)
project(week14_srs LANGUAGES C CXX)

configure_file(../glad/src/gl.c gl.c COPYONLY)
add_executable(week14-srs main.cpp "${CMAKE_CURRENT_BINARY_DIR}/gl.c")
target_compile_features(week14-srs PRIVATE cxx_std_17)
target_include_directories(week14-srs PRIVATE ../glad/include ../include ../external/stb)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../external/glm/glm/glm.hpp")
    target_include_directories(week14-srs PRIVATE ../external/glm)
else()
    include(FetchContent)
    if(POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW)
    endif()
    FetchContent_Declare(glm
        URL https://codeload.github.com/g-truc/glm/tar.gz/refs/tags/1.0.1
        URL_HASH SHA256=9F3174561FD26904B23F0DB5E560971CBF9B3CBDA0B280F04D5C379D03BF234C
    )
    set(GLM_BUILD_LIBRARY OFF CACHE BOOL "")
    FetchContent_MakeAvailable(glm)
    target_link_libraries(week14-srs PRIVATE glm::glm)
endif()
if(MSVC)
    target_compile_options(week14-srs PRIVATE /utf-8)
    target_compile_definitions(week14-srs PRIVATE GLFW_DLL)
    set_property(TARGET week14-srs PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    configure_file(../lib-mingw-w64/libglfw3dll.a glfw3.lib COPYONLY)
    target_link_libraries(week14-srs PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/glfw3.lib")
    add_custom_command(TARGET week14-srs POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/../lib-mingw-w64/glfw3.dll" "$<TARGET_FILE_DIR:week14-srs>"
        VERBATIM)
else()
    configure_file(../lib-mingw-w64/libglfw3.a libglfw3.a COPYONLY)
    target_link_libraries(week14-srs PRIVATE -L. glfw3 gdi32)
endif()

add_custom_target(week14-assets
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:week14-srs>/assets"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/container.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/container_specular.png"
        "$<TARGET_FILE_DIR:week14-srs>/assets"
    VERBATIM)
add_dependencies(week14-srs week14-assets)

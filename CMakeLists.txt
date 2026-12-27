cmake_minimum_required(VERSION 3.24)

project(DissertationProject
        VERSION 0.1.0
        DESCRIPTION "Dissertation Project"
        LANGUAGES CXX C
)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Choose the build type" FORCE)
endif()

# ==============================================================================
# Dependencies
# ==============================================================================
include(FetchContent)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.deps/glfw-src")
    set(FETCHCONTENT_SOURCE_DIR_GLFW "${CMAKE_CURRENT_SOURCE_DIR}/.deps/glfw-src")
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.deps/glm-src")
    set(FETCHCONTENT_SOURCE_DIR_GLM "${CMAKE_CURRENT_SOURCE_DIR}/.deps/glm-src")
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.deps/tinyobjloader-src")
    set(FETCHCONTENT_SOURCE_DIR_TINYOBJLOADER "${CMAKE_CURRENT_SOURCE_DIR}/.deps/tinyobjloader-src")
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.deps/imgui-src")
    set(FETCHCONTENT_SOURCE_DIR_IMGUI "${CMAKE_CURRENT_SOURCE_DIR}/.deps/imgui-src")
endif()

FetchContent_Declare(glfw
        GIT_REPOSITORY https://github.com/glfw/glfw.git
        GIT_TAG 3.4
        GIT_SHALLOW TRUE
)

FetchContent_Declare(glm
        GIT_REPOSITORY https://github.com/g-truc/glm.git
        GIT_TAG 1.0.2
        GIT_SHALLOW TRUE
)

FetchContent_Declare(tinyobjloader
        GIT_REPOSITORY https://github.com/tinyobjloader/tinyobjloader.git
        GIT_TAG v2.0.0rc13
        GIT_SHALLOW TRUE
)

FetchContent_Declare(imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui
        GIT_TAG docking
        GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(glfw glm tinyobjloader imgui)

find_package(Vulkan REQUIRED)

# ==============================================================================
# ImGui Static Library
# ==============================================================================
set(IMGUI_SOURCES
        ${imgui_SOURCE_DIR}/imgui.cpp
        ${imgui_SOURCE_DIR}/imgui_demo.cpp
        ${imgui_SOURCE_DIR}/imgui_draw.cpp
        ${imgui_SOURCE_DIR}/imgui_tables.cpp
        ${imgui_SOURCE_DIR}/imgui_widgets.cpp
        ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp
)

add_library(imgui STATIC ${IMGUI_SOURCES})
target_compile_features(imgui PUBLIC cxx_std_20)
target_include_directories(imgui PUBLIC
        ${imgui_SOURCE_DIR}
        ${imgui_SOURCE_DIR}/backends
        ${Vulkan_INCLUDE_DIRS}
)
target_link_libraries(imgui PUBLIC glfw Vulkan::Vulkan)

# ==============================================================================
# Shader Compilation Pipeline
# ==============================================================================
function(compile_shaders TARGET_NAME SHADER_INPUT_DIR SHADER_OUTPUT_DIR)
    set(COMPILED_SHADERS "")
    file(MAKE_DIRECTORY "${SHADER_OUTPUT_DIR}")

    set(SHADER_MACROS "")
    if(DP_GPU_ARCHITECTURE STREQUAL "BINDLESS")
        list(APPEND SHADER_MACROS "-DUSE_BINDLESS")
    endif()

    find_program(GLSLC_EXECUTABLE NAMES glslc HINTS "$ENV{VULKAN_SDK}/Bin")
    if(GLSLC_EXECUTABLE)
        file(GLOB_RECURSE GLSL_FILES "${SHADER_INPUT_DIR}/*.glsl")
        foreach(SHADER_FILE ${GLSL_FILES})
            get_filename_component(FILENAME ${SHADER_FILE} NAME_WE)

            set(VERT_OUT "${SHADER_OUTPUT_DIR}/${FILENAME}_vert.spv")
            add_custom_command(
                    OUTPUT ${VERT_OUT}
                    COMMAND ${GLSLC_EXECUTABLE} -fshader-stage=vert -DVERTEX_SHADER ${SHADER_MACROS} -o ${VERT_OUT} ${SHADER_FILE}
                    DEPENDS ${SHADER_FILE}
            )
            list(APPEND COMPILED_SHADERS ${VERT_OUT})

            set(VERT_INSTANCED_OUT "${SHADER_OUTPUT_DIR}/${FILENAME}_instanced_vert.spv")
            add_custom_command(
                    OUTPUT ${VERT_INSTANCED_OUT}
                    COMMAND ${GLSLC_EXECUTABLE} -fshader-stage=vert -DVERTEX_SHADER -DUSE_INSTANCING ${SHADER_MACROS} -o ${VERT_INSTANCED_OUT} ${SHADER_FILE}
                    DEPENDS ${SHADER_FILE}
            )
            list(APPEND COMPILED_SHADERS ${VERT_INSTANCED_OUT})

            set(VERT_PUSH_OUT "${SHADER_OUTPUT_DIR}/${FILENAME}_push_vert.spv")
            add_custom_command(
                    OUTPUT ${VERT_PUSH_OUT}
                    COMMAND ${GLSLC_EXECUTABLE} -fshader-stage=vert -DVERTEX_SHADER -DUSE_PUSH_CONSTANTS ${SHADER_MACROS} -o ${VERT_PUSH_OUT} ${SHADER_FILE}
                    DEPENDS ${SHADER_FILE}
            )
            list(APPEND COMPILED_SHADERS ${VERT_PUSH_OUT})

            set(FRAG_OUT "${SHADER_OUTPUT_DIR}/${FILENAME}_frag.spv")
            add_custom_command(
                    OUTPUT ${FRAG_OUT}
                    COMMAND ${GLSLC_EXECUTABLE} -fshader-stage=frag -DFRAGMENT_SHADER ${SHADER_MACROS} -o ${FRAG_OUT} ${SHADER_FILE}
                    DEPENDS ${SHADER_FILE}
            )
            list(APPEND COMPILED_SHADERS ${FRAG_OUT})
        endforeach()
    endif()

    if(COMPILED_SHADERS)
        add_custom_target(${TARGET_NAME}_Shaders ALL DEPENDS ${COMPILED_SHADERS})
        add_dependencies(${TARGET_NAME} ${TARGET_NAME}_Shaders)
    endif()
endfunction()

# ==============================================================================
# Sources & Target
# ==============================================================================
file(GLOB_RECURSE PROJECT_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
file(GLOB_RECURSE PROJECT_HEADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h")

add_executable(DissertationProject ${PROJECT_SOURCES} ${PROJECT_HEADERS})

target_compile_features(DissertationProject PUBLIC cxx_std_20)

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/src" PREFIX "Source Files" FILES ${PROJECT_SOURCES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/include" PREFIX "Header Files" FILES ${PROJECT_HEADERS})

# ==============================================================================
# Code Formatting
# ==============================================================================
list(FILTER PROJECT_SOURCES EXCLUDE REGEX ".*/src/Vendor/.*")
list(FILTER PROJECT_HEADERS EXCLUDE REGEX ".*/src/Vendor/.*")

find_program(CLANG_FORMAT_EXE clang-format)

if(CLANG_FORMAT_EXE)
    add_custom_target(format
            COMMAND ${CLANG_FORMAT_EXE} -style=file -i ${PROJECT_SOURCES} ${PROJECT_HEADERS}
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            COMMENT "Running clang-format on project's source and header files..."
    )
endif()

# ==============================================================================
# Configuration & Linking
# ==============================================================================
target_include_directories(DissertationProject PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        ${Vulkan_INCLUDE_DIRS}
)

target_include_directories(DissertationProject SYSTEM PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src/Vendor"
)

target_compile_definitions(DissertationProject PRIVATE
        GLFW_INCLUDE_VULKAN
        GLM_FORCE_LEFT_HANDED
        GLM_FORCE_DEPTH_ZERO_TO_ONE
        GLM_ENABLE_EXPERIMENTAL
        GLM_FORCE_RADIANS
        GLM_FORCE_SSE2
)

set(DP_CPU_ARCHITECTURE "DOP" CACHE STRING "CPU Architecture to build (DOP or OOP)")
set_property(CACHE DP_CPU_ARCHITECTURE PROPERTY STRINGS "DOP" "OOP")

set(DP_GPU_ARCHITECTURE "TRADITIONAL" CACHE STRING "GPU Architecture to build (TRADITIONAL or BINDLESS)")
set_property(CACHE DP_GPU_ARCHITECTURE PROPERTY STRINGS "TRADITIONAL" "BINDLESS")

if(DP_CPU_ARCHITECTURE STREQUAL "DOP")
    target_compile_definitions(DissertationProject PRIVATE DP_DOP_CPU)
elseif(DP_CPU_ARCHITECTURE STREQUAL "OOP")
    target_compile_definitions(DissertationProject PRIVATE DP_OOP_CPU)
endif()

if(DP_GPU_ARCHITECTURE STREQUAL "BINDLESS")
    target_compile_definitions(DissertationProject PRIVATE DP_BINDLESS_GPU)
elseif(DP_GPU_ARCHITECTURE STREQUAL "TRADITIONAL")
    target_compile_definitions(DissertationProject PRIVATE DP_TRADITIONAL_GPU)
endif()

target_link_libraries(DissertationProject PRIVATE
        imgui
        glfw
        glm::glm
        Vulkan::Vulkan
        ${CMAKE_DL_LIBS}
        tinyobjloader
)

# ==============================================================================
# Asset Deployment & Shader Compilation Pipeline
# ==============================================================================
set(INTERMEDIATE_SHADERS_DIR "${CMAKE_BINARY_DIR}/compiled_shaders")
set(FINAL_ASSETS_DIR "$<TARGET_FILE_DIR:DissertationProject>/assets")

# 1. Shader Compilation
compile_shaders(DissertationProject "${CMAKE_CURRENT_SOURCE_DIR}/assets" "${INTERMEDIATE_SHADERS_DIR}")

# 2. Symlink on Linux, copy on Windows for efficient asset deployment
if(UNIX)
    add_custom_command(TARGET DissertationProject POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E create_symlink
            "${CMAKE_CURRENT_SOURCE_DIR}/assets"
            "${FINAL_ASSETS_DIR}"
            COMMENT "Symlinking assets folder"
    )
else()
    add_custom_command(TARGET DissertationProject POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/assets"
            "${FINAL_ASSETS_DIR}"
            COMMENT "Deploying raw assets if modified"
    )
endif()

if(DP_GPU_ARCHITECTURE STREQUAL "BINDLESS")
    set(SHADER_SUBDIR "bindless")
else()
    set(SHADER_SUBDIR "traditional")
endif()

add_custom_command(TARGET DissertationProject POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${FINAL_ASSETS_DIR}/shaders/${SHADER_SUBDIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
        "${INTERMEDIATE_SHADERS_DIR}"
        "${FINAL_ASSETS_DIR}/shaders/${SHADER_SUBDIR}"
        COMMENT "Deploying compiled shaders if modified"
)

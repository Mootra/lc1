cmake_minimum_required(VERSION 3.30)
project(lc1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# clangd reads a compilation database, and .clangd points at this tree's;
# without this the file is only produced when someone remembers to pass
# -DCMAKE_EXPORT_COMPILE_COMMANDS, which is exactly the kind of thing that
# silently rots. Every build tree gets its own.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(cmake/CompilerOptions.cmake)


#################################### Options ##########
option(BUILD_TESTING "Build tests" OFF)
#######################################################

add_subdirectory(third-party)

# All dependencies but VMA-Hpp (see third-party/) come from conan, so the build
# is identical on Linux and Windows. GLFW must NOT be built with a static Vulkan
# loader -- see the comment at the bottom of conanfile.py for why nothing here
# links a loader at all.
find_package(glfw3 CONFIG REQUIRED)
find_package(VulkanHeaders CONFIG REQUIRED)
find_package(glm CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(stb CONFIG REQUIRED)
FetchContent_MakeAvailable(vmahpp)
find_package(tinyobjloader CONFIG REQUIRED)
find_package(TinyGLTF CONFIG REQUIRED)
find_package(Ktx CONFIG REQUIRED)
find_package(mikktspace CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(reflectcpp CONFIG REQUIRED)
find_package(freetype CONFIG REQUIRED)
find_package(OpenAL CONFIG REQUIRED)
find_package(drmp3 CONFIG REQUIRED)
find_package(drwav CONFIG REQUIRED)

add_subdirectory(shaders)

add_subdirectory(liblc1)

add_executable(lc1_export_animation EXCLUDE_FROM_ALL tools/export-animation.cpp)
target_link_libraries(lc1_export_animation PRIVATE lc1_engine)
# The binary directory must leave the root lc1 executable path available.
add_subdirectory(lc1 app)

# The build tree shares the checkout's entire runtime directory.
if(NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_CURRENT_BINARY_DIR)
    set(runtime_source "${CMAKE_CURRENT_SOURCE_DIR}/runtime")
    set(runtime_link "${CMAKE_CURRENT_BINARY_DIR}/runtime")
    if(IS_SYMLINK "${runtime_link}")
        file(READ_SYMLINK "${runtime_link}" runtime_target)
    elseif(EXISTS "${runtime_link}")
        # Preserve local saves and settings when upgrading a build tree.
        set(runtime_backup "${CMAKE_CURRENT_BINARY_DIR}.runtime-backup")
        if(EXISTS "${runtime_backup}" OR IS_SYMLINK "${runtime_backup}")
            message(FATAL_ERROR
                "Move '${runtime_link}' aside before configuring. "
                "Backup already exists at '${runtime_backup}'.")
        endif()
        file(RENAME "${runtime_link}" "${runtime_backup}")
    endif()
    if(NOT "${runtime_target}" STREQUAL "${runtime_source}")
        file(CREATE_LINK "${runtime_source}" "${runtime_link}" SYMBOLIC)
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

if(NOT DEFINED CMAKE_RUNTIME_OUTPUT_DIRECTORY)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
endif()

# Game executable. Output name stays lc1 so the Makefile works.
add_executable(lc1
    logging.cpp
    main.cpp
    application.cpp
    imgui-layer.cpp
    character-preview-renderer.cpp
    graphics-settings.cpp
)
target_link_libraries(lc1 PRIVATE lc1_game)
add_imgui_backends(TARGET lc1 BACKENDS vulkan glfw DEPS
    vulkan-headers::vulkan-headers glfw)
# Conan ships optional font loaders alongside the backend sources. FreeType
# reads the same CFF/OpenType face used by world text; stb_truetype cannot load
# that face.
find_path(IMGUI_FREETYPE_DIR imgui_freetype.h
    HINTS ${imgui_INCLUDE_DIRS} PATH_SUFFIXES ../res/misc/freetype REQUIRED)
target_sources(lc1 PRIVATE "${IMGUI_FREETYPE_DIR}/imgui_freetype.cpp")
target_include_directories(lc1 PRIVATE "${IMGUI_FREETYPE_DIR}")
target_link_libraries(lc1 PRIVATE Freetype::Freetype)

# A MinGW link pulls the compiler's own runtime in as DLLs -- libstdc++-6.dll,
# libgcc_s_seh-1.dll and libwinpthread-1.dll -- which are present on the machine
# that compiled it and absent everywhere the exe is actually meant to run.
# Nothing else in the link is affected: the Conan dependency graph already uses
# static libraries here, and the Vulkan loader is dlopen'd at runtime rather
# than linked. -static covers all three at once
# (-static-libgcc/-static-libstdc++ alone would leave winpthread).
#
# This lives here rather than in profiles/mingw64's tools.build:exelinkflags
# because CMAKE_EXE_LINKER_FLAGS_INIT is read only on a tree's *first*
# configure: a profile change silently does nothing to an existing build tree,
# and the resulting exe looks fine until it is copied to another machine.
if(MINGW)
    target_link_options(lc1 PRIVATE -static)
endif()

lc1_enable_warnings(lc1)
add_dependencies(lc1 shaders)

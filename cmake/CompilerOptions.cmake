include(CheckCXXCompilerFlag)
include(CheckLinkerFlag)
include(CheckCXXSourceCompiles)
include(CMakePushCheckState)

# Sources and UI string literals use UTF-8 regardless of the Windows code page.
if(MSVC OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
endif()

# clang-cl reports compiler ID Clang but accepts the MSVC command-line dialect.
# Probe the chosen flags rather than assuming every compiler in a family
# supports them.
if(MSVC OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    set(lc1_warning_candidates /W4)
else()
    set(lc1_warning_candidates -Wall -Wextra -Wpedantic)
endif()
set(lc1_warning_options)
foreach(flag IN LISTS lc1_warning_candidates)
    string(MAKE_C_IDENTIFIER "${flag}" flag_id)
    check_cxx_compiler_flag("${flag}" lc1_supports_${flag_id})
    if(lc1_supports_${flag_id})
        list(APPEND lc1_warning_options "${flag}")
    endif()
endforeach()

function(lc1_enable_warnings target)
    target_compile_options(${target} PRIVATE ${lc1_warning_options})
endfunction()

# AddressSanitizer, off by default: it costs real runtime and memory, which is
# the wrong default for an ordinary build. Probed rather than assumed -- the
# MinGW cross compiler here has no sanitizer runtime installed at all, so a
# clear configure-time failure beats an unexplained link error.
#
# check_cxx_source_compiles, not check_cxx_compiler_flag: the warning flags
# above only need the compile line, while -fsanitize=address must reach the link
# line too, and check_cxx_compiler_flag passes its flag to the compile line
# alone. Against clang that check fails on its own missing link flag --
# "undefined reference to __asan_init" -- reporting no sanitizer support for a
# compiler that has it.
option(lc1_enable_asan "Build with AddressSanitizer" OFF)
if(lc1_enable_asan)
    cmake_push_check_state()
    set(CMAKE_REQUIRED_FLAGS -fsanitize=address)
    check_cxx_source_compiles("int main() { return 0; }" lc1_supports_asan)
    cmake_pop_check_state()
    if(NOT lc1_supports_asan)
        message(FATAL_ERROR
            "lc1_enable_asan is ON, but ${CMAKE_CXX_COMPILER} "
            "cannot compile and link with -fsanitize=address")
    endif()
    # Global options rather than a per-target function like lc1_enable_warnings:
    # ASan instruments every object that ends up in the executable, the imgui
    # backends and each test target included, so a target list kept here would
    # rot the next time a target is added. The compile option instruments; the
    # link option is what pulls the runtime in, and without it the instrumented
    # objects fail to link. Frame pointers keep ASan's stack traces readable
    # above -O0, where the compiler drops them.
    add_compile_options(-fsanitize=address -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address)
endif()

# Template-heavy Debug objects (including save.cpp) exceed ordinary COFF's
# section limit on both native MSVC and MinGW. Apply the dialect's big-object
# flag to every project C++ target, including tests, before targets are
# declared.
if(MSVC OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    set(lc1_big_object_option /bigobj)
elseif(MINGW)
    set(lc1_big_object_option -Wa,-mbig-obj)
endif()
if(DEFINED lc1_big_object_option)
    check_cxx_compiler_flag("${lc1_big_object_option}" lc1_supports_big_obj)
    if(NOT lc1_supports_big_obj)
        message(FATAL_ERROR
            "The Windows target requires a compiler supporting "
            "${lc1_big_object_option}")
    endif()
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:${lc1_big_object_option}>)
endif()

# Static MinGW runtimes are required for standalone Windows executables.
# Fail during configuration if the selected linker cannot provide them.
if(MINGW)
    check_linker_flag(CXX "-static" lc1_supports_static_link)
    if(NOT lc1_supports_static_link)
        message(FATAL_ERROR
            "The MinGW target requires a linker supporting -static")
    endif()
endif()

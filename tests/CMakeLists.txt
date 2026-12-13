# Keep the documented standalone test binaries beside the application.
if(NOT DEFINED CMAKE_RUNTIME_OUTPUT_DIRECTORY)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
endif()

function(lc1_add_test_executable target library)
    add_executable(${target} ${ARGN})
    target_link_libraries(${target} PRIVATE ${library})
    lc1_enable_warnings(${target})
endfunction()

find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
add_test(NAME descriptor_heap_shader_interfaces
    COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check_heap_shaders.py"
        --sample-shading "${PROJECT_BINARY_DIR}/shaders/shader.spv"
        "${PROJECT_BINARY_DIR}/shaders/shader.spv"
        "${PROJECT_BINARY_DIR}/shaders/visibility.spv"
        "${PROJECT_BINARY_DIR}/shaders/ddgi-trace.spv"
        "${PROJECT_BINARY_DIR}/shaders/ddgi-blend.spv"
        "${PROJECT_BINARY_DIR}/shaders/ddgi-resolve.spv"
        "${PROJECT_BINARY_DIR}/shaders/temporal-shadows.spv"
        "${PROJECT_BINARY_DIR}/shaders/spatial-shadows.spv"
        "${PROJECT_BINARY_DIR}/shaders/tone-map.spv"
        "${PROJECT_BINARY_DIR}/shaders/text.spv"
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")
add_test(NAME heap_struct_generator
    COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/test_heap_struct_generator.py"
        --slangc "${SLANGC_EXECUTABLE}"
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")

add_executable(lc1_error_tests
    error.cpp
    "${PROJECT_SOURCE_DIR}/liblc1/src/error.cpp"
)
target_include_directories(lc1_error_tests PRIVATE
    "${PROJECT_SOURCE_DIR}/liblc1/include"
)
lc1_enable_warnings(lc1_error_tests)
add_test(NAME error_diagnostics
    COMMAND lc1_error_tests
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")

lc1_add_test_executable(lc1_descriptor_heap_capacity_tests lc1_engine
    descriptor-heap-capacity.cpp
)
add_test(NAME descriptor_heap_capacity
    COMMAND lc1_descriptor_heap_capacity_tests
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")

lc1_add_test_executable(lc1_input_tests lc1_engine input.cpp)
add_test(NAME input_routing
    COMMAND lc1_input_tests
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")

lc1_add_test_executable(lc1_world_map_tests lc1_game world-map.cpp)

lc1_add_test_executable(lc1_continent_tests lc1_game continent.cpp)

lc1_add_test_executable(lc1_character_tests lc1_game character.cpp)

lc1_add_test_executable(lc1_combat_tests lc1_game combat.cpp)
add_test(NAME combat
    COMMAND lc1_combat_tests
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")

lc1_add_test_executable(lc1_dialog_tests lc1_game dialog.cpp)

# Save tests use immutable fixtures, independent of the editable runtime saves.
lc1_add_test_executable(lc1_save_tests lc1_game save.cpp)
add_test(NAME save_data
    COMMAND lc1_save_tests
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME runtime_save_data
    COMMAND lc1_save_tests runtime/saves/01
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")

lc1_add_test_executable(lc1_model_animation_tests lc1_game model-animation.cpp)
add_test(NAME model_animation
    COMMAND lc1_model_animation_tests
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")

lc1_add_test_executable(lc1_scene_tests lc1_engine scene.cpp)
add_test(NAME scene
    COMMAND lc1_scene_tests
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")

lc1_add_test_executable(lc1_model_tests lc1_engine model.cpp)
add_test(NAME model
    COMMAND lc1_model_tests
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")

lc1_add_test_executable(lc1_model_loading_tests lc1_engine model-loading.cpp)
add_test(NAME model_loading
    COMMAND lc1_model_loading_tests
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")

lc1_add_test_executable(lc1_tangent_tests lc1_engine tangent-space.cpp)

lc1_add_test_executable(lc1_game_simulation_tests lc1_game game-simulation.cpp)
add_test(NAME game_simulation
    COMMAND lc1_game_simulation_tests
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/fixtures")

lc1_add_test_executable(lc1_environment_tests lc1_game environment.cpp)
add_test(NAME environment
    COMMAND lc1_environment_tests "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/environment.yaml"
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")

lc1_add_test_executable(lc1_soundscape_tests lc1_game soundscape.cpp)
add_test(NAME soundscape
    COMMAND lc1_soundscape_tests
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")
add_test(NAME audio_playback
    COMMAND lc1_soundscape_tests --backend
    "${PROJECT_BINARY_DIR}/runtime/assets"
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")
set_tests_properties(audio_playback PROPERTIES
    ENVIRONMENT "ALSOFT_DRIVERS=null"
)

lc1_add_test_executable(lc1_game_world_tests lc1_game game-world.cpp)
add_test(NAME game_world
    COMMAND lc1_game_world_tests
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME villager_locomotion
    COMMAND lc1_character_tests --villager-activity
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")
add_test(NAME villager_activity
    COMMAND lc1_game_world_tests "${PROJECT_BINARY_DIR}/runtime"
    "${PROJECT_SOURCE_DIR}/runtime/saves/01"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/fixtures")

lc1_add_test_executable(lc1_player_view_tests lc1_game player-view.cpp)

lc1_add_test_executable(lc1_game_ui_tests lc1_game game-ui.cpp)
add_test(NAME game_ui
    COMMAND lc1_game_ui_tests
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")

add_executable(lc1_graphics_settings_tests
    graphics-settings.cpp
    "${PROJECT_SOURCE_DIR}/lc1/graphics-settings.cpp"
)
target_link_libraries(lc1_graphics_settings_tests PRIVATE
    lc1_engine
    imgui::imgui
)
lc1_enable_warnings(lc1_graphics_settings_tests)
add_test(NAME graphics_settings
    COMMAND lc1_graphics_settings_tests
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")

lc1_add_test_executable(lc1_render_graph_tests lc1_engine render-graph.cpp)

lc1_add_test_executable(lc1_cloud_noise_tests lc1_engine cloud-noise.cpp)

# The font test reads runtime/assets/fonts like the game does, and skips a face
# that is absent from a custom runtime asset tree.
lc1_add_test_executable(lc1_font_tests lc1_engine font.cpp)
add_test(NAME font_layout
    COMMAND lc1_font_tests
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")

if(MINGW)
    foreach(target IN ITEMS
        lc1_error_tests
        lc1_input_tests
        lc1_world_map_tests
        lc1_continent_tests
        lc1_character_tests
        lc1_combat_tests
        lc1_dialog_tests
        lc1_save_tests
        lc1_model_animation_tests
        lc1_scene_tests
        lc1_model_tests
        lc1_model_loading_tests
        lc1_tangent_tests
        lc1_game_simulation_tests
        lc1_environment_tests
        lc1_soundscape_tests
        lc1_game_world_tests
        lc1_player_view_tests
        lc1_game_ui_tests
        lc1_render_graph_tests
        lc1_cloud_noise_tests
        lc1_font_tests
    )
        target_link_options(${target} PRIVATE -static)
    endforeach()
endif()

if(NOT CMAKE_CROSSCOMPILING)
    # GPU integration targets need a display/GPU and the Conan run env.
    lc1_add_test_executable(lc1_descriptor_heap_tests lc1_engine
        EXCLUDE_FROM_ALL descriptor-heap.cpp
    )
    add_dependencies(lc1_descriptor_heap_tests descriptor_heap_test_shader)

    lc1_add_test_executable(lc1_descriptor_heap_bulk_tests lc1_engine
        EXCLUDE_FROM_ALL descriptor-heap-bulk.cpp
    )
    add_dependencies(lc1_descriptor_heap_bulk_tests
        descriptor_heap_bulk_test_shader
    )

    lc1_add_test_executable(lc1_temporal_shadow_tests lc1_engine
        EXCLUDE_FROM_ALL temporal-shadows.cpp
    )
    add_dependencies(lc1_temporal_shadow_tests shaders)

    lc1_add_test_executable(lc1_shadow_path_tests lc1_engine
        EXCLUDE_FROM_ALL shadow-paths.cpp
    )
    add_dependencies(lc1_shadow_path_tests shaders)

    add_executable(lc1_pbr_tests EXCLUDE_FROM_ALL
        pbr.cpp
        "${PROJECT_SOURCE_DIR}/lc1/imgui-layer.cpp"
        "${PROJECT_SOURCE_DIR}/lc1/character-preview-renderer.cpp"
    )
    target_link_libraries(lc1_pbr_tests PRIVATE
        lc1_game
        imgui_backend
        Freetype::Freetype
    )
    target_sources(lc1_pbr_tests PRIVATE
        "${IMGUI_FREETYPE_DIR}/imgui_freetype.cpp"
    )
    target_include_directories(lc1_pbr_tests PRIVATE "${IMGUI_FREETYPE_DIR}")
    lc1_enable_warnings(lc1_pbr_tests)
    add_dependencies(lc1_pbr_tests shaders)

    lc1_add_test_executable(lc1_cloud_tests lc1_engine
        EXCLUDE_FROM_ALL clouds.cpp
    )
    add_dependencies(lc1_cloud_tests shaders)

    add_test(NAME world_map
        COMMAND lc1_world_map_tests
        WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_test(NAME continent
        COMMAND lc1_continent_tests
        WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_test(NAME character
        COMMAND lc1_character_tests
        WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_test(NAME dialog
        COMMAND lc1_dialog_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/dialogs/catalog.yaml"
        WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_test(NAME runtime_dialog_data
        COMMAND lc1_dialog_tests
        "${PROJECT_BINARY_DIR}/runtime/dialogs/catalog.yaml" --validate
        WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_test(NAME tangent_space
        COMMAND lc1_tangent_tests
        WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_test(NAME player_view
        COMMAND lc1_player_view_tests
        WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_test(NAME render_graph
        COMMAND lc1_render_graph_tests
        WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_test(NAME cloud_noise
        COMMAND lc1_cloud_noise_tests
        WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")
endif()

lc1_add_test_executable(lc1_logging_tests lc1_engine
    logging.cpp "${PROJECT_SOURCE_DIR}/lc1/logging.cpp")
add_test(NAME logging COMMAND lc1_logging_tests
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")

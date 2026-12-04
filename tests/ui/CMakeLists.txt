find_package(Qt6 REQUIRED COMPONENTS Test)

add_executable(bl_ui_tests
    test_project_controller.cpp
    test_main_window.cpp
    test_autosave_manager.cpp
    test_action_registry.cpp
    test_shortcuts_dialog.cpp
    test_timeline_edit_controller.cpp
    test_clip_edit_controller.cpp
    test_timeline_panel.cpp
    test_timeline_tabs.cpp
    test_speed_drag.cpp
    test_template_picker.cpp
    test_transport_controller.cpp
    test_preview_panel.cpp
    test_gl_compositor_backend.cpp
    test_scopes_panel.cpp
    test_media_bin_panel.cpp
    test_source_monitor_panel.cpp
    test_inspector_panel.cpp
    test_mixer_controller.cpp
    test_mixer_panel.cpp
    test_mixer_meters.cpp
    test_export_settings.cpp
    test_export_runner.cpp
    test_mixdown.cpp
    test_export_ui.cpp
    test_export_batch.cpp
    test_title_editor.cpp
    test_quality_metrics_dialog.cpp
)

target_link_libraries(bl_ui_tests PRIVATE bl::ui bl::core bl_timeline bl::render GTest::gtest GTest::gtest_main Qt6::Widgets Qt6::Test)

# test_export_runner.cpp drives a UDP socket end to end; Winsock lives in ws2_32.
if(WIN32)
    target_link_libraries(bl_ui_tests PRIVATE ws2_32)
endif()

target_compile_features(bl_ui_tests PRIVATE cxx_std_17)

target_include_directories(bl_ui_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src/ui)

target_compile_definitions(bl_ui_tests PRIVATE
    BL_TEST_PLUGIN_DIR="$<TARGET_FILE_DIR:bl_ui_tests>"
    BL_TEST_MEDIA_DIR="$<TARGET_FILE_DIR:bl_ui_tests>/media"
)

bl_enable_warnings(bl_ui_tests)

if(BL_BUILD_LADSPA)
    # Same LADSPA fixture as the unit tests, staged next to the UI test binary
    # so the export mixdown test can apply a real audio insert.
    add_library(ladspa_ui_test_gain MODULE ../fixtures/ladspa/ladspa_test_gain.c)
    target_include_directories(ladspa_ui_test_gain PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/ladspa
    )
    set_target_properties(ladspa_ui_test_gain PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY $<TARGET_FILE_DIR:bl_ui_tests>/ladspa
        RUNTIME_OUTPUT_DIRECTORY $<TARGET_FILE_DIR:bl_ui_tests>/ladspa
        OUTPUT_NAME ladspa_test_gain
        PREFIX ""
    )
    target_compile_definitions(bl_ui_tests PRIVATE
        BL_TEST_LADSPA_DIR="$<TARGET_FILE_DIR:bl_ui_tests>/ladspa"
    )
    add_dependencies(bl_ui_tests ladspa_ui_test_gain)
endif()

# Fixtures must exist before the POST_BUILD copy below stages them next to
# the test binary; force the generation order regardless of build scheduling.
add_dependencies(bl_ui_tests bl_media_fixtures)

include(GoogleTest)
gtest_discover_tests(bl_ui_tests DISCOVERY_TIMEOUT 120)

add_custom_command(TARGET bl_ui_tests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_BINARY_DIR}/../media
            $<TARGET_FILE_DIR:bl_ui_tests>/media
    COMMENT "Copying media fixtures next to test binary"
    VERBATIM
)

if(BL_BUILD_PLUGINS)
    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/plugins-copied.stamp
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                ${CMAKE_BINARY_DIR}/plugins
                $<TARGET_FILE_DIR:bl_ui_tests>/plugins
        COMMAND ${CMAKE_COMMAND} -E touch
                ${CMAKE_CURRENT_BINARY_DIR}/plugins-copied.stamp
        DEPENDS h264 vp9 av1 theora mpeg4 aac flac vorbis opus
        COMMENT "Copying codec plugins next to UI test binary"
        VERBATIM
    )
    add_custom_target(bl_ui_tests_plugins ALL
        DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/plugins-copied.stamp
    )
    add_dependencies(bl_ui_tests bl_ui_tests_plugins)
endif()

if(COMMAND bl_stage_ffmpeg_runtime)
    bl_stage_ffmpeg_runtime(bl_ui_tests)
endif()
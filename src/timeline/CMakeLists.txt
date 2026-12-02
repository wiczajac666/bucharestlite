add_library(bl_timeline STATIC
    clip.cpp
    keyframes.cpp
    track.cpp
    sequence.cpp
    timeline.cpp
    subtitle_import.cpp
    subtitle_generator.cpp
    title.cpp
    title_template.cpp
    svg_title.cpp
    project_template.cpp
    nested_sequence.cpp
    multi_cam.cpp
)

target_include_directories(bl_timeline PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/../../include
)

target_link_libraries(bl_timeline PUBLIC bl_core nlohmann_json::nlohmann_json)

bl_enable_warnings(bl_timeline)

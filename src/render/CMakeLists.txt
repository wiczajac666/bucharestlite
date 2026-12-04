add_library(bl_render STATIC
    effect.cpp
    color_grade_graph.cpp
    color_management.cpp
    cube_lut.cpp
    frame_cache.cpp
    compositor.cpp
    compositor_backend.cpp
    mask_raster.cpp
    motion_tracker.cpp
    scopes.cpp
    media_decode_source.cpp
    preview_engine.cpp
    thumbnail.cpp
    quality_metrics.cpp
    stabilization.cpp
    media_bin_thumbnail_engine.cpp
    timeline_clip_thumbnail_engine.cpp
)

if(BL_BUILD_FREE0R)
    target_sources(bl_render PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../plugins/frei0r/frei0r_adapter.cpp
    )
    target_compile_definitions(bl_render PUBLIC BL_BUILD_FREE0R=1)
    set(FREI0R_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/frei0r)
    if(EXISTS ${FREI0R_INCLUDE_DIR}/frei0r.h)
        target_include_directories(bl_render PRIVATE ${FREI0R_INCLUDE_DIR})
    endif()
    target_link_libraries(bl_render PUBLIC dl)
endif()

if(BL_BUILD_OPENFX)
    target_sources(bl_render PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../plugins/openfx/openfx_adapter.cpp
    )
    target_compile_definitions(bl_render PUBLIC BL_BUILD_OPENFX=1)
    set(OPENFX_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/openfx)
    if(EXISTS ${OPENFX_INCLUDE_DIR}/ofxCore.h)
        target_include_directories(bl_render PRIVATE ${OPENFX_INCLUDE_DIR})
    endif()
    target_link_libraries(bl_render PUBLIC dl)
endif()

add_library(bl::render ALIAS bl_render)

target_include_directories(bl_render PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/../../include
)
target_include_directories(bl_render PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_features(bl_render PUBLIC cxx_std_17)

target_link_libraries(bl_render PUBLIC bl_core bl_timeline nlohmann_json::nlohmann_json)

bl_enable_warnings(bl_render)

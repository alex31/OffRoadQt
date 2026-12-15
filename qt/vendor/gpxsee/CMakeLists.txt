# SPDX-License-Identifier: GPL-3.0-only
add_library(offroad-garmin-img STATIC
    common/coordinates.cpp
    common/range.cpp
    common/rectc.cpp
    common/textcodec.cpp
    map/IMG/bitstream.cpp
    map/IMG/deltastream.cpp
    map/IMG/demfile.cpp
    map/IMG/demtree.cpp
    map/IMG/huffmanbuffer.cpp
    map/IMG/huffmanstream.cpp
    map/IMG/huffmantable.cpp
    map/IMG/huffmantext.cpp
    map/IMG/imgdata.cpp
    map/IMG/jls.cpp
    map/IMG/lblfile.cpp
    map/IMG/mapdata_img.cpp
    map/IMG/netfile.cpp
    map/IMG/nodfile.cpp
    map/IMG/rgnfile.cpp
    map/IMG/style_img.cpp
    map/IMG/subfile_img.cpp
    map/IMG/trefile.cpp
    map/IMG/vectortile_img.cpp
)
set_target_properties(offroad-garmin-img PROPERTIES AUTOMOC OFF)
target_include_directories(offroad-garmin-img SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(offroad-garmin-img PUBLIC Qt6::Gui)

cmake_minimum_required(VERSION 3.20)
project(zonepeek VERSION 0.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# zonepeek: passthrough zones you draw in VR (rectangles, circles) in the PC stream, on the Steam Frame; a zone can
# stay open or open only while a hand is in it.
#  - engine/ (peekengine, a git submodule): the hand tracker, the Vulkan layer that cuts the holes in vrcompositor
#    (lib/libzonepeek_holes_layer.so), the shader variants, the panel drawing, zonepeek-capture.
#  - zonepeek-holes: the app: menu entry, dashboard panel, bar icon, the zone editor (controllers), saved zones.
# ---------------------------------------------------------------------------
set(PEEK_APP zonepeek)
add_subdirectory(engine)

add_executable(zonepeek-holes src/app/zones_main.cpp)
target_include_directories(zonepeek-holes PRIVATE src)
target_link_libraries(zonepeek-holes PRIVATE peek_engine peek_room)
# libopenvr_api.so is found in ../lib; libstdc++ is static so the binary does not depend on the toolchain's.
set_target_properties(zonepeek-holes PROPERTIES INSTALL_RPATH "$ORIGIN/../lib" BUILD_RPATH "$ORIGIN")
target_link_options(zonepeek-holes PRIVATE -static-libstdc++ -static-libgcc)
install(TARGETS zonepeek-holes RUNTIME DESTINATION bin)

install(FILES assets/zonepeek.png DESTINATION share/zonepeek)
install(FILES assets/input/actions.json assets/input/bindings_frame_controller.json DESTINATION share/zonepeek/input)
install(FILES NOTICE LICENSE DESTINATION share/doc/zonepeek)
install(FILES engine/NOTICE DESTINATION share/doc/zonepeek RENAME NOTICE.engine)

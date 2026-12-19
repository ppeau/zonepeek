cmake_minimum_required(VERSION 3.20)
project(zonepeek VERSION 0.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# zonepeek: passthrough zones you draw in VR (rectangles, circles) in the PC stream, on the Steam Frame; a zone can
# stay open or open only while a hand is in it.
#  - engine/ (peekengine, a git submodule): the hand tracker, the Vulkan layer that cuts the holes in vrcompositor
#    (lib/libzonepeek_holes_layer.so), the shader variants, the panel drawing, zonepeek-capture.
#  - zonepeek-holes: the app (to come: zone editing with the controllers, saved zones, hand-triggered zones).
# ---------------------------------------------------------------------------
set(PEEK_APP zonepeek)
add_subdirectory(engine)

install(FILES NOTICE LICENSE DESTINATION share/doc/zonepeek)
install(FILES engine/NOTICE DESTINATION share/doc/zonepeek RENAME NOTICE.engine)

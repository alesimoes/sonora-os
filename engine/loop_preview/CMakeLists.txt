# The loop preview (ADR-0260, ADR-0275): the voice the audio thread plays,
# the worker's decode and stretch, and the two commands. Compiled into
# sonora_control as engine/elastic is, whose StretcherFactory it uses, so
# engine/control's own CMakeLists.txt is left as it is. Only PreviewVoice's
# process() runs on the audio thread.
set(_loop_preview ${CMAKE_CURRENT_SOURCE_DIR})
target_sources(sonora_control PRIVATE
  ${_loop_preview}/src/preview_voice.cpp
  ${_loop_preview}/src/preview_render.cpp
  ${_loop_preview}/src/loop_preview_service.cpp)
target_include_directories(sonora_control PUBLIC ${_loop_preview}/include)

add_executable(test_preview_voice tests/test_preview_voice.cpp)
target_link_libraries(test_preview_voice PRIVATE sonora_control)
add_test(NAME preview_voice COMMAND test_preview_voice)

add_executable(test_loop_preview tests/test_loop_preview.cpp)
target_link_libraries(test_loop_preview PRIVATE sonora_control)
add_test(NAME loop_preview COMMAND test_loop_preview)

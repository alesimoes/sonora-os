# The synthesised factory kit, apart from sonora_drumkit so that only those who
# offer it (the window, the kit menu) link the generator. Neutral.
add_library(sonora_drumkit_factory STATIC factory_kit.cpp kick.cpp snare.cpp)
target_link_libraries(sonora_drumkit_factory PUBLIC sonora_drumkit PRIVATE sonora_dsp)
set_property(TARGET sonora_drumkit_factory PROPERTY POSITION_INDEPENDENT_CODE ON)

add_executable(test_dsp_drumkit_factory ../tests/test_drumkit_factory.cpp)
target_link_libraries(test_dsp_drumkit_factory PRIVATE sonora_drumkit_factory sonora_dsp)
add_test(NAME dsp_drumkit_factory COMMAND test_dsp_drumkit_factory)

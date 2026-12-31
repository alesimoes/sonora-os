# FakeEngine (ADR-0007 §7): the provider's fake, for interface tests. Links
# common/model so that the model path applies operations with the real
# apply(); a fake with its own would be a second implementation to drift.
add_library(sonora_api_fake STATIC src/fake_engine.cpp src/fake_engine_editors.cpp
            src/fake_engine_devices.cpp src/fake_engine_loop_preview.cpp
            src/fake_engine_rate.cpp src/fake_engine_missing.cpp
            src/fake_engine_autosave.cpp src/fake_engine_mix_assist.cpp
            src/fake_engine_about.cpp src/fake_engine_files.cpp
            src/fake_engine_loudness.cpp src/fake_engine_balance.cpp
            src/fake_engine_unused_media.cpp
            src/fake_scope_writer.cpp
            src/fake_trim_plugin.cpp
            src/fake_agent_session.cpp
            src/fake_guitar_rebuild.cpp src/fake_guitar_layer.cpp
            src/fake_band_plugin.cpp src/fake_meter_channel_plugin.cpp)
target_include_directories(sonora_api_fake PUBLIC include)
target_link_libraries(sonora_api_fake PUBLIC sonora_api PRIVATE sonora_model)

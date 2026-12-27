# Presets of the AI tone/mix family (ADR-0330): the `sonora.preset/1`
# codec, its validator, the two-tier library over an injected file seam,
# and the disk implementation of that seam. Neutral (ADR-0008 §1): standard
# C++17, common/json, common/base, and common/platform for the syncs.
add_library(sonora_presets STATIC
    src/preset_enums.cpp src/preset_read.cpp src/preset_write.cpp
    src/preset_validate.cpp src/preset_library.cpp src/factory_guitar.cpp
    # One plug-in's parameter presets, factory and user (ADR-0393).
    src/param_preset.cpp src/param_preset_library.cpp)
target_include_directories(sonora_presets PUBLIC include)
target_link_libraries(sonora_presets PUBLIC sonora_json PRIVATE sonora_sha256)

add_library(sonora_presets_disk STATIC src/disk_preset_files.cpp)
target_link_libraries(sonora_presets_disk PUBLIC sonora_presets PRIVATE sonora_platform)

add_executable(presets_contract_test tests/test_presets_codec.cpp tests/presets_fixture.cpp)
target_link_libraries(presets_contract_test PRIVATE sonora_presets)
add_test(NAME presets_contract COMMAND presets_contract_test)

add_executable(presets_validate_test tests/test_presets_validate.cpp tests/presets_fixture.cpp)
target_link_libraries(presets_validate_test PRIVATE sonora_presets)
add_test(NAME presets_validate COMMAND presets_validate_test)

add_executable(presets_library_test tests/test_presets_library.cpp tests/presets_fixture.cpp)
target_link_libraries(presets_library_test PRIVATE sonora_presets)
add_test(NAME presets_library COMMAND presets_library_test)

add_executable(presets_disk_test tests/test_presets_disk.cpp)
target_link_libraries(presets_disk_test PRIVATE sonora_presets_disk)
add_test(NAME presets_disk COMMAND presets_disk_test)

add_executable(presets_factory_test tests/test_presets_factory.cpp tests/presets_fixture.cpp)
target_link_libraries(presets_factory_test PRIVATE sonora_presets)
add_test(NAME presets_factory COMMAND presets_factory_test)

add_executable(presets_param_test tests/test_param_presets.cpp)
target_link_libraries(presets_param_test PRIVATE sonora_presets)
add_test(NAME presets_param COMMAND presets_param_test)

# Writes share/sonora/presets/<family>/*.preset.json (install step, ADR-0330 §4).
add_executable(sonora_make_factory_presets app/make_factory_presets.cpp)
target_link_libraries(sonora_make_factory_presets PRIVATE sonora_presets)

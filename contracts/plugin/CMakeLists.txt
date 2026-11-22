# ACCEPTED, layout version 1 (ADR-0012 §5): the shared-memory layout between
# the engine and a plugin host process, and the session's read-only clock
# region. Owned jointly by plugin-engineer and rt-engineer (ADR-0007 §4.3).
# Header-only and platform-neutral (ADR-0008): layout, offsets, the
# parameter ring and the last-value table, no OS calls. The wake lives in
# common/platform (wake.h).
add_library(sonora_plugin_protocol INTERFACE)
target_include_directories(sonora_plugin_protocol INTERFACE include)
target_link_libraries(sonora_plugin_protocol INTERFACE sonora_base)

# The layout asserts are compile-time: this test failing to build is the
# contract test failing.
find_package(Threads REQUIRED)
add_executable(test_plugin_protocol tests/test_protocol.cpp)
target_link_libraries(test_plugin_protocol PRIVATE sonora_plugin_protocol Threads::Threads)
add_test(NAME plugin_protocol COMMAND test_plugin_protocol)

# HostControl, wire version 1 (ADR-0012 §4): the engine <-> host socket's
# messages, frames, the OS-free Link, the state blob and its file name. No
# OS calls (ADR-0008): the socket pair is common/platform's ControlChannel.
add_library(sonora_plugin_host_control STATIC src/host_control.cpp src/render_mode.cpp src/set_file.cpp
            include/sonora/plugin/host_control.h include/sonora/plugin/render_mode.h
            include/sonora/plugin/set_file.h)
target_link_libraries(sonora_plugin_host_control PUBLIC sonora_plugin_protocol sonora_sha256)

add_executable(test_plugin_host_control tests/test_host_control.cpp)
target_link_libraries(test_plugin_host_control PRIVATE sonora_plugin_host_control)
add_test(NAME plugin_host_control_unit COMMAND test_plugin_host_control)

# Render mode, wire 6 (ADR-0305): SetRenderMode, its ordering, an old-wire
# host's refusal, and a fake host that honours it (fake_render_host.h).
add_executable(test_plugin_render_mode tests/test_render_mode.cpp)
target_link_libraries(test_plugin_render_mode PRIVATE sonora_plugin_host_control)
add_test(NAME plugin_render_mode COMMAND test_plugin_render_mode)

# File slots, wire 7 (ADR-0345): SetFile and FileSet, their refusals, an
# old-wire host's refusal, and a fake host that loads (fake_file_host.h).
add_executable(test_plugin_set_file tests/test_set_file.cpp)
target_link_libraries(test_plugin_set_file PRIVATE sonora_plugin_host_control)
add_test(NAME plugin_set_file COMMAND test_plugin_set_file)

# The probe record, record version 3 (ADR-0012, amendment of 2026-10-19,
# item 2; ADR-0017 Y2; ADR-0029 presets): what `sonora-plugin-host --probe` prints and the engine's plugin
# catalog caches, with its one codec. Standard library only, like the rest
# of contracts/ (ADR-0007): no common/json here.
add_library(sonora_plugin_probe_record STATIC src/probe_record.cpp
            include/sonora/plugin/probe_record.h)
target_include_directories(sonora_plugin_probe_record PUBLIC include)
target_link_libraries(sonora_plugin_probe_record PUBLIC sonora_base)

add_executable(test_plugin_probe_record tests/test_probe_record.cpp)
target_link_libraries(test_plugin_probe_record PRIVATE sonora_plugin_probe_record)
add_test(NAME plugin_probe_record COMMAND test_plugin_probe_record)

# The telemetry region (ADR-0057; layout version 2, ADR-0272): a third, read-only
# region of per-insert meters and a response curve, written by a plugin's
# audio thread through a seqlock. Header-only like protocol.h.
add_executable(test_plugin_telemetry tests/test_telemetry.cpp)
target_link_libraries(test_plugin_telemetry PRIVATE sonora_plugin_protocol Threads::Threads)
add_test(NAME plugin_telemetry COMMAND test_plugin_telemetry)

# Version 2 (ADR-0272): the spectrum rings, the wanted flag, the curves'
# own seqlock and a version 1 reader's refusal; one writer and one reader
# thread, for TSan on main.
add_executable(test_plugin_telemetry_spectrum tests/test_telemetry_spectrum.cpp)
target_link_libraries(test_plugin_telemetry_spectrum PRIVATE sonora_plugin_protocol Threads::Threads)
add_test(NAME plugin_telemetry_spectrum COMMAND test_plugin_telemetry_spectrum)

# sonora-agent-tools: the ssp/1 tool server over MCP stdio
# (ai.agent_protocol slices T1/T1-B, ADR-0337/0338/0341). Split by domain:
# mcp/ framing and dispatch, ssp/ schemas, registry and providers, policy/
# the server half of the contract's safety checks, bridge/ the engine seam
# and its control-socket client. No network: the only socket is the
# engine's local one, through common/platform.
add_library(sonora_agent_tools_core STATIC
    mcp/json_line.cpp mcp/line_reader.cpp mcp/server.cpp mcp/jsonl.cpp
    ssp/schema.cpp ssp/registry.cpp ssp/schema_catalog.cpp ssp/session_provider.cpp
    ssp/read_common.cpp ssp/read_strips.cpp ssp/read_views_session.cpp ssp/read_views_mix.cpp
    ssp/read_views_time.cpp ssp/read_provider.cpp ssp/latency_provider.cpp
    ssp/write_transport.cpp ssp/command_target.cpp ssp/write_mix_ops.cpp ssp/write_mix_inserts.cpp
    ssp/write_mix_insert_add.cpp ssp/write_media.cpp ssp/ui_provider.cpp
    ssp/track_plan.cpp ssp/structure_plan.cpp ssp/write_track_provider.cpp
    ssp/write_auto.cpp ssp/refx_provider.cpp ssp/refx_style.cpp
    policy/session_policy.cpp
    bridge/agent_session.cpp
    config/mcp_config.cpp)
target_include_directories(sonora_agent_tools_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(sonora_agent_tools_core PUBLIC sonora_json sonora_api sonora_model)

# The edit write tools (T3b): they build model operations, so they link the model.
add_library(sonora_agent_tools_edit STATIC ssp/write_edit.cpp ssp/write_edit_ops.cpp
            ssp/write_edit_staged.cpp)
target_link_libraries(sonora_agent_tools_edit PUBLIC sonora_agent_tools_core sonora_model)

add_library(sonora_agent_tools_socket STATIC bridge/socket_engine_link.cpp)
target_link_libraries(sonora_agent_tools_socket PUBLIC sonora_agent_tools_core PRIVATE sonora_platform)

# Slice T3f: session, file, import and bounce tools. Their edits are op_codec
# bytes, so this library, unlike the core, needs the model.
add_library(sonora_agent_tools_write STATIC ssp/write_session.cpp ssp/render_provider.cpp)
target_link_libraries(sonora_agent_tools_write PUBLIC sonora_agent_tools_core sonora_model)

# The reference analyser as a child process (ADR-0339, ADR-0349).
add_library(sonora_agent_tools_refx STATIC ssp/refx_process.cpp)
target_link_libraries(sonora_agent_tools_refx PUBLIC sonora_agent_tools_core PRIVATE sonora_platform)

# Every provider the server registers (ADR-0380 slice T1): the executable
# and the conformance test build this one list.
add_library(sonora_agent_tools_server STATIC server_tools.cpp)
target_link_libraries(sonora_agent_tools_server PUBLIC sonora_agent_tools_core
                      sonora_agent_tools_edit sonora_agent_tools_write sonora_agent_tools_refx)

add_executable(sonora-agent-tools main.cpp)
target_link_libraries(sonora-agent-tools PRIVATE sonora_agent_tools_server sonora_agent_tools_socket)

set(_ssp_dir ${CMAKE_SOURCE_DIR}/docs/protocol/ssp/v1)

foreach(_t mcp_server policy schema mcp_config read_tools write_mix refx)
    add_executable(agent_${_t}_test tests/test_${_t}.cpp)
    target_link_libraries(agent_${_t}_test PRIVATE sonora_agent_tools_core)
    target_compile_definitions(agent_${_t}_test PRIVATE SSP_SCHEMA_DIR="${_ssp_dir}")
    add_test(NAME agent_${_t} COMMAND agent_${_t}_test)
endforeach()
# The analyser as a child: a stand-in script plays sonora-analyze.
add_executable(agent_refx_process_test tests/test_refx_process.cpp)
target_link_libraries(agent_refx_process_test PRIVATE sonora_agent_tools_refx sonora_platform)
target_compile_definitions(agent_refx_process_test PRIVATE
                           FAKE_ANALYZE="${CMAKE_CURRENT_SOURCE_DIR}/tests/fake-sonora-analyze.sh")
add_test(NAME agent_refx_process COMMAND agent_refx_process_test)
# The refx test also reads the report schema (the privacy rule, plan 3.3).
target_compile_definitions(agent_refx_test PRIVATE
                           REFX_SCHEMA="${CMAKE_SOURCE_DIR}/docs/schemas/refx-1.schema.json")

# The contract's FakeAgentSession behind the server, in both framings.
add_executable(agent_conformance_test tests/test_conformance.cpp)
target_link_libraries(agent_conformance_test PRIVATE sonora_agent_tools_server sonora_api_fake
                      sonora_model)
target_compile_definitions(agent_conformance_test PRIVATE SSP_SCHEMA_DIR="${_ssp_dir}")
add_test(NAME agent_conformance COMMAND agent_conformance_test)

# Slice T3a: the transport and record tools, the recording hold and the
# capability gate, against the same fake.
add_executable(agent_write_transport_test tests/test_write_transport.cpp)
target_link_libraries(agent_write_transport_test PRIVATE sonora_agent_tools_core sonora_api_fake
                      sonora_model)
target_compile_definitions(agent_write_transport_test PRIVATE SSP_SCHEMA_DIR="${_ssp_dir}")
add_test(NAME agent_write_transport COMMAND agent_write_transport_test)
# The edit write tools against the contract's FakeAgentSession.
add_executable(agent_write_edit_test tests/test_write_edit.cpp)
target_link_libraries(agent_write_edit_test PRIVATE sonora_agent_tools_edit sonora_api_fake)
target_compile_definitions(agent_write_edit_test PRIVATE SSP_SCHEMA_DIR="${_ssp_dir}")
add_test(NAME agent_write_edit COMMAND agent_write_edit_test)
# Slice T3d: tracks, groups, VCA masters and folders as ops through agent.apply.
add_executable(agent_write_track_test tests/test_write_track.cpp)
target_link_libraries(agent_write_track_test PRIVATE sonora_agent_tools_core sonora_api_fake
                      sonora_model)
target_compile_definitions(agent_write_track_test PRIVATE SSP_SCHEMA_DIR="${_ssp_dir}")
add_test(NAME agent_write_track COMMAND agent_write_track_test)
# The mixer, insert, send, bus and routing tools, and the track target of
# per-track commands (ADR-0348), against the same fake.
add_executable(agent_write_mix_tools_test tests/test_write_mix_tools.cpp)
target_link_libraries(agent_write_mix_tools_test PRIVATE sonora_agent_tools_core sonora_api_fake
                      sonora_model)
target_compile_definitions(agent_write_mix_tools_test PRIVATE SSP_SCHEMA_DIR="${_ssp_dir}")
add_test(NAME agent_write_mix_tools COMMAND agent_write_mix_tools_test)
# The automation and marker write tools against the contract's fake.
add_executable(agent_write_auto_test tests/test_write_auto.cpp)
target_link_libraries(agent_write_auto_test PRIVATE sonora_agent_tools_core sonora_api_fake
                      sonora_model)
target_compile_definitions(agent_write_auto_test PRIVATE SSP_SCHEMA_DIR="${_ssp_dir}")
add_test(NAME agent_write_auto COMMAND agent_write_auto_test)
add_executable(agent_write_session_test tests/test_write_session.cpp)
target_link_libraries(agent_write_session_test PRIVATE sonora_agent_tools_write sonora_api_fake)
target_compile_definitions(agent_write_session_test PRIVATE SSP_SCHEMA_DIR="${_ssp_dir}")
add_test(NAME agent_write_session COMMAND agent_write_session_test)

# render.subset and render.solo (plan finisher.role_rack G1): the argument
# each sends, the render id it answers, the contract's command it runs.
add_executable(agent_render_tools_test tests/test_render_tools.cpp)
target_link_libraries(agent_render_tools_test PRIVATE sonora_agent_tools_write sonora_api_fake)
target_compile_definitions(agent_render_tools_test PRIVATE SSP_SCHEMA_DIR="${_ssp_dir}")
add_test(NAME agent_render_tools COMMAND agent_render_tools_test)

# latency.report (plan engine.bounce_realtime_lead B2): the tool maps to the
# engine's command and answers the parsed report.
add_executable(agent_latency_tools_test tests/test_latency_tools.cpp)
target_link_libraries(agent_latency_tools_test PRIVATE sonora_agent_tools_core sonora_api_fake
                      sonora_model)
target_compile_definitions(agent_latency_tools_test PRIVATE SSP_SCHEMA_DIR="${_ssp_dir}")
add_test(NAME agent_latency_tools COMMAND agent_latency_tools_test)

# The control-socket client against a listener in the test: hello, version
# gate, request and reply by sequence.
add_executable(agent_socket_link_test tests/test_socket_link.cpp)
target_link_libraries(agent_socket_link_test PRIVATE sonora_agent_tools_socket sonora_platform)
add_test(NAME agent_socket_link COMMAND agent_socket_link_test)

# The binary itself: MCP handshake on stdin, clean exit on EOF.
add_test(NAME agent_tools_stdio
         COMMAND sh -c "printf '%s\\n' '{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{}}' | \"$<TARGET_FILE:sonora-agent-tools>\" --schemas \"${_ssp_dir}\" --endpoint \"${CMAKE_CURRENT_BINARY_DIR}/no-engine.sock\" | grep -q '\"version\":\"ssp/1\"'")

# The desktop package (ADR-0290). bin/ also holds sonora-analyze, which the
# server looks for beside itself; the schemas have no built-in default, so
# the path here is the one the connect guide passes to --schemas.
install(TARGETS sonora-agent-tools RUNTIME DESTINATION bin)
install(DIRECTORY ${_ssp_dir}/ DESTINATION share/sonora/ssp/v1
        FILES_MATCHING PATTERN "*.schema.json" PATTERN "coverage.json"
        PATTERN "examples" EXCLUDE
        PATTERN "proposed" EXCLUDE)
install(FILES ${CMAKE_SOURCE_DIR}/docs/user/connect-claude-code.md
        DESTINATION share/doc/sonora)
add_test(NAME agent_install_layout
         COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/test-install-layout.sh
                 ${CMAKE_COMMAND} ${CMAKE_CURRENT_BINARY_DIR}
                 $<TARGET_FILE:sonora-agent-tools>)

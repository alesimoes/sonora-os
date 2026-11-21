# sonora-agent-tools: the ssp/1 tool server over MCP stdio
# (ai.agent_protocol slice T1, ADR-0337/0338). Standard C++ and common/json
# only: no network, no engine link yet (the control-socket bridge binds to
# contract C1). Split by domain: mcp/ framing and dispatch, ssp/ registry and
# schema, policy/ the server half of the safety limits, bridge/ the engine
# seam.
add_library(sonora_agent_tools_core STATIC
    mcp/json_line.cpp mcp/line_reader.cpp mcp/server.cpp mcp/jsonl.cpp
    ssp/schema.cpp ssp/registry.cpp
    policy/ranges.cpp policy/session_policy.cpp)
target_include_directories(sonora_agent_tools_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(sonora_agent_tools_core PUBLIC sonora_json)

add_executable(sonora-agent-tools main.cpp)
target_link_libraries(sonora-agent-tools PRIVATE sonora_agent_tools_core)

foreach(_t mcp_server policy schema)
    add_executable(agent_${_t}_test tests/test_${_t}.cpp)
    target_link_libraries(agent_${_t}_test PRIVATE sonora_agent_tools_core)
    add_test(NAME agent_${_t} COMMAND agent_${_t}_test)
endforeach()

# The binary itself: MCP handshake on stdin, clean exit on EOF.
add_test(NAME agent_tools_stdio
         COMMAND sh -c "printf '%s\\n' '{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{}}' | \"$<TARGET_FILE:sonora-agent-tools>\" | grep -q '\"version\":\"ssp/1\"'")

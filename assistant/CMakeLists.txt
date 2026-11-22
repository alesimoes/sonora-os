# The opt-in Claude layer (ADR-0155). The contract is header-only: the
# feature bundle, the request builder's and reply parser's declarations,
# the KeyStore and HttpTransport seams and their fakes. The pure core
# (assistant/src/core) is a library of its own beside it. Sonora has no
# network code (ADR-0332): Claude runs through the local CLI only.
add_library(sonora_assistant_contract INTERFACE)
target_include_directories(sonora_assistant_contract INTERFACE include)
# reply_parser.h produces a model::Plan (ADR-0038).
target_link_libraries(sonora_assistant_contract INTERFACE sonora_model)

add_library(sonora_assistant_core STATIC
    src/core/request_builder.cpp src/core/reply_parser.cpp src/core/assistant_core.cpp
    src/core/feature_bundle_json.cpp)
target_include_directories(sonora_assistant_core PUBLIC src/core)
target_link_libraries(sonora_assistant_core PUBLIC sonora_assistant_contract
                      PRIVATE sonora_json)

add_executable(assistant_core_test tests/test_core_assistant.cpp)
target_link_libraries(assistant_core_test PRIVATE sonora_assistant_core)
add_test(NAME assistant_core COMMAND assistant_core_test)

# The bundle's JSON, pinned to the golden file engine/control emits against
# (ADR-0307 section 2).
add_executable(assistant_bundle_json_test tests/test_bundle_json.cpp)
target_link_libraries(assistant_bundle_json_test PRIVATE sonora_assistant_core)
target_compile_definitions(assistant_bundle_json_test PRIVATE
                           BUNDLE_GOLDEN="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/bundle.json")
add_test(NAME assistant_bundle_json COMMAND assistant_bundle_json_test)

add_executable(assistant_contract_test tests/test_contract.cpp)
target_link_libraries(assistant_contract_test PRIVATE sonora_assistant_contract)
add_test(NAME assistant_contract COMMAND assistant_contract_test)

# The local Claude Code engine contract (ADR-0332): argv/env as data, states,
# scripted engine and launcher. Spawns nothing.
add_executable(assistant_claude_engine_contract_test tests/test_claude_engine_contract.cpp)
target_link_libraries(assistant_claude_engine_contract_test PRIVATE sonora_assistant_contract)
add_test(NAME assistant_claude_engine_contract COMMAND assistant_claude_engine_contract_test)

# No code of ours names the CLI's credential file (ADR-0332, owner 2026-11-21).
if(UNIX)
  add_test(NAME assistant_no_credentials
           COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/scan_no_credentials.sh
                   ${PROJECT_SOURCE_DIR})
endif()

# The local Claude Code engine (ADR-0332, slice L2): neutral job and reply
# code in src/cli, the POSIX launcher edge in src/posix. Nothing here opens a
# socket; the tests run stub `claude` scripts, never the real CLI.
add_library(sonora_assistant_cli STATIC src/cli/claude_cli_engine.cpp src/cli/claude_cli_reply.cpp)
target_link_libraries(sonora_assistant_cli PUBLIC sonora_assistant_contract Threads::Threads
                      PRIVATE sonora_json)

add_executable(assistant_claude_cli_engine_test tests/test_claude_cli_engine.cpp)
target_link_libraries(assistant_claude_cli_engine_test PRIVATE sonora_assistant_cli)
add_test(NAME assistant_claude_cli_engine COMMAND assistant_claude_cli_engine_test)

if(UNIX)
  add_library(sonora_assistant_posix STATIC src/posix/posix_process_launcher.cpp)
  target_link_libraries(sonora_assistant_posix PUBLIC sonora_assistant_contract Threads::Threads)

  add_executable(assistant_posix_process_launcher_test tests/test_posix_process_launcher.cpp)
  target_link_libraries(assistant_posix_process_launcher_test PRIVATE sonora_assistant_posix
                        sonora_assistant_cli)
  add_test(NAME assistant_posix_process_launcher COMMAND assistant_posix_process_launcher_test)
endif()

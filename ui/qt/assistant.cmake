# The Mix Assistant, its Claude runner and Settings > Assistant (ADR-0307, the
# interface half of claude.assistant): the runner on a worker thread over
# sonora_assistant_core, the window's model, the settings page's, and their
# QML; hooked in here so the shared lists stay untouched. Included at the end
# of CMakeLists.txt, after sonora_ui_qml exists.
#
# No socket, TLS or HTTP code exists in the tree (ADR-0332; tools/check-deps.sh).
if(NOT TARGET sonora_assistant_core)
  # The portable UI build (ADR-0071) never reaches the root's assistant hook.
  add_subdirectory(${CMAKE_SOURCE_DIR}/assistant ${CMAKE_BINARY_DIR}/assistant)
endif()
if(NOT TARGET sonora_ui_refx_online)
  # The downloader edge of online references (ADR-0350), bound by online_downloader.
  add_subdirectory(${CMAKE_SOURCE_DIR}/ui/refx_online ${CMAKE_BINARY_DIR}/ui/refx_online)
endif()

set(SONORA_UI_ASSISTANT_QML
  qml/MixAssistantWindow.qml qml/AssistantStepCard.qml qml/AssistantPage.qml qml/RefxPanel.qml
  qml/OnlineRefsSettings.qml)
sonora_ui_library(sonora_ui_assistant QT SOURCES
  assistant/assistant_prefs.h assistant/assistant_prefs_qt.h assistant/assistant_prefs_qt.cpp
  assistant/claude_job.h assistant/claude_job.cpp
  assistant/claude_status.h assistant/claude_status.cpp
  assistant/local_claude.h assistant/local_claude.cpp
  assistant/assistant_runner.h assistant/assistant_runner.cpp
  assistant/features_source.h assistant/features_source.cpp
  assistant/assistant_hookup.h assistant/assistant_hookup.cpp
  mix_assistant/step_diff.h mix_assistant/step_diff.cpp
  mix_assistant/mix_assistant_model.h mix_assistant/mix_assistant_model.cpp
  mix_assistant/refx_source.h mix_assistant/refx_fakes.h
  mix_assistant/refx_report_view.h mix_assistant/refx_report_view.cpp
  mix_assistant/refx_panel_model.h mix_assistant/refx_panel_model.cpp
  mix_assistant/refx_process_source.h mix_assistant/refx_process_source.cpp
  assistant/online_downloader.h assistant/online_downloader.cpp
  assistant/online_refs_prefs.h assistant/online_refs_prefs_qt.h assistant/online_refs_prefs_qt.cpp
  mix_assistant/online_notice_text.h mix_assistant/references_store.h mix_assistant/references_store.cpp
  mix_assistant/online_ref_model.h mix_assistant/online_ref_model.cpp
  mix_assistant/online_refs_env.h mix_assistant/online_refs_env.cpp
  settings/assistant_page.h settings/assistant_page.cpp
  ${SONORA_UI_ASSISTANT_QML})
set_source_files_properties(${SONORA_UI_ASSISTANT_QML} PROPERTIES HEADER_FILE_ONLY ON)
target_include_directories(sonora_ui_assistant PUBLIC assistant mix_assistant settings)
target_link_libraries(sonora_ui_assistant PUBLIC
  sonora_ui_core sonora_ui_session sonora_ui_shell sonora_assistant_core sonora_api sonora_model
  sonora_platform sonora_analyze sonora_ui_refx_online)
if(TARGET sonora_assistant_cli AND TARGET sonora_assistant_posix)
  # The operator's own `claude -p` (ADR-0332); no socket, no key.
  target_compile_definitions(sonora_ui_assistant PRIVATE SONORA_UI_ASSISTANT_CLI)
  target_link_libraries(sonora_ui_assistant PUBLIC sonora_assistant_cli sonora_assistant_posix)
else()
  target_link_libraries(sonora_ui_assistant PUBLIC sonora_assistant_contract)
endif()
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_assistant)
qt_add_resources(sonora_ui_qml sonora_qml_assistant PREFIX /sonora FILES ${SONORA_UI_ASSISTANT_QML})

# The Claude job and the runner against a FakeTransport: switch off builds no
# transport and reads no key; no key is a line, not a call; a scripted reply
# is steps in the engine's member shape; a refused reply keeps its reason; a
# timeout is an API error; the key reaches the transport and nothing else; a
# cancelled answer is dropped. No test touches the network.
add_executable(test_ui_assistant_runner tests/test_assistant_runner.cpp)
target_link_libraries(test_ui_assistant_runner PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_assistant_runner COMMAND test_ui_assistant_runner)
set_tests_properties(ui_assistant_runner PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The diff rows and the readable body.
add_executable(test_ui_assistant_diff tests/test_assistant_diff.cpp)
target_link_libraries(test_ui_assistant_diff PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_assistant_diff COMMAND test_ui_assistant_diff)
set_tests_properties(ui_assistant_diff PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Settings > Assistant: off by default, the
# model name, "What is sent"; and the page loads.
add_executable(test_ui_assistant_page tests/test_assistant_page.cpp)
target_link_libraries(test_ui_assistant_page PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_assistant_page COMMAND test_ui_assistant_page)
set_tests_properties(ui_assistant_page PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The window's model against the fake engine and a FakeTransport, state by
# state; and the window loads.
add_executable(test_ui_mix_assistant tests/test_mix_assistant.cpp)
target_link_libraries(test_ui_mix_assistant PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_mix_assistant COMMAND test_ui_mix_assistant)
set_tests_properties(ui_mix_assistant PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The "From reference..." panel against a scripted source: the report rows with
# their grades and the non-commercial label, progress and Cancel, a failure in
# words, Apply asking for the plan with `refx:<tag>`; the style is dropped by
# picking a library one and by a new session. No process, no engine, no clock.
add_executable(test_ui_refx_panel tests/test_refx_panel.cpp)
target_link_libraries(test_ui_refx_panel PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_refx_panel COMMAND test_ui_refx_panel)
set_tests_properties(ui_refx_panel PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The production source against a fake sonora-analyze (a shell script the test
# writes): the report read back, a failure's first line, Cancel ending the
# group, and mix.refx.register carrying the tag and seven numbers, never the
# path. Waits on the child's exit, never on a clock.
add_executable(test_ui_refx_process tests/test_refx_process_source.cpp)
target_link_libraries(test_ui_refx_process PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_refx_process COMMAND test_ui_refx_process)
set_tests_properties(ui_refx_process PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The real QML over the fake engine: Setup > Mix Assistant, Suggest, Apply, and
# the Assistant tab of Preferences with its switch and the sheet.
add_executable(test_ui_assistant_views tests/test_assistant_views.cpp)
target_link_libraries(test_ui_assistant_views PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_assistant_views PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_assistant_views COMMAND test_ui_assistant_views)
set_tests_properties(ui_assistant_views PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The state of the operator's Claude Code: every state's row and help text, the
# probe held off the calling thread, one at a time, and the Mix Assistant's
# "Claude layer unavailable: <reason>" with the native steps kept. A fake
# engine and a hand-stepped runner: no process, no thread.
add_executable(test_ui_claude_status tests/test_claude_status.cpp)
target_link_libraries(test_ui_claude_status PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_claude_status COMMAND test_ui_claude_status)
set_tests_properties(ui_claude_status PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The app's downloader binding (ADR-0350) against fake-ytdlp.sh: off spawns
# nothing, a missing tool spawns nothing, a fetch ends in a WAV with the
# tool's version for the note, and an online analysis carries the lossy flags.
add_executable(test_ui_online_downloader tests/test_online_downloader.cpp)
target_link_libraries(test_ui_online_downloader PRIVATE sonora_ui_qt)
target_compile_definitions(test_ui_online_downloader PRIVATE
  FAKE_YTDLP="${CMAKE_SOURCE_DIR}/plugins/analyze/tests/data/fake-ytdlp.sh")
add_test(NAME ui_online_downloader COMMAND test_ui_online_downloader)
set_tests_properties(ui_online_downloader PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Online references (ADR-0350): the preference off by default, the first-use
# notice and its pinned text, the link line against FakeOnlineFetcher (no
# process, no network, no clock), the lossy badge and the note of origin kept
# only in the library, and the folders. Off: no fetcher is ever created.
add_executable(test_ui_online_refs tests/test_online_refs.cpp)
target_link_libraries(test_ui_online_refs PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_online_refs COMMAND test_ui_online_refs)
set_tests_properties(ui_online_refs PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Online references (ai.reference_fx_youtube, ADR-0350): the user's own
# downloader, run from the UI process like ui/tone_match runs the analyzer.
# Finding it and its version, the process behind analyze::OnlineFetcher, and
# the 0700 cache it writes into. The engine and sonora-analyze never touch
# the network; nothing here links a network library either.
add_library(sonora_ui_refx_online STATIC
  include/sonora/ui_refx_online/online_tool.h
  include/sonora/ui_refx_online/online_cache.h
  include/sonora/ui_refx_online/process_online_fetcher.h
  src/online_tool.cpp
  src/online_cache.cpp
  src/process_online_fetcher.cpp)
target_include_directories(sonora_ui_refx_online PUBLIC include)
target_link_libraries(sonora_ui_refx_online PUBLIC sonora_analyze sonora_platform)
target_compile_features(sonora_ui_refx_online PUBLIC cxx_std_17)

foreach(_t tool cache fetcher)
  add_executable(test_ui_refx_online_${_t} tests/test_refx_online_${_t}.cpp)
  target_link_libraries(test_ui_refx_online_${_t} PRIVATE sonora_ui_refx_online)
  target_compile_definitions(test_ui_refx_online_${_t} PRIVATE
    FAKE_YTDLP="${CMAKE_SOURCE_DIR}/plugins/analyze/tests/data/fake-ytdlp.sh")
  add_test(NAME ui_refx_online_${_t} COMMAND test_ui_refx_online_${_t})
  set_tests_properties(ui_refx_online_${_t} PROPERTIES LABELS "ui;refx_online")
endforeach()

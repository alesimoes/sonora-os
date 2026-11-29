# `sonora-analyze render-batch` (ADR-0310, plan P2): offline training pairs
# (chain settings -> features) over the tonematch renderer and extractor.
# Needs the tonematch fragment's sources (it is read after it).
target_sources(sonora_analyze PRIVATE src/render_batch/render_batch.cpp)
target_include_directories(sonora_analyze PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/render_batch)
target_sources(sonora-analyze PRIVATE app/cmd_render_batch.cpp)

# The command's source is compiled into its test, like tonematch_command: the
# exit codes, the cancel flag and the bytes run without a subprocess.
sonora_tonematch_test(render_batch test_render_batch.cpp app/cmd_render_batch.cpp)
target_include_directories(test_analyze_render_batch PRIVATE app)

# `sonora-analyze predictor-gate` (ADR-0310 section 7, plan P5): the ship
# gate of a predictor head, measured through the product's pipeline. The
# decision is training/predictor/gate.py's.
target_sources(sonora_analyze PRIVATE src/predictor/predictor_gate.cpp)
target_sources(sonora-analyze PRIVATE app/cmd_predictor_gate.cpp)
sonora_tonematch_test(predictor_gate test_predictor_gate.cpp)

# Spectral match (ADR-0379 §5): a per-bin gain curve at FFT 131072, the filter
# it designs (minimum phase by default, linear phase on request), its offline
# application, the closed-loop update, and the gain-file and sidecar codecs.
# Neutral (ADR-0008): standard C++17 on common/dsp's FFT, no I/O, no threads.
# band_curve is AS Loudness' Reference view (ADR-0419): 109-point stereo power
# curves, their comparison, and which source holds a region.
# Offline only: it allocates, and nothing here is called from a `process`.
add_library(sonora_spectral_match STATIC
  src/gain_curve.cpp
  src/filter_design.cpp
  src/match_loop.cpp
  src/sidecar.cpp
  src/band_curve.cpp)
target_include_directories(sonora_spectral_match PUBLIC include)
target_link_libraries(sonora_spectral_match PUBLIC sonora_dsp)

# Named dsp_*: the Portable (MSVC) job runs `ctest -R 'dsp_|native_'`.
foreach(_t filter sidecar loop band_curve curve_compare)
  add_executable(dsp_spectral_match_${_t} tests/test_${_t}.cpp)
  target_link_libraries(dsp_spectral_match_${_t} PRIVATE sonora_spectral_match)
  add_test(NAME dsp_spectral_match_${_t} COMMAND dsp_spectral_match_${_t})
endforeach()

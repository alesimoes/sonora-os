# Stem separation contract (ADR-0165): interface, fake, separators registry;
# rendering stems to files (ADR-0223); ONNX model backend (ADR-0284).
# Hooked from common/groove/CMakeLists.txt until the root file takes it.
file(GLOB _stems_src CONFIGURE_DEPENDS src/*.cpp)

# ONNX Runtime, found the way plugins/analyze does it. Off by default: with the
# option off, or the library absent, a stub compiles and nothing registers.
option(SONORA_STEMS_ONNX "Build the ONNX model stem separator (needs ONNX Runtime)" OFF)
set(_stems_ort FALSE)
if(SONORA_STEMS_ONNX)
  find_library(SONORA_STEMS_ORT_LIBRARY onnxruntime)
  find_path(SONORA_STEMS_ORT_INCLUDE_DIR onnxruntime_cxx_api.h
            PATH_SUFFIXES onnxruntime onnxruntime/core/session)
  if(SONORA_STEMS_ORT_LIBRARY AND SONORA_STEMS_ORT_INCLUDE_DIR)
    set(_stems_ort TRUE)
  else()
    message(STATUS "sonora_stems: ONNX Runtime not found; model separator disabled")
  endif()
endif()
if(_stems_ort)
  list(APPEND _stems_src src/runner/ort_runner.cpp)
else()
  list(APPEND _stems_src src/runner/stub_runner.cpp)
endif()

add_library(sonora_stems STATIC ${_stems_src})
target_include_directories(sonora_stems PUBLIC include)
target_compile_features(sonora_stems PUBLIC cxx_std_17)
# Stem files are written through common/audiofile (ADR-0223).
target_link_libraries(sonora_stems PRIVATE sonora_audiofile)
if(_stems_ort)
  target_include_directories(sonora_stems PRIVATE ${SONORA_STEMS_ORT_INCLUDE_DIR})
  target_link_libraries(sonora_stems PRIVATE ${SONORA_STEMS_ORT_LIBRARY})
endif()

file(GLOB _stems_tests CONFIGURE_DEPENDS tests/test_*.cpp)
foreach(_f ${_stems_tests})
  get_filename_component(_n ${_f} NAME_WE)
  string(REGEX REPLACE "^test_" "" _n ${_n})
  add_executable(stems_${_n}_test ${_f})
  target_link_libraries(stems_${_n}_test PRIVATE sonora_stems sonora_audiofile)
  add_test(NAME stems_${_n} COMMAND stems_${_n}_test)
  set_tests_properties(stems_${_n} PROPERTIES LABELS stems)
endforeach()

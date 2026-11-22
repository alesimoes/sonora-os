# The single source of Sonora's version, build id and channel (ADR-0343).
# Neutral (ADR-0008): standard C++ only; links nothing.
include(${PROJECT_SOURCE_DIR}/cmake/SonoraVersion.cmake)
sonora_add_version_library(src/version.cpp)

add_executable(test_version tests/test_version.cpp)
target_link_libraries(test_version PRIVATE sonora_version)
add_test(NAME version_values COMMAND test_version)

# CMake's formula and tools/build-id.sh's on the same repositories.
if(UNIX)
  add_test(NAME version_build_id_agree
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/test-build-id.sh)
  set_tests_properties(version_build_id_agree PROPERTIES
    SKIP_RETURN_CODE 77 ENVIRONMENT "CMAKE_COMMAND=${CMAKE_COMMAND}")
endif()

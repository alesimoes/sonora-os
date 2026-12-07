# The update check (ADR-0344): the manifest's shape, its parser and rules,
# Ed25519 and SHA-2 written here (no crypto library; see ed25519.h), the
# checker that drives the injected fetchers, and their fakes. Neutral
# (ADR-0008): no network, no OS call; the edge (the Qt interface)
# implements the fetchers, and the engine never links this.

# Empty until the owner picks a host and makes the release key
# (docs/update-publishing.md): an empty value leaves the check "not
# configured", so no build talks to anyone by accident.
set(SONORA_UPDATE_BASE_URL "" CACHE STRING
  "https base URL of the update manifest (<base>/<channel>/manifest.json); empty disables the check")
set(SONORA_UPDATE_PUBLIC_KEYS "" CACHE STRING
  "Built-in Ed25519 public keys, hex, comma-separated (current[,next]); empty disables the check")

add_library(sonora_update STATIC
  src/sha2.cpp
  src/ed25519.cpp
  src/semver.cpp
  src/manifest_parse.cpp
  src/policy.cpp
  src/checker.cpp
  src/package_check.cpp
  src/config.cpp)
target_include_directories(sonora_update PUBLIC include)
target_link_libraries(sonora_update PUBLIC sonora_json)
set_source_files_properties(src/config.cpp PROPERTIES COMPILE_DEFINITIONS
  "SONORA_UPDATE_BASE_URL=\"${SONORA_UPDATE_BASE_URL}\";SONORA_UPDATE_PUBLIC_KEYS=\"${SONORA_UPDATE_PUBLIC_KEYS}\"")

add_library(sonora_update_fakes INTERFACE)
target_include_directories(sonora_update_fakes INTERFACE testing/include)
target_link_libraries(sonora_update_fakes INTERFACE sonora_update)

# The real appliers (.deb through pkexec, image through sonora-update); they
# start processes only through an injected ProcessRunner.
add_library(sonora_update_apply STATIC src/channel_appliers.cpp)
target_link_libraries(sonora_update_apply PUBLIC sonora_update)

add_executable(test_channel_appliers tests/test_channel_appliers.cpp)
target_link_libraries(test_channel_appliers PRIVATE sonora_update_apply sonora_update_fakes)
add_test(NAME update_channel_appliers COMMAND test_channel_appliers)

add_executable(test_update_fakes tests/test_update_fakes.cpp)
target_link_libraries(test_update_fakes PRIVATE sonora_update_fakes)
add_test(NAME update_fakes COMMAND test_update_fakes)

# SHA-256/512 digests and RFC 8032 vectors; golden_vectors.h comes from
# tests/make_golden_vectors.py (fixed TEST seeds, never a release key).
add_executable(test_update_crypto tests/test_update_crypto.cpp)
target_link_libraries(test_update_crypto PRIVATE sonora_update)
add_test(NAME update_crypto COMMAND test_update_crypto)

# Manifest parsing, versions, the rules, the admin file.
add_executable(test_update_manifest tests/test_update_manifest.cpp)
target_link_libraries(test_update_manifest PRIVATE sonora_update)
add_test(NAME update_manifest COMMAND test_update_manifest)

# The whole check against the fake server: consent, the exact requests,
# signature before parse, rotation, expiry, downgrade, the package check.
add_executable(test_update_checker tests/test_update_checker.cpp)
target_link_libraries(test_update_checker PRIVATE sonora_update_fakes)
add_test(NAME update_checker COMMAND test_update_checker)

# The owner's signing and publishing scripts, with a throwaway key.
find_program(SONORA_OPENSSL_CLI openssl)
if(SONORA_OPENSSL_CLI AND CMAKE_HOST_UNIX)
  add_test(NAME update_publish_tools
    COMMAND ${PROJECT_SOURCE_DIR}/tools/test-update-manifest.sh)
  add_test(NAME update_keygen_guard
    COMMAND ${PROJECT_SOURCE_DIR}/tools/test-update-keygen.sh)
endif()

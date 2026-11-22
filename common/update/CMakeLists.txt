# The update check's interfaces and the manifest's shape (ADR-0344), and
# their fakes. Neutral (ADR-0008): no network, no OS call; the edge (the Qt
# interface) implements the fetchers, and the engine never links this.
add_library(sonora_update INTERFACE)
target_include_directories(sonora_update INTERFACE include)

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

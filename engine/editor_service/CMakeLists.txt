# engine/editor_service (ADR-0088): the interface the engine offers for
# opening a plug-in's own editor, and its in-memory fake. Header-only and
# std only, so engine/control and the UI's tests can both use it without a
# new module edge.
add_library(sonora_editor_service INTERFACE)
target_include_directories(sonora_editor_service INTERFACE include)
target_compile_features(sonora_editor_service INTERFACE cxx_std_17)

# The rules over the hosts that run the inserts (amendment of 2026-11-15,
# item 4), std only: engine/control gives it the document and the hosts
# through EditorHost.
add_library(sonora_editor_service_hosted STATIC src/hosted_editor_service.cpp)
target_link_libraries(sonora_editor_service_hosted PUBLIC sonora_editor_service)

add_executable(test_plugin_editor_service tests/test_plugin_editor_service.cpp)
target_link_libraries(test_plugin_editor_service PRIVATE sonora_editor_service)
add_test(NAME plugin_editor_service COMMAND test_plugin_editor_service)

add_executable(test_hosted_editor_service tests/test_hosted_editor_service.cpp)
target_link_libraries(test_hosted_editor_service PRIVATE sonora_editor_service_hosted)
add_test(NAME hosted_editor_service COMMAND test_hosted_editor_service)

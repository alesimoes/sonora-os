# Smart Controls (ADR-0117): the pure core. Hooked in from ui/client.
add_library(sonora_smart_controls STATIC src/smart_controls.cpp src/store.cpp)
target_include_directories(sonora_smart_controls PUBLIC include)
target_link_libraries(sonora_smart_controls PUBLIC sonora_json)

add_executable(test_smart_controls tests/test_smart_controls.cpp)
target_link_libraries(test_smart_controls PRIVATE sonora_smart_controls)
add_test(NAME smart_controls COMMAND test_smart_controls)
set_tests_properties(smart_controls PROPERTIES LABELS ui)

# The Qt part joins sonora_ui_session, which ui/qt defines after this
# directory, so it waits for the end of the top-level configure. CMake
# refuses add_subdirectory there, so the file is included instead: it runs
# in the top-level directory's scope and names its paths absolutely.
function(_sonora_smart_controls_qt)
  if(TARGET sonora_ui_session AND
     EXISTS ${CMAKE_SOURCE_DIR}/ui/qt/smart_controls/CMakeLists.txt)
    include(${CMAKE_SOURCE_DIR}/ui/qt/smart_controls/CMakeLists.txt)
  endif()
endfunction()
if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.19)
  cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL _sonora_smart_controls_qt)
endif()

# ADR-0243: same reason as ui/keymap: sonora_portable_ui does not collect this
# directory, so the label-ui test was never built under MSVC.
function(_sonora_smart_controls_portable)
  if(TARGET sonora_portable_ui)
    add_dependencies(sonora_portable_ui test_smart_controls)
    if(TARGET test_ui_smart_controls)
      add_dependencies(sonora_portable_ui test_ui_smart_controls)
    endif()
  endif()
endfunction()
if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.19)
  cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL _sonora_smart_controls_portable)
endif()

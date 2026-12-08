# The page, its manifest and its icon are compiled in: the helper reads no
# file at run time. The page's script is the files below, in this order.
set(PHONE_WEB ${CMAKE_CURRENT_SOURCE_DIR}/../web)
set(PHONE_SCRIPTS buffer.js loudness.js player.js link.js page.js)
set(PHONE_WEB_FILES ${PHONE_WEB}/page.html ${PHONE_WEB}/manifest.webmanifest ${PHONE_WEB}/icon.png)
set(PHONE_SCRIPT "")
foreach(_script IN LISTS PHONE_SCRIPTS)
  file(READ ${PHONE_WEB}/${_script} _text)
  string(APPEND PHONE_SCRIPT "${_text}")
  list(APPEND PHONE_WEB_FILES ${PHONE_WEB}/${_script})
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PHONE_WEB_FILES})
file(READ ${PHONE_WEB}/page.html PHONE_PAGE)
string(REPLACE "/*PHONE_SCRIPT*/" "${PHONE_SCRIPT}" PHONE_PAGE "${PHONE_PAGE}")
file(READ ${PHONE_WEB}/manifest.webmanifest PHONE_MANIFEST)
file(READ ${PHONE_WEB}/icon.png _icon HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "\\\\x\\1" PHONE_ICON "${_icon}")
configure_file(src/page_html.cpp.in ${CMAKE_CURRENT_BINARY_DIR}/page_html.cpp @ONLY)

# Listed so that a change to the page counts as a change to this library.
set_source_files_properties(${PHONE_WEB_FILES} PROPERTIES HEADER_FILE_ONLY ON)
add_library(sonora_phone_core STATIC
  src/http_request.cpp
  src/token.cpp
  src/net_policy.cpp
  src/pcm_fanout.cpp
  src/phone_service.cpp
  ${CMAKE_CURRENT_BINARY_DIR}/page_html.cpp
  ${PHONE_WEB_FILES})
target_include_directories(sonora_phone_core PUBLIC include)
target_link_libraries(sonora_phone_core PUBLIC sonora_api)

add_executable(test_phone_http_request tests/test_http_request.cpp)
target_link_libraries(test_phone_http_request PRIVATE sonora_phone_core)
add_test(NAME phone_http_request COMMAND test_phone_http_request)

add_executable(test_phone_policy tests/test_phone_policy.cpp)
target_link_libraries(test_phone_policy PRIVATE sonora_phone_core)
add_test(NAME phone_policy COMMAND test_phone_policy)

add_executable(test_phone_service tests/test_phone_service.cpp)
target_link_libraries(test_phone_service PRIVATE sonora_phone_core sonora_api_fake)
add_test(NAME phone_service COMMAND test_phone_service)

# The page's pure logic (delay, catch-up, loudness, state polling) and the assembled script,
# where node is installed. Nothing is built or shipped with node.
find_program(SONORA_NODE NAMES node nodejs)
if(SONORA_NODE)
  foreach(_web buffer loudness link page)
    add_test(NAME phone_web_${_web} COMMAND ${SONORA_NODE} ${PHONE_WEB}/test_${_web}.js)
  endforeach()
else()
  message(STATUS "node not found: the phone page's script tests are not registered")
endif()

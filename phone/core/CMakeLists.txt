# The page is compiled in: the helper reads no file at run time.
set(PHONE_PAGE_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/../web/page.html)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PHONE_PAGE_SOURCE})
file(READ ${PHONE_PAGE_SOURCE} PHONE_PAGE)
configure_file(src/page_html.cpp.in ${CMAKE_CURRENT_BINARY_DIR}/page_html.cpp @ONLY)

add_library(sonora_phone_core STATIC
  src/http_request.cpp
  src/token.cpp
  src/net_policy.cpp
  src/pcm_fanout.cpp
  src/phone_service.cpp
  ${CMAKE_CURRENT_BINARY_DIR}/page_html.cpp)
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

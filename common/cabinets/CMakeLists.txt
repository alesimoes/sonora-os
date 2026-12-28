# What a guitar cabinet is made of (ADR-0417): shapes, speakers, microphones
# and their places, as data. Header only, no dependency: AS Cab offers from it
# and the editor draws from it, so the two cannot disagree.
add_library(sonora_cabinets INTERFACE)
target_include_directories(sonora_cabinets INTERFACE include)
target_compile_features(sonora_cabinets INTERFACE cxx_std_17)

add_executable(cabinets_catalog_test tests/test_catalog.cpp)
target_link_libraries(cabinets_catalog_test PRIVATE sonora_cabinets)
add_test(NAME native_cabinets_catalog COMMAND cabinets_catalog_test)

add_executable(cabinets_rig_test tests/test_rig.cpp)
target_link_libraries(cabinets_rig_test PRIVATE sonora_cabinets)
add_test(NAME native_cabinets_rig COMMAND cabinets_rig_test)

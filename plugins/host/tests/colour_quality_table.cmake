# The colour processors' VST3 table (common/model/src/colour_quality_ids.h,
# ADR-0011 Amendment 5) against the bundles as built: the session migration
# pins Quality by these ids, so a wrong one would silently change a saved mix.
# Included from plugins/host/CMakeLists.txt; needs a VST3 host and the bundles.
if(VST3SDK_INCLUDE_DIR)
  foreach(_b tube tube-mono saturator saturator-mono tape tape-mono mixbus mixbus-mono)
    if(TARGET sonora-${_b}-vst3)
      get_property(_cid GLOBAL PROPERTY SONORA_NATIVE_${_b}_VST3_ID)
      add_test(NAME native_colour_quality_table_${_b}
               COMMAND ${CMAKE_COMMAND} -DHOST=$<TARGET_FILE:sonora-plugin-host>
                       -DBUNDLE=${SONORA_NATIVE_VST3_DIR}/sonora-${_b}.vst3 -DCID=${_cid}
                       -DHEADER=${CMAKE_SOURCE_DIR}/common/model/src/colour_quality_ids.h
                       -P ${CMAKE_CURRENT_LIST_DIR}/check_colour_quality.cmake)
      set_tests_properties(native_colour_quality_table_${_b} PROPERTIES LABELS plugins)
    endif()
  endforeach()
endif()

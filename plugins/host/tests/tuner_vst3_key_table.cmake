# The session key's VST3 tuner table (common/model/src/tuner_vst3.h,
# ADR-0294) against the bundles as built: the model loads no plugin, so a
# moved class id, ParamID or step count fails here, not while recording.
# Included from plugins/host/CMakeLists.txt; needs a VST3 host and the tuner.
if(VST3SDK_INCLUDE_DIR AND TARGET sonora-tuner-vst3 AND TARGET sonora-tuner-mono-vst3)
  foreach(_b tuner tuner-mono)
    get_property(_cid GLOBAL PROPERTY SONORA_NATIVE_${_b}_VST3_ID)
    add_test(NAME native_tuner_vst3_key_table_${_b}
             COMMAND ${CMAKE_COMMAND} -DHOST=$<TARGET_FILE:sonora-plugin-host>
                     -DBUNDLE=${SONORA_NATIVE_VST3_DIR}/sonora-${_b}.vst3 -DCID=${_cid}
                     -DHEADER=${CMAKE_SOURCE_DIR}/common/model/src/tuner_vst3.h
                     -P ${CMAKE_CURRENT_LIST_DIR}/check_tuner_vst3.cmake)
    set_tests_properties(native_tuner_vst3_key_table_${_b} PROPERTIES LABELS plugins)
  endforeach()
endif()

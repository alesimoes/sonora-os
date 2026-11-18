# Run by CPack after staging, before archiving (CPACK_PRE_BUILD_SCRIPTS).
# The TGZ is install.sh's input, so install.sh sits at its root, beside usr/;
# the .deb never carries it (dpkg is its installer).
if(NOT CPACK_GENERATOR STREQUAL "TGZ")
  return()
endif()
set(_src "${CPACK_SONORA_INSTALL_SH}")
if(NOT EXISTS "${_src}")
  return()
endif()
# With the top-level directory on, the staged tree is <tmp>/<file name>/usr/...
set(_root "${CPACK_TEMPORARY_DIRECTORY}")
if(IS_DIRECTORY "${_root}/${CPACK_PACKAGE_FILE_NAME}")
  set(_root "${_root}/${CPACK_PACKAGE_FILE_NAME}")
endif()
file(COPY "${_src}" DESTINATION "${_root}"
     FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE
                      WORLD_READ WORLD_EXECUTE)

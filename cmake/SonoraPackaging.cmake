# The desktop package (ADR-0290): `cpack -G DEB` / `cpack -G TGZ` from a full
# Linux build tree. One package, `sonora`, amd64. The install layout is the
# install() rules of each module plus the files below; the maintainer scripts
# come from packaging/linux/ (written by the packaging scripts slice) and are
# only hooked when present, so a tree without them still configures.
#
# Reproducible: version from git describe (or SONORA_PACKAGE_VERSION), no
# timestamp of ours in the artefacts; set SOURCE_DATE_EPOCH when calling cpack
# so the archive members carry a fixed mtime.

set(_sonora_pkg_dir "${CMAKE_SOURCE_DIR}/packaging/linux")

# Source copy for postinst and install.sh, which write
# /etc/security/limits.d/95-sonora-audio.conf byte-equal to it.
install(FILES "${CMAKE_SOURCE_DIR}/audio-stack/limits-audio.conf"
        DESTINATION share/sonora/audio-stack)

# The launcher, menu entry and icon belong to other slices; installed when
# they exist.
if(EXISTS "${_sonora_pkg_dir}/sonora")
  install(PROGRAMS "${_sonora_pkg_dir}/sonora" DESTINATION bin)
endif()
if(EXISTS "${_sonora_pkg_dir}/lib")
  # Shell helpers the launcher and maintainer scripts source.
  install(DIRECTORY "${_sonora_pkg_dir}/lib/" DESTINATION share/sonora/lib
          USE_SOURCE_PERMISSIONS FILES_MATCHING PATTERN "*.sh")
endif()
if(EXISTS "${_sonora_pkg_dir}/org.sonora.Sonora.desktop")
  install(FILES "${_sonora_pkg_dir}/org.sonora.Sonora.desktop" DESTINATION share/applications)
endif()
if(EXISTS "${_sonora_pkg_dir}/org.sonora.Sonora.svg")
  install(FILES "${_sonora_pkg_dir}/org.sonora.Sonora.svg"
          DESTINATION share/icons/hicolor/scalable/apps)
endif()

# Copyright file (Debian policy) and, when the build links libaaf or
# libptformat, those libraries themselves. They are not Debian packages, and
# sonora-ui links them by name (NEEDED), so without them the package installs
# and then does not start. They go to lib/sonora, the directory of the plug-in
# host, and sonora-ui finds them through RUNPATH $ORIGIN/../lib/sonora, which
# also survives install.sh --prefix. (A launcher LD_LIBRARY_PATH would not
# cover running sonora-ui directly.) Licences: GPL-2.0-or-later (libaaf) and
# LGPL-2.1-or-later (libptformat); both allow redistribution, the texts and
# the upstream source commits are in the copyright file.
set(_sonora_copyright "${CMAKE_BINARY_DIR}/packaging/copyright")
file(READ "${_sonora_pkg_dir}/copyright" _sonora_cr)
set(_sonora_bundle)
if(SONORA_WITH_LIBAAF)
  list(APPEND _sonora_bundle "${LIBAAF_LIBRARY}")
endif()
if(SONORA_WITH_LIBPTFORMAT)
  list(APPEND _sonora_bundle "${PTFORMAT_LIBRARY}")
endif()
foreach(_lib IN LISTS _sonora_bundle)
  if(NOT EXISTS "${_lib}")
    message(FATAL_ERROR "packaging: cannot bundle '${_lib}': not a file (set LIBAAF_LIBRARY / PTFORMAT_LIBRARY)")
  endif()
  get_filename_component(_name "${_lib}" NAME)
  file(REAL_PATH "${_lib}" _real)
  # Installed under the name the binary asks for, whatever the symlink chain.
  install(FILES "${_real}" DESTINATION lib/sonora RENAME "${_name}"
          PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
endforeach()
if(_sonora_bundle)
  file(READ "${_sonora_pkg_dir}/copyright-bundled-libs" _sonora_cr_libs)
  string(APPEND _sonora_cr "${_sonora_cr_libs}")
  install(DIRECTORY "${_sonora_pkg_dir}/licenses/" DESTINATION share/doc/sonora/licenses
          FILES_MATCHING PATTERN "*.txt")
  foreach(_t sonora-ui)
    if(TARGET ${_t})
      set_target_properties(${_t} PROPERTIES INSTALL_RPATH "\$ORIGIN/../lib/sonora")
    endif()
  endforeach()
  # dpkg-shlibdeps must look in the staging tree's copy (path in the package).
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS_PRIVATE_DIRS "/usr/lib/sonora")
endif()
file(WRITE "${_sonora_copyright}" "${_sonora_cr}")
install(FILES "${_sonora_copyright}" DESTINATION share/doc/sonora)

# Version: explicit, else git describe (v1.2.3-4-gabc -> 1.2.3+4.gabc), else 0.0.0.
if(DEFINED SONORA_PACKAGE_VERSION)
  set(_sonora_version "${SONORA_PACKAGE_VERSION}")
else()
  set(_sonora_version "0.0.0")
  find_package(Git QUIET)
  if(GIT_FOUND)
    execute_process(COMMAND "${GIT_EXECUTABLE}" describe --tags --always --match "v[0-9]*"
                    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                    OUTPUT_VARIABLE _desc OUTPUT_STRIP_TRAILING_WHITESPACE
                    RESULT_VARIABLE _rc ERROR_QUIET)
    if(_rc EQUAL 0 AND _desc MATCHES "^v([0-9][^-]*)(-([0-9]+)-g([0-9a-f]+))?$")
      set(_sonora_version "${CMAKE_MATCH_1}")
      if(CMAKE_MATCH_3)
        string(APPEND _sonora_version "+${CMAKE_MATCH_3}.g${CMAKE_MATCH_4}")
      endif()
    elseif(_rc EQUAL 0 AND _desc MATCHES "^[0-9a-f]+$")
      # No release tag yet: a Debian version must start with a digit.
      set(_sonora_version "0.0.0+g${_desc}")
    endif()
  endif()
endif()

set(CPACK_PACKAGE_NAME "sonora")
set(CPACK_PACKAGE_VERSION "${_sonora_version}")
set(CPACK_PACKAGE_VENDOR "SonoraOS")
set(CPACK_PACKAGE_CONTACT "Alexandre Simoes <alsimoes1983@gmail.com>")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "${CPACK_PACKAGE_CONTACT}")
# Empty until the project site exists: CPack omits the Homepage field then.
set(SONORA_PACKAGE_HOMEPAGE "" CACHE STRING "Homepage field of the .deb (empty = omitted)")
if(SONORA_PACKAGE_HOMEPAGE)
  set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "${SONORA_PACKAGE_HOMEPAGE}")
endif()
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Multitrack recording engine and interface")
set(CPACK_PACKAGE_DESCRIPTION
    "SonoraOS's recording engine, Qt interface, plug-in host, native LV2 and\nVST3 plug-ins and key maps, for Debian and Ubuntu desktops.")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "sonora")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_STRIP_FILES ON)
set(CPACK_GENERATOR "DEB;TGZ")
set(CPACK_PACKAGE_FILE_NAME "sonora_${_sonora_version}_amd64")
# The TGZ is install.sh's input: one top directory holding the /usr tree.
set(CPACK_ARCHIVE_COMPONENT_INSTALL OFF)
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)

set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "amd64")
set(CPACK_DEBIAN_PACKAGE_SECTION "sound")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
# dpkg-shlibdeps fills the library names it finds; these are the runtime
# pieces it cannot see (the Qt platform plugin, the audio server).
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_DEPENDS
    "libqt6core6t64 | libqt6core6, libqt6widgets6t64 | libqt6widgets6, qt6-qpa-plugins, pipewire, pipewire-jack, libjack-jackd2-0 | libjack0, libsndfile1")
# yt-dlp + ffmpeg: the optional online reference (ADR-0350). Recommends, not
# Depends: the feature is off by default and the app runs without them.
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "libnotify-bin, yt-dlp, ffmpeg")

set(_sonora_scripts)
foreach(_s postinst prerm postrm)
  if(EXISTS "${_sonora_pkg_dir}/${_s}")
    list(APPEND _sonora_scripts "${_sonora_pkg_dir}/${_s}")
  endif()
endforeach()
if(_sonora_scripts)
  set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA "${_sonora_scripts}")
  # dpkg wants maintainer scripts 0755 whatever their mode in git.
  set(CPACK_DEBIAN_PACKAGE_CONTROL_STRICT_PERMISSION ON)
else()
  message(STATUS "packaging: no maintainer scripts in packaging/linux yet; the .deb has none")
endif()

# install.sh at the TGZ's root (needs CMake 3.19 for pre-build scripts).
set(CPACK_SONORA_INSTALL_SH "${_sonora_pkg_dir}/install.sh")
set(CPACK_PRE_BUILD_SCRIPTS "${CMAKE_SOURCE_DIR}/cmake/SonoraTgzExtras.cmake")

include(CPack)

# The package's Debian changelog (usr/share/doc/sonora/changelog.gz): policy
# 12.7 asks for it and lintian's no-changelog is an error. It is one entry
# for this build, made from the version and the commit's own date and hash;
# no history is invented. Same commit, same bytes: no clock, `gzip -9n` drops
# the name and mtime.

# sonora_deb_changelog(<version> <maintainer> <source_dir> <out_gz>)
function(sonora_deb_changelog version maintainer source_dir out_gz)
  find_program(SONORA_GZIP gzip)
  if(NOT SONORA_GZIP)
    message(FATAL_ERROR "packaging: gzip is needed for the .deb changelog")
  endif()
  set(_date "Thu, 01 Jan 1970 00:00:00 +0000")
  set(_sha "unknown")
  if(NOT GIT_EXECUTABLE)
    find_program(GIT_EXECUTABLE git)
  endif()
  if(GIT_EXECUTABLE)
    # UTC and the C locale: the day and month names must not follow the builder.
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env TZ=UTC0 LC_ALL=C
                            "${GIT_EXECUTABLE}" -C "${source_dir}" log -1
                            "--format=%cd" "--date=format-local:%a, %d %b %Y %H:%M:%S +0000"
                    OUTPUT_VARIABLE _d OUTPUT_STRIP_TRAILING_WHITESPACE
                    RESULT_VARIABLE _rc ERROR_QUIET)
    if(_rc EQUAL 0 AND _d MATCHES "^[A-Z][a-z][a-z], [0-9][0-9] [A-Z][a-z][a-z] [0-9][0-9][0-9][0-9] ")
      set(_date "${_d}")
    endif()
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${source_dir}" rev-parse --short=9 HEAD
                    OUTPUT_VARIABLE _s OUTPUT_STRIP_TRAILING_WHITESPACE
                    RESULT_VARIABLE _rc ERROR_QUIET)
    if(_rc EQUAL 0 AND _s)
      set(_sha "${_s}")
    endif()
  endif()
  # Quoted pieces: a ';' in a list would be eaten by an unquoted expansion.
  string(CONCAT _text
         "sonora (${version}) unstable; urgency=low\n\n"
         "  * Build of commit ${_sha}.\n\n"
         " -- ${maintainer}  ${_date}\n")
  get_filename_component(_dir "${out_gz}" DIRECTORY)
  file(MAKE_DIRECTORY "${_dir}")
  file(WRITE "${_dir}/changelog" "${_text}")
  execute_process(COMMAND "${SONORA_GZIP}" -9 -n -c "${_dir}/changelog"
                  OUTPUT_FILE "${out_gz}" RESULT_VARIABLE _rc)
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "packaging: gzip of the changelog failed (${_rc})")
  endif()
endfunction()

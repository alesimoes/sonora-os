# ADR-0012 Consequences, auditor A3: common/platform contributes exactly
# wake_all() to the audio thread. Run by ctest (plugin_client_rt_reachability
# and its canaries) as `cmake -P`, with:
#
#   NM                the toolchain's nm
#   RT_OBJECTS        the object files on the audio thread's path: src/rt.cpp
#                     (the OBJECT library sonora_plugin_client_rt) and
#                     engine/core's PluginChainRunner, which calls it
#                     (sonora_core_chain_runner)
#   WAKE_OBJECTS      common/platform's objects; the one built from wake.cpp
#                     is checked as wake_all's body
#   CORE_LIB          engine/core's archive (Session::process)
#   PLATFORM_INCLUDE  common/platform/include
#
# An ALLOWLIST, not a list of known-bad names (rt-safety-auditor M1 on PR
# #49): every undefined symbol of the audio thread's object must be one of
# the few below, so any out-of-line callee at all, whatever its name (a
# libstdc++ string member, a condition variable, clock_gettime), fails. What
# the object calls inline is compiled into it, and its own references show
# up here. One level deeper, wake_all's object may reach only the raw
# syscall. Checks:
#  1. rt.cpp's and the runner's objects: only the allowlist.
#  2. wake.cpp's object: only syscall (and the same instrumentation), plus,
#     in the RTSan build, the scope around that syscall (auditor A1/A3).
#  3. engine/core references no common/platform symbol: Session::process
#     reaches the platform only through check 1's objects. engine/core links
#     engine/plugin_client, which links common/platform PRIVATE: the link
#     reaches the final executable, the include directory does not reach
#     engine/core, so a platform include there fails to compile (ADR-0007
#     §1) and this check catches what a declaration alone could still do.
#  4. wake_all is the only SONORA_RT declaration in common/platform.

cmake_minimum_required(VERSION 3.16)

set(failures 0)

function(undefined_symbols file out)
  execute_process(COMMAND ${NM} -C -u ${file}
                  OUTPUT_VARIABLE text ERROR_VARIABLE err RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "${NM} -C -u ${file} failed (${rc}): ${err}")
  endif()
  # Demangled names can hold ';' and brackets; neither matters here.
  string(REPLACE ";" "," text "${text}")
  string(REPLACE "[" "<" text "${text}")
  string(REPLACE "]" ">" text "${text}")
  string(REPLACE "\n" ";" lines "${text}")
  set(symbols)
  foreach(line IN LISTS lines)
    string(STRIP "${line}" line)
    if(line MATCHES "^[Uw] (.+)$")
      list(APPEND symbols "${CMAKE_MATCH_1}")
    endif()
  endforeach()
  set(${out} "${symbols}" PARENT_SCOPE)
endfunction()

# The build's own instrumentation (sanitizers, stack protector), never the
# code's calls. RTSan's are named one by one: __rtsan_disable is a call the
# code makes, and only wake_all's object may make it (check 2).
set(instrumentation "^__(asan|tsan|ubsan|msan|lsan|sanitizer)_" "^__stack_chk_fail$" "^__stack_chk_guard$"
    "^__rtsan_(realtime_enter|realtime_exit|ensure_initialized)$")

function(defined_symbols file out)
  execute_process(COMMAND ${NM} -C --defined-only ${file}
                  OUTPUT_VARIABLE text ERROR_VARIABLE err RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "${NM} -C --defined-only ${file} failed (${rc}): ${err}")
  endif()
  string(REPLACE ";" "," text "${text}")
  string(REPLACE "[" "<" text "${text}")
  string(REPLACE "]" ">" text "${text}")
  string(REPLACE "\n" ";" lines "${text}")
  set(symbols)
  foreach(line IN LISTS lines)
    string(STRIP "${line}" line)
    if(line MATCHES "^[0-9a-fA-F]+ [TtWw] (.+)$")
      list(APPEND symbols "${CMAKE_MATCH_1}")
    endif()
  endforeach()
  set(${out} "${symbols}" PARENT_SCOPE)
endfunction()

function(check_allowed obj what)
  set(allowed ${ARGN})
  undefined_symbols(${obj} symbols)
  list(LENGTH symbols n)
  message(STATUS "${obj}: ${n} undefined symbol(s)")
  foreach(sym IN LISTS symbols)
    message(STATUS "  ${sym}")
    set(ok FALSE)
    foreach(pattern IN LISTS allowed instrumentation)
      if(sym MATCHES "${pattern}")
        set(ok TRUE)
      endif()
    endforeach()
    if(NOT ok)
      if(sym MATCHES "sonora::platform::")
        message(SEND_ERROR "${what} reaches common/platform beyond wake_all: ${sym}")
      else()
        message(SEND_ERROR "${what} references '${sym}', which is not on its allowlist")
      endif()
      math(EXPR failures "${failures} + 1")
      set(failures ${failures} PARENT_SCOPE)
    endif()
  endforeach()
endfunction()

list(LENGTH RT_OBJECTS n_objects)
if(n_objects EQUAL 0)
  message(FATAL_ERROR "RT_OBJECTS is empty")
endif()
# Beyond the C memory functions and wake_all: PluginClient's four
# audio-thread entry points (fade_node: a node the session does not run,
# #68 review item 4), whose bodies are in rt.cpp's object and held to
# this same list (checked below, not assumed), and the RTTI vtables a polymorphic class's typeinfo names
# (PluginChainRunner : InsertChainRunner). Those are data, never called.
set(client_entry "^sonora::plugin_client::PluginClient::(begin_callback|process_chain|process_tail|end_callback|fade_node)\\(")
foreach(obj IN LISTS RT_OBJECTS)
  check_allowed(${obj} "the audio thread"
                "^memcpy$" "^memset$" "^memmove$" "^sonora::platform::wake_all\\("
                "${client_entry}"
                "^vtable for __cxxabiv1::__(si_)?class_type_info$")
endforeach()

# The allowlist admits PluginClient's entry points by name only because
# their bodies sit in an RT_OBJECTS object and so are held to it too. A name
# proves neither: a body moved to client.cpp, or a same-named overload
# defined there and called by the runner, would match the name and escape
# the allowlist. So each one referenced must be defined, with that exact
# signature, in one of RT_OBJECTS (PR #59 RT re-audit).
set(rt_defined)
foreach(obj IN LISTS RT_OBJECTS)
  defined_symbols(${obj} defs)
  list(APPEND rt_defined ${defs})
endforeach()
foreach(obj IN LISTS RT_OBJECTS)
  undefined_symbols(${obj} symbols)
  foreach(sym IN LISTS symbols)
    if(sym MATCHES "${client_entry}")
      list(FIND rt_defined "${sym}" at)
      if(at EQUAL -1)
        message(SEND_ERROR "${obj} calls '${sym}', which no RT_OBJECTS object defines: its body escapes the allowlist")
        math(EXPR failures "${failures} + 1")
      else()
        message(STATUS "  ${sym}: defined in RT_OBJECTS")
      endif()
    endif()
  endforeach()
endforeach()

set(found_wake FALSE)
foreach(obj IN LISTS WAKE_OBJECTS)
  get_filename_component(name ${obj} NAME)
  if(name MATCHES "^wake\\.cpp\\.o(bj)?$")
    set(found_wake TRUE)
    # _GLOBAL_OFFSET_TABLE_ is the address table every position-independent
    # object references (sonora_platform is built PIC for the cab plugin): a
    # data symbol, no code behind it, so it cannot block or allocate.
    check_allowed(${obj} "wake_all's object" "^syscall$" "^__rtsan_(disable|enable)$"
                  "^_GLOBAL_OFFSET_TABLE_$")
  endif()
endforeach()
if(NOT found_wake)
  message(SEND_ERROR "common/platform's wake.cpp object was not among WAKE_OBJECTS")
  math(EXPR failures "${failures} + 1")
endif()

undefined_symbols(${CORE_LIB} core_symbols)
foreach(sym IN LISTS core_symbols)
  if(sym MATCHES "sonora::platform::")
    message(SEND_ERROR "engine/core references common/platform: ${sym}")
    math(EXPR failures "${failures} + 1")
  endif()
endforeach()

# Read whole and split on newlines by hand: a declaration's ';' would split
# it again as a CMake list, so the count is kept in a plain counter.
file(GLOB_RECURSE headers ${PLATFORM_INCLUDE}/*.h)
set(n_rt 0)
set(n_wake 0)
foreach(h IN LISTS headers)
  file(READ ${h} text)
  string(REPLACE ";" "," text "${text}")
  string(REPLACE "\n" ";" lines "${text}")
  foreach(line IN LISTS lines)
    string(STRIP "${line}" line)
    if(line MATCHES "SONORA_RT" AND NOT line MATCHES "^//" AND NOT line MATCHES "^#")
      math(EXPR n_rt "${n_rt} + 1")
      if(line MATCHES "wake_all\\(")
        math(EXPR n_wake "${n_wake} + 1")
      endif()
    endif()
  endforeach()
endforeach()
if(NOT n_rt EQUAL 1 OR NOT n_wake EQUAL 1)
  message(SEND_ERROR "common/platform must declare exactly one SONORA_RT function, wake_all; found ${n_rt}")
  math(EXPR failures "${failures} + 1")
endif()

if(failures GREATER 0)
  message(FATAL_ERROR "${failures} reachability violation(s)")
endif()
message(STATUS "rt reachability: ok (allowlist held; wake_all is the only common/platform symbol on the audio thread's path)")

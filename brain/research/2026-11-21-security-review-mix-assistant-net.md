# Security review: Mix Assistant network, key and runner (2026-11-21)

Read-only review of code merged on main: #1099 (`assistant/src/net/`,
`FileKeyStore`, `default_key_path()`, `tools/check-deps.sh`), `assistant/src/core`
(`parse_reply`, `build_request`), #1104 (`ui/qt/assistant/`: `claude_job`,
`AssistantRunner`, hookup) and #1100 (`mix_assist_service`, `feature_extract`).
No network request was made. Line numbers are on main at 12275497d.

## Findings

### 1. Blocking: SIGPIPE can kill the UI during an upload

`assistant/src/net/socket_transport.cpp:79` (`SSL_write` over a plain socket BIO).
The socket has no `MSG_NOSIGNAL` path and nothing in `ui/` ignores SIGPIPE
(grep for `SIGPIPE`/`SIG_IGN` in `ui/` finds nothing;
`common/platform/src/posix/process.cpp:278` resets SIGPIPE to default in
children). Scenario: the peer (API front end, proxy, middlebox) closes or resets
the connection while the request body (up to `max_request_bytes`) is still being
written, e.g. an early 413/400 then close -> the next `write()` inside OpenSSL
raises SIGPIPE -> the Sonora UI process dies instead of showing "API error".
Fix: ignore SIGPIPE once (transport init or the UI's `main`), or a socket BIO
that sends with `MSG_NOSIGNAL`; regression test with the loopback TLS server
closing after reading the head.

### 2. Non-blocking: name resolution is outside the deadline; shutdown joins it

`socket_transport.cpp:64` calls blocking `getaddrinfo` before the 30 s deadline
applies, and `ui/qt/assistant/assistant_runner.cpp:19-20` (`~AssistantRunner`:
`quit(); wait();`) joins the worker with a request in flight. Scenario: a broken
resolver (live USB, no network, DNS configured) -> resolver timeouts plus the
30 s TLS deadline -> closing Sonora hangs until both expire. Fix: bound
resolution by the deadline and let the destructor abandon the job instead of
joining it.

BACKLOG: `- [ ] assistant: bound getaddrinfo by the request deadline and do not join an in-flight Claude request on UI shutdown (security review 2026-11-21 #2)`

### 3. Non-blocking: an unframed reply cut at EOF is accepted

`assistant/src/net/http_wire.cpp` `response_complete(..., at_eof=true)` returns
true for a body with neither `Content-Length` nor chunked framing, and
`socket_transport.cpp:104` treats `SSL_ERROR_SYSCALL`/`SSL_ERROR_SSL` (EOF
without close_notify, which an on-path attacker can cause with a TCP FIN/RST)
as a clean end. Scenario: unframed 2xx body truncated by an injected FIN ->
handed on as complete. Low impact today: the API frames replies and truncated
JSON fails `parse_reply`. Fix: accept an unframed body only after
`SSL_ERROR_ZERO_RETURN`.

BACKLOG: `- [ ] assistant: accept an unframed HTTP body only after TLS close_notify, not on SSL_ERROR_SYSCALL/SSL (security review 2026-11-21 #3)`

## Checked and found sound

- TLS: no plain-text path; `SSL_VERIFY_PEER`; CA load failure refuses; SNI and
  `SSL_set1_host` set; TLS >= 1.2; verify result re-checked after the
  handshake; redirects not followed (3xx is non-2xx); `https://` only; a build
  without TLS returns `NoTls` before any socket.
- Header/CRLF: the key passes `header_safe` (rejects < 0x20 and 0x7f); URL
  host/path refuse CR/LF/space; extra headers are fixed config.
- DoS: response capped at `kMaxResponseBytes`; connect/read/write bound by one
  deadline; an overflowing `Content-Length` ends in a `split_response` refusal.
- Key: never logged (the log line has host, status, sizes) and the UI passes no
  log sink; file written via a 0600 `O_EXCL` temp + `fsync` + rename (no
  create-then-chmod window), directory 0700; a group/other-readable key file is
  refused on load; 4 KiB cap; never in argv or environment.
- Reply: only the four `kReplyOps`; ids must be in the bundle and the snapshot;
  gains within `kMinGainDb..kMaxGainDb`, pan -1..1, finite; title/reason
  <= 300 bytes valid UTF-8; then `plan_problem`. A track name carrying a prompt
  injection can at most choose among those bounded steps, which the operator
  previews before Apply.
- Data leaving the machine: names, levels, sends, measurements, insert names
  (allowed by ADR-0155 section 2); implicit hardware buses skipped; no audio,
  no file paths.
- Stale Apply: `engine/control/src/mix_assist_service.cpp:69` refuses a plan
  whose base revision is not current; undo reverts the compound as one step.
- Runner threading: the worker gets a copy of the job and never touches the key
  store; the answer is queued to the runner and dropped by Qt if it is gone; the
  ticket check drops cancelled answers.

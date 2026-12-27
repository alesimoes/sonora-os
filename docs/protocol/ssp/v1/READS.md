# ssp/1 read tools and resources (slice T2)

Every read is a view of the staged session the engine returns for
`agent.read` (the session file's JSON, `brain/specs/session-format.md`), so
a read sees this job's own pending changes, needs an open agent session
(`agent.begin` first; before it the refusal is `agent: no such agent
session`) and costs one engine request. Server code: `tools/agent/ssp/read_*`.

| Tool | Resource (first page) | Answers |
|---|---|---|
| `session.info` | | name, rate, format, key, counts |
| `session.read` | `ssp://session` | info and one line per strip (role, fader, pan, mute, solo) |
| `tracks.list` | `ssp://tracks` | kind, mono/stereo, inputs, monitor, folder, groups, VCAs, counts |
| `track.get` | | one track and its playlists |
| `regions.list` | | regions of a playlist: position, length, offset, gain, fades, and `channels` as `region.place` takes them |
| `sources.list` | `ssp://sources` | the audio files: `src:` id, path, channels, length, take, track |
| `groups.list` | `ssp://groups` | groups, VCAs, folders with members |
| `mixer.read` | `ssp://mixer` | per strip: fader, pan, sends, output, inserts with plug-in identity and the first parameters |
| `insert.get` | | one insert with every parameter value |
| `automation.read` | | one strip's lanes and their first points |
| `transport.read` | `ssp://transport` | saved loop, punch, rolls, count-off, record modes |
| `timeline.read` | `ssp://timeline` | tempo map and markers |
| `latency.report` | none | the playing plan's delay compensation and shortfall, the Master's latency and each present insert's latency per strip |

`latency.report` is the one read that is not a view of the session document:
the numbers are the engine's published state block (the ones the interface
draws), so the tool runs the engine's `latency.report` command through
`agent.command` (Full profile; Careful runs no command) and answers the
parsed report, `resource.latency_report.schema.json`. Strips are tracks, then
buses, then the Master, named `trk:N`, `bus:N`, `master` as `mixer.read`
names them; a strip's inserts are the present slots (`slot` 0 is A) with
`plugin`, `latency_frames` and `bypassed`. `compensation_frames` is what
every track is delayed by to line up with the slowest; a track's
`shortfall_frames` is how early it still arrives because compensation fell
short. `shortfall_frames` is reported for tracks only (it is the header's
`compensation_shortfall_frames`, an upper bound): on a bus or the Master 0
means unknown, not "no shortfall". The report describes the plan that is
playing, so an edit not yet republished is not in it. Refused while recording (every agent.command is), and refused with `latency.report: the engine state is not published yet` before the engine has published its state, never answered with zeros.

All carry `readOnlyHint: true`. The agent job's staged diff is `agent.diff`
(session provider), not repeated here.

Ids are opaque (ADR-0337): `trk:12`, `bus:60`, `vca:7`, `grp:3`, `fld:2`,
`pl:11` (playlist), `rgn:21`, `src:7`, `mrk:40`, `master`, and `ins:<strip number or
master>/<slot>` for an insert. The write tools take them as they are read; `reg:21`
and `mk:40`, the form of the reads before 2026-12-27, are still accepted.

## Bounds

A list answers `{"total", "offset", "next_offset", "items"}`; `next_offset`
is null on the last page. `limit` is at most 200 (100 for `mixer.read` and
`automation.read`); a page also stops at 48 KiB of JSON, so a page of
heavy items is shorter than `limit` and `next_offset` says where to go on.
A resource address takes the same page: `ssp://tracks?offset=50&limit=20`.
A 120-track session is three `tracks.list` pages. `mixer.read` shows 8
parameters per insert (`param_count`, `params_truncated`); `insert.get`
shows up to 512. `automation.read` returns `points` points per lane
(default 32, at most 512) with `point_count`.

## Gaps for the engine (no agent request reads these yet)

These have a schema in this directory but no provider, so they are not
offered; an engine request in `api/agent_control.h` (E1/E2) is the missing
piece.

- `catalog.list`, `presets.list`, `presets.get`: the installed plug-in
  catalogue (ids, kinds, mono/stereo, parameter ranges) and presets. The
  staged session names a plug-in but not what else could be inserted or the
  range of a parameter.
- `meters.read`: peak, RMS, short-term LUFS per strip. `agent.measure` is
  the only level request and measures the master at commit.
- `analysis.get`: reports an action tool produced.
- Live transport (playhead, playing, recording, armed tracks): the session
  file holds the settings only; `transport.read` says `live.available:
  false`. Record arm is engine state, not saved.
- Missing media: the document lists sources but not whether the files are
  there (the wire has a missing-media request the agent session cannot
  reach).
- The agent job's audit trail: kept in the engine, no request returns it.

# Plan: video.track - Video track: import, frame-accurate display

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-15
Grouped items: ships in ONE PR with video.timecode (the group's second half,
same feature branch). Optional post-launch work (ADR-0025). Verified
2026-11-15: nothing on origin/main implements it.

## 1. Goal and user experience  (architect)
The user imports one video file (File > Import Video). A video lane with a
thumbnail strip appears at the top of the Edit window, and a Video window shows
the frame under the playhead, locked to the transport: scrub, play and stop show
the exact frame for the timecode. An offset field nudges the video against the
timeline. The video's own audio is not played (import it as audio separately).
Out of scope: export with video, several videos, conforming, hardware video out.
Acceptance: a 25 fps burned-in-counter test clip parked at 00:00:10:00 shows
frame 250.

## 2. Design  (visual-designer)
Video window (resizable, aspect-locked, timecode overlay toggle) and the track
lane. Spec via `faceplate-design` in `docs/design/video.md`; reviewed before
slice D starts.

## 3. Contracts and integrations  (architect + owner engineer)
ADR-0256. New module `common/video`: `video_source.h` (`VideoSource`: open,
info{fps,frames,w,h}, `decode(frame_index, Frame&)`), `FrameCache`, a
`VideoDecoder` interface injected. Fake: `FakeVideoSource` whose pixels encode
the frame index. Model: `VideoRef{path,hash,offset_frames,fps}` in the session,
op `SetVideo` in its own header `op_video.h`. The file stays outside the
session folder (relative path); a missing file is a loud warning at open, never
a silent drop. The UI reads the transport position from the existing position
atomic; decoding never runs on the audio thread.
Reserved numbers: ADR 0256, protocol 85, session-file bump for the ref.
Acceptance: fake plus contract test (index round trip) pass.

## 4. DAW core  (rt-engineer)
N/A for the audio thread: video is read on a worker thread. Verify the
transport position is already exposed; if new code is needed on the core, the
slice is re-graded high and re-assigned.

## 5. Plugins, DSP, host  (dsp-engineer)
Real decoder `FfmpegVideoSource` behind the interface: LGPL libavcodec and
libavformat loaded dynamically, no GPL or non-free codecs (ADR-0004 licence
stance). Decode-ahead thread with a bounded cache; seek to keyframe then decode
forward. Paths: `common/video/src/ffmpeg_source.cpp`, package list in `iso/`.
UNVERIFIED (assumption): Debian's libav decodes H.264 and ProRes within our
licence stance and seeks frame-exactly at 1080p within one frame time on the
target CPU. Hand to the researcher: measure seek-and-decode latency and review
the licence before slice C starts.

## 6. UI  (ui-engineer)
Video window, track lane, offset field and import command, bound to
`VideoSource` and `SetVideo`. Regenerate and open the video scenes under
docs/images.
Acceptance: scrubbing shows the matching frame with the fake source.

## 7. Tests  (tester)
`common/video/tests/test_frame_cache.cpp`, `test_video_lock.cpp` (position to
frame index at every rate incl. 29.97df, with offset), op codec and undo,
session file with a missing video (warning, not dropped). Real decoder test on
a tiny generated clip, skipped loudly when libav is absent. A new `video`
module label wired in the root label function.

## 8. QA  (tester)
Import a clip; play, scrub, step; change offset; save, move the clip, reopen
(warning shown); undo the import.

## 9. Quality checks
No RT path. TSan and ASan nightly on the decode thread. Review focus: thread
hand-off, cache bound, licence of linked libraries. Docs: brain spec
`video.md`.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`. New operation in its own header.

## 11. Dependencies and order
Needs video.timecode slice A. Contract A first, then B, C, D, E in parallel,
integrator, one PR.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A contract: VideoSource, FakeVideoSource, VideoRef, SetVideo, ADR | driver-engineer | M | high | opus | plan-vv-a | timecode A | common/video, common/model |
| B design spec | visual-designer | S | low | haiku | plan-vv-b | main | docs/design |
| C ffmpeg decoder, cache, decode thread | dsp-engineer | L | med | sonnet | plan-vv-c | A | common/video/src, iso |
| D video window and track lane | ui-engineer | L | med | sonnet | plan-vv-d | A, B | ui |
| E tests and fixtures | tester | M | low | sonnet | plan-vv-e | A | common/video/tests |
Integrator: same as video.timecode.
Single PR title: video: timecode rates and session start, video track locked to the timeline

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| libav in-process or helper process? | in-process worker thread; helper only if the licence review says so |
| Codecs | H.264, ProRes, MPEG-4; others give a loud "unsupported" |
| Proxy files? | no; decode live, revisit if the measurement fails |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines

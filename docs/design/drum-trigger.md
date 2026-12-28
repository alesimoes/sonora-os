# AS Drum Trigger and the Drum Kit Maker (design spec)

Plan `planning/plans/dsp.drum_trigger.md`, ADR-0400. Parameter ids
and ranges are the plan's §3.2. Original drawing, theme tokens (`Theme.*`,
`face*` of `docs/design/faceplate-tonematch.md` §2.3); nothing traced, no
brand, artist or song name. Type is the theme's; no asset is added.

Two screens. The **faceplate** is where the mix happens, so the hits lead: a
wide strip shows what triggered and what did not. The **Kit Maker** is a tool
window in the family of Guitar Layer and Guitar Rebuild.

## 1. Faceplate (616 wide, in the 640 insert panel)

Mood: a one-unit rack drum module. Matte charcoal, a recessed dark display, one
green lamp per hit, few large knobs.

```
+--------------------------------------------------------------------------+
| AS Drum Trigger [KICK|SNARE|HI TOM|MID TOM|FLOOR]        (o) HIT  [ byp ]|  28
+--------------------------------------------------------------------------+
| KIT [Kit name        v]  1 layer, 4 takes            [Make a kit...]     |  32
+--------------------------------------------------------------------------+
|  0 |                                                                     |
|    |   #       #   #          #       #                                  |
| -24|---#-------#---#----------#-------#------------- threshold (drag) ---|  132
|    |   #   :   #   #    x     #   :   #        # triggered  : quiet      |
| -60|___#___:___#___#____x_____#___:___#___     x leakage    ! too soon   |
|      last 6 s                                   212 hits, 9 ignored      |
+--------------------------------------------------------------------------+
| DETECT                              | KEY                                |
| THRESH  REJECT  RETRIG [Set from    | [Off|Veto|Trigger]   KEY ==        |  104
|  (  )    (  )    (  )     track]    |  no key bus chosen                 |
+--------------------------------------------------------------------------+
| SAMPLE                                      | TIMING                     |
| LEVEL  DYN  REF  TUNE  LENGTH               | OFFSET  [+|-]  [Align]     |  104
|  (  )  (  ) (  ) (  )  (  )                 |  (  )  [Live|Aligned] 15 ms|
+--------------------------------------------------------------------------+
| LISTEN [Off|Sample|Rejected|Key]          TRACK ----------O KIT   100 %  |  44
+--------------------------------------------------------------------------+
```

- **Kit menu**: the kits of the kit folder by name (`drumkit::list_kits`), no file
  chooser; a damaged one is listed dimmed with its reason. Last line:
  `Other file...`. Where the state table says `Load...`, it is this menu.
- **Hit strip**: one bar per hit, height = level, colour plus a different shape
  per state (never colour alone). Hover: level, reason, time. Dragging the line
  moves `threshold`. Fed by the `hit_*` meters.
- **Mix** is a wide slider with words at its ends, not a knob: it is the control
  used most.
- `Set from track`: after 8 hits, proposes threshold (halfway, in dB, between
  the loud group and the quiet group), `ref_level` and shows both as ghosts on
  the strip; click again to take them. Off, with the reason, before 8 hits.
- `Align`: takes the suggested offset and polarity. Off until 8 hits.
- Aligned shows its latency in ms; Live shows "sample about N ms late".
- Double-click resets a knob; the value under it is typable.

| State | Look |
|---|---|
| No kit | kit row: "No kit loaded: the track passes unchanged." `Make a kit...` highlighted, sample controls dimmed |
| Kit failed | the same row in `faceCaution` with the loader's sentence and `Load...` |
| Kit has no snare | SNARE selected: "This kit has no snare." track passes |
| No signal | "Play the track to see its hits." in the strip |
| Key chosen, plugin set to Off | "Key bus connected, not used." |
| Veto or Trigger without a key | `faceCaution`: "Choose a key bus on the insert." |

## 2. Drum Kit Maker (window, minimum 960 x 600)

```
+----------------------------------------------------------------------------+
| Drum Kit Maker                                                     [Close] |
+----------------------------------------------------------------------------+
| SOURCE  file name                              [Choose file] [Use track]   |
|  ~~~~~~~~~[======= region =======]~~~~~~~~~~~~~~~~~~~~~  [Whole song]      |
|  This is: (o) Song  ( ) Drums only  ( ) Kick / Snare / each tom only       |
|  Separator: installed name  [NC model]                          [Analyze]  |
+------------------------------------------+---------------------------------+
| [ KICK 14 ] [ SNARE 6 ] (1) sort: best   | SELECTED HIT                    |
|  *  91 Good    0:41.2  ~~|\_____         |   ~~~|\  waveform, shaded where |
|  *  84 Good    1:02.7  ~~|\____          |      | \____ the next hit starts|
|  *  composite of 14     ~|\_______       |  Free tail          310 ms      |
|  -  62 Usable  1:03.1  ~~|\__            |  Other instruments  low         |
|       guitar under it                    |  Cymbals            some        |
|  x  31 Poor    1:03.2  ~~|\_             |  Clipping           none        |
|       next kick after 68 ms              |  [Play] [In song] [Loop with..] |
|                                          |  [Accept A]      [Reject R]     |
+------------------------------------------+---------------------------------+
| KIT  name [__________]                    Kick: [this hit v]              |
|                                           Snare: [this hit v]              |
| Kept on this computer and in sessions that use it. Releasing music with    |
| hits from someone else's recording may need their permission.              |
|                                              [Save]  [Save and load]       |
+----------------------------------------------------------------------------+
```

(1) The drums this source was searched for: kick and snare, or the one drum it
is said to hold. The files tab lists all five.

**Each piece is one hit by default**: the best kept one is marked "in the kit",
and Enter puts the selected hit there. The Kit row reads `Kick: this hit |
composite | set`; composite is off until chosen.

**WAV hits**: `[Add WAV hit...]` beside `Choose file` adds a file straight to the
kick, the snare or a tom, plays it, and needs no Analyze. With only WAV hits the list
shows them by file name, without score or verdict.

`*` kept (accepted, or suggested in a lighter tone), `-` not kept, `x`
rejected. The reason is always on the row: a score alone teaches nothing.

`In song` plays 2 s of the original around the hit, so the ear can judge what
was lost. Playing goes through the preview voice; while a take records the
buttons are off with that reason.

| Key | Action |
|---|---|
| Up / Down | previous / next hit, plays it |
| Space | play / stop |
| O | in song |
| A / R | accept / reject, then the next hit |
| U | back to suggested |
| Tab | next drum |
| Ctrl+Z | undo in this window |
| Esc | stop, then close (asks when there are unsaved choices) |

| State | Message |
|---|---|
| Empty | "Choose a song, a drum track or a solo drum passage. Solo drums give the best kit." |
| Song, no separator | caution, before Analyze: "No separator installed. Hits will have other instruments in them; the snare will probably not be usable." |
| Analyzing | step and progress (Separating, Finding hits, Measuring), `Stop`; separating a song takes minutes |
| Few hits | "3 snare hits, none clean. Try another region with fewer cymbals, or a drums-only file." The kick can still be saved |
| Mastered song, one level | "All hits are about as loud: one layer." |
| Not enough memory | the command's sentence, with "use a shorter region" |
| Failed | held notice with the reason, choices kept |
| Saved | "Saved. 'Save and load' puts it on <track>." |

The verdict word follows the plan's limits: a hit cut from a mix without a
separator never reads Good.

## 3. Words

English and Portuguese in the window's text table: Kick / Bumbo, Snare / Caixa,
High tom / Tom agudo, Mid tom / Tom medio (with accent), Floor tom / Surdo,
Accept / Aceitar, Reject / Rejeitar, In song / Na musica (with accent in the
table), Make a kit / Criar kit, Leakage / Vazamento, Align / Alinhar.

## 4. Unmeasured

The cost of the hit strip (one item, at most 10 updates a second, 6 s of bars)
in the UI process; whether four colours plus shapes read at 1280x720.

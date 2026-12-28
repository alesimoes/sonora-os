# Faceplates: the classic heads in AS Amp and their cabinets in AS Cab

Mockup: open `index.html` in a browser (no server, no network). Query keys:
`?view=head|cab&head=razor&theme=classic|modern&cab=slant&speaker=0&mic=0&pos=1&grille=1&check`.
Control tables: `heads.md`, `cabinets.md`. Plan: `planning/plans/native-classic-heads.md`.

Everything is original vector drawing made for Sonora (licence: the project's,
GPL-3.0-or-later). System fonts only (Liberation Sans, then DejaVu Sans; both
freely licensed). No brand, logo, model number or artist name; no image was
traced, copied or committed.

## Names

| Id | Name | State |
|---|---|---|
| razor, brass, crown, anvil, chime | Razor, Brass, Crown, Anvil, Chime | the plan's |
| bulwark, forge, ember, apex | Bulwark, Forge, Ember, Apex | the approved plan's |

The approved plan and ADR-0417 (`feat/classic-heads`) came after the first
version of these drawings. **Where they differ, the contract wins**; the plan's
section 2 lists the differences (parameter ids, three channels on Bulwark and
Apex, three tone knobs on Ember, fewer strip controls). The mockup carries the
contract's names, cabinets, speakers, places and distance default; the head
panels still show the first control sets.

Names live in `heads.js` (`HEADS`) and `cabs.js`.

## Layout

- Face 900 px wide at 1x, the existing faceplate design width. Head art 314 px,
  studio strip 74 px (Anvil adds a 56 px rear strip); tallest view 456 px.
- Cabinet view 900 x 560.
- Both fit the insert panel at 1280x720. Below 900 px the face scales as one
  piece (`FaceplateView`).
- Order on a head: shell, front (grille or metal with our name plate), the
  control panel, then the strip with the controls no real head has (voice,
  input, gate, tight, sag, mix, output, normalise, and depth/bright where the
  head has none of its own). Strip controls keep the same order on every head.
- Modern theme: same geometry, flat shell (no grain, no corner caps), front
  `#2b2d32` (Anvil `#777d85`); Ember keeps its light shell.

## Control kinds and sizes (px at 1x)

| Kind | Size | Hit target |
|---|---|---|
| Panel knob (`FaceKnob`) | 40; 32 (Anvil, Anchor power); 30 (Vector); 28 (Anchor tone) | the circle, never under 28 |
| Ember knobs, pointer | 46, 38 | same |
| Strip knob | 30 | 30 |
| Bat toggle / rocker / latch button | art 18-32 | 24 x 36 |
| Cabinet segmented buttons | 105 x 28, 84 x 28 | same |
| Slider | track 4, handle 16 | width x 24 |
| Legends | 10 px bold; 8-9 px secondary; 7 px scale figures | - |

Every graphic control takes keyboard focus (arrows, Space); the microphone is
also reachable through the position and microphone buttons.

## Colour tokens

`tokens.js` is the source: `tolex`, `tolex-grain`, `front`, `mesh`, `trim`,
`panel`, `panel-ink`, `panel-line`, `knob`, `knob-cap`, `knob-edge`, `pointer`,
`piping`, `legend`, `legend-dim`, `jack`, `lamp`, `lamp-green`, `lamp-blue`,
`lamp-amber`, `strip`, `strip-ink`, `strip-accent`.

## What the engineers build

ui-engineer:
1. Face variants chosen by `voice` (one table per head; do not grow
   `plugin_face_racks.cpp`). New parts: head shell, front textures (grain,
   mesh, lattice, weave, tread; paint them once into a cached image), jack,
   rocker.
2. Cabinet view: drawing from `CABS`-like data (mm sizes, speaker count,
   angled, open), grille toggle (view state, not a parameter), mic drag with
   snap to five radii (the catalogue's radii), distance
   slider with side view, speaker plate, response graph (20 Hz - 20 kHz log,
   +12 / -36 dB, redrawn within one frame).
3. Decorative items (standby, input jacks, foot switch, lamps) are not
   parameters; give them no hover and no tab stop in the product. The power
   switch is bypass.

dsp-engineer:
1. Confirm the new parameters in `heads.md` (several go beyond the plan) and
   the `distance` range in `cabinets.md`.
2. Publish the model's magnitude response for the graph. `response.js` only
   imitates it for the mockup; its figures are not a voicing.

## Checked

`index.html?check` in headless Chrome 1x: 118 views (9 heads x 2 themes, 5
cabinets x 4 microphones x 5 positions), 0 texts overlapping another text, a
control, or leaving the panel. Screens looked at at 1280x720.

## Unverified

- Fonts in the application (Qt may pick another face; re-run the overlap check
  there), DPI scaling above 1x, render cost of the textures and of redrawing the
  graph while dragging. Nothing was built.
- Modern theme: overlap check only, not looked at.
- Head fronts and panels, by how they were checked (proportion and order only):
  - public photo or maker manual: Brass, Razor (panel order from the manual,
    panel colour from a photo), Anvil (manual front view), Forge (maker photo),
    Ember (photo).
  - partly: Crown (photo of a sibling two-channel model; order of the
    master-volume row is from memory), Chime (photo of the combo front only; its
    control panel is from memory).
  - **from memory only**: Bulwark and Apex. No maker manual or photo could be
    fetched. Treat their control sets and colours as a sketch. Bulwark's real
    unit may have a third channel and a graphic equaliser, which are not drawn.
- Cabinet proportions (they only shape the drawing).

Differences from the first draft of the plan: Brass has its four inputs on the
right (the photo shows so); Razor's panel is light silver; the drawings are in
this folder.

Looked at, not stored in the repository: the Peavey 6505 owner's manual and the
Mesa 90s Dual Rectifier manual (links in the research note), the Rivera
Knucklehead Tre page on rivera.com, and Wikimedia Commons / Wikipedia photos of
a 1959SLP head, a JCM800 stack, an AC30, a Tiny Terror head, an Orange
AD30/PPC412 stack and a 6505 stack.

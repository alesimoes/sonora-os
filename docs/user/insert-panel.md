# Insert panel

## What it is

The generic Insert panel shows the controls of a plug-in insert. Before, each
control sat in a cell of fixed height, so a long list of choices (the delay's
18 note values) spilled over the rows around it and names were cut off. Now
each cell is as tall as what is in it (ADR-0304).

## How to use it

- **Cells.** A cell holds the name, the control and the readout. A long name
  wraps to two lines; only then is it cut, and hovering shows it whole. A
  readout is never cut: the cells of a section widen for the widest readout
  shown, up to 132 px.
- **Columns.** Cells fill the section in equal columns, at least 88 px wide
  each. A choice takes a whole row.
- **Sections.** Click a section heading to fold or unfold it. Sonora
  remembers which sections you folded, per plug-in kind.
- **Choices.** A choice with at most 6 steps and at most 30 label characters
  in all is drawn as segments. Anything longer is a drop-down: it shows the
  current label, opens a list over the panel, and steps with Up, Down or the
  mouse wheel.
- **Help.** A plug-in with a faceplate has a **?** in the title row. It opens
  a window over the whole application with what the plug-in is, how to use it
  step by step, every control with its range and default, the technical
  details (algorithm, latency, quality modes) and a drawing of its circuit.
  Esc or Close shuts it; the panel is unchanged. The same pages are on the
  public site, https://sonoraos.web.app (a copy is at
  https://alesimoes.github.io/sonora-os/).
- **Width.** Drag the panel's left edge. The width is kept between 360 and
  720 px (456 px by default) and is remembered.

## Limits

- Width and folded sections are interface preferences, not part of the
  session. They do not change when you open another session.
- The name always sits above its control, never beside it.
- No hint exists yet to collapse a section by default.

## What it does not do

- It does not change any parameter, range or plug-in. It only lays out what
  the plug-in already reports.

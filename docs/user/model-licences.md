# Model licences and the "NC model" label

## What it is

Some neural models and datasets are free to use only for personal,
non-commercial work. The owner's rule (2026-11-20) allows them on the owner's
own machine, with strict labelling (ADR-0321). This page is the policy as it
stands on main. Files you import yourself are covered in
[Shared tone library](tone-library.md).

## The rules

- A non-commercial model is marked `use: personal_non_commercial` on its model
  card.
- Its weights are a per-machine asset. They are never committed to git, never
  in a distributed image and never uploaded. The image build fetches only
  cleared weights. The build check refuses such a model in anything that ships.
- Wherever such a model took part, the report or window shows the label
  **NC model** and the model's name.
- Data with a licence we do not know counts as excluded, not allowed. A model
  with no readable card counts as non-commercial.
- Code with no licence at all stays out of the tree.

## Limits

- No non-commercial model ships today, so you do not see the label yet. The
  label comes with the first one.
- Handing the image to anyone else, or selling it, first means removing or
  replacing every such asset with a cleared one.

## What it does not do

- It is not legal advice. It records what the model's authors published.
- It does not make a non-commercial model usable in a shared or sold image.

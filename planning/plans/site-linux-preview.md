# Plan: site-linux-preview - publish the Linux package for download

Status: approved (owner, 2026-12-13)
Written by: coordinator   Dispatched by: coordinator

- Goal: the site's Download page links to the Linux `.deb`, tarball and SHA256SUMS.
- Files: GitHub pre-release `preview-2026-12-13` (not a `v*` tag, so
  release-packages.yml does not run). Built from f1b0e6e77 on the owner's
  machine under a neutral path, so no shipped file carries local paths.
- Site: `site/` here and the generator in the separate site folder.
- Out of scope: stick image, Windows setup, signing, apt repository.
- Done: links answer 200; downloaded checksums match.

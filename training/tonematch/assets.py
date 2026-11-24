# SPDX-License-Identifier: GPL-3.0-or-later
"""The fitted model as a session asset (ADR-0323 section 2).

`<session>/assets/tonematch/<sha256>.nam` and `<sha256>.card.json`, the sha
being that of the .nam's bytes. Content-addressed: the same sha is never
rewritten, and a file is written whole to a temporary name and renamed, so a
cancel or a crash leaves either the complete asset or none. The relative
paths are exactly what plugins/native/tonematch's `validate_asset` accepts.
"""
import hashlib
import json
import os

ASSET_DIR = "assets/tonematch"


def sha256_bytes(data):
    return hashlib.sha256(data).hexdigest()


def model_relative_path(sha):
    return f"{ASSET_DIR}/{sha}.nam"


def card_relative_path(sha):
    return f"{ASSET_DIR}/{sha}.card.json"


def _write_atomic(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + ".part"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, path)


def store_model(session, nam_path):
    """Copies a .nam into the session by content address; returns (sha256, relative path)."""
    with open(nam_path, "rb") as f:
        data = f.read()
    sha = sha256_bytes(data)
    dest = os.path.join(session, model_relative_path(sha))
    if not os.path.exists(dest):
        _write_atomic(dest, data)
    return sha, model_relative_path(sha)


def store_card(session, sha, card):
    dest = os.path.join(session, card_relative_path(sha))
    if not os.path.exists(dest):
        _write_atomic(dest, (json.dumps(card, indent=1) + "\n").encode("utf-8"))
    return card_relative_path(sha)

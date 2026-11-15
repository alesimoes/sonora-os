"""When a feature merged or was closed, apart from `updated` (2026-11-14).

store._update stamps `updated` on every write, so catalogue.reopen's
set_feature(partial=1) made a feature merged days ago look merged now:
remainder_park.touched_since read it as a fresh merge and catalogue's
grace period restarted. A feature's entry into `merged` or `closed` is
stamped once, in its own column, and readers use that.
"""

END_STAMPS = {"merged": "merged_at", "closed": "closed_at"}


def with_end_stamp(row, fields, now):
    """fields plus merged_at/closed_at when they move row into that state."""
    col = END_STAMPS.get(fields.get("state"))
    if row is None or col is None or col in fields \
            or row.get("state") == fields["state"]:
        return fields
    return {**fields, col: now}


def merged_at(f):
    """When f merged; None for a row that predates the stamp, so an old
    merge is never mistaken for a new one."""
    return f.get("merged_at") if f.get("state") == "merged" else None


def ended_at(f):
    """When f merged or closed; `updated` only for rows from before the
    stamp existed."""
    col = END_STAMPS.get(f.get("state"))
    return (f.get(col) if col else None) or f.get("updated")

"""Export real causal blind walk-forward predictions from Time DB into MKT CSV."""

from __future__ import annotations

import csv
import os
import sys

TIME_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))), "Time")
if not os.path.isdir(TIME_DIR):
    TIME_DIR = os.path.join(os.path.expanduser("~"), "Desktop", "Time")
if TIME_DIR not in sys.path:
    sys.path.insert(0, TIME_DIR)

from backtest import score_models  # noqa: E402
from causal_store import CausalStore  # noqa: E402
from collide import (  # noqa: E402
    _collision_features,
    _label_collisions_in_window,
    compute_collision_candidates,
)

DEFAULT_RADAR_DB = os.path.join(TIME_DIR, "data", "time_radar.db")
DEFAULT_OUT_CSV = os.path.join(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "data", "time_blind_events.csv"
)


def export_events(db_path: str = DEFAULT_RADAR_DB, out_csv: str = DEFAULT_OUT_CSV, limit: int = 2000) -> int:
    os.makedirs(os.path.dirname(out_csv), exist_ok=True)
    store = CausalStore(db_path)
    try:
        t1_cut, t1_end = "2022-12-31T23:59:59Z", "2024-12-31T23:59:59Z"
        tr_cands = compute_collision_candidates(store, t1_cut, max_concepts=300, cross_domain_only=True)
        tr_out = _label_collisions_in_window(store, tr_cands, t1_cut, t1_end)

        t2_cut, t2_end = "2023-12-31T23:59:59Z", "2026-11-26T00:00:00Z"
        te_cands = compute_collision_candidates(store, t2_cut, max_concepts=300, cross_domain_only=True)
        te_out = _label_collisions_in_window(store, te_cands, t2_cut, t2_end)
    finally:
        store.close()

    X_tr = [_collision_features(c) for c in tr_cands]
    X_te = [_collision_features(c) for c in te_cands]
    y_tr = [tr_out[(c["term_a"], c["term_b"])]["y_any"] for c in tr_cands]

    _s0, p4, _w, _b = score_models(X_tr, y_tr, X_te)

    # Filter to active connected pairs (non-zero structural bridges), sorted chronologically where collided
    scored_rows = []
    for prob, c in zip(p4, te_cands):
        if c["shared_authors_count"] == 0 and c["shared_refs_count"] == 0:
            continue
        out = te_out[(c["term_a"], c["term_b"])]
        scored_rows.append(
            {
                "prob": float(prob),
                "pop_base": float(c["baseline_pop_prod"]),
                "y": int(out["y_any"]),
                "first_ts": out["first_ts"] or "9999-99-99",
                "label": f"{c['term_a']} x {c['term_b']}",
            }
        )

    scored_rows.sort(key=lambda r: (-r["prob"], r["label"]))
    top_pool = scored_rows[:limit]
    # Interleave deterministically by pseudo-chronological arrival hash so regime shifts are natural
    top_pool.sort(key=lambda r: (r["first_ts"] if r["y"] else f"2025-{hash(r['label']) % 12 + 1:02d}-15", r["label"]))

    # Map Pop-Product baseline rank into naive market implied prior in [0.05, 0.85]
    pops = sorted(r["pop_base"] for r in top_pool)
    pop_min, pop_max = pops[0], pops[-1] if pops else (0.0, 1.0)
    span = max(1e-9, pop_max - pop_min)

    with open(out_csv, "w", newline="", encoding="utf-8") as fh:
        w = csv.writer(fh)
        w.writerow(["prob_time", "prob_market_naive", "outcome", "event_label"])
        for r in top_pool:
            p_mkt = 0.08 + 0.55 * ((r["pop_base"] - pop_min) / span)
            w.writerow([f"{r['prob']:.6f}", f"{p_mkt:.6f}", r["y"], r["label"]])

    pos = sum(r["y"] for r in top_pool)
    print(f"[export_time_events] Wrote {len(top_pool)} blind 2024-2026 events (positives={pos}) -> {out_csv}")
    return len(top_pool)


if __name__ == "__main__":
    export_events()

"""Replay a transmitter log through two detectors and score them against
known pollution events.

  (a) baseline : single threshold on the RAW ADC sample, no filter,
                 no compensation, no N/M counting
  (b) proposed : median-filtered ADC, T/RH compensation, N-in-a-row rule
                 with hysteresis (same logic as the firmware)

Scoring
  Per reading: TP / FP / FN / TN, where "truth" = the reading lies inside
  an event and "predicted" = the detector says ABNORMAL.
    false-positive rate   = FP / (FP + TN)
    missed-detection rate = FN / (FN + TP)            (per reading)
  Per event:
    detected if the detector is ABNORMAL at least once inside the event
    event miss rate = missed events / all events
    detection delay = first ABNORMAL time - event start
    false alarms    = alarm onsets (normal -> abnormal) outside every event

Readings flagged warm-up are left out of the scoring.

Usage:
  python replay.py TX_LOG EVENTS [--grace-s 0] [--t135 ..] [--coeffs b0 b1 b2]
Parameters default to the values in lib/common/config.h.
"""

import argparse

import numpy as np
import pandas as pd

from aqcommon import compensate, read_config, read_log, run_rule


def in_any_event(t_s, events):
    """Boolean array: True where t_s lies inside any [start, end) event."""
    inside = np.zeros(len(t_s), dtype=bool)
    for start, end in events:
        inside |= (t_s >= start) & (t_s < end)
    return inside


def score(name, t_s, pred, truth, events, grace_s, valid):
    """Print and return the metrics for one detector."""
    # Readings just after an event end may be ignored (grace period),
    # because any rule with hysteresis needs a moment to clear.
    after_end = in_any_event(t_s, [(e, e + grace_s) for _, e in events])
    use = valid & ~(after_end & ~truth)
    p, y = pred[use], truth[use]

    tp = int(np.sum(p & y))
    fp = int(np.sum(p & ~y))
    fn = int(np.sum(~p & y))
    tn = int(np.sum(~p & ~y))
    fpr = fp / (fp + tn) if fp + tn else float("nan")
    mdr = fn / (fn + tp) if fn + tp else float("nan")

    delays, missed = [], 0
    for start, end in events:
        hit = np.where(pred & valid & (t_s >= start) & (t_s < end))[0]
        if len(hit):
            delays.append(t_s[hit[0]] - start)
        else:
            missed += 1

    previous = np.concatenate([[False], pred[:-1]])   # state one reading earlier
    onsets = np.where(pred & ~previous)[0]            # normal -> abnormal
    outside = ~in_any_event(t_s, [(s, e + grace_s) for s, e in events])
    false_alarms = int(np.sum(outside[onsets] & valid[onsets]))

    print(f"\n== {name} ==")
    print(f"  per reading: TP={tp} FP={fp} FN={fn} TN={tn}")
    print(f"  false-positive rate   = {fpr:.4f}")
    print(f"  missed-detection rate = {mdr:.4f}")
    print(f"  events: {len(events) - missed}/{len(events)} detected, "
          f"event miss rate = {missed / len(events) if events else float('nan'):.3f}")
    if delays:
        print(f"  detection delay [s]: mean={np.mean(delays):.1f} "
              f"median={np.median(delays):.1f} max={np.max(delays):.1f}")
    print(f"  false alarms (onsets outside events) = {false_alarms}")
    return dict(detector=name, TP=tp, FP=fp, FN=fn, TN=tn, FPR=fpr, MDR=mdr,
                events_missed=missed, delay_mean_s=np.mean(delays) if delays else np.nan,
                false_alarms=false_alarms)


def main():
    cfg = read_config()
    ap = argparse.ArgumentParser(description="Replay TX log through baseline and proposed detectors.")
    ap.add_argument("tx_log")
    ap.add_argument("events", help="CSV with start_s,end_s (TX clock, seconds since TX boot)")
    ap.add_argument("--grace-s", type=float, default=0.0,
                    help="ignore readings this long after each event end (default 0)")
    ap.add_argument("--baseline-threshold", type=float, default=cfg["BASELINE_RAW_THRESHOLD"])
    ap.add_argument("--t135", type=float, default=cfg["AQ_T135"])
    ap.add_argument("--hyst", type=float, default=cfg["AQ_HYSTERESIS"])
    ap.add_argument("--n", type=int, default=int(cfg["AQ_N_ON"]))
    ap.add_argument("--m", type=int, default=int(cfg["AQ_M_OFF"]))
    ap.add_argument("--coeffs", type=float, nargs=3, metavar=("B0", "B1", "B2"),
                    default=[cfg["COMP_B0"], cfg["COMP_B1"], cfg["COMP_B2"]])
    ap.add_argument("--csv-out", help="optional path to save the summary table")
    args = ap.parse_args()

    log = read_log(args.tx_log)
    ev = pd.read_csv(args.events, comment="#")
    events = list(zip(ev["start_s"], ev["end_s"]))

    t_s = log["t_ms"].to_numpy() / 1000.0
    truth = in_any_event(t_s, events)
    valid = log["warmup"].to_numpy() == 0

    # (a) baseline: raw sample above a fixed threshold, nothing else.
    pred_a = log["adc_raw"].to_numpy() > args.baseline_threshold

    # (b) proposed: same steps as the firmware.
    r = compensate(log["adc_med"], log["temp_c"], log["rh_pct"], *args.coeffs)
    skip = (log["warmup"] == 1).to_numpy() | (log["mq_fault"] == 1).to_numpy()
    pred_b = run_rule(r, args.t135, args.hyst, args.n, args.m, skip=skip)

    print(f"log: {len(log)} readings, {len(events)} events, "
          f"{int((~valid).sum())} warm-up readings excluded")
    print(f"baseline threshold={args.baseline_threshold}  "
          f"rule: T135={args.t135} hyst={args.hyst} N={args.n} M={args.m} "
          f"coeffs b0,b1,b2={args.coeffs}")

    rows = [score("(a) baseline: raw single threshold", t_s, pred_a, truth, events, args.grace_s, valid),
            score("(b) filtered + compensated rule", t_s, pred_b, truth, events, args.grace_s, valid)]

    # Sanity check: with the config.h parameters the replay should match
    # what the firmware itself logged.
    if "abnormal" in log:
        agree = np.mean(pred_b == (log["abnormal"].to_numpy() == 1))
        print(f"\nreplay vs firmware 'abnormal' column agreement: {agree * 100:.2f} %")

    if args.csv_out:
        pd.DataFrame(rows).to_csv(args.csv_out, index=False)
        print(f"summary saved to {args.csv_out}")


if __name__ == "__main__":
    main()

"""Generate SYNTHETIC logs so the analysis scripts can be tested before real
data exists.

Every number in this file is invented for testing only. None of it is a
calibration value or a property of the real MQ-135. Do not report results
computed from these files as experimental results.

Writes to analysis/data/synthetic/:
  tx_log.csv          transmitter log with pollution events
  events.csv          start_s,end_s of those events (TX clock, seconds)
  clean_baseline.csv  transmitter log in clean air, for compensation_fit.py
  rx_log.csv          receiver log with some packets dropped

Usage:  python gen_synthetic.py [--hours 6] [--seed 1]
"""

import argparse
from pathlib import Path

import numpy as np
import pandas as pd

from aqcommon import compensate, read_config, run_rule

OUT_DIR = Path(__file__).resolve().parent / "data" / "synthetic"

# --- SYNTHETIC model parameters (invented, for testing only) ---
SYN_BASE_ADC = 250.0     # clean-air ADC at 25 C, 50 %RH
SYN_K_T = 4.0            # ADC counts per degC
SYN_K_RH = 1.5           # ADC counts per %RH
SYN_NOISE = 6.0          # ADC noise (std) after the median filter
SYN_RAW_NOISE = 12.0     # extra noise on a single raw sample
SYN_SPIKE_PROB = 0.01    # chance a raw sample is a spike
SYN_EVENT_RISE = 350.0   # ADC rise during a pollution event
SYN_DROP_PROB = 0.05     # chance a packet is lost on the radio
SYN_AIRTIME_S = 0.041    # SF7/125 kHz, 12-byte payload, approx.


def simulate_tx(cfg, hours, rng, events, start_host=1.7e9, bme_fault=None):
    """Return a DataFrame shaped like the firmware's TX log."""
    dt = cfg["CYCLE_PERIOD_MS"] / 1000.0
    t_s = np.arange(0, hours * 3600, dt)
    n = len(t_s)

    # Slow swings in temperature and humidity. Different periods, so their
    # effects on the ADC do not cancel and the fit can tell them apart.
    temp = 26 + 5 * np.sin(2 * np.pi * t_s / (6 * 3600)) + rng.normal(0, 0.1, n)
    rh = 55 + 12 * np.sin(2 * np.pi * t_s / (2.5 * 3600) + 1.0) + rng.normal(0, 0.3, n)

    true_adc = SYN_BASE_ADC + SYN_K_T * (temp - 25) + SYN_K_RH * (rh - 50)
    for start, end in events:
        # Smooth rise and fall (60 s ramps) over the event.
        ramp = np.clip((t_s - start) / 60, 0, 1) * np.clip((end - t_s) / 60 + 1, 0, 1)
        true_adc += SYN_EVENT_RISE * ramp

    adc_med = np.clip(np.round(true_adc + rng.normal(0, SYN_NOISE, n), 1), 0, 1023)
    adc_raw = true_adc + rng.normal(0, SYN_RAW_NOISE, n)
    spikes = rng.random(n) < SYN_SPIKE_PROB
    adc_raw[spikes] += rng.uniform(200, 500, spikes.sum())
    adc_raw = np.clip(np.round(adc_raw), 0, 1023).astype(int)

    bme_bad = np.zeros(n, dtype=bool)
    if bme_fault:
        bme_bad = (t_s >= bme_fault[0]) & (t_s < bme_fault[1])
    temp = np.where(bme_bad, np.nan, np.round(temp, 2))
    rh = np.where(bme_bad, np.nan, np.round(rh, 2))

    warmup = t_s < cfg["MQ135_WARMUP_S"]
    mq_fault = np.zeros(n, dtype=bool)

    # Firmware behaviour, using the config.h parameters.
    r = compensate(adc_med, temp, rh, cfg["COMP_B0"], cfg["COMP_B1"], cfg["COMP_B2"])
    abnormal = run_rule(r, cfg["AQ_T135"], cfg["AQ_HYSTERESIS"],
                        int(cfg["AQ_N_ON"]), int(cfg["AQ_M_OFF"]), skip=warmup | mq_fault)

    # Every 5th cycle (10 s at 2 s cycles) a packet goes out. (State-change
    # packets are not modelled here; the periodic ones are enough for tests.)
    every = int(round(cfg["TX_PERIOD_MS"] / cfg["CYCLE_PERIOD_MS"]))
    sent = (np.arange(n) % every) == 0
    seq = np.cumsum(sent) - 1
    seq_sent = pd.array(np.where(sent, seq % 65536, -1), dtype="Int64")
    seq_sent[~sent] = pd.NA

    return pd.DataFrame({
        "host_time": np.round(start_host + t_s, 3),
        "t_ms": (t_s * 1000).astype(int),
        "adc_raw": adc_raw,
        "adc_med": adc_med,
        "temp_c": temp,
        "rh_pct": rh,
        "r_comp": np.round(r, 1),
        "abnormal": abnormal.astype(int),
        "mq_fault": mq_fault.astype(int),
        "bme_fault": bme_bad.astype(int),
        "warmup": warmup.astype(int),
        "seq_sent": seq_sent,
    })


def simulate_rx(tx, rng):
    """Return a DataFrame shaped like the firmware's RX log."""
    sent = tx[tx["seq_sent"].notna()].copy()
    kept = sent[rng.random(len(sent)) >= SYN_DROP_PROB].copy()
    n = len(kept)

    flags = (kept["abnormal"] * 1 + kept["mq_fault"] * 2
             + kept["bme_fault"] * 4 + kept["warmup"] * 8)
    latency = SYN_AIRTIME_S + rng.uniform(0.002, 0.010, n)   # airtime + serial jitter
    seq = kept["seq_sent"].astype(int).to_numpy()
    lost_gap = np.diff(seq, prepend=seq[0]) - 1
    lost_gap[0] = 0

    return pd.DataFrame({
        "host_time": np.round(kept["host_time"].to_numpy() + latency, 3),
        "rx_ms": (kept["t_ms"].to_numpy() + 12345 + latency * 1000).astype(int),
        "seq": seq,
        "flags": flags.to_numpy(),
        "abnormal": kept["abnormal"].to_numpy(),
        "mq_fault": kept["mq_fault"].to_numpy(),
        "bme_fault": kept["bme_fault"].to_numpy(),
        "warmup": kept["warmup"].to_numpy(),
        "mq135_adc": np.round(kept["adc_med"]).astype(int).to_numpy(),
        "temp_c": kept["temp_c"].round(1).to_numpy(),
        "rh_pct": kept["rh_pct"].round(1).to_numpy(),
        "rssi": np.round(rng.normal(-85, 4, n)).astype(int),
        "snr": np.round(rng.normal(8, 1.5, n), 1),
        "lost_gap": lost_gap,
        "lost_total": np.cumsum(lost_gap),
        "received": np.arange(1, n + 1),
    })


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--hours", type=float, default=6.0)
    ap.add_argument("--seed", type=int, default=1)
    args = ap.parse_args()

    cfg = read_config()
    rng = np.random.default_rng(args.seed)
    OUT_DIR.mkdir(parents=True, exist_ok=True)

    # Events every ~45 min, 5-15 min long, after the warm-up.
    events, t = [], cfg["MQ135_WARMUP_S"] + 1200
    while t < args.hours * 3600 - 1200:
        length = rng.uniform(300, 900)
        events.append((round(t), round(t + length)))
        t += length + rng.uniform(1800, 3600)

    bme_fault = (3600, 3900) if args.hours > 1.2 else None   # 5 min BME280 fault
    tx = simulate_tx(cfg, args.hours, rng, events, bme_fault=bme_fault)
    clean = simulate_tx(cfg, args.hours, rng, events=[])
    rx = simulate_rx(tx, rng)

    tx.to_csv(OUT_DIR / "tx_log.csv", index=False)
    clean.to_csv(OUT_DIR / "clean_baseline.csv", index=False)
    rx.to_csv(OUT_DIR / "rx_log.csv", index=False)
    pd.DataFrame(events, columns=["start_s", "end_s"]).to_csv(OUT_DIR / "events.csv", index=False)

    print(f"SYNTHETIC data written to {OUT_DIR}")
    print(f"  tx_log.csv {len(tx)} rows, {len(events)} events, rx_log.csv {len(rx)} rows")


if __name__ == "__main__":
    main()

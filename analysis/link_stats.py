"""Radio link statistics from the receiver log.

  * PDR (packet delivery ratio) from sequence numbers:
        received / expected,  expected = span of sequence numbers seen.
    A large backwards jump in seq means the transmitter restarted; each run
    between restarts is counted separately. Packets lost before the first
    or after the last received packet cannot be seen.
  * RSSI and SNR statistics.
  * Latency, only if BOTH logs were captured with serial_log.py (which adds
    a PC host_time column): rx host_time - tx host_time for the same seq.
    The TX prints its row just before transmitting, so this includes the
    airtime, plus some USB-serial delay on both sides.

Usage:
  python link_stats.py RX_LOG [--tx-log TX_LOG]
"""

import argparse

import numpy as np
import pandas as pd

from aqcommon import read_log


def split_runs(seq):
    """Split the sequence list wherever the transmitter restarted.

    Returns a list of 1-D arrays of 'unwrapped' sequence numbers (65535 -> 0
    wrap-around is turned into 65536, 65537, ...)."""
    runs, current, offset = [], [int(seq[0])], 0
    for prev, s in zip(seq[:-1], seq[1:]):
        diff = (int(s) - int(prev)) % 65536
        if diff >= 0x8000:                 # jumped backwards: TX restarted
            runs.append(np.array(current))
            current, offset = [int(s)], 0
            continue
        if int(s) < int(prev):             # forward wrap-around
            offset += 65536
        current.append(int(s) + offset)
    runs.append(np.array(current))
    return runs


def describe(name, x):
    x = pd.Series(x).dropna()
    print(f"  {name}: mean={x.mean():.1f} std={x.std():.1f} min={x.min():.1f} "
          f"p5={x.quantile(0.05):.1f} median={x.median():.1f} max={x.max():.1f}")


def main():
    ap = argparse.ArgumentParser(description="PDR, RSSI/SNR and latency from RX log.")
    ap.add_argument("rx_log")
    ap.add_argument("--tx-log", help="TX log (needed for latency, with host_time)")
    args = ap.parse_args()

    rx = read_log(args.rx_log)
    if rx.empty:
        raise SystemExit("RX log has no packets")

    runs = split_runs(rx["seq"].to_numpy())
    received = sum(len(np.unique(r)) for r in runs)
    expected = sum(int(r.max() - r.min() + 1) for r in runs)
    print(f"packets received: {received}")
    print(f"packets expected (from seq span): {expected}")
    print(f"packets lost: {expected - received}")
    print(f"PDR = {received / expected:.4f}")
    if len(runs) > 1:
        print(f"note: {len(runs) - 1} transmitter restart(s) detected")
    if "lost_total" in rx:
        print(f"(firmware lost_total at end of log: {int(rx['lost_total'].iloc[-1])})")

    print("\nsignal:")
    describe("RSSI [dBm]", rx["rssi"])
    describe("SNR  [dB] ", rx["snr"])

    if args.tx_log:
        tx = read_log(args.tx_log)
        if "host_time" not in rx or "host_time" not in tx:
            print("\nlatency: not available (capture both logs with serial_log.py)")
            return
        if len(runs) > 1:
            print("\nlatency: skipped - TX restarted, sequence numbers are ambiguous")
            return
        sent = tx[tx["seq_sent"].notna()][["seq_sent", "host_time"]]
        sent = sent.rename(columns={"seq_sent": "seq", "host_time": "t_tx"})
        sent["seq"] = sent["seq"].astype(int)
        both = rx[["seq", "host_time"]].merge(sent, on="seq")
        lat_ms = (both["host_time"] - both["t_tx"]) * 1000
        print(f"\nlatency over {len(both)} matched packets:")
        describe("latency [ms]", lat_ms)


if __name__ == "__main__":
    main()

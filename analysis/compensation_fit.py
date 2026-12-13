"""Fit the compensation baseline B(T, RH) = b0 + b1*T + b2*RH by least
squares from a CLEAN-AIR transmitter log.

Only readings with valid T/RH, no MQ-135 fault and warm-up finished are
used. The script reports the standard deviation of the MQ-135 baseline
  * without compensation (spread around a constant)
  * with compensation    (spread of the fit residuals)
and prints the #define lines to paste into lib/common/config.h.

Usage:
  python compensation_fit.py CLEAN_TX_LOG [--plot out.png]
"""

import argparse

import numpy as np

from aqcommon import read_log


def main():
    ap = argparse.ArgumentParser(description="Least-squares fit of B(T, RH) from clean-air data.")
    ap.add_argument("tx_log", help="transmitter log recorded in clean air")
    ap.add_argument("--plot", help="save a before/after plot to this PNG file")
    args = ap.parse_args()

    log = read_log(args.tx_log)
    ok = ((log["warmup"] == 0) & (log["mq_fault"] == 0) & (log["bme_fault"] == 0)
          & log["temp_c"].notna() & log["rh_pct"].notna())
    d = log[ok]
    if len(d) < 10:
        raise SystemExit(f"only {len(d)} usable readings - record more clean-air data")

    y = d["adc_med"].to_numpy(dtype=float)
    t = d["temp_c"].to_numpy(dtype=float)
    rh = d["rh_pct"].to_numpy(dtype=float)

    # Design matrix: one column per coefficient [1, T, RH].
    X = np.column_stack([np.ones_like(t), t, rh])
    (b0, b1, b2), *_ = np.linalg.lstsq(X, y, rcond=None)

    resid = y - X @ np.array([b0, b1, b2])
    sd_without = np.std(y, ddof=1)        # constant baseline = mean
    sd_with = np.std(resid, ddof=3)       # 3 fitted parameters
    r2 = 1 - np.sum(resid ** 2) / np.sum((y - y.mean()) ** 2)

    print(f"usable readings: {len(d)} of {len(log)}")
    print(f"T range {t.min():.1f}..{t.max():.1f} C, RH range {rh.min():.1f}..{rh.max():.1f} %")
    print(f"fit: B = {b0:.3f} + {b1:.4f}*T + {b2:.4f}*RH   (R^2 = {r2:.3f})")
    print(f"baseline std without compensation: {sd_without:.2f} ADC counts")
    print(f"baseline std with compensation:    {sd_with:.2f} ADC counts")
    print(f"reduction: {(1 - sd_with / sd_without) * 100:.1f} %")
    print("\nPaste into lib/common/config.h (only if the fit is sound):")
    print(f"#define COMP_B0   {b0:.3f}f")
    print(f"#define COMP_B1   {b1:.4f}f")
    print(f"#define COMP_B2   {b2:.4f}f")
    print("Note: fit is only valid inside the T/RH range above.")

    if args.plot:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt

        x = d["t_ms"].to_numpy() / 3.6e6
        fig, ax = plt.subplots(2, 1, sharex=True, figsize=(9, 5))
        ax[0].plot(x, y - y.mean(), lw=0.8)
        ax[0].set_ylabel("ADC - mean")
        ax[0].set_title(f"Without compensation (std {sd_without:.1f})")
        ax[1].plot(x, resid, lw=0.8)
        ax[1].set_ylabel("ADC - B(T,RH)")
        ax[1].set_title(f"With compensation (std {sd_with:.1f})")
        ax[1].set_xlabel("time since TX start [h]")
        fig.tight_layout()
        fig.savefig(args.plot, dpi=120)
        print(f"plot saved to {args.plot}")


if __name__ == "__main__":
    main()

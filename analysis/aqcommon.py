"""Shared helpers for the analysis scripts.

* read_config()  - reads the numeric #defines from lib/common/config.h, so
                   the PC uses exactly the same parameters as the firmware.
* read_log()     - loads a TX or RX serial log (CSV, '#' lines are comments).
* compensate() / run_rule() - Python copies of the firmware logic in
                   lib/common/aq_logic.cpp. Keep the two in step.
"""

from pathlib import Path
import re

import numpy as np
import pandas as pd

CONFIG_H = Path(__file__).resolve().parent.parent / "lib" / "common" / "config.h"

# Matches lines like:  #define AQ_T135   512.0f   // comment
_DEFINE = re.compile(r"^\s*#define\s+(\w+)\s+(-?[0-9.]+)[fFuUlL]*\b")


def read_config(path=CONFIG_H):
    """Return {name: float} for every numeric #define in config.h."""
    values = {}
    for line in Path(path).read_text().splitlines():
        m = _DEFINE.match(line)
        if m:
            values[m.group(1)] = float(m.group(2))
    return values


def read_log(path):
    """Load a serial CSV log, skipping '#' comment lines.

    Works for raw firmware logs and for logs captured with serial_log.py
    (which adds a host_time column).
    """
    return pd.read_csv(path, comment="#", skipinitialspace=True)


def compensate(a135, temp_c, rh_pct, b0, b1, b2):
    """R = A135 - (b0 + b1*T + b2*RH). Where T or RH is missing (BME280
    fault) only the constant baseline b0 is used, as in the firmware."""
    a135 = np.asarray(a135, dtype=float)
    t = np.asarray(temp_c, dtype=float)
    rh = np.asarray(rh_pct, dtype=float)
    bme_ok = ~(np.isnan(t) | np.isnan(rh))
    baseline = np.where(bme_ok, b0 + b1 * np.nan_to_num(t) + b2 * np.nan_to_num(rh), b0)
    return a135 - baseline


def run_rule(values, t135, hysteresis, n_on, m_off, skip=None):
    """Replay the N-in-a-row / M-in-a-row hysteresis rule.

    values : sequence of R values, one per reading
    skip   : optional boolean sequence; where True the rule is not updated
             and the state is held (firmware does this during warm-up and
             MQ-135 fault).
    Returns a boolean numpy array: True where the state is ABNORMAL.
    """
    abnormal = False
    above = below = 0
    out = np.zeros(len(values), dtype=bool)
    for i, v in enumerate(values):
        if skip is None or not skip[i]:
            if not abnormal:
                above = above + 1 if v > t135 else 0
                if above >= n_on:
                    abnormal, above, below = True, 0, 0
            else:
                below = below + 1 if v < t135 - hysteresis else 0
                if below >= m_off:
                    abnormal, above, below = False, 0, 0
        out[i] = abnormal
    return out

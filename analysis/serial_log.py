"""Record a Nano's serial output to a CSV file, adding a PC timestamp.

Each data line gets a leading host_time column (seconds, Unix time).
Comment lines starting with '#' are written unchanged. Capture TX and RX
on the SAME PC so their host_time values can be compared for latency.

Usage:
  python serial_log.py /dev/ttyUSB0 tx_log.csv
  python serial_log.py /dev/ttyUSB1 rx_log.csv
Stop with Ctrl+C.
"""

import argparse
import time

import serial  # pyserial


def main():
    ap = argparse.ArgumentParser(description="Serial-to-CSV logger with PC timestamps.")
    ap.add_argument("port")
    ap.add_argument("out")
    ap.add_argument("--baud", type=int, default=115200)
    args = ap.parse_args()

    with serial.Serial(args.port, args.baud, timeout=1) as ser, open(args.out, "w") as f:
        print(f"logging {args.port} -> {args.out} (Ctrl+C to stop)")
        try:
            while True:
                raw = ser.readline()
                if not raw:
                    continue
                now = time.time()          # timestamp as soon as the line arrives
                line = raw.decode("ascii", errors="replace").strip()
                if not line:
                    continue
                if line.startswith("#"):
                    out = line
                elif line.startswith(("t_ms", "rx_ms")):
                    out = "host_time," + line      # header row
                else:
                    out = f"{now:.3f},{line}"
                f.write(out + "\n")
                f.flush()
                print(out)
        except KeyboardInterrupt:
            print("\nstopped")


if __name__ == "__main__":
    main()

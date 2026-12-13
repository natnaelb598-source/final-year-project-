# LoRa Air-Quality Monitor (final-year project)

Two Arduino Nanos linked by point-to-point LoRa (SX127x):

- **Transmitter (`tx`)**: MQ-135 + BME280. Filters, compensates, applies the
  air-quality rule and sends a 12-byte packet.
- **Receiver (`rx`)**: checks packets, drives buzzer / LEDs / optional OLED,
  detects communication loss.

Shared code is in `lib/common`. Analysis scripts (Python, PC only) are in `analysis/`.

Full wiring, build commands and the bench-test checklist are added in later steps.

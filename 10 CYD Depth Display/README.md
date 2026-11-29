# CYD water-depth display

This is the ESP32 display half of the LR30 water-depth system. The LR30 Slave
continues receiving LoRa packets and prints a `DEPTH_MM=<integer>` line on its
PA9 / USART1 TX output. The CYD parses that serial line and shows a large
metres reading, millimetres, a 0-10 m gauge, and a live/stale-data indicator.
The LR30 Master and Slave firmware is in `..\09 Water Depth Keil`.

## Wiring

| LR30 Slave | CYD |
|---|---|
| PA9 / USART1 TX, development-board header pin 29 | GPIO27 / UART2 RX (tentative; see below) |
| GND, development-board header pin 18 | GND |

This is one-way 3.3 V UART at 9600 baud. The CYD does not need its own LoRa
radio. Do not connect CYD TX to the LR30 for this setup, do not connect the
5 V pins, and never connect the sensor's 4-20 mA output to the CYD.

GPIO27 is a plausible UART input on the usual ESP32-2432S028 wiring and is
configurable as `CYD_UART_RX_PIN` in `platformio.ini`. **Verify that GPIO27 is
present on an exposed CYD header and is not occupied on your exact board
revision before wiring.** Send a clear photo of both sides/header labels to
confirm or choose another GPIO. If changed, update the build flag in
`platformio.ini` and use the matching pin in your wiring.

## Build and upload

1. Install Visual Studio Code with the PlatformIO IDE extension (or install
   PlatformIO Core).
2. Open this `10 CYD Depth Display` folder as the PlatformIO project.
   PlatformIO downloads the ESP32 Arduino framework and the pinned TFT_eSPI
   library automatically.
3. Build the `cyd_esp32_2432s028` environment and upload it over USB to the CYD.
   Check **Tools > Port** / the PlatformIO device list if the automatic serial
   port is not selected.
4. Open the CYD USB serial monitor at 115200 baud for debug messages. The
   separate LR30-to-CYD UART link remains at 9600 baud.

The display setup is for the common 2.8-inch ESP32-2432S028 ILI9341 CYD:
320x240 landscape, TFT SPI on GPIO12-15 and GPIO2, and backlight GPIO21. Verify
the CYD marking and display type against your actual board before using this
configuration; CYD boards are sold in variants with different displays and
peripheral wiring.

## Depth calibration and display scale

The gauge is configured for a tank/probe range of 0-10 m. Its reading is only
accurate if the probe's calibrated 0-10 m range is installed at the bottom of
the tank and the converter maps sensor **4 mA to 0 V** and **20 mA to 3.3 V**.
The LR30 Master currently uses those endpoints. If the converter instead maps
0-20 mA to 0-3.3 V, set `SENSOR_ZERO_OUTPUT_MV` to 660 in the LR30 Keil
`UserConfig.h`. Confirm the sensor/converter documentation before treating
these readings as calibrated.

The Slave sends one data line per valid received LoRa packet. The CYD ignores
other Slave console messages, rejects malformed/out-of-range depth values, and
shows a red **NO DATA** indicator after six seconds without a valid line.

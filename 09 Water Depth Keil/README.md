# LR30 water-depth firmware

This is based on the manufacturer's `LR20&30-900` STM32 HAL/SX126x example.
It has two targets: **Master** (sensor sender) and **Slave** (serial-console
receiver). The legacy `WaterDepth.uvprojx` is for Arm Compiler 5/uVision5; the
`WaterDepth.csolution.yml` project is the portable Arm Compiler 6 build used
from VS Code or the included PowerShell script.

## Board and sensor wiring

- The board manual identifies the MCU as STM32F103C8T6. This project is
  configured with 64 KiB flash and 20 KiB RAM for that MCU.
- The sender samples **PB0 / ADC1_IN8** (development-board header pin 13).
  Connect the converter voltage output there and connect converter ground to
  board GND. The LoRa radio already uses PA0-PA7.
- Set the converter to map the sensor's **4-20 mA** signal to **0-3.3 V**.
  Never connect the current-loop output directly to an STM32 pin or let PB0
  exceed 3.3 V. Power the sensor and converter as their own documentation
  specifies.
- `SENSOR_RANGE_MM` is configured to 10000 for the described 0-10 m probe.
  Verify that this matches the probe label/datasheet before installing it.
  The same setting is used by both targets.
- `SENSOR_ZERO_OUTPUT_MV` and `SENSOR_FULL_SCALE_OUTPUT_MV` default to 0 and
  3300 for a 4-20 mA to 0-3.3 V converter setting. If the converter instead
  maps 0-20 mA to 0-3.3 V, set the zero-output value to 660.
- Both water-depth targets match the vendor demo's LoRa settings: 915 MHz, SF9,
  125 kHz bandwidth, coding rate 4/6, explicit headers, CRC disabled, normal IQ,
  and an 8-symbol preamble. They explicitly configure sync word `0x12` (the
  SX126x private-network sync word), equivalent to the vendor demo's reset
  default. DIO1 uses the vendor demo's rising-edge interrupt with pulldown.
  Confirm that the frequency is
  supported by your module variant and permitted in your location before
  transmitting. The vendor radio setup also specifies 22 dBm transmit power;
  verify the local power and duty-cycle limits and adjust `sx126x_set_tx_params`
  in `LR_driver\UserConfig.c` if required.

   ## Portable build (no administrator install)

   The VS Code Keil Studio Pack includes the CMSIS project tooling, but compiling
   also requires Arm Compiler and the CMSIS device pack. The portable tool versions
   used here are Arm Compiler 6.24.0, CMSIS-Toolbox 2.15.0, CMake 3.28.4, and
   Ninja 1.12.0. They are expected under `%LOCALAPPDATA%\Arm`; Arm Compiler must
   also have a valid license. The STM32 HAL and CMSIS source are included in this
   project, and the C8 device header/startup support is included under `SDK`.
   The portable toolchain is installed for the current Windows user, so no
   administrator installation is needed. The Arm Compiler Community license is
   for eligible non-commercial use.

   The workspace path contains `&`, which breaks the Windows linker command when
   building directly from that path. The script stages a clean-path copy in
   `%TEMP%`, builds both targets, and places the resulting Intel HEX files here:

   - `LR20&30-900\Project\PortableBuild\Master\WaterDepth.hex`
   - `LR20&30-900\Project\PortableBuild\Slave\WaterDepth.hex`

   In PowerShell, run:

   ```powershell
   cd "09 Water Depth Keil\LR20&30-900\Project"
   powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build-portable.ps1
   ```

   The script does not install software or flash the boards. If it reports a
   missing tool, install or extract the listed portable tool version under
   `%LOCALAPPDATA%\Arm`. A failed build leaves its temporary staged sources in
   `%TEMP%` for inspection. `-ExecutionPolicy Bypass` applies only to this
   PowerShell process and does not change the system policy; if your organization
   blocks it, ask IT to allow the script rather than overriding a managed policy.

   The VS Code solution can also be opened with the Keil Studio Pack. The
   converter does not import the legacy AC5 `.uvprojx`; use the separate
   `WaterDepth.csolution.yml` AC6 solution. Run the provided script for a
   reproducible build from this workspace path.
   The CMSIS Solution extension is relevant to opening the AC6 solution; the
   script uses the command-line tools directly. CMSIS Debugger and debugger
   companion extensions are not required for programming over the board's UART
   bootloader.

   ## Program and monitor

   Program one board with the Master HEX and the other with the Slave HEX by
   following the LR30 board manual's **Type-C UART serial-download** procedure
   and the matching DX-SMART burning tutorial. Keil builds the firmware; use the
   serial-download tool for programming rather than Keil's debugger download
   button.

   Open the Slave board's Type-C serial port at 9600 baud. The Master sends
   `D=<depth in mm>` every two seconds. On receiving a valid reading, the Slave
   prints `DEPTH_MM=<depth in mm>` followed by a human-readable depth line.
   The `DEPTH_MM` line is intended for the CYD serial display project in
   `..\10 CYD Depth Display`.
   At startup, the current build prints `[BOOT]` progress messages and checks
   each SX126x initialization command. BUSY waits are limited to one second; a
   timeout reports the BUSY pin level instead of hanging silently. SPI transfer
   and SX126x command failures are also reported on UART. Use the last printed
   `[RESET]`, `[EARLY]`, `[BOOT]`, `[RADIO]`, or `[FAULT]` line to narrow down
   the failing step. `[RESET]` is sent from the reset handler after `SystemInit`
   but before C runtime startup; `[EARLY]` is sent from `main()` before HAL
   initialization. The AC6 build retargets C stdio to UART instead of semihosting.
   A HardFault prints SCB fault registers and the stacked PC/LR/xPSR over UART.
   Invalid received frames report their length, RSSI/SNR, and first 24 bytes in
   hex. If RX buffer status reports zero length, the receiver scans a bounded
   FIFO window for a newline-terminated `D=` frame before discarding the event;
   unrecoverable events dump up to eight bytes for diagnosis.
   The Master prints its LoRa payload bytes and distinguishes a started TX from
   the radio's TX-complete event; failed TX commands are reported on UART.

   ### Verified radio link and zero-length RX status

   A hardware check with the Master on COM13 and Slave on COM14 at 9600 baud
   confirmed repeated Master transmissions and Slave output such as
   `DEPTH_MM=4894`. During diagnosis, the Slave reported `RX_DONE` and a zero
   payload length, while the FIFO contained
   `44 3D 34 39 30 33 0A` (`D=4903\n`). The extra bytes in the probe can be stale
   FIFO contents and are not part of the frame.

   The zero-length status caused the original receiver to discard packets even
   though the frame bytes were present. The receiver now scans at most 20 bytes
   from the reported FIFO address, including wraparound, and recovers only a
   newline-terminated `D=` frame; the normal depth parser then validates it.
   The reason the radio reports a zero length despite holding packet data has
   not been determined. A `[RADIO] recovered depth frame from FIFO` message
   followed by `DEPTH_MM=...` indicates successful reception, not a radio
   failure. The sync word was not the cause: `0x12` matches the SX126x private
   reset default used by the vendor demo.

   ### UART/flash programming test

   To test firmware flashing and the serial console without initializing the LoRa
   radio, run `powershell.exe -NoProfile -ExecutionPolicy Bypass -File
   .\build-flash-test.ps1` from the `Project` directory. Flash the resulting
   `FlashTestBuild\LR30_FlashTest.hex` to the board. At 9600 baud, 8-N-1, no flow
   control, the board repeatedly prints `FLASH TEST OK - STM32 is running`.
   This test image does not run the water-depth or LoRa application; reflash the
   appropriate Master or Slave image afterwards.

## Slave-to-CYD serial connection

- Slave PA9 / USART1 TX (board header pin 29) → CYD UART RX (GPIO27 by default
  in the CYD project).
- Slave GND (header pin 18) → CYD GND.
- Both signal pins are 3.3 V logic. This is one-way serial; do not connect the
  CYD TX to the LR30 or connect the 5 V rails.
- Confirm GPIO27 is exposed/free on your particular CYD before wiring. It is
  defined once as `CYD_UART_RX_PIN` in the CYD project's `platformio.ini` and
  can be changed to another available GPIO.
- The CYD display has a separate firmware project. See
  `..\10 CYD Depth Display\README.md`.

The board manual and supplied example both specify 9600 baud for the console.

The HEX files have been built and checked for valid Intel HEX checksums and
addresses within the STM32F103C8's 64 KiB flash range. The firmware has not
been flashed or tested on hardware; verify the sensor calibration, LoRa
operation, and local frequency/power requirements on the actual boards.

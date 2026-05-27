# RP2040 Hexpansion

Turn an RP2040 board into a [Tildagon badge](https://tildagon.badge.emfcamp.org/) hexpansion that serves a MicroPython app over I2C — no physical EEPROM chip required.

The RP2040 emulates a standard I2C EEPROM (like a 24LC512) in RAM, complete with the THEX identification header and a LittleFS filesystem containing your badge app. The badge discovers it on insertion and loads the app automatically.

## How it works

1. **Early init** — A GCC constructor starts the I2C slave within ~5ms of power-on, before the badge scans the hexpansion slot.
2. **Header** — The first 32 bytes contain the THEX manifest (magic, version, VID/PID, friendly name, filesystem offset, checksum). The badge reads this to identify the hexpansion.
3. **Filesystem** — A LittleFS image containing `app.py` is embedded into the firmware at build time. The badge mounts this and runs the app.
4. **Persistence** — When the badge writes to the EEPROM (e.g. your app saving state), changes are debounced and persisted to RP2040 flash so they survive power cycles. A hash of the embedded image ensures firmware updates replace stale data.

## Project structure

```
├── platformio.ini          PlatformIO build config
├── embed_badge_app.py      Pre-build script: app.py → LittleFS → C header
├── include/
│   ├── config.h            I2C pin definitions
│   └── hexpansion.h        EEPROM size, header constants, public API
├── src/
│   ├── hexpansion.cpp      I2C slave ISR, header builder, flash persistence
│   └── main.cpp            Minimal setup/loop
└── badge-app/
    └── app.py              Your Tildagon badge app (hello world example)
```

## Quick start

### Prerequisites

- [PlatformIO](https://platformio.org/) (CLI or VS Code extension)
- An RP2040 board (RP2040-Tiny, Pico, etc.)

### Build and flash

```bash
pio run                    # build firmware
pio run -t upload          # flash via USB (hold BOOTSEL, plug in, release)
```

### Write your app

Edit `badge-app/app.py` with your Tildagon app code. The pre-build script automatically packages it into the firmware image on each build. See the [Tildagon app development docs](https://tildagon.badge.emfcamp.org/tildagon-apps/development/) for the app API.

The example app is a simple counter (UP +1, DOWN -1, OK resets to zero) that also displays which hexpansion port it's plugged into.

## Configuration

### Pin mapping

Edit `include/config.h` to match your wiring. The I2C pins must connect to the hexpansion slot's SDA and SCL lines:

```c
#define PIN_I2C_SDA 12
#define PIN_I2C_SCL 13
```

### EEPROM size

The default is 64KB (maximum for 16-bit I2C addressing). This gives ~63KB of usable LittleFS space for your app. To use less RAM, reduce `HEX_EEPROM_SIZE` in `include/hexpansion.h` and `EEPROM_SIZE` in `embed_badge_app.py` — keep them in sync.

### Identity

Set your hexpansion's identity in `include/hexpansion.h`:

```c
#define HEX_VID             0x0000      // vendor ID
#define HEX_PID             0x0000      // product ID
#define HEX_UNIQUE_ID       0x0000      // unique ID
#define HEX_FRIENDLY_NAME   "example"   // up to 9 chars
```

## Technical details

### I2C slave implementation

The I2C slave uses raw pico-sdk register access (not Arduino Wire) for reliable interrupt-driven slave mode. The ISR runs from RAM (`__not_in_flash_func`) to avoid flash access latency during I2C transactions.

Protocol is standard I2C EEPROM with 2-byte addressing:
- **Write:** `[addr_hi] [addr_lo] [data...]`
- **Read:** `[addr_hi] [addr_lo] <repeated start> [read data...]`

### THEX header format (32 bytes)

| Offset | Size | Field |
|--------|------|-------|
| 0 | 4 | Magic (`THEX`) |
| 4 | 4 | Manifest version (`2024`) |
| 8 | 2 | Filesystem offset (LE) |
| 10 | 2 | Page size (LE) |
| 12 | 4 | Total EEPROM size (LE) |
| 16 | 2 | Vendor ID (LE) |
| 18 | 2 | Product ID (LE) |
| 20 | 2 | Unique ID (LE) |
| 22 | 9 | Friendly name (null-padded) |
| 31 | 1 | Checksum (XOR of bytes 1–30, seeded 0x55) |

### Resource usage

With the example app (Pico target):
- **RAM:** ~29% of 256KB (64KB EEPROM buffer + framework overhead)
- **Flash:** ~8% of 2MB

The onboard LED blinks as a heartbeat to confirm the firmware is running. For Pico W, change `board = rpipicow` in `platformio.ini` (RAM usage increases to ~52% due to the WiFi driver).

## Extending this

This project is a minimal starting point. To add your own hardware (radio, sensors, LEDs, etc.):

1. Add libraries to `lib_deps` in `platformio.ini`
2. Add pin definitions to `include/config.h`
3. Add your hardware init and logic to `src/main.cpp`
4. Optionally add UART communication between your firmware and the badge app (the hexpansion connector has GPIO pins available beyond I2C)

## License

MIT

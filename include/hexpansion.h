#ifndef HEXPANSION_H
#define HEXPANSION_H

#include <Arduino.h>

// Tildagon hexpansion EEPROM header (32 bytes at address 0x00).
// The badge reads this on insertion to identify the hexpansion
// and locate the LittleFS filesystem containing the badge app.
//
// Header layout:
//   [0..3]   Magic   "THEX"
//   [4..7]   Version "2024"
//   [8..9]   FS offset (little-endian) — where LittleFS starts
//   [10..11] Page size
//   [12..15] Total EEPROM size (little-endian)
//   [16..17] Vendor ID
//   [18..19] Product ID
//   [20..21] Unique ID
//   [22..30] Friendly name (9 chars, null-padded)
//   [31]     Checksum (XOR of bytes 1..30, seeded with 0x55)

#define HEX_MAGIC           "THEX"
#define HEX_MANIFEST_VER    "2024"
#define HEX_VID             0x0000
#define HEX_PID             0x0000
#define HEX_UNIQUE_ID       0x0000
#define HEX_FRIENDLY_NAME   "example"

// Emulated EEPROM parameters.
// The RP2040 holds this entirely in RAM and presents it over I2C
// as a standard EEPROM at address 0x50. The badge treats it like
// a 24LC256 (32KB) or 24LC512 (64KB).
//
// Max size is 64KB — limited by the 16-bit I2C address (2-byte
// addressing). The RP2040-Tiny has 264KB SRAM so this is fine.
#define HEX_EEPROM_SIZE     65536   // 64KB
#define HEX_PAGE_SIZE       64
#define HEX_FS_OFFSET       64      // LittleFS starts after header page
#define HEX_I2C_ADDR        0x50
#define HEX_HEADER_SIZE     32

namespace Hexpansion {
    void begin();
    void update();   // call from loop() — debounced save on I2C writes
}

#endif // HEXPANSION_H

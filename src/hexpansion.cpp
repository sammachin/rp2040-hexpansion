#include "hexpansion.h"
#include "eeprom_image.h"
#include "config.h"
#include <Wire.h>
#include <LittleFS.h>
#include "hardware/i2c.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"

// Which I2C peripheral to use as the slave.
// i2c0 = GPIO 12/13 on RP2040-Tiny. Change if using different pins.
#define I2C_HW i2c0

// ---- EEPROM RAM buffer ----
// The entire emulated EEPROM lives in SRAM. The I2C slave ISR
// reads/writes directly into this buffer with zero-copy.

static uint8_t eeprom[HEX_EEPROM_SIZE];
static volatile uint16_t addr = 0;
static volatile uint8_t addrHi = 0;
static volatile enum { S_ADDR_HI, S_ADDR_LO, S_DATA } rxState = S_ADDR_HI;

// ---- Persistence ----
// When the badge writes to the EEPROM (e.g. app saving state),
// we debounce and persist the filesystem region to RP2040 flash
// so it survives power cycles.

static volatile bool dirty = false;
static unsigned long lastWriteMs = 0;
#define SAVE_DEBOUNCE_MS 2000

static const char* EEPROM_FILE = "/eeprom_fs.bin";

// ---- Header construction ----
// Build the 32-byte identification header at address 0x00.

static uint8_t computeChecksum(const uint8_t* hdr) {
    uint8_t s = 0x55;
    for (int i = 1; i <= 30; i++) {
        s ^= hdr[i];
    }
    return s;
}

static void buildHeader() {
    uint8_t* h = eeprom;

    memcpy(&h[0], HEX_MAGIC, 4);       // "THEX"
    memcpy(&h[4], HEX_MANIFEST_VER, 4); // "2024"

    // Filesystem offset (16-bit LE)
    h[8]  = HEX_FS_OFFSET & 0xFF;
    h[9]  = (HEX_FS_OFFSET >> 8) & 0xFF;

    // Page size (16-bit LE)
    h[10] = HEX_PAGE_SIZE & 0xFF;
    h[11] = (HEX_PAGE_SIZE >> 8) & 0xFF;

    // Total EEPROM size (32-bit LE)
    uint32_t total = HEX_EEPROM_SIZE;
    h[12] = total & 0xFF;
    h[13] = (total >> 8) & 0xFF;
    h[14] = (total >> 16) & 0xFF;
    h[15] = (total >> 24) & 0xFF;

    // IDs
    h[16] = HEX_VID & 0xFF;
    h[17] = (HEX_VID >> 8) & 0xFF;
    h[18] = HEX_PID & 0xFF;
    h[19] = (HEX_PID >> 8) & 0xFF;
    h[20] = HEX_UNIQUE_ID & 0xFF;
    h[21] = (HEX_UNIQUE_ID >> 8) & 0xFF;

    // Friendly name (9 bytes, null-padded)
    memset(&h[22], 0, 9);
    strncpy((char*)&h[22], HEX_FRIENDLY_NAME, 9);

    h[31] = computeChecksum(h);
}

// ---- I2C slave ISR ----
// Runs from RAM (not flash) for reliable timing.
// Implements standard I2C EEPROM protocol:
//   Write: [addr_hi] [addr_lo] [data...]
//   Read:  [addr_hi] [addr_lo] <restart> [read data...]

static void __not_in_flash_func(i2c_slave_isr)() {
    i2c_hw_t *hw = I2C_HW->hw;
    uint32_t stat = hw->intr_stat;

    // Byte received from master
    if (stat & I2C_IC_INTR_STAT_R_RX_FULL_BITS) {
        uint8_t b = (uint8_t)hw->data_cmd;
        if (rxState == S_ADDR_HI) {
            addrHi = b;
            rxState = S_ADDR_LO;
        } else if (rxState == S_ADDR_LO) {
            addr = ((uint16_t)addrHi << 8) | b;
            if (addr >= HEX_EEPROM_SIZE) addr = 0;
            rxState = S_DATA;
        } else {
            // Data write — badge is modifying the EEPROM
            if (addr < HEX_EEPROM_SIZE) {
                eeprom[addr++] = b;
                if (addr >= HEX_EEPROM_SIZE) addr = 0;
                dirty = true;
            }
        }
    }

    // Master wants to read
    if (stat & I2C_IC_INTR_STAT_R_RD_REQ_BITS) {
        hw->clr_rd_req;
        hw->data_cmd = eeprom[addr];
        addr = (addr + 1) % HEX_EEPROM_SIZE;
    }

    // Stop condition — reset address state machine
    if (stat & I2C_IC_INTR_STAT_R_STOP_DET_BITS) {
        hw->clr_stop_det;
        rxState = S_ADDR_HI;
    }

    // Repeated start — also reset for new address phase
    if (stat & I2C_IC_INTR_STAT_R_RESTART_DET_BITS) {
        hw->clr_restart_det;
        rxState = S_ADDR_HI;
    }
}

// ---- I2C slave setup ----
// Uses raw pico-sdk registers (not Arduino Wire) because we need
// slave mode with interrupt-driven I/O.

static void startI2CSlave() {
    gpio_init(PIN_I2C_SDA);
    gpio_init(PIN_I2C_SCL);
    gpio_set_function(PIN_I2C_SDA, GPIO_FUNC_I2C);
    gpio_set_function(PIN_I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(PIN_I2C_SDA);
    gpio_pull_up(PIN_I2C_SCL);

    i2c_init(I2C_HW, 100000);

    // Switch to slave mode
    I2C_HW->hw->enable = 0;
    I2C_HW->hw->con = I2C_IC_CON_SPEED_VALUE_FAST << I2C_IC_CON_SPEED_LSB
                     | I2C_IC_CON_IC_RESTART_EN_BITS
                     | I2C_IC_CON_TX_EMPTY_CTRL_BITS;
    I2C_HW->hw->sar = HEX_I2C_ADDR;
    I2C_HW->hw->enable = 1;

    // Enable slave interrupts
    I2C_HW->hw->intr_mask = I2C_IC_INTR_MASK_M_RX_FULL_BITS
                           | I2C_IC_INTR_MASK_M_RD_REQ_BITS
                           | I2C_IC_INTR_MASK_M_STOP_DET_BITS
                           | I2C_IC_INTR_MASK_M_RESTART_DET_BITS;

    irq_set_exclusive_handler(I2C0_IRQ, i2c_slave_isr);
    irq_set_enabled(I2C0_IRQ, true);
}

// ---- Early init ----
// GCC constructor runs before main(). This gets the I2C slave
// answering within ~5ms of power-on, before the badge times out
// its EEPROM scan.

static void __attribute__((constructor)) earlyI2CInit() {
    memset(eeprom, 0xFF, HEX_EEPROM_SIZE);
    buildHeader();

#if EEPROM_IMAGE_SIZE > 0
    uint32_t fsSize = HEX_EEPROM_SIZE - HEX_FS_OFFSET;
    uint32_t copySize = (EEPROM_IMAGE_SIZE < fsSize) ? EEPROM_IMAGE_SIZE : fsSize;
    memcpy(&eeprom[HEX_FS_OFFSET], eeprom_image, copySize);
#endif

    startI2CSlave();
}

// ---- Flash persistence ----
// Save/load the filesystem region to RP2040 flash via LittleFS.
// A hash of the embedded image is stored alongside so that
// firmware updates (new app.py) replace stale saved data.

static bool loadFromFlash() {
    File f = LittleFS.open(EEPROM_FILE, "r");
    if (!f) return false;

    uint32_t savedHash;
    if (f.read((uint8_t*)&savedHash, 4) != 4) {
        f.close();
        return false;
    }

    if (savedHash != EEPROM_IMAGE_HASH) {
        f.close();
        LittleFS.remove(EEPROM_FILE);
        Serial.println("[Hexpansion] Firmware updated, discarding old EEPROM save");
        return false;
    }

    uint32_t fsSize = HEX_EEPROM_SIZE - HEX_FS_OFFSET;
    size_t got = f.read(&eeprom[HEX_FS_OFFSET], fsSize);
    f.close();
    Serial.printf("[Hexpansion] Loaded saved EEPROM (%u bytes)\n", got);
    return true;
}

static void saveToFlash() {
    File f = LittleFS.open(EEPROM_FILE, "w");
    if (!f) {
        Serial.println("[Hexpansion] Failed to save EEPROM");
        return;
    }
    uint32_t hash = EEPROM_IMAGE_HASH;
    f.write((uint8_t*)&hash, 4);
    uint32_t fsSize = HEX_EEPROM_SIZE - HEX_FS_OFFSET;
    f.write(&eeprom[HEX_FS_OFFSET], fsSize);
    f.close();
    Serial.printf("[Hexpansion] Saved EEPROM to flash (%u bytes)\n", fsSize);
}

// ---- Public API ----

void Hexpansion::begin() {
    // I2C slave is already running from the constructor.
    // Now that LittleFS is available, try loading a saved image
    // (badge may have written to the EEPROM since last boot).
    loadFromFlash();

    Serial.printf("[Hexpansion] I2C slave 0x%02X on GPIO %d/%d (%uKB)\n",
        HEX_I2C_ADDR, PIN_I2C_SDA, PIN_I2C_SCL, HEX_EEPROM_SIZE / 1024);

}

void Hexpansion::update() {
    // Debounced save: if the badge wrote to the EEPROM via I2C,
    // wait for writes to settle then persist to flash.
    if (dirty) {
        if (lastWriteMs == 0) {
            lastWriteMs = millis();
        }
        if (millis() - lastWriteMs >= SAVE_DEBOUNCE_MS) {
            dirty = false;
            lastWriteMs = 0;
            saveToFlash();
        }
    }
}

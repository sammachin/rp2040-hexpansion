#ifndef CONFIG_H
#define CONFIG_H

// I2C pins for the hexpansion connector.
// These must match the HS_I and HS_J pads on the Tildagon hexpansion slot.
// Adjust to match your RP2040 board wiring.
#define PIN_I2C_SDA 12
#define PIN_I2C_SCL 13

#endif // CONFIG_H

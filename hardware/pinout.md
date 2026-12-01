# Hardware connections (from firmware)

| Module | Interface | ESP32 pins / address |
|---|---|---|
| MAX30102 | I2C | SDA GPIO21, SCL GPIO22; 0x57 |
| DS3231 | I2C | SDA GPIO21, SCL GPIO22; 0x68 |
| LCD1602 | I2C | SDA GPIO21, SCL GPIO22; 0x27 |
| DS18B20 | 1-Wire | GPIO4 |

The I2C bus is configured for 100 kHz. The course report describes a 18650 battery supply and MT3608 boost module. This table is a firmware-derived pin assignment, not a verified schematic. Check breakout-board supply levels, pull-ups and power/ground connections before wiring. Original CAD schematic and BOM were not supplied.

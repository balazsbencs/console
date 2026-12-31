#ifndef RS_LP5018_H
#define RS_LP5018_H

#include "daisy_seed.h"
#include "pedal_controls.h"
#include <stdint.h>

/*
 * Minimal I2C1 driver for the TI LP5018 18-channel ultrasonic-PWM RGB LED driver.
 * Hardware wiring (per docs/hardware/daisy-pedal-schematic.md):
 *   SCL = D11, SDA = D12, ADDR0 = DGND, ADDR1 = DGND -> 7-bit address 0x28
 *   6 common-anode RGB LEDs on OUT0..OUT17, anodes on +5V_LED.
 */
class Lp5018Driver {
public:
    bool Init(daisy::I2CHandle &i2c, uint8_t addr_7bit = 0x28);
    void WriteLeds(const rs_rgb leds[6], uint8_t master_brightness = 180);

private:
    bool WriteReg(uint8_t reg, uint8_t val);
    daisy::I2CHandle *i2c_ = nullptr;
    uint8_t addr_ = 0x28;
};

#endif

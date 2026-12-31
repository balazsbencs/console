#include "lp5018.h"

namespace {
constexpr uint8_t REG_DEVICE_CONFIG0 = 0x00;
constexpr uint8_t REG_DEVICE_CONFIG1 = 0x01;
constexpr uint8_t REG_LED_CONFIG0    = 0x02;
constexpr uint8_t REG_LED0_BRIGHT    = 0x07; /* LED0..LED5 brightness: 0x07..0x0C */
constexpr uint8_t REG_OUT0_COLOR     = 0x0F; /* LP5018 OUT0..OUT17 = 0x0F..0x20 */
constexpr uint8_t REG_RESET          = 0x27;
}

bool Lp5018Driver::WriteReg(uint8_t reg, uint8_t val) {
    if (!i2c_) return false;
    uint8_t buf[2] = {reg, val};
    return i2c_->TransmitBlocking(addr_, buf, 2, 10) == daisy::I2CHandle::Result::OK;
}

bool Lp5018Driver::Init(daisy::I2CHandle &i2c, uint8_t addr_7bit) {
    i2c_ = &i2c;
    addr_ = addr_7bit;

    /* Reset and enable chip with log-scale dimming + auto-increment */
    WriteReg(REG_RESET, 0xFF);
    daisy::System::Delay(2);
    if (!WriteReg(REG_DEVICE_CONFIG0, 0x40)) return false; /* Chip_EN = 1 */
    if (!WriteReg(REG_DEVICE_CONFIG1, 0x3C)) return false; /* Log_Scale_EN + Auto_Incr_EN + PWM_Dithering */
    if (!WriteReg(REG_LED_CONFIG0, 0x00)) return false;    /* Independent LED brightness */

    /* Set default per-LED brightness */
    uint8_t bbuf[7] = {REG_LED0_BRIGHT, 180, 180, 180, 180, 180, 180};
    return i2c_->TransmitBlocking(addr_, bbuf, sizeof(bbuf), 10) == daisy::I2CHandle::Result::OK;
}

void Lp5018Driver::WriteLeds(const rs_rgb leds[6], uint8_t master_brightness) {
    if (!i2c_ || !leds) return;

    uint8_t bbuf[7] = {
        REG_LED0_BRIGHT,
        master_brightness, master_brightness, master_brightness,
        master_brightness, master_brightness, master_brightness
    };
    i2c_->TransmitBlocking(addr_, bbuf, sizeof(bbuf), 10);

    /* Burst-write all 18 color channels (OUT0..OUT17) in a single I2C transaction */
    uint8_t cbuf[19];
    cbuf[0] = REG_OUT0_COLOR;
    for (int i = 0; i < 6; ++i) {
        cbuf[1 + i * 3 + 0] = leds[i].r;
        cbuf[1 + i * 3 + 1] = leds[i].g;
        cbuf[1 + i * 3 + 2] = leds[i].b;
    }
    i2c_->TransmitBlocking(addr_, cbuf, sizeof(cbuf), 10);
}

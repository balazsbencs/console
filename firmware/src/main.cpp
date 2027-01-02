#include "daisy_seed.h"
#include "lp5018.h"
#include "util/PersistentStorage.h"

extern "C" {
#include "pedal_controls.h"
#include "pedal_engine.h"
}

#include <atomic>
#include <cmath>
#include <cstring>

using namespace daisy;

namespace {

constexpr size_t kBlockSize = 64;
constexpr float kSampleRate = 48000.0f;

struct PresetFlashData {
    uint32_t magic;
    uint8_t active_preset;
    uint8_t hardware_pad_active;
    uint8_t reserved[2];
    rs_pedal_params presets[RS_CTRL_PRESET_COUNT];

    bool operator!=(const PresetFlashData &other) const {
        return std::memcmp(this, &other, sizeof(*this)) != 0;
    }
};

constexpr uint32_t kPresetMagic = 0x52504431u; /* "RPD1" */

DaisySeed hw;
PersistentStorage<PresetFlashData> g_storage(hw.qspi);
I2CHandle i2c1;
Lp5018Driver leds;
GPIO pad_sel_gpio;
GPIO bypass_sense_gpio;
Switch buttons[RS_CTRL_BTN_COUNT];
Switch fs2_capture;

rs_pedal_engine *g_engine = nullptr;
rs_pedal_controls g_ctrl;

/* Double-buffered parameter snapshot passed lock-free from main loop -> audio ISR */
rs_pedal_params g_param_slots[2];
std::atomic<int> g_active_slot{0};

/* Audio -> main loop telemetry */
std::atomic<float> g_input_peak{0.0f};
std::atomic<uint32_t> g_last_block_cycles{0};
std::atomic<uint32_t> g_max_block_cycles{0};

/* Scratch buffers for polarity inversion (Stage 2 op-amp pad is inverting) */
float g_in_l[kBlockSize];
float g_in_r[kBlockSize];

void AudioCallback(AudioHandle::InputBuffer in, AudioHandle::OutputBuffer out, size_t size) {
    const uint32_t start_cycles = DWT->CYCCNT;

    if (!g_engine || size > kBlockSize) {
        for (size_t i = 0; i < size; ++i) {
            out[0][i] = in[0][i];
            out[1][i] = in[1][i];
        }
        return;
    }

    /* Pull latest parameter snapshot */
    const rs_pedal_params &p = g_param_slots[g_active_slot.load(std::memory_order_acquire)];
    rs_pedal_set(g_engine, &p);

    /* Measure peak input & restore non-inverting polarity from Stage 2 inverting pad */
    float peak = 0.0f;
    for (size_t i = 0; i < size; ++i) {
        float l = -in[0][i];
        float r = -in[1][i];
        float a = fabsf(l);
        float b = fabsf(r);
        if (a > peak) peak = a;
        if (b > peak) peak = b;
        g_in_l[i] = l;
        g_in_r[i] = r;
    }

    float prev_peak = g_input_peak.load(std::memory_order_relaxed);
    if (peak > prev_peak) {
        g_input_peak.store(peak, std::memory_order_relaxed);
    }

    /* Run shared C11 pedal DSP engine (exact same code as RetroPedal.clap) */
    rs_pedal_process(g_engine, g_in_l, g_in_r, out[0], out[1], size);

    const uint32_t elapsed = DWT->CYCCNT - start_cycles;
    g_last_block_cycles.store(elapsed, std::memory_order_relaxed);
    uint32_t prev_max = g_max_block_cycles.load(std::memory_order_relaxed);
    if (elapsed > prev_max) {
        g_max_block_cycles.store(elapsed, std::memory_order_relaxed);
    }
}

void InitHardware() {
    hw.Configure();
    hw.Init();
    hw.SetAudioBlockSize(kBlockSize);
    hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);

    /* Enable Cortex-M7 DWT cycle counter for CPU load profiling */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    /* 10 native ADC channels: D15..D24 (no external muxes) */
    AdcChannelConfig adc_cfg[RS_CTRL_POT_COUNT];
    const Pin pot_pins[RS_CTRL_POT_COUNT] = {
        seed::D15, seed::D16, seed::D17, seed::D18, seed::D19,
        seed::D20, seed::D21, seed::D22, seed::D23, seed::D24,
    };
    for (int i = 0; i < RS_CTRL_POT_COUNT; ++i) {
        adc_cfg[i].InitSingle(pot_pins[i]);
    }
    hw.adc.Init(adc_cfg, RS_CTRL_POT_COUNT);
    hw.adc.Start();

    /* 6 tactile buttons: D0..D5 */
    const Pin btn_pins[RS_CTRL_BTN_COUNT] = {
        seed::D0, seed::D1, seed::D2, seed::D3, seed::D4, seed::D5,
    };
    for (int i = 0; i < RS_CTRL_BTN_COUNT; ++i) {
        buttons[i].Init(btn_pins[i], 50.0f);
    }

    /* Footswitch 2 (Capture / Gesture): D6 */
    fs2_capture.Init(seed::D6, 50.0f);

    /* Optional external Relay Bypass sense: D7 */
    bypass_sense_gpio.Init(seed::D7, GPIO::Mode::INPUT, GPIO::Pull::PULLUP);

    /* Hardware 0 dB / -12 dB auto-pad control (ADG1436 IN1/IN2): D8 */
    pad_sel_gpio.Init(seed::D8, GPIO::Mode::OUTPUT);
    pad_sel_gpio.Write(false); /* Boot in 0 dB (Guitar) mode */

    /* I2C1 on D11 (SCL) / D12 (SDA) -> TI LP5018 RGB LED driver */
    I2CHandle::Config i2c_cfg;
    i2c_cfg.periph = I2CHandle::Config::Peripheral::I2C_1;
    i2c_cfg.speed  = I2CHandle::Config::Speed::I2C_400KHZ;
    i2c_cfg.mode   = I2CHandle::Config::Mode::I2C_MASTER;
    i2c_cfg.pin_config.scl = seed::D11;
    i2c_cfg.pin_config.sda = seed::D12;
    i2c1.Init(i2c_cfg);
    leds.Init(i2c1, 0x28);

    /* USB Serial for live CPU cycle profiling */
    hw.StartLog(false);
}

} // namespace

int main(void) {
    InitHardware();

    /* Create and prepare shared DSP engine (large buffers auto-routed to 64 MB SDRAM) */
    g_engine = rs_pedal_create();
    if (!g_engine || !rs_pedal_prepare(g_engine, kSampleRate, /*oversampling=*/false)) {
        /* Blink onboard LED rapidly on fatal init error */
        while (true) {
            hw.SetLed(true);
            System::Delay(80);
            hw.SetLed(false);
            System::Delay(80);
        }
    }

    rs_pedal_controls_init(&g_ctrl);

    /* Load saved presets & pad calibration from Daisy QSPI Flash (offset 4 MB) */
    PresetFlashData defaults{};
    defaults.magic = kPresetMagic;
    defaults.active_preset = 0;
    defaults.hardware_pad_active = 0;
    std::memcpy(defaults.presets, g_ctrl.presets, sizeof(defaults.presets));
    g_storage.Init(defaults, 0x400000u);
    const PresetFlashData &saved = g_storage.GetSettings();
    if (saved.magic == kPresetMagic && saved.active_preset < RS_CTRL_PRESET_COUNT) {
        std::memcpy(g_ctrl.presets, saved.presets, sizeof(g_ctrl.presets));
        g_ctrl.active_preset = saved.active_preset;
        g_ctrl.params = g_ctrl.presets[g_ctrl.active_preset];
        g_ctrl.hardware_pad_active = saved.hardware_pad_active != 0;
        g_ctrl.params.pad_alt = g_ctrl.hardware_pad_active ? 1.0f : 0.0f;
        pad_sel_gpio.Write(g_ctrl.hardware_pad_active);
    }

    g_param_slots[0] = g_ctrl.params;
    g_param_slots[1] = g_ctrl.params;
    g_active_slot.store(0, std::memory_order_release);

    hw.StartAudio(AudioCallback);

    uint32_t last_tick_ms = System::GetNow();
    uint32_t last_log_ms = last_tick_ms;

    while (true) {
        const uint32_t now = System::GetNow();
        if (now - last_tick_ms >= 20) { /* 50 Hz control loop */
            last_tick_ms = now;

            float pots[RS_CTRL_POT_COUNT];
            for (int i = 0; i < RS_CTRL_POT_COUNT; ++i) {
                pots[i] = hw.adc.GetFloat(i);
            }

            bool btns[RS_CTRL_BTN_COUNT];
            for (int i = 0; i < RS_CTRL_BTN_COUNT; ++i) {
                buttons[i].Debounce();
                btns[i] = buttons[i].Pressed();
            }
            fs2_capture.Debounce();
            const bool fs2 = fs2_capture.Pressed();

            const float peak = g_input_peak.exchange(0.0f, std::memory_order_relaxed);
            rs_pedal_controls_tick(&g_ctrl, pots, btns, fs2, peak);

            /* Drive ADG1436 hardware -12 dB line pad on D8 */
            pad_sel_gpio.Write(g_ctrl.hardware_pad_active);

            /* Persist presets / pad state to QSPI Flash outside audio ISR */
            if (g_ctrl.preset_dirty) {
                g_ctrl.preset_dirty = false;
                PresetFlashData &slot = g_storage.GetSettings();
                slot.magic = kPresetMagic;
                slot.active_preset = g_ctrl.active_preset;
                slot.hardware_pad_active = g_ctrl.hardware_pad_active ? 1 : 0;
                std::memcpy(slot.presets, g_ctrl.presets, sizeof(slot.presets));
                g_storage.Save();
            }

            /* Publish updated DSP params lock-free to audio callback */
            const int next_slot = 1 - g_active_slot.load(std::memory_order_relaxed);
            g_param_slots[next_slot] = g_ctrl.params;
            g_active_slot.store(next_slot, std::memory_order_release);

            /* Refresh 6x RGB LEDs over I2C1 */
            rs_rgb rgb[6];
            rs_pedal_controls_leds(&g_ctrl, rgb);
            leds.WriteLeds(rgb, 180);
        }

        /* Print CPU load every 1 second over USB serial (480 MHz / 48 kHz * 64 = 640,000 cycles/block) */
        if (now - last_log_ms >= 1000) {
            last_log_ms = now;
            const uint32_t cur_cyc = g_last_block_cycles.load(std::memory_order_relaxed);
            const uint32_t max_cyc = g_max_block_cycles.exchange(0, std::memory_order_relaxed);
            const float cur_pct = (100.0f * (float)cur_cyc) / 640000.0f;
            const float max_pct = (100.0f * (float)max_cyc) / 640000.0f;
            hw.PrintLine("CPU: %.1f%% (peak %.1f%%) | Order: %s | Pad: %s",
                         cur_pct, max_pct,
                         rs_pedal_order_name(g_ctrl.params.chain_order),
                         g_ctrl.hardware_pad_active ? "-12dB" : "0dB");
        }
    }
}

/*
 * Neo Trinity Controller v2 — Kastle 2 application
 * Copyright (c) 2026
 */
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include "common/core/App.hpp"
#include "common/core/Hardware.hpp"
#include "common/core/Kastle2.hpp"
#include "common/core/midi/Message.hpp"
#include "common/dsp/math/qmath.hpp"

namespace kastle2 {
class NeoTrinityController : public virtual App {
public:
    enum class Page : uint8_t { DIRECT, MODULATION, ROUTING, COUNT };
    enum class OperatingMode : uint8_t { DIRECT, MODULATION };
    enum class SideMode : uint8_t { LEFT, RIGHT, VOICE };
    enum class NeoMode : uint8_t { LFO, ENV, CV };
    enum class Source : uint8_t { LFO, SEQUENCER, ENVELOPE, RANDOM, COUNT };
    enum class Destination : uint8_t { RATE, ATTENUVERSION, BIPOLAR, MUTE, LFO_SHAPE, ENV_SHAPE, CV_QUANTIZER_SCALE };

    void Init() override;
    void DeInit() override;
    FASTCODE void AudioLoop(q15_t *input, q15_t *output, size_t size) override;
    void UiLoop() override;
    void MidiCallback(midi::Message *msg) override;
    void MemoryInitialization() override {}
    uint8_t GetId() override { return 0x41; }

private:
    static constexpr size_t kControls = 7;
    static constexpr uint16_t kSelectThreshold = 64;
    static constexpr uint32_t kLedOverlayMs = 180;
    struct Control {
        uint8_t route_mask = 1;
        SideMode side = SideMode::LEFT;
        Destination destination = Destination::RATE;
        bool modulation_enabled = false;
        Source source = Source::LFO;
        float depth = 0.5f;
        float offset = 0.5f;
        uint8_t direct_value = 64;
        uint8_t last_cc[3][2] = {{255,255},{255,255},{255,255}};
        uint8_t last_value[3][2] = {{255,255},{255,255},{255,255}};
        uint32_t last_random_ms = 0;
        uint8_t random_value = 64;
    };
    static constexpr std::array<Hardware::AnalogInput,kControls> kPots = {
        Hardware::AnalogInput::POT_1, Hardware::AnalogInput::POT_2,
        Hardware::AnalogInput::POT_3, Hardware::AnalogInput::POT_4,
        Hardware::AnalogInput::POT_5, Hardware::AnalogInput::POT_6,
        Hardware::AnalogInput::POT_7
    };
    static constexpr std::array<const char*,kControls> kControlNames = {
        "Pitch Mod","Timbre Mod","LFO Mod","Env","Pitch","Timbre","LFO"
    };

    Page page_ = Page::DIRECT;
    OperatingMode operating_mode_ = OperatingMode::DIRECT;
    std::array<Control,kControls> controls_{};
    size_t selected_control_ = 0;
    NeoMode side_modes_[3][2] = {
        {NeoMode::LFO,NeoMode::LFO},
        {NeoMode::LFO,NeoMode::LFO},
        {NeoMode::LFO,NeoMode::LFO}
    };
    float lfo_rate_hz_ = 1.0f;
    bool shift_gesture_used_ = false;
    bool shift_was_pressed_ = false;
    uint16_t shift_pot_baseline_[kControls] = {};
    uint16_t page_pot_baseline_[kControls] = {};
    bool page_baseline_valid_ = false;
    uint32_t led_overlay_until_ = 0;
    uint8_t led_overlay_r_ = 0, led_overlay_g_ = 0, led_overlay_b_ = 0;
    bool led_overlay_spectrum_ = false;
    uint8_t destination_feedback_index_ = 0;

    uint16_t ReadPot(size_t index) const;
    static float Clamp01(float value);
    static uint8_t ToCcValue(float value);
    static bool PotMoved(uint16_t now, uint16_t before, uint16_t threshold = 24);
    void CapturePageBaseline();
    void HandleShiftSelection();
    void SelectControl(size_t index);
    void ShowLedOverlay(uint8_t r,uint8_t g,uint8_t b,uint32_t duration=kLedOverlayMs,bool spectrum=false);
    void SetSideMode(uint8_t channel,uint8_t side,NeoMode mode);
    void SetVoicePair(uint8_t channel);
    void UpdateDirectPage();
    void UpdateModulationPage();
    void UpdateRoutingPage();
    void UpdateLeds();
    void CyclePage();
    void ToggleOperatingMode();
    float ReadSource(Control &control);
    void SendDestination(size_t index,uint8_t value);
    bool ResolveCc(const Control &control,uint8_t channel,uint8_t side,Destination dest,uint8_t &cc) const;
    size_t BuildValidDestinations(const Control &control,Destination *out,size_t capacity) const;
    void SendModeCc(uint8_t channel,uint8_t side,NeoMode mode);
};
}

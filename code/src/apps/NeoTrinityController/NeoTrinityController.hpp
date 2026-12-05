/*
 * Neo Trinity Controller — direct-only Kastle 2 application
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
#include "NeoTrinityConfig.hpp"

namespace kastle2 {
class NeoTrinityController : public virtual App {
public:
    enum class NeoMode : uint8_t { LFO, ENV, CV };

    void Init() override;
    void DeInit() override;
    FASTCODE void AudioLoop(q15_t *input, q15_t *output, size_t size) override;
    void UiLoop() override;
    void MidiCallback(midi::Message *msg) override;
    void MemoryInitialization() override {}
    uint8_t GetId() override { return 0x41; }

private:
    static constexpr size_t kModInputs = neo_trinity::kKnobCount;
    static constexpr uint16_t kModActivityThreshold = 28;
    static constexpr uint32_t kModIdleTimeoutMs = 2000;
    static constexpr std::array<Hardware::AnalogInput,kModInputs> kModInputPins = {
        // Fixed physical order: macro knobs 1–6 map to patchbay inputs 1–6.
        Hardware::AnalogInput::PITCH_1,
        Hardware::AnalogInput::PITCH_2,
        Hardware::AnalogInput::PARAM_1,
        Hardware::AnalogInput::PARAM_2,
        Hardware::AnalogInput::MODE,
        Hardware::AnalogInput::RESET
    };
    static constexpr uint16_t kGestureThreshold = 64;
    static constexpr float kMinLfoHz = 0.05f;
    static constexpr float kMaxLfoHz = 10.0f;

    static constexpr std::array<Hardware::AnalogInput,7> kPotInputs = {
        Hardware::AnalogInput::POT_1, Hardware::AnalogInput::POT_2,
        Hardware::AnalogInput::POT_3, Hardware::AnalogInput::POT_4,
        Hardware::AnalogInput::POT_5, Hardware::AnalogInput::POT_6,
        Hardware::AnalogInput::POT_7
    };

    neo_trinity::ControlConfiguration config_{};
    uint8_t active_page_ = 0;
    bool voice_mode_ = false;
    std::array<neo_trinity::Side, neo_trinity::kKnobCount> knob_sides_{};
    // Cache by physical knob, assignment slot, MIDI channel and side.
    uint8_t assignment_last_sent_[neo_trinity::kKnobCount]
                                 [neo_trinity::kMaxAssignmentsPerKnob][16][2]{};
    NeoMode neo_mode_ = NeoMode::LFO;
    float lfo_rate_hz_ = 1.0f;
    std::array<uint16_t, neo_trinity::kKnobCount> shift_pot_baselines_{};
    bool shift_gesture_used_ = false;
    bool shift_mode_chord_used_ = false;
    bool mode_gesture_used_ = false;
    uint32_t led_feedback_until_ = 0;
    std::array<uint16_t,kModInputs> mod_last_value_ = {};
    std::array<uint32_t,kModInputs> mod_last_change_ms_ = {};
    std::array<bool,kModInputs> mod_initialized_ = {};
    std::array<bool,kModInputs> mod_active_ = {};

    uint16_t ReadPot(size_t index) const;
    static uint8_t ToCcValue(uint16_t raw);
    static bool PotMoved(uint16_t now,uint16_t before,uint16_t threshold=kGestureThreshold);
    void HandleShiftGesture();
    void CyclePage(bool forward);
    void UpdateModulationActivity(uint32_t now);
    uint16_t ApplyAttenuverter(size_t input,uint16_t knob_value) const;
    void UpdateDirectControls();
    void LoadDefaultConfiguration();
    void DispatchMacro(size_t knob_index, uint8_t value);
    void SendAssignment(size_t knob_index, size_t assignment_index,
                        const neo_trinity::ParameterAssignment &assignment,
                        uint8_t value, bool force_both_sides = false);
    uint8_t ResolveAssignmentValue(const neo_trinity::ParameterAssignment &assignment,
                                   uint8_t value) const;
    void UpdateLeds();
};
}

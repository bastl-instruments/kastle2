/*
 * Neo Trinity Controller — direct-only Kastle 2 application
 * Copyright (c) 2026
 */
#include "NeoTrinityController.hpp"
#include <algorithm>
#include "pico/stdlib.h"
#include "common/core/Kastle2.hpp"

using namespace kastle2;

namespace {
constexpr uint8_t kModeValues[] = {21,63,106};
}

void NeoTrinityController::Init() {
    active_page_ = 0;
    LoadDefaultConfiguration();
    voice_mode_ = config_.hardware.voice_mode_startup_enabled;
    knob_sides_ = config_.hardware.knob_sides;
    for (auto &knob : assignment_last_sent_)
        for (auto &assignment : knob)
            for (auto &channel : assignment)
                for (auto &side : channel) side = 255;
    neo_mode_ = NeoMode::LFO;
    lfo_rate_hz_ = 1.0f;

    for (uint8_t p=0; p<static_cast<uint8_t>(Hardware::Pot::COUNT); ++p)
        Kastle2::base.SetMidiOutPotEnabled(static_cast<Hardware::Pot>(p),false);
    Kastle2::base.SetFeatureEnabled(Base::Feature::LFO_MOD_MAPPING,false);
    Kastle2::base.GetLfo().SetFrequency(lfo_rate_hz_);

    shift_gesture_used_ = false;
    shift_mode_chord_used_ = false;
    mode_gesture_used_ = false;
    for (size_t i = 0; i < neo_trinity::kKnobCount; ++i)
        shift_pot_baselines_[i] = ReadPot(i);
    mod_initialized_.fill(false);
    mod_active_.fill(false);
    mod_last_change_ms_.fill(0);
    led_feedback_until_ = 0;
    DispatchMacro(0, kModeValues[static_cast<uint8_t>(neo_mode_)]);
}
void NeoTrinityController::DeInit() {}

FASTCODE void NeoTrinityController::AudioLoop(q15_t *input,q15_t *output,size_t size) {
    for(size_t i=0;i<size*2;++i) output[i]=input[i];
}
void NeoTrinityController::MidiCallback(midi::Message *msg) { (void)msg; }

uint16_t NeoTrinityController::ReadPot(size_t index) const {
    if(index>=kPotInputs.size()) return 0;
    const int32_t raw=Kastle2::hw.GetAnalogValue(kPotInputs[index]);
    return static_cast<uint16_t>(std::clamp<int32_t>(raw,0,4095));
}
uint8_t NeoTrinityController::ToCcValue(uint16_t raw) {
    return static_cast<uint8_t>(std::clamp<int>((static_cast<uint32_t>(raw)*127u+2047u)/4095u,0,127));
}
bool NeoTrinityController::PotMoved(uint16_t now,uint16_t before,uint16_t threshold) {
    return now>before ? now-before>=threshold : before-now>=threshold;
}

void NeoTrinityController::CyclePage(bool forward) {
    if (config_.page_count == 0) return;
    if (forward)
        active_page_ = static_cast<uint8_t>((active_page_ + 1) % config_.page_count);
    else
        active_page_ = static_cast<uint8_t>(
            (active_page_ + config_.page_count - 1) % config_.page_count);
    for (auto &knob : assignment_last_sent_)
        for (auto &assignment : knob)
            for (auto &channel : assignment)
                for (auto &side : channel) side = 255;
    led_feedback_until_ = to_ms_since_boot(get_absolute_time()) + 220;
}

void NeoTrinityController::HandleShiftGesture() {
    const bool shift = Kastle2::hw.Pressed(Hardware::Button::SHIFT);
    const bool mode = Kastle2::hw.Pressed(Hardware::Button::MODE);

    if (Kastle2::hw.JustPressed(Hardware::Button::SHIFT)) {
        shift_gesture_used_ = false;
        shift_mode_chord_used_ = false;
        for (size_t i = 0; i < neo_trinity::kKnobCount; ++i)
            shift_pot_baselines_[i] = ReadPot(i);
    }

    // SHIFT+MODE advances one page; the chord consumes both button taps.
    if (shift && mode && !shift_mode_chord_used_) {
        shift_mode_chord_used_ = true;
        shift_gesture_used_ = true;
        mode_gesture_used_ = true;
        CyclePage(true);
    }

    // While SHIFT is held, each moved knob selects a side from its absolute
    // position: lower half = LEFT, upper half = RIGHT.
    if (shift && !shift_mode_chord_used_) {
        for (size_t i = 0; i < neo_trinity::kKnobCount; ++i) {
            const uint16_t position = ReadPot(i);
            if (!PotMoved(position, shift_pot_baselines_[i])) continue;
            shift_gesture_used_ = true;
            const neo_trinity::Side selected =
                position < 2048 ? neo_trinity::Side::LEFT : neo_trinity::Side::RIGHT;
            if (knob_sides_[i] != selected) {
                knob_sides_[i] = selected;
                for (auto &slot : assignment_last_sent_[i])
                    for (auto &channel : slot)
                        for (auto &side : channel) side = 255;
                led_feedback_until_ = to_ms_since_boot(get_absolute_time()) + 180;
            }
            shift_pot_baselines_[i] = position;
        }
    }

    if (Kastle2::hw.JustReleased(Hardware::Button::SHIFT)) {
        if (!shift_gesture_used_) CyclePage(false);
        shift_mode_chord_used_ = false;
        shift_gesture_used_ = false;
    }

    if (Kastle2::hw.JustReleased(Hardware::Button::MODE)) {
        if (!mode_gesture_used_ && !shift) {
            voice_mode_ = !voice_mode_;
            // VOICE changes the destination CC pair for MODE_PARAMETER, so
            // invalidate values as well as the effective routing state.
            for (auto &knob : assignment_last_sent_)
                for (auto &assignment : knob)
                    for (auto &channel : assignment)
                        for (auto &side : channel) side = 255;
        }
        mode_gesture_used_ = false;
    }
}

void NeoTrinityController::UpdateModulationActivity(uint32_t now) {
    for(size_t i=0;i<kModInputs;++i) {
        const int32_t raw=Kastle2::hw.GetAnalogValue(kModInputPins[i]);
        const uint16_t value=static_cast<uint16_t>(std::clamp<int32_t>(raw,0,4095));
        if(!mod_initialized_[i]) {
            mod_last_value_[i]=value;
            mod_last_change_ms_[i]=now;
            mod_initialized_[i]=true;
            continue;
        }

        if(PotMoved(value,mod_last_value_[i],kModActivityThreshold)) {
            mod_last_value_[i]=value;
            mod_last_change_ms_[i]=now;
            mod_active_[i]=true;
        } else if(now-mod_last_change_ms_[i]>=kModIdleTimeoutMs) {
            mod_active_[i]=false;
        }
    }
}

uint16_t NeoTrinityController::ApplyAttenuverter(size_t input,uint16_t knob_value) const {
    if(input>=kModInputs || !mod_active_[input]) return knob_value;

    const int32_t raw=Kastle2::hw.GetAnalogValue(kModInputPins[input]);
    const int32_t cv=std::clamp<int32_t>(raw,0,4095)-2048;
    const int32_t amount=static_cast<int32_t>(knob_value)-2048;
    const int32_t modulated=2048+(cv*amount)/2048;
    return static_cast<uint16_t>(std::clamp<int32_t>(modulated,0,4095));
}


void NeoTrinityController::LoadDefaultConfiguration() {
    using namespace neo_trinity;
    config_ = ControlConfiguration{};
    config_.patch.device_count = 1;
    config_.patch.first_midi_channel = 1;
    config_.hardware.voice_mode_startup_enabled = false;
    config_.hardware.modulation_activity_threshold = kModActivityThreshold;
    config_.hardware.modulation_idle_timeout_ms = kModIdleTimeoutMs;
    config_.hardware.knob_sides.fill(Side::LEFT);
    config_.page_count = 1;
    ControlPage &page = config_.pages[0];
    page.id = "default";
    page.name = "Default";
    page.alias = "Default";
    page.led2_color = {48, 112, 196};
    const auto set = [&page](uint8_t knob, const char *alias,
                             ParameterKind kind, uint8_t cc, const char *label) {
        KnobMacro &macro = page.knobs[knob];
        macro.alias = alias;
        macro.assignment_count = 1;
        macro.assignments[0] = {kind, 0, 0, cc, label, "", ""};
    };
    set(0, "Mode selection", ParameterKind::MODE_SELECT, 3, "Mode selection");
    set(1, "Mute", ParameterKind::MUTE, 4, "Mute");
    set(2, "Mode-specific parameter", ParameterKind::MODE_PARAMETER, 12, "Mode-specific parameter");
    set(3, "Bipolar", ParameterKind::BIPOLAR, 5, "Bipolar");
    set(4, "Rate", ParameterKind::RATE, 2, "Rate");
    set(5, "Attenuversion", ParameterKind::ATTENUVERSION, 7, "Attenuversion");
}

uint8_t NeoTrinityController::ResolveAssignmentValue(
    const neo_trinity::ParameterAssignment &assignment, uint8_t value) const {
    if (assignment.kind == neo_trinity::ParameterKind::MODE_SELECT)
        return kModeValues[static_cast<uint8_t>(neo_mode_)];
    return value;
}

void NeoTrinityController::SendAssignment(
    size_t knob_index, size_t assignment_index,
    const neo_trinity::ParameterAssignment &assignment,
    uint8_t value, bool force_both_sides) {
    using namespace neo_trinity;
    if (knob_index >= kKnobCount || assignment_index >= kMaxAssignmentsPerKnob ||
        !IsValidAssignment(config_.patch, assignment)) return;
    const uint8_t channel = ResolveMidiChannel(config_.patch, assignment);
    const bool both = force_both_sides || voice_mode_;
    uint8_t left_cc = assignment.base_cc;
    uint8_t right_cc = static_cast<uint8_t>(assignment.base_cc + kRightSideCcOffset);
    uint8_t left_value = value;
    uint8_t right_value = value;
    if (assignment.kind == ParameterKind::MODE_PARAMETER) {
        switch (neo_mode_) {
        case NeoMode::LFO: left_cc = 12; right_cc = 32; break;
        case NeoMode::ENV: left_cc = 15; right_cc = 35; break;
        case NeoMode::CV: left_cc = 18; right_cc = 38; break;
        }
        if (both) { left_cc = 18; right_cc = 35; }
    } else if (assignment.kind == ParameterKind::MODE_SELECT) {
        left_cc = 3;
        right_cc = 23;
        if (both) {
            left_value = kModeValues[static_cast<uint8_t>(NeoMode::CV)];
            right_value = kModeValues[static_cast<uint8_t>(NeoMode::ENV)];
        }
    }
    const uint8_t first_side = both ? 0 :
        (knob_sides_[knob_index] == Side::RIGHT ? 1 : 0);
    const uint8_t last_side = both ? 1 : first_side;
    for (uint8_t side = first_side; side <= last_side; ++side) {
        const uint8_t cc = side == 0 ? left_cc : right_cc;
        const uint8_t send_value = side == 0 ? left_value : right_value;
        uint8_t &cached = assignment_last_sent_[knob_index][assignment_index][channel][side];
        if (cached == send_value) continue;
        midi::Message msg(midi::Message::Type::CONTROL_CHANGE, channel, cc, send_value);
        if (Kastle2::midi.Send(&msg)) cached = send_value;
    }
}

void NeoTrinityController::DispatchMacro(size_t knob_index, uint8_t value) {
    using namespace neo_trinity;
    if (active_page_ >= config_.page_count || knob_index >= kKnobCount) return;
    const KnobMacro &macro = config_.pages[active_page_].knobs[knob_index];
    const uint8_t count = std::min<uint8_t>(macro.assignment_count, kMaxAssignmentsPerKnob);
    for (uint8_t i = 0; i < count; ++i) {
        const ParameterAssignment &assignment = macro.assignments[i];
        SendAssignment(knob_index, i, assignment, ResolveAssignmentValue(assignment, value));
    }
}


void NeoTrinityController::UpdateDirectControls() {
    if (!voice_mode_ && !Kastle2::hw.Pressed(Hardware::Button::MODE)) {
        const uint16_t p1 = ReadPot(0);
        const uint8_t band = static_cast<uint8_t>(std::min<uint16_t>((static_cast<uint32_t>(p1) * 3u) / 4096u, 2));
        if (static_cast<uint8_t>(neo_mode_) != band) {
            neo_mode_ = static_cast<NeoMode>(band);
            for (auto &knob : assignment_last_sent_)
                for (auto &assignment : knob)
                    for (auto &channel : assignment)
                        for (auto &side : channel) side = 255;
        }
    }
    // Each physical patchbay input modulates the macro at the same index.
    // Apply modulation before dispatch so every assignment in a macro receives
    // the same effective value.
    DispatchMacro(1, ToCcValue(ApplyAttenuverter(1, ReadPot(1))));
    if (!Kastle2::hw.Pressed(Hardware::Button::MODE))
        DispatchMacro(2, ToCcValue(ApplyAttenuverter(2, ReadPot(2))));
    DispatchMacro(3, ToCcValue(ApplyAttenuverter(3, ReadPot(3))));
    DispatchMacro(4, ToCcValue(ApplyAttenuverter(4, ReadPot(4))));
    DispatchMacro(5, ToCcValue(ApplyAttenuverter(5, ReadPot(5))));
    const float normalized = static_cast<float>(ReadPot(6)) / 4095.0f;
    lfo_rate_hz_ = kMinLfoHz + normalized * (kMaxLfoHz - kMinLfoHz);
    Kastle2::base.GetLfo().SetFrequency(lfo_rate_hz_);
    // Macro 1's MODE_SELECT assignment remains categorical; any additional
    // continuous assignments on that macro receive the modulated value.
    const uint16_t mode_macro_value = static_cast<uint16_t>(
        kModeValues[static_cast<uint8_t>(neo_mode_)] * 4095u / 127u);
    DispatchMacro(0, ToCcValue(ApplyAttenuverter(0, mode_macro_value)));
}
void NeoTrinityController::UpdateLeds() {
    const uint32_t now=to_ms_since_boot(get_absolute_time());
    if(now<led_feedback_until_) {
        Kastle2::hw.SetLed(Hardware::Led::LED_1,255,255,255);
    } else if (voice_mode_) {
        Kastle2::hw.SetLed(Hardware::Led::LED_1,255,255,255);
    } else {
        Kastle2::hw.SetLed(Hardware::Led::LED_1,255,0,0);
    }
    if (active_page_ < config_.page_count) {
        const auto &color = config_.pages[active_page_].led2_color;
        Kastle2::hw.SetLed(Hardware::Led::LED_2, color.red, color.green, color.blue);
    } else {
        Kastle2::hw.SetLed(Hardware::Led::LED_2, 0, 0, 0);
    }
    const uint32_t half_period_ms=static_cast<uint32_t>(500.0f/std::max(lfo_rate_hz_,0.05f));
    const bool lfo_led_on=((now/std::max<uint32_t>(half_period_ms,1u))&1u)==0;
    uint8_t red=0,green=0,blue=0;
    switch(neo_mode_) {
    case NeoMode::LFO: blue=255; break;
    case NeoMode::ENV: green=255; break;
    case NeoMode::CV: red=255; green=96; break;
    }
    Kastle2::hw.SetLed(Hardware::Led::LED_3,
        lfo_led_on?red:0,lfo_led_on?green:0,lfo_led_on?blue:0);
}

void NeoTrinityController::UiLoop() {
    HandleShiftGesture();
    const uint32_t now=to_ms_since_boot(get_absolute_time());
    UpdateModulationActivity(now);

    if(!Kastle2::hw.Pressed(Hardware::Button::SHIFT))
        UpdateDirectControls();
    UpdateLeds();
}

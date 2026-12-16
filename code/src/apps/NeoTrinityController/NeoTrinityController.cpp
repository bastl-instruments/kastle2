/*
 * Neo Trinity Controller — direct-only Kastle 2 application
 * Copyright (c) 2026
 */
#include "NeoTrinityController.hpp"
#include "NeoTrinityGeneratedConfig.hpp"
#include "NeoTrinityFlashConfig.hpp"
#include <algorithm>
#include <new>
#include "pico/stdlib.h"
#include "common/core/Kastle2.hpp"

using namespace kastle2;

namespace {
constexpr uint8_t kModeValues[] = {21,63,106};
}

void NeoTrinityController::Init() {
    active_page_ = 0;
    LoadDefaultConfiguration();
    for (auto &knob : assignment_last_sent_)
        for (auto &assignment : knob)
            for (auto &channel : assignment) channel = 255;
    for (auto &knob : assignment_last_cc_)
        for (auto &assignment : knob)
            for (auto &channel : assignment) channel = 255;
    neo_mode_ = NeoMode::LFO;
    lfo_rate_hz_ = 1.0f;

    for (uint8_t p=0; p<static_cast<uint8_t>(Hardware::Pot::COUNT); ++p)
        Kastle2::base.SetMidiOutPotEnabled(static_cast<Hardware::Pot>(p),false);
    Kastle2::base.SetFeatureEnabled(Base::Feature::LFO_MOD_MAPPING,false);
    Kastle2::base.GetLfo().SetFrequency(lfo_rate_hz_);

    shift_mode_chord_used_ = false;
    mod_initialized_.fill(false);
    mod_active_.fill(false);
    mod_last_change_ms_.fill(0);
    led_feedback_until_ = 0;
    ApplyPageSettings();
    DispatchMacro(0, kModeValues[static_cast<uint8_t>(neo_mode_)]);
}
void NeoTrinityController::DeInit() {}

FASTCODE void NeoTrinityController::AudioLoop(q15_t *input,q15_t *output,size_t size) {
    for(size_t i=0;i<size*2;++i) output[i]=input[i];
}
void NeoTrinityController::MidiCallback(midi::Message *msg) { (void)msg; }

bool NeoTrinityController::SendCc(uint8_t channel, uint8_t cc, uint8_t value) {
    midi::Message msg(midi::Message::Type::CONTROL_CHANGE, channel, cc, value);
    return Kastle2::midi.Send(&msg);
}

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
            for (auto &channel : assignment) channel = 255;
    for (auto &knob : assignment_last_cc_)
        for (auto &assignment : knob)
            for (auto &channel : assignment) channel = 255;
    ApplyPageSettings();
    led_feedback_until_ = to_ms_since_boot(get_absolute_time()) + 220;
}

void NeoTrinityController::HandleShiftGesture() {
    const bool shift = Kastle2::hw.Pressed(Hardware::Button::SHIFT);
    const bool mode = Kastle2::hw.Pressed(Hardware::Button::MODE);

    if (Kastle2::hw.JustPressed(Hardware::Button::SHIFT))
        shift_mode_chord_used_ = false;

    // SHIFT+MODE advances one page; the chord consumes the SHIFT tap.
    if (shift && mode && !shift_mode_chord_used_) {
        shift_mode_chord_used_ = true;
        CyclePage(true);
    }

    if (Kastle2::hw.JustReleased(Hardware::Button::SHIFT)) {
        if (!shift_mode_chord_used_) CyclePage(false);
        shift_mode_chord_used_ = false;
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
    // Keep a known-good compiled configuration as the recovery path. A missing,
    // corrupt, or unsupported K2NT block must never prevent the app from starting.
    // Construct in place: assigning from a by-value return would build a
    // ~13.7 KB temporary on the 4 KiB stack.
    new (&config_) neo_trinity::ControlConfiguration(
        neo_trinity::MakeGeneratedConfiguration());
    flash_config_status_ = neo_trinity::LoadFlashConfiguration(config_);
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
    uint8_t value) {
    using namespace neo_trinity;
    if (knob_index >= kKnobCount || assignment_index >= kMaxAssignmentsPerKnob ||
        !IsValidAssignment(config_.patch, assignment)) return;

    const uint8_t channel = ResolveMidiChannel(config_.patch, assignment);
    const size_t settings_index =
        static_cast<size_t>(assignment.device_index) * kChannelsPerDevice * 2 +
        assignment.neo_channel;
    auto &channel_settings = config_.pages[active_page_].channel_settings[settings_index];
    uint8_t base_cc = assignment.base_cc;
    if (assignment.kind == ParameterKind::MODE_PARAMETER) {
        base_cc = channel_settings.mode == 0 ? 12 :
                  channel_settings.mode == 1 ? 15 : 18;
    } else if (assignment.kind == ParameterKind::TRIG_GENERATOR_MODE_SELECT) {
        base_cc = 10;
    } else if (assignment.kind == ParameterKind::TRIG_GENERATOR_VALUE) {
        base_cc = 11;
    }
    const uint8_t cc = static_cast<uint8_t>(base_cc +
        ((assignment.neo_channel % 2) ? kAlternateNeoChannelCcOffset : 0));
    uint8_t &cached = assignment_last_sent_[knob_index][assignment_index][channel];
    uint8_t &cached_cc = assignment_last_cc_[knob_index][assignment_index][channel];
    if (cached == value && cached_cc == cc) {
        if (assignment.kind == ParameterKind::MODE_SELECT)
            channel_settings.mode = static_cast<uint8_t>(neo_mode_);
        return;
    }
    if (SendCc(channel, cc, value)) {
        cached = value;
        cached_cc = cc;
        if (assignment.kind == ParameterKind::MODE_SELECT)
            channel_settings.mode = static_cast<uint8_t>(neo_mode_);
    }
}

void NeoTrinityController::ApplyPageSettings() {
    using namespace neo_trinity;
    if (active_page_ >= config_.page_count) return;
    const ControlPage &page = config_.pages[active_page_];
    for (uint8_t device = 0; device < config_.patch.device_count; ++device) {
        for (uint8_t neo_channel = 0; neo_channel < kChannelsPerDevice * 2; ++neo_channel) {
            const auto &settings = page.channel_settings[
                static_cast<size_t>(device) * kChannelsPerDevice * 2 + neo_channel];
            const uint8_t pair = neo_channel % 2;
            const uint8_t midi_channel = static_cast<uint8_t>(
                (config_.patch.first_midi_channel - 1) +
                device * kChannelsPerDevice + neo_channel / 2);
            const uint8_t offset = pair ? kAlternateNeoChannelCcOffset : 0;
            if (settings.send_mode)
                SendCc(midi_channel, static_cast<uint8_t>(3 + offset),
                       kModeValues[settings.mode]);
            const uint8_t mode_cc = settings.mode == 0 ? 12 :
                                    settings.mode == 1 ? 15 : 18;
            SendCc(midi_channel, static_cast<uint8_t>(mode_cc + offset),
                   settings.mode_parameter);
            SendCc(midi_channel, static_cast<uint8_t>(pair ? 22 : 2),
                   settings.rate);
        }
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
    {
        const uint16_t p1 = ReadPot(0);
        const uint8_t band = static_cast<uint8_t>(std::min<uint16_t>((static_cast<uint32_t>(p1) * 3u) / 4096u, 2));
        if (static_cast<uint8_t>(neo_mode_) != band) {
            neo_mode_ = static_cast<NeoMode>(band);
            for (auto &knob : assignment_last_sent_)
                for (auto &assignment : knob)
                    for (auto &channel : assignment) channel = 255;
        }
    }
    // Dispatch mode selection first so mode-specific assignments later in
    // the frame resolve against the newly selected per-channel mode.
    const uint16_t mode_macro_value = static_cast<uint16_t>(
        kModeValues[static_cast<uint8_t>(neo_mode_)] * 4095u / 127u);
    DispatchMacro(0, ToCcValue(ApplyAttenuverter(0, mode_macro_value)));
    // Each physical patchbay input modulates the macro at the same index.
    // Apply modulation before dispatch so every assignment in a macro receives
    // the same effective value.
    DispatchMacro(1, ToCcValue(ApplyAttenuverter(1, ReadPot(1))));
    DispatchMacro(2, ToCcValue(ApplyAttenuverter(2, ReadPot(2))));
    DispatchMacro(3, ToCcValue(ApplyAttenuverter(3, ReadPot(3))));
    DispatchMacro(4, ToCcValue(ApplyAttenuverter(4, ReadPot(4))));
    DispatchMacro(5, ToCcValue(ApplyAttenuverter(5, ReadPot(5))));
    const float normalized = static_cast<float>(ReadPot(6)) / 4095.0f;
    lfo_rate_hz_ = kMinLfoHz + normalized * (kMaxLfoHz - kMinLfoHz);
    Kastle2::base.GetLfo().SetFrequency(lfo_rate_hz_);
}
void NeoTrinityController::UpdateLeds() {
    const uint32_t now=to_ms_since_boot(get_absolute_time());
    if(now<led_feedback_until_) {
        Kastle2::hw.SetLed(Hardware::Led::LED_1,255,255,255);
    } else {
        Kastle2::hw.SetLed(Hardware::Led::LED_1,0,0,0);
    }
    if (flash_config_status_ != neo_trinity::FlashConfigStatus::LOADED) {
        // Temporary flash-read diagnostic: when the K2NT magic is missing,
        // display the four bytes actually visible through the XIP mapping.
        if (flash_config_status_ == neo_trinity::FlashConfigStatus::MISSING_MAGIC) {
            const volatile auto *raw = reinterpret_cast<const volatile uint8_t *>(
                neo_trinity::kFlashConfigAddress);
            Kastle2::hw.SetLed(Hardware::Led::LED_2, raw[0], raw[1], raw[2]);
            Kastle2::hw.SetLed(Hardware::Led::LED_1, raw[3], 0, 0);
        } else {
            // Other diagnostic colors identify header, CRC, and payload errors.
            uint8_t red = 255, green = 0, blue = 0;
            switch (flash_config_status_) {
            case neo_trinity::FlashConfigStatus::MISSING_MAGIC: break;
            case neo_trinity::FlashConfigStatus::INVALID_HEADER: red = 255; green = 96; blue = 0; break; // orange
            case neo_trinity::FlashConfigStatus::INVALID_CRC: red = 255; green = 0; blue = 160; break; // magenta
            case neo_trinity::FlashConfigStatus::INVALID_PAYLOAD: red = 255; green = 160; blue = 0; break; // amber
            case neo_trinity::FlashConfigStatus::LOADED: break;
            }
            Kastle2::hw.SetLed(Hardware::Led::LED_2, red, green, blue);
        }
    } else if (active_page_ < config_.page_count) {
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

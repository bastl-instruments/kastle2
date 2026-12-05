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
constexpr uint8_t kCcModeLeft = 3;
constexpr uint8_t kCcModeRight = 23;
constexpr uint8_t kCcMuteLeft = 4, kCcMuteRight = 24;
constexpr uint8_t kCcBipolarLeft = 5, kCcBipolarRight = 25;
constexpr uint8_t kCcRateLeft = 2, kCcRateRight = 22;
constexpr uint8_t kCcAttenuversionLeft = 7, kCcAttenuversionRight = 27;
constexpr uint8_t kCcLfoShapeLeft = 12, kCcLfoShapeRight = 32;
constexpr uint8_t kCcEnvShapeLeft = 15, kCcEnvShapeRight = 35;
constexpr uint8_t kCcCvScaleLeft = 18, kCcCvScaleRight = 38;
constexpr uint8_t kModeValues[] = {21,63,106};
constexpr uint8_t kChannelMasks[] = {1,2,4,3,5,6,7};
constexpr uint8_t kMidiChannelsPerBank = 3;
}

void NeoTrinityController::Init() {
    side_mode_ = SideMode::LEFT;
    active_page_ = 0;
    LoadDefaultConfiguration();
    voice_mode_ = config_.hardware.voice_mode_startup_enabled;
    knob_sides_ = config_.hardware.knob_sides;
    for (auto &knob : assignment_last_sent_)
        for (auto &assignment : knob)
            for (auto &channel : assignment)
                for (auto &side : channel) side = 255;
    bank_index_ = 0;
    neo_mode_ = NeoMode::LFO;
    channel_mask_ = 1;
    last_effective_mask_ = channel_mask_;
    reset_voltage_active_ = false;
    reset_last_voltage_ms_ = to_ms_since_boot(get_absolute_time());
    reset_last_value_ = 0;
    lfo_rate_hz_ = 1.0f;
    last_mode_value_ = 255;
    for (auto &pot : last_sent_)
        for (auto &channel : pot)
            for (auto &side : channel) side = 255;

    for (uint8_t p=0; p<static_cast<uint8_t>(Hardware::Pot::COUNT); ++p)
        Kastle2::base.SetMidiOutPotEnabled(static_cast<Hardware::Pot>(p),false);
    Kastle2::base.SetFeatureEnabled(Base::Feature::LFO_MOD_MAPPING,false);
    Kastle2::base.GetLfo().SetFrequency(lfo_rate_hz_);

    shift_gesture_used_ = false;
    bank_gesture_used_ = false;
    mode_gesture_used_ = false;
    for (size_t i = 0; i < neo_trinity::kKnobCount; ++i)
        shift_pot_baselines_[i] = ReadPot(i);
    mod_initialized_.fill(false);
    mod_active_.fill(false);
    mod_last_change_ms_.fill(0);
    overlay_masks_.fill(0);
    overlay_assigning_ = false;
    overlay_target_pot_ = -1;
    overlay_preview_mask_ = channel_mask_;
    overlay_confirm_mask_ = 0;
    overlay_confirm_started_ms_ = 0;
    led_feedback_until_ = 0;
    SendModeCc(0,0,neo_mode_);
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

void NeoTrinityController::SendModeCc(uint8_t channel,uint8_t side,NeoMode mode) {
    if(channel>=15 || side>=2) return;
    const uint8_t cc=side==0?kCcModeLeft:kCcModeRight;
    const uint8_t value=kModeValues[static_cast<uint8_t>(mode)];
    midi::Message msg(midi::Message::Type::CONTROL_CHANGE,channel,cc,value);
    Kastle2::midi.Send(&msg);
}
void NeoTrinityController::SendVoicePair(uint8_t channel) {
    SendModeCc(channel,0,NeoMode::CV);
    SendModeCc(channel,1,NeoMode::ENV);
}
void NeoTrinityController::SetNeoMode(NeoMode mode) {
    if(side_mode_==SideMode::VOICE || mode==neo_mode_) return;
    neo_mode_=mode;
    last_mode_value_=static_cast<uint8_t>(mode);
    const uint8_t side=side_mode_==SideMode::LEFT?0:1;
    const uint8_t effective_mask=GetEffectiveGlobalMask();
    for(uint8_t local=0;local<3;++local)
        if(effective_mask&(1u<<local))
            SendModeCc(static_cast<uint8_t>(bank_index_*kMidiChannelsPerBank+local),side,neo_mode_);
    for(auto &pot:last_sent_)
        for(auto &channel:pot)
            for(auto &value:channel) value=255;
    led_feedback_until_=to_ms_since_boot(get_absolute_time())+180;
}
void NeoTrinityController::SetArrangement(SideMode mode) {
    if(mode==side_mode_) return;
    side_mode_=mode;
    const uint8_t effective_mask=GetEffectiveGlobalMask();
    if(side_mode_==SideMode::VOICE) {
        for(uint8_t local=0;local<3;++local)
            if(effective_mask&(1u<<local))
                SendVoicePair(static_cast<uint8_t>(bank_index_*kMidiChannelsPerBank+local));
    } else {
        const uint8_t side=side_mode_==SideMode::LEFT?0:1;
        for(uint8_t local=0;local<3;++local)
            if(effective_mask&(1u<<local))
                SendModeCc(static_cast<uint8_t>(bank_index_*kMidiChannelsPerBank+local),side,neo_mode_);
    }
    for(auto &pot:last_sent_)
        for(auto &channel:pot)
            for(auto &value:channel) value=255;
    led_feedback_until_=to_ms_since_boot(get_absolute_time())+220;
}
void NeoTrinityController::SetChannelMask(uint8_t mask) {
    mask &= 0x07;
    if(mask==0 || mask==channel_mask_) return;
    channel_mask_=mask;
    // A global mask change resets every per-knob destination.
    overlay_masks_.fill(0);
    overlay_confirm_mask_=0;
    const uint8_t effective_mask=GetEffectiveGlobalMask();
    for(uint8_t local=0;local<3;++local) {
        if(!(effective_mask&(1u<<local))) continue;
        const uint8_t channel=static_cast<uint8_t>(bank_index_*kMidiChannelsPerBank+local);
        if(side_mode_==SideMode::VOICE) SendVoicePair(channel);
        else SendModeCc(channel,side_mode_==SideMode::LEFT?0:1,neo_mode_);
    }
    last_effective_mask_=effective_mask;
    for(auto &pot:last_sent_)
        for(auto &channel:pot)
            for(auto &value:channel) value=255;
    led_feedback_until_=to_ms_since_boot(get_absolute_time())+180;
}
void NeoTrinityController::SetBank(uint8_t bank) {
    if(bank>=kBankCount || bank==bank_index_) return;
    bank_index_=bank;
    const uint8_t effective_mask=GetEffectiveGlobalMask();
    for(uint8_t local=0;local<3;++local) {
        if(!(effective_mask&(1u<<local))) continue;
        const uint8_t channel=static_cast<uint8_t>(bank_index_*kMidiChannelsPerBank+local);
        if(side_mode_==SideMode::VOICE) SendVoicePair(channel);
        else SendModeCc(channel,side_mode_==SideMode::LEFT?0:1,neo_mode_);
    }
    last_effective_mask_=effective_mask;
    for(auto &pot:last_sent_)
        for(auto &channel:pot)
            for(auto &value:channel) value=255;
    led_feedback_until_=to_ms_since_boot(get_absolute_time())+260;
    bank_feedback_until_=to_ms_since_boot(get_absolute_time())+650;
}
void NeoTrinityController::CycleBank() {
    SetBank(static_cast<uint8_t>((bank_index_+1)%kBankCount));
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

void NeoTrinityController::CycleArrangement(bool forward) {
    int value=static_cast<int>(side_mode_);
    value=(value+(forward?1:2))%3;
    SetArrangement(static_cast<SideMode>(value));
}

void NeoTrinityController::HandleShiftGesture() {
    const bool shift = Kastle2::hw.Pressed(Hardware::Button::SHIFT);
    const bool mode = Kastle2::hw.Pressed(Hardware::Button::MODE);

    if (Kastle2::hw.JustPressed(Hardware::Button::SHIFT)) {
        shift_gesture_used_ = false;
        bank_gesture_used_ = false;
        for (size_t i = 0; i < neo_trinity::kKnobCount; ++i)
            shift_pot_baselines_[i] = ReadPot(i);
    }

    // SHIFT+MODE advances one page; the chord consumes both button taps.
    if (shift && mode && !bank_gesture_used_) {
        bank_gesture_used_ = true;
        shift_gesture_used_ = true;
        mode_gesture_used_ = true;
        CyclePage(true);
    }

    // While SHIFT is held, each moved knob selects a side from its absolute
    // position: lower half = LEFT, upper half = RIGHT.
    if (shift && !bank_gesture_used_) {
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
        bank_gesture_used_ = false;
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

void NeoTrinityController::HandleOverlayGesture() {
    const bool shift=Kastle2::hw.Pressed(Hardware::Button::SHIFT);
    const bool mode=Kastle2::hw.Pressed(Hardware::Button::MODE);

    // MODE alone enters overlay assignment. SHIFT+MODE remains the bank chord.
    if(Kastle2::hw.JustPressed(Hardware::Button::MODE) && !shift) {
        overlay_assigning_=true;
        overlay_target_pot_=-1;
        overlay_preview_mask_=channel_mask_;
        overlay_mask_changed_=false;
        overlay_mask_baseline_=ReadPot(2);
        overlay_pot_baselines_.fill(0);
        constexpr size_t targets[] = {1,3,4,5};
        for(size_t p : targets) overlay_pot_baselines_[p]=ReadPot(p);
    }

    if(overlay_assigning_ && mode && !shift) {
        // The first eligible control knob moved selects the overlay target.
        if(overlay_target_pot_<0) {
            constexpr size_t targets[] = {1,3,4,5};
            for(size_t p : targets) {
                if(PotMoved(ReadPot(p),overlay_pot_baselines_[p])) {
                    overlay_target_pot_=static_cast<int8_t>(p);
                    break;
                }
            }
        }

        // Once a target knob is selected, knob 3 previews its overlay mask.
        // Before that, MODE+knob 3 is reserved for RESET attenuverter depth.
        if(overlay_target_pot_>=0) {
            const uint16_t mask_pot=ReadPot(2);
            if(PotMoved(mask_pot,overlay_mask_baseline_)) {
                const uint8_t index=static_cast<uint8_t>(
                    std::min<uint16_t>((static_cast<uint32_t>(mask_pot)*7u)/4096u,6));
                overlay_preview_mask_=kChannelMasks[index];
                overlay_mask_changed_=true;
                overlay_mask_baseline_=mask_pot;
            }
        }
    }

    if(Kastle2::hw.JustReleased(Hardware::Button::MODE) && overlay_assigning_) {
        if(overlay_target_pot_>=0) {
            mode_gesture_used_=true;
            if(overlay_mask_changed_ && overlay_preview_mask_!=0) {
                const size_t target=static_cast<size_t>(overlay_target_pot_);
                overlay_masks_[target]=overlay_preview_mask_;
                for(auto &channel:last_sent_[target])
                    for(auto &value:channel) value=255;
                overlay_confirm_mask_=overlay_preview_mask_;
                overlay_confirm_started_ms_=to_ms_since_boot(get_absolute_time());
            }
        }
        overlay_assigning_=false;
        overlay_target_pot_=-1;
        // A MODE tap with no overlay target remains an arrangement-cycle tap.
    }

    // If SHIFT joins an in-progress assignment, cancel it cleanly.
    if(overlay_assigning_ && shift) {
        overlay_assigning_=false;
        overlay_target_pot_=-1;
        mode_gesture_used_=true;
    }
}

void NeoTrinityController::SendPotCc(size_t pot,uint8_t cc_left,uint8_t cc_right,uint8_t value) {
    if(pot>=kPots) return;
    const uint8_t destination_mask=overlay_masks_[pot]?overlay_masks_[pot]:GetEffectiveGlobalMask();
    for(uint8_t local=0;local<3;++local) {
        if(!(destination_mask&(1u<<local))) continue;
        const uint8_t ch=static_cast<uint8_t>(bank_index_*kMidiChannelsPerBank+local);
        const uint8_t first=side_mode_==SideMode::RIGHT?1:0;
        const uint8_t last=side_mode_==SideMode::LEFT?0:1;
        for(uint8_t side=first;side<=last;++side) {
            const uint8_t cc=side==0?cc_left:cc_right;
            if(last_sent_[pot][ch][side]==value) continue;
            midi::Message msg(midi::Message::Type::CONTROL_CHANGE,ch,cc,value);
            if(Kastle2::midi.Send(&msg)) last_sent_[pot][ch][side]=value;
        }
    }
}
void NeoTrinityController::SendModeSpecificPot(uint8_t value) {
    const uint8_t effective_mask=GetEffectiveGlobalMask();
    for(uint8_t local=0;local<3;++local) {
        if(!(effective_mask&(1u<<local))) continue;
        const uint8_t ch=static_cast<uint8_t>(bank_index_*kMidiChannelsPerBank+local);
        if(side_mode_==SideMode::VOICE) {
            if(last_sent_[2][ch][0]!=value) {
                midi::Message msg(midi::Message::Type::CONTROL_CHANGE,ch,kCcCvScaleLeft,value);
                if(Kastle2::midi.Send(&msg)) last_sent_[2][ch][0]=value;
            }
            if(last_sent_[2][ch][1]!=value) {
                midi::Message msg(midi::Message::Type::CONTROL_CHANGE,ch,kCcEnvShapeRight,value);
                if(Kastle2::midi.Send(&msg)) last_sent_[2][ch][1]=value;
            }
        } else {
            const uint8_t side=side_mode_==SideMode::LEFT?0:1;
            uint8_t cc=0;
            if(neo_mode_==NeoMode::LFO) cc=side==0?kCcLfoShapeLeft:kCcLfoShapeRight;
            else if(neo_mode_==NeoMode::ENV) cc=side==0?kCcEnvShapeLeft:kCcEnvShapeRight;
            else cc=side==0?kCcCvScaleLeft:kCcCvScaleRight;
            if(last_sent_[2][ch][side]!=value) {
                midi::Message msg(midi::Message::Type::CONTROL_CHANGE,ch,cc,value);
                if(Kastle2::midi.Send(&msg)) last_sent_[2][ch][side]=value;
            }
        }
    }
}

uint8_t NeoTrinityController::GetEffectiveGlobalMask() const {
    if(!reset_voltage_active_ || !Kastle2::hw.Pressed(Hardware::Button::MODE) ||
       (overlay_assigning_ && overlay_target_pot_>=0))
        return channel_mask_;

    // MODE + LFO MOD attenuverts the RESET voltage. The knob center is zero;
    // positive/negative travel applies up to +/-3 steps in the circular mask list.
    const int32_t attenuverter=static_cast<int32_t>(ReadPot(2))-2048;
    const int32_t reset_cv=reset_last_value_;
    const int32_t numerator=reset_cv*attenuverter*3;
    constexpr int32_t denominator=4095*2048;
    const int32_t offset=numerator>=0
        ? (numerator+denominator/2)/denominator
        : (numerator-denominator/2)/denominator;

    uint8_t base_index=0;
    for(uint8_t i=0;i<7;++i) {
        if(kChannelMasks[i]==channel_mask_) {
            base_index=i;
            break;
        }
    }
    const int32_t wrapped=(static_cast<int32_t>(base_index)+offset+7*4)%7;
    return kChannelMasks[static_cast<uint8_t>(wrapped)];
}

void NeoTrinityController::UpdateResetMaskModulation(uint32_t now) {
    const int32_t raw=std::clamp<int32_t>(
        Kastle2::hw.GetAnalogValue(Hardware::AnalogInput::RESET),0,4095);
    if(raw>kResetVoltageThreshold) {
        reset_voltage_active_=true;
        reset_last_voltage_ms_=now;
        reset_last_value_=static_cast<uint16_t>(raw);
    } else if(now-reset_last_voltage_ms_>=kModIdleTimeoutMs) {
        reset_voltage_active_=false;
        reset_last_value_=0;
    }

    const uint8_t effective_mask=GetEffectiveGlobalMask();
    if(effective_mask==last_effective_mask_) return;

    // Reassert mode configuration on channels newly selected by the CV offset.
    for(uint8_t local=0;local<3;++local) {
        if(!(effective_mask&(1u<<local))) continue;
        const uint8_t channel=static_cast<uint8_t>(bank_index_*kMidiChannelsPerBank+local);
        if(side_mode_==SideMode::VOICE) SendVoicePair(channel);
        else SendModeCc(channel,side_mode_==SideMode::LEFT?0:1,neo_mode_);
    }
    last_effective_mask_=effective_mask;

    // Force current physical values to the newly selected destinations.
    for(auto &pot:last_sent_)
        for(auto &channel:pot)
            for(auto &value:channel) value=255;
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
    config_.hardware.modulation_routes[0] = {true, ModSource::PITCH_MOD, 4, 127};
    config_.hardware.modulation_routes[1] = {true, ModSource::TIMBRE_MOD, 5, 127};
    config_.hardware.modulation_routes[2] = {true, ModSource::MODE_MOD, 2, 127};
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
    DispatchMacro(1, ToCcValue(ReadPot(1)));
    if (!Kastle2::hw.Pressed(Hardware::Button::MODE))
        DispatchMacro(2, ToCcValue(ApplyAttenuverter(2, ReadPot(2))));
    DispatchMacro(3, ToCcValue(ReadPot(3)));
    DispatchMacro(4, ToCcValue(ApplyAttenuverter(0, ReadPot(4))));
    DispatchMacro(5, ToCcValue(ApplyAttenuverter(1, ReadPot(5))));
    const float normalized = static_cast<float>(ReadPot(6)) / 4095.0f;
    lfo_rate_hz_ = kMinLfoHz + normalized * (kMaxLfoHz - kMinLfoHz);
    Kastle2::base.GetLfo().SetFrequency(lfo_rate_hz_);
    DispatchMacro(0, kModeValues[static_cast<uint8_t>(neo_mode_)]);
}
void NeoTrinityController::UpdateLeds() {
    const uint32_t now=to_ms_since_boot(get_absolute_time());
    if(now<bank_feedback_until_) {
        switch(bank_index_) {
        case 0: Kastle2::hw.SetLed(Hardware::Led::LED_1,0,0,255); break;
        case 1: Kastle2::hw.SetLed(Hardware::Led::LED_1,160,0,255); break;
        case 2: Kastle2::hw.SetLed(Hardware::Led::LED_1,0,190,190); break;
        case 3: Kastle2::hw.SetLed(Hardware::Led::LED_1,255,128,0); break;
        default: Kastle2::hw.SetLed(Hardware::Led::LED_1,255,0,128); break;
        }
    } else if(now<led_feedback_until_) {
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

/*
 * Neo Trinity Controller v2 — Kastle 2 application
 * Copyright (c) 2026
 */
#include "NeoTrinityController.hpp"
#include <algorithm>
#include <cstdlib>
#include "pico/stdlib.h"
#include "common/core/Kastle2.hpp"

using namespace kastle2;

namespace {
constexpr uint8_t kLeftCcRate=2, kRightCcRate=22;
constexpr uint8_t kLeftCcMute=4, kRightCcMute=24;
constexpr uint8_t kLeftCcBipolar=5, kRightCcBipolar=25;
constexpr uint8_t kLeftCcAttenuversion=7, kRightCcAttenuversion=27;
constexpr uint8_t kLeftCcLfoShape=12, kRightCcLfoShape=32;
constexpr uint8_t kLeftCcEnvShape=15, kRightCcEnvShape=35;
constexpr uint8_t kLeftCcCvScale=18, kRightCcCvScale=38;
}

void NeoTrinityController::Init() {
    page_=Page::DIRECT;
    operating_mode_=OperatingMode::DIRECT;
    selected_control_=0;
    controls_={};
    for(auto &c:controls_) {
        c.route_mask=1; c.side=SideMode::LEFT; c.destination=Destination::RATE;
        c.modulation_enabled=false; c.source=Source::LFO; c.depth=.5f; c.offset=.5f;
        c.direct_value=64;
        for(uint8_t ch=0;ch<3;++ch) for(uint8_t s=0;s<2;++s) {
            c.last_cc[ch][s]=255; c.last_value[ch][s]=255;
        }
    }
    for(uint8_t p=0;p<static_cast<uint8_t>(Hardware::Pot::COUNT);++p)
        Kastle2::base.SetMidiOutPotEnabled(static_cast<Hardware::Pot>(p),false);
    Kastle2::base.SetFeatureEnabled(Base::Feature::LFO_MOD_MAPPING,false);
    lfo_rate_hz_=1.0f;
    Kastle2::base.GetLfo().SetFrequency(lfo_rate_hz_);
    shift_gesture_used_=false; shift_was_pressed_=false; page_baseline_valid_=false;
    led_overlay_until_=0;
    CapturePageBaseline();
}
void NeoTrinityController::DeInit() {}

FASTCODE void NeoTrinityController::AudioLoop(q15_t *input,q15_t *output,size_t size) {
    for(size_t i=0;i<size*2;++i) output[i]=input[i];
}
void NeoTrinityController::MidiCallback(midi::Message *msg) { (void)msg; }

uint16_t NeoTrinityController::ReadPot(size_t i) const {
    if(i>=kPots.size()) return 0;
    const int32_t raw=Kastle2::hw.GetAnalogValue(kPots[i]);
    return static_cast<uint16_t>(std::clamp<int32_t>(raw,0,4095));
}
float NeoTrinityController::Clamp01(float v) { return std::clamp(v,0.0f,1.0f); }
uint8_t NeoTrinityController::ToCcValue(float v) {
    return static_cast<uint8_t>(std::clamp(static_cast<int>(v*127.0f+0.5f),0,127));
}
bool NeoTrinityController::PotMoved(uint16_t a,uint16_t b,uint16_t t) {
    return (a>b ? a-b : b-a)>=t;
}
void NeoTrinityController::CapturePageBaseline() {
    for(size_t i=0;i<kControls;++i) page_pot_baseline_[i]=ReadPot(i);
    page_baseline_valid_=true;
}
void NeoTrinityController::ShowLedOverlay(uint8_t r,uint8_t g,uint8_t b,uint32_t duration,bool spectrum) {
    led_overlay_r_=r; led_overlay_g_=g; led_overlay_b_=b;
    led_overlay_spectrum_=spectrum;
    led_overlay_until_=to_ms_since_boot(get_absolute_time())+duration;
}
void NeoTrinityController::SelectControl(size_t i) {
    if(i>=kControls || i==selected_control_) return;
    selected_control_=i;
    shift_gesture_used_=true;
    page_baseline_valid_=false;
    ShowLedOverlay(255,255,255,110);
}
void NeoTrinityController::HandleShiftSelection() {
    const bool pressed=Kastle2::hw.Pressed(Hardware::Button::SHIFT);
    if(Kastle2::hw.JustPressed(Hardware::Button::SHIFT)) {
        shift_gesture_used_=false;
        for(size_t i=0;i<kControls;++i) shift_pot_baseline_[i]=ReadPot(i);
    }
    if(pressed) {
        for(size_t i=0;i<kControls;++i) {
            if(PotMoved(ReadPot(i),shift_pot_baseline_[i],kSelectThreshold)) {
                shift_gesture_used_=true;
                SelectControl(i);
                shift_pot_baseline_[i]=ReadPot(i);
                break;
            }
        }
    }
    if(Kastle2::hw.JustReleased(Hardware::Button::SHIFT)) {
        if(!shift_gesture_used_) ToggleOperatingMode();
        page_baseline_valid_=false;
    }
    shift_was_pressed_=pressed;
}
void NeoTrinityController::CyclePage() {
    page_=static_cast<Page>((static_cast<uint8_t>(page_)+1)%static_cast<uint8_t>(Page::COUNT));
    page_baseline_valid_=false;
}
void NeoTrinityController::ToggleOperatingMode() {
    operating_mode_=operating_mode_==OperatingMode::DIRECT ? OperatingMode::MODULATION : OperatingMode::DIRECT;
}

void NeoTrinityController::SendModeCc(uint8_t channel,uint8_t side,NeoMode mode) {
    if(channel>=3 || side>=2) return;

    // TEST: Neo Trinity mode selection is being probed as three adjacent
    // MIDI-value bands: LFO 0-41, ENV 42-84, CV 85-127.
    // Send the midpoint of each band so the test is not sensitive to edges.
    static constexpr uint8_t kModeValues[] = {21,63,106};
    const uint8_t cc = side==0 ? 3 : 23;
    const uint8_t value = kModeValues[static_cast<uint8_t>(mode)];

    midi::Message msg(midi::Message::Type::CONTROL_CHANGE,channel,cc,value);
    Kastle2::midi.Send(&msg);
}

void NeoTrinityController::SetSideMode(uint8_t ch,uint8_t side,NeoMode mode) {
    if(ch>=3 || side>=2) return;
    if(side_modes_[ch][side]==mode) return;
    side_modes_[ch][side]=mode;
    SendModeCc(ch,side,mode);
    for(auto &c:controls_) {
        c.last_cc[ch][side]=255;
        c.last_value[ch][side]=255;
    }
}
void NeoTrinityController::SetVoicePair(uint8_t ch) {
    SetSideMode(ch,0,NeoMode::CV);
    SetSideMode(ch,1,NeoMode::ENV);
}

bool NeoTrinityController::ResolveCc(const Control &c,uint8_t ch,uint8_t side,Destination d,uint8_t &cc) const {
    if(ch>=3 || side>=2) return false;
    const bool left=(side==0);
    if(c.side==SideMode::LEFT && !left) return false;
    if(c.side==SideMode::RIGHT && left) return false;
    const NeoMode mode=side_modes_[ch][side];
    switch(d) {
    case Destination::RATE: cc=left?kLeftCcRate:kRightCcRate; return true;
    case Destination::ATTENUVERSION: cc=left?kLeftCcAttenuversion:kRightCcAttenuversion; return true;
    case Destination::BIPOLAR: cc=left?kLeftCcBipolar:kRightCcBipolar; return true;
    case Destination::MUTE: cc=left?kLeftCcMute:kRightCcMute; return true;
    case Destination::LFO_SHAPE:
        if(mode!=NeoMode::LFO) return false;
        cc=left?kLeftCcLfoShape:kRightCcLfoShape; return true;
    case Destination::ENV_SHAPE:
        if(mode!=NeoMode::ENV) return false;
        cc=left?kLeftCcEnvShape:kRightCcEnvShape; return true;
    case Destination::CV_QUANTIZER_SCALE:
        if(mode!=NeoMode::CV) return false;
        cc=left?kLeftCcCvScale:kRightCcCvScale; return true;
    default: return false;
    }
}
size_t NeoTrinityController::BuildValidDestinations(const Control &c,Destination *out,size_t cap) const {
    static constexpr Destination candidates[]={
        Destination::RATE,Destination::ATTENUVERSION,Destination::BIPOLAR,
        Destination::MUTE,Destination::LFO_SHAPE,Destination::ENV_SHAPE,
        Destination::CV_QUANTIZER_SCALE
    };
    size_t count=0;
    for(Destination d:candidates) {
        bool valid=true, any=false;
        for(uint8_t ch=0;ch<3;++ch) if(c.route_mask&(1u<<ch)) {
            for(uint8_t side=0;side<2;++side) {
                if(c.side==SideMode::LEFT && side!=0) continue;
                if(c.side==SideMode::RIGHT && side!=1) continue;
                // Voice mode only offers the mode-specific destination on its matching member.
                if(c.side==SideMode::VOICE && d==Destination::ENV_SHAPE && side==0) continue;
                if(c.side==SideMode::VOICE && d==Destination::CV_QUANTIZER_SCALE && side==1) continue;
                uint8_t cc=0;
                if(ResolveCc(c,ch,side,d,cc)) any=true;
                else if(d==Destination::LFO_SHAPE || d==Destination::ENV_SHAPE || d==Destination::CV_QUANTIZER_SCALE) valid=false;
            }
        }
        if(valid && any && count<cap) out[count++]=d;
    }
    return count;
}

void NeoTrinityController::SendDestination(size_t index,uint8_t value) {
    if(index>=kControls) return;
    Control &c=controls_[index];
    for(uint8_t ch=0;ch<3;++ch) {
        if(!(c.route_mask&(1u<<ch))) continue;
        for(uint8_t side=0;side<2;++side) {
            uint8_t cc=0;
            if(!ResolveCc(c,ch,side,c.destination,cc)) continue;
            if(c.last_cc[ch][side]==cc && c.last_value[ch][side]==value) continue;
            midi::Message msg(midi::Message::Type::CONTROL_CHANGE,ch,cc,value);
            if(Kastle2::midi.Send(&msg)) {
                c.last_cc[ch][side]=cc; c.last_value[ch][side]=value;
            }
        }
    }
}
float NeoTrinityController::ReadSource(Control &c) {
    switch(c.source) {
    case Source::LFO:
        return Clamp01(static_cast<float>(Kastle2::base.GetLfo().GetTriangleOut())/static_cast<float>(Q31_MAX));
    case Source::SEQUENCER:
        return Clamp01(static_cast<float>(Kastle2::base.GetSequencer().GetCvOutput())/1023.0f);
    case Source::ENVELOPE:
        return Clamp01(static_cast<float>(Kastle2::base.GetInputEnvelopeFollower().GetEnvelope())/static_cast<float>(Q15_MAX));
    case Source::RANDOM: {
        const uint32_t now=to_ms_since_boot(get_absolute_time());
        if(now-c.last_random_ms>=80) {
            c.last_random_ms=now;
            c.random_value=static_cast<uint8_t>(std::rand()&0x7f);
        }
        return static_cast<float>(c.random_value)/127.0f;
    }
    default: return 0.5f;
    }
}

void NeoTrinityController::UpdateDirectPage() {
    for(size_t i=0;i<kControls;++i) {
        controls_[i].direct_value=ToCcValue(static_cast<float>(ReadPot(i))/4095.0f);
    }
}
void NeoTrinityController::UpdateModulationPage() {
    Control &c=controls_[selected_control_];
    if(!page_baseline_valid_) CapturePageBaseline();
    // Pitch Mod: modulation enable/disable.
    const uint16_t p1=ReadPot(0);
    if(PotMoved(p1,page_pot_baseline_[0])) {
        const bool enabled=p1>=2048;
        if(enabled!=c.modulation_enabled) {
            c.modulation_enabled=enabled;
            ShowLedOverlay(enabled?0:0,enabled?210:0,enabled?255:0);
        }
        page_pot_baseline_[0]=p1;
    }
    // Timbre Mod: source selection.
    const uint16_t p2=ReadPot(1);
    if(PotMoved(p2,page_pot_baseline_[1])) {
        const uint8_t n=static_cast<uint8_t>(std::min<uint16_t>((p2*4u)/4096u,3));
        c.source=static_cast<Source>(n);
        static constexpr uint8_t colors[4][3]={{0,120,255},{0,255,80},{255,170,0},{220,0,255}};
        ShowLedOverlay(colors[n][0],colors[n][1],colors[n][2],260);
        page_pot_baseline_[1]=p2;
    }
    // LFO Mod: offset.
    const uint16_t p3=ReadPot(2);
    if(PotMoved(p3,page_pot_baseline_[2])) { c.offset=static_cast<float>(p3)/4095.0f; page_pot_baseline_[2]=p3; }
    // Env: global LFO rate.
    const uint16_t p4=ReadPot(3);
    if(PotMoved(p4,page_pot_baseline_[3])) {
        lfo_rate_hz_=0.05f+(static_cast<float>(p4)/4095.0f)*9.95f;
        Kastle2::base.GetLfo().SetFrequency(lfo_rate_hz_);
        page_pot_baseline_[3]=p4;
    }
    // Pitch: modulation depth.
    const uint16_t p5=ReadPot(4);
    if(PotMoved(p5,page_pot_baseline_[4])) { c.depth=static_cast<float>(p5)/4095.0f; page_pot_baseline_[4]=p5; }
}
void NeoTrinityController::UpdateRoutingPage() {
    Control &c=controls_[selected_control_];
    if(!page_baseline_valid_) CapturePageBaseline();
    // Pitch Mod: LEFT / RIGHT / VOICE.
    const uint16_t p1=ReadPot(0);
    if(PotMoved(p1,page_pot_baseline_[0])) {
        const SideMode next=p1<1365?SideMode::LEFT:(p1<2730?SideMode::RIGHT:SideMode::VOICE);
        if(next!=c.side) {
            c.side=next;
            if(next==SideMode::VOICE) for(uint8_t ch=0;ch<3;++ch) if(c.route_mask&(1u<<ch)) SetVoicePair(ch);
            ShowLedOverlay(next==SideMode::LEFT?255:0,next==SideMode::RIGHT?255:0,next==SideMode::VOICE?255:0,320);
        }
        page_pot_baseline_[0]=p1;
    }
    // Timbre Mod: LFO / ENV / CV for the selected side; ignored in VOICE.
    const uint16_t p2=ReadPot(1);
    if(PotMoved(p2,page_pot_baseline_[1])) {
        if(c.side!=SideMode::VOICE) {
            const NeoMode mode=p2<1365?NeoMode::LFO:(p2<2730?NeoMode::ENV:NeoMode::CV);
            const uint8_t side=c.side==SideMode::LEFT?0:1;
            for(uint8_t ch=0;ch<3;++ch) if(c.route_mask&(1u<<ch)) {
                bool voice_locked=false;
                for(size_t other=0;other<kControls;++other) {
                    if(other==selected_control_) continue;
                    if(controls_[other].side==SideMode::VOICE &&
                       (controls_[other].route_mask&(1u<<ch))) voice_locked=true;
                }
                if(!voice_locked) SetSideMode(ch,side,mode);
            }
        }
        page_pot_baseline_[1]=p2;
    }
    // LFO Mod: MIDI channel mask.
    const uint16_t p3=ReadPot(2);
    if(PotMoved(p3,page_pot_baseline_[2])) {
        static constexpr uint8_t masks[7]={1,2,4,3,5,6,7};
        const uint8_t ix=static_cast<uint8_t>(std::min<uint16_t>((p3*7u)/4096u,6));
        if(c.route_mask!=masks[ix]) {
            c.route_mask=masks[ix];
            if(c.side==SideMode::VOICE) for(uint8_t ch=0;ch<3;++ch) if(c.route_mask&(1u<<ch)) SetVoicePair(ch);
            ShowLedOverlay(0,0,255,220);
        }
        page_pot_baseline_[2]=p3;
    }
    // Env: context-sensitive semantic destination.
    const uint16_t p4=ReadPot(3);
    if(PotMoved(p4,page_pot_baseline_[3])) {
        Destination valid[7];
        const size_t n=BuildValidDestinations(c,valid,7);
        if(n) {
            const size_t ix=std::min<size_t>((static_cast<size_t>(p4)*n)/4096,n-1);
            c.destination=valid[ix];
            destination_feedback_index_=static_cast<uint8_t>(ix);
            const uint8_t hue=static_cast<uint8_t>((ix*255u)/std::max<size_t>(1,n));
            ShowLedOverlay(static_cast<uint8_t>(255-hue),static_cast<uint8_t>(hue),static_cast<uint8_t>(128+(hue/2)),420,true);
        }
        page_pot_baseline_[3]=p4;
    }

    // A mode or channel-mask change can invalidate the current semantic destination.
    // Fall back to the first destination valid across every selected channel.
    Destination valid_now[7];
    const size_t valid_count=BuildValidDestinations(c,valid_now,7);
    bool current_is_valid=false;
    for(size_t i=0;i<valid_count;++i) if(valid_now[i]==c.destination) current_is_valid=true;
    if(!current_is_valid && valid_count>0) c.destination=valid_now[0];
}

void NeoTrinityController::UpdateLeds() {
    const uint32_t now=to_ms_since_boot(get_absolute_time());
    if(now<led_overlay_until_) {
        if(led_overlay_spectrum_) {
            const uint8_t h=static_cast<uint8_t>((now/5u)&0xffu);
            uint8_t r=0,g=0,b=0;
            if(h<85) { r=255-h*3; g=h*3; }
            else if(h<170) { const uint8_t x=h-85; g=255-x*3; b=x*3; }
            else { const uint8_t x=h-170; b=255-x*3; r=x*3; }
            Kastle2::hw.SetLed(Hardware::Led::LED_1,r,g,b);
        } else if((now/75u)%2u==0u) {
            Kastle2::hw.SetLed(Hardware::Led::LED_1,led_overlay_r_,led_overlay_g_,led_overlay_b_);
        } else {
            Kastle2::hw.SetLed(Hardware::Led::LED_1,0,0,0);
        }
    } else if(operating_mode_==OperatingMode::DIRECT) {
        Kastle2::hw.SetLed(Hardware::Led::LED_1,255,48,0);
    } else if(!controls_[selected_control_].modulation_enabled) {
        Kastle2::hw.SetLed(Hardware::Led::LED_1,0,0,0);
    } else {
        Kastle2::hw.SetLed(Hardware::Led::LED_1,0,180,255);
    }
    const uint8_t mask=controls_[selected_control_].route_mask;
    Kastle2::hw.SetLed(Hardware::Led::LED_2,(mask&1)?255:0,(mask&2)?255:0,(mask&4)?255:0);
    switch(page_) {
    case Page::DIRECT: Kastle2::hw.SetLed(Hardware::Led::LED_3,255,0,0); break;
    case Page::MODULATION: Kastle2::hw.SetLed(Hardware::Led::LED_3,0,255,0); break;
    case Page::ROUTING: Kastle2::hw.SetLed(Hardware::Led::LED_3,0,0,255); break;
    default: Kastle2::hw.SetLed(Hardware::Led::LED_3,0,0,0); break;
    }
}

void NeoTrinityController::UiLoop() {
    HandleShiftSelection();
    if(Kastle2::hw.JustReleased(Hardware::Button::MODE)) {
        CyclePage();
    }
    if(!Kastle2::hw.Pressed(Hardware::Button::SHIFT)) {
        if(page_==Page::MODULATION) UpdateModulationPage();
        else if(page_==Page::ROUTING) UpdateRoutingPage();
        else if(operating_mode_==OperatingMode::DIRECT) UpdateDirectPage();
    }

    // The active operating mode determines output independently of the visible page.
    for(size_t i=0;i<kControls;++i) {
        Control &c=controls_[i];
        uint8_t value=c.direct_value;
        if(operating_mode_==OperatingMode::MODULATION && c.modulation_enabled) {
            const float source=ReadSource(c);
            value=ToCcValue(Clamp01(c.offset+((source-0.5f)*2.0f*c.depth)));
        }
        SendDestination(i,value);
    }
    UpdateLeds();
}

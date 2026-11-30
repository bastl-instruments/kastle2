/*
 * Neo Trinity Controller — Kastle 2 application
 * Copyright (c) 2026
 */
#include "NeoTrinityController.hpp"

#include <algorithm>
#include <cstdlib>
#include "pico/stdlib.h"
#include "common/core/Kastle2.hpp"

using namespace kastle2;

void NeoTrinityController::Init()
{
    page_ = Page::DIRECT;
    operating_mode_ = OperatingMode::DIRECT;
    selected_slot_ = 0;
    lfo_rate_hz_ = 1.0f;

    // The controller owns the seven physical knobs; suppress Base's default
    // outgoing knob CC stream so it cannot collide with Neo Trinity messages.
    for (uint8_t pot_index = 0;
         pot_index < static_cast<uint8_t>(Hardware::Pot::COUNT);
         ++pot_index)
    {
        Kastle2::base.SetMidiOutPotEnabled(static_cast<Hardware::Pot>(pot_index), false);
    }

    // Keep Base's clock, LFO, sequencer and input envelope follower available.
    // Disable only the standard LFO-to-pot mapping, which would compete with
    // this application's page-based control surface.
    Kastle2::base.SetFeatureEnabled(Base::Feature::LFO_MOD_MAPPING, false);

    slots_ = {};
    for (auto &slot : slots_)
    {
        slot.cc = 2;
        slot.route_mask = 0x01;
        slot.source = Source::LFO;
        slot.depth = 0.5f;
        slot.offset = 0.5f;
        slot.direct_value = 64;
        slot.last_value[0] = slot.last_value[1] = slot.last_value[2] = 255;
    }

    Kastle2::base.GetLfo().SetFrequency(lfo_rate_hz_);
}

void NeoTrinityController::DeInit() {}

FASTCODE void NeoTrinityController::AudioLoop(q15_t *input, q15_t *output, size_t size)
{
    // Controller firmware leaves the Kastle audio path untouched.
    for (size_t i = 0; i < size * 2; ++i)
    {
        output[i] = input[i];
    }
}

void NeoTrinityController::MidiCallback(midi::Message *msg)
{
    // Base handles clock sync before the app callback. This app currently
    // consumes no incoming CCs or notes.
    (void)msg;
}

uint16_t NeoTrinityController::ReadPot(size_t index) const
{
    if (index >= kPots.size()) return 0;
    const int32_t raw = Kastle2::hw.GetAnalogValue(kPots[index]);
    return static_cast<uint16_t>(std::clamp<int32_t>(raw, 0, 4095));
}

float NeoTrinityController::Clamp01(float value)
{
    return std::clamp(value, 0.0f, 1.0f);
}

uint8_t NeoTrinityController::ToCcValue(float value)
{
    return static_cast<uint8_t>(std::clamp(static_cast<int>(value * 127.0f + 0.5f), 0, 127));
}

void NeoTrinityController::CyclePage()
{
    page_ = static_cast<Page>((static_cast<uint8_t>(page_) + 1) %
                              static_cast<uint8_t>(Page::COUNT));
}

void NeoTrinityController::ToggleOperatingMode()
{
    operating_mode_ = operating_mode_ == OperatingMode::DIRECT
                          ? OperatingMode::MODULATION
                          : OperatingMode::DIRECT;
}

void NeoTrinityController::SendSlot(size_t slot_index, uint8_t value)
{
    if (slot_index >= slots_.size()) return;
    Slot &slot = slots_[slot_index];

    for (uint8_t channel = 0; channel < 3; ++channel)
    {
        if ((slot.route_mask & (1u << channel)) == 0) continue;
        if (slot.last_value[channel] == value) continue;

        // Message copies its USB packet into the MIDI output queue in Send().
        // Channels are zero-based: 0, 1, 2 correspond to MIDI channels 1, 2, 3.
        midi::Message message(midi::Message::Type::CONTROL_CHANGE,
                              channel, slot.cc, value);
        if (Kastle2::midi.Send(&message))
        {
            slot.last_value[channel] = value;
        }
    }
}

float NeoTrinityController::ReadSource(Slot &slot)
{
    switch (slot.source)
    {
    case Source::LFO:
    {
        const float value = static_cast<float>(Kastle2::base.GetLfo().GetTriangleOut()) /
                            static_cast<float>(Q31_MAX);
        return Clamp01(value);
    }
    case Source::SEQUENCER:
        return Clamp01(static_cast<float>(Kastle2::base.GetSequencer().GetCvOutput()) / 1023.0f);
    case Source::ENVELOPE:
        return Clamp01(static_cast<float>(Kastle2::base.GetInputEnvelopeFollower().GetEnvelope()) /
                       static_cast<float>(Q15_MAX));
    case Source::RANDOM:
    {
        const uint32_t now = to_ms_since_boot(get_absolute_time());
        if (now - slot.last_random_ms >= 80)
        {
            slot.last_random_ms = now;
            slot.random_value = static_cast<uint8_t>(std::rand() & 0x7F);
        }
        return static_cast<float>(slot.random_value) / 127.0f;
    }
    default:
        return 0.5f;
    }
}

void NeoTrinityController::UpdateDirectPage()
{
    // DIRECT performance page: each physical knob updates its stored slot value.
    for (size_t i = 0; i < kSlots; ++i)
    {
        const float normalized = static_cast<float>(ReadPot(i)) / 4095.0f;
        slots_[i].direct_value = ToCcValue(normalized);
        SendSlot(i, slots_[i].direct_value);
    }
}

void NeoTrinityController::UpdateModulationPage()
{
    // Knob 1 selects one of seven destination slots. The remaining controls
    // edit that slot's source and modulation amount/center; knob 5 sets LFO rate.
    selected_slot_ = std::min<size_t>((ReadPot(0) * kSlots) / 4096, kSlots - 1);
    Slot &slot = slots_[selected_slot_];

    const uint8_t source_index = static_cast<uint8_t>(
        std::min<uint16_t>((ReadPot(1) * static_cast<uint16_t>(Source::COUNT)) / 4096,
                           static_cast<uint16_t>(Source::COUNT) - 1));
    slot.source = static_cast<Source>(source_index);
    slot.depth = static_cast<float>(ReadPot(2)) / 4095.0f;
    slot.offset = static_cast<float>(ReadPot(3)) / 4095.0f;
    lfo_rate_hz_ = 0.05f + (static_cast<float>(ReadPot(4)) / 4095.0f) * 9.95f;
    Kastle2::base.GetLfo().SetFrequency(lfo_rate_hz_);

    // Modulate all configured slots independently, each with exactly one source.
    for (size_t i = 0; i < kSlots; ++i)
    {
        Slot &target = slots_[i];
        const float source = ReadSource(target);
        const float modulated = Clamp01(target.offset + ((source - 0.5f) * 2.0f * target.depth));
        SendSlot(i, ToCcValue(modulated));
    }
}

void NeoTrinityController::UpdateRoutingPage()
{
    // Knob 1 selects a slot; knob 2 selects its CC destination; knob 3 selects
    // the route mask. The route mask is shared by DIRECT and MODULATION modes.
    selected_slot_ = std::min<size_t>((ReadPot(0) * kSlots) / 4096, kSlots - 1);
    Slot &slot = slots_[selected_slot_];

    const size_t destination_index = std::min<size_t>(
        (static_cast<size_t>(ReadPot(1)) * kDestinationCcs.size()) / 4096,
        kDestinationCcs.size() - 1);
    const uint8_t new_cc = kDestinationCcs[destination_index];
    if (new_cc != slot.cc)
    {
        slot.cc = new_cc;
        slot.last_value[0] = slot.last_value[1] = slot.last_value[2] = 255;
    }

    // Quantize the third knob to seven useful route combinations.
    const uint8_t mask_index = std::min<uint8_t>(
        static_cast<uint8_t>((ReadPot(2) * 7u) / 4096u), 6);
    static constexpr uint8_t masks[7] = {1, 2, 4, 3, 5, 6, 7};
    slot.route_mask = masks[mask_index];
}

void NeoTrinityController::UpdateLeds()
{
    // LED 1: operating mode. LED 2: selected slot's MIDI route mask.
    // LED 3: current page.
    if (operating_mode_ == OperatingMode::DIRECT)
        Kastle2::hw.SetLed(Hardware::Led::LED_1, 255, 48, 0);
    else
        Kastle2::hw.SetLed(Hardware::Led::LED_1, 0, 180, 255);

    const uint8_t mask = slots_[selected_slot_].route_mask;
    const uint8_t r = (mask & 0x01) ? 255 : 0;
    const uint8_t g = (mask & 0x02) ? 255 : 0;
    const uint8_t b = (mask & 0x04) ? 255 : 0;
    Kastle2::hw.SetLed(Hardware::Led::LED_2, r, g, b);

    switch (page_)
    {
    case Page::DIRECT:
        Kastle2::hw.SetLed(Hardware::Led::LED_3, 255, 0, 0);
        break;
    case Page::MODULATION:
        Kastle2::hw.SetLed(Hardware::Led::LED_3, 0, 255, 0);
        break;
    case Page::ROUTING:
        Kastle2::hw.SetLed(Hardware::Led::LED_3, 0, 0, 255);
        break;
    default:
        Kastle2::hw.SetLed(Hardware::Led::LED_3, 0, 0, 0);
        break;
    }
}

void NeoTrinityController::UiLoop()
{
    // MODE advances the configuration page. SHIFT toggles the active
    // operating mode. Base's normal button/layer processing remains intact.
    if (Kastle2::hw.JustReleased(Hardware::Button::MODE))
    {
        CyclePage();
    }
    if (Kastle2::hw.JustReleased(Hardware::Button::SHIFT))
    {
        ToggleOperatingMode();
    }

    // Pages edit configuration; the operating mode independently determines
    // which values are sent. Configuration pages never repurpose the output mode.
    switch (page_)
    {
    case Page::DIRECT:
        if (operating_mode_ == OperatingMode::DIRECT)
            UpdateDirectPage();
        break;
    case Page::MODULATION:
        UpdateModulationPage();
        break;
    case Page::ROUTING:
        UpdateRoutingPage();
        break;
    default:
        break;
    }

    if (operating_mode_ == OperatingMode::DIRECT)
    {
        // Re-send cached values if destination or route was changed on a setup page.
        if (page_ != Page::DIRECT)
        {
            for (size_t i = 0; i < kSlots; ++i)
                SendSlot(i, slots_[i].direct_value);
        }
    }
    else
    {
        // Exactly one selected source per slot; no source summing or bus.
        for (size_t i = 0; i < kSlots; ++i)
        {
            Slot &slot = slots_[i];
            const float source = ReadSource(slot);
            const float value = Clamp01(slot.offset + ((source - 0.5f) * 2.0f * slot.depth));
            SendSlot(i, ToCcValue(value));
        }
    }

    UpdateLeds();
}

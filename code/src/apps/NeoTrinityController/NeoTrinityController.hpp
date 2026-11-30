/*
 * Neo Trinity Controller — Kastle 2 application
 * Copyright (c) 2026
 * Based on the Bastl Instruments Kastle 2 application framework (MIT).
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

namespace kastle2
{
class NeoTrinityController : public virtual App
{
public:
    enum class Page : uint8_t { DIRECT, MODULATION, ROUTING, COUNT };
    enum class OperatingMode : uint8_t { DIRECT, MODULATION };
    enum class Source : uint8_t { LFO, SEQUENCER, ENVELOPE, RANDOM, COUNT };

    void Init() override;
    void DeInit() override;
    FASTCODE void AudioLoop(q15_t *input, q15_t *output, size_t size) override;
    void UiLoop() override;
    void MidiCallback(midi::Message *msg) override;
    void MemoryInitialization() override {}

    uint8_t GetId() override { return 0x41; }

private:
    static constexpr size_t kSlots = 7;
    static constexpr size_t kMaxDestinations = 39;

    struct Slot
    {
        uint8_t cc = 2;
        uint8_t route_mask = 0x01;
        Source source = Source::LFO;
        float depth = 0.5f;
        float offset = 0.5f;
        uint8_t direct_value = 64;
        uint8_t last_value[3] = {255, 255, 255};
        uint32_t last_random_ms = 0;
        uint8_t random_value = 64;
    };

    static constexpr std::array<Hardware::AnalogInput, kSlots> kPots = {
        Hardware::AnalogInput::POT_1, Hardware::AnalogInput::POT_2,
        Hardware::AnalogInput::POT_3, Hardware::AnalogInput::POT_4,
        Hardware::AnalogInput::POT_5, Hardware::AnalogInput::POT_6,
        Hardware::AnalogInput::POT_7
    };

    static constexpr std::array<uint8_t, kMaxDestinations> kDestinationCcs = {
        1, 2, 3, 4, 5, 6, 7, 8, 9, 10,
        12, 13, 14, 15, 16, 17, 18, 19, 20, 21,
        22, 23, 24, 25, 26, 27, 28, 29, 30,
        32, 33, 34, 35, 36, 37, 38, 39, 40, 41
    };

    Page page_ = Page::DIRECT;
    OperatingMode operating_mode_ = OperatingMode::DIRECT;
    std::array<Slot, kSlots> slots_{};
    size_t selected_slot_ = 0;
    float lfo_rate_hz_ = 1.0f;

    uint16_t ReadPot(size_t index) const;
    static uint8_t ToCcValue(float value);
    static float Clamp01(float value);
    float ReadSource(Slot &slot);
    void SendSlot(size_t slot_index, uint8_t value);
    void UpdateDirectPage();
    void UpdateModulationPage();
    void UpdateRoutingPage();
    void UpdateLeds();
    void CyclePage();
    void ToggleOperatingMode();
};
}

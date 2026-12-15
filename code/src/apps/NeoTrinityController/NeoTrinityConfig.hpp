/*
 * Neo Trinity Controller configuration model.
 *
 * The browser editor JSON is the source of truth. The schema-v5 JSON-to-C++
 * generator emits NeoTrinityGeneratedConfig.hpp; firmware does not parse JSON
 * at runtime.
 */
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace kastle2::neo_trinity {

constexpr uint8_t kMaxDevices = 5;
constexpr uint8_t kChannelsPerDevice = 3;
constexpr uint8_t kMaxPages = 16;
constexpr uint8_t kKnobCount = 6;
constexpr uint8_t kMaxAssignmentsPerKnob = 8;
constexpr uint8_t kMidiCcMax = 127;
constexpr uint8_t kAlternateNeoChannelCcOffset = 20;

enum class ParameterKind : uint8_t {
    CUSTOM,
    MODE_SELECT,
    MUTE,
    MODE_PARAMETER,
    BIPOLAR,
    RATE,
    ATTENUVERSION,
    LFO_SHAPE,
    ENV_SHAPE,
    CV_QUANTIZER_SCALE,
    TRIG_GENERATOR_MODE_SELECT,
    TRIG_GENERATOR_VALUE
};

struct RgbColor {
    uint8_t red = 0;
    uint8_t green = 0;
    uint8_t blue = 0;
};

constexpr std::array<RgbColor, 8> kLedColorPalette{{
    {0x39, 0x78, 0xC5}, // Blue
    {0x8B, 0x5C, 0xC7}, // Purple
    {0x18, 0xA2, 0xB8}, // Teal
    {0xD9, 0x77, 0x32}, // Orange
    {0xD6, 0x5A, 0x91}, // Pink
    {0x5D, 0x9B, 0x65}, // Green
    {0xC1, 0x8B, 0x36}, // Amber
    {0x65, 0x75, 0x8B}  // Slate
}};

constexpr bool IsValidLedColor(const RgbColor &color) {
    for (const auto &preset : kLedColorPalette) {
        if (color.red == preset.red && color.green == preset.green &&
            color.blue == preset.blue) return true;
    }
    return false;
}

/*
 * One row in a knob macro. device_index is zero-based. neo_channel is
 * the selected Neo Trinity output A-F (0-5). A/B share MIDI channel 1,
 * C/D share MIDI channel 2, E/F share MIDI channel 3; B/D/F use CC + 20.
 *
 * Aliases/comments are retained in the generated configuration for traceability
 * and future UI/diagnostic use. They are not needed by the MIDI hot path.
 */
struct ParameterAssignment {
    ParameterKind kind = ParameterKind::CUSTOM;
    uint8_t device_index = 0;
    uint8_t neo_channel = 0;
    uint8_t base_cc = 0;
    const char *parameter_label = "";
    const char *alias = "";
    const char *comment = "";
};

struct KnobMacro {
    const char *alias = "";
    const char *comment = "";
    uint8_t assignment_count = 0;
    std::array<ParameterAssignment, kMaxAssignmentsPerKnob> assignments{};
};

struct DeviceChannelSettings {
    bool send_mode = true;
    uint8_t mode = 0; // 0=LFO, 1=ENV, 2=CV
    uint8_t rate = 64;
    uint8_t mode_parameter = 64;
};

struct ControlPage {
    const char *id = "";
    const char *name = "";
    const char *alias = "";
    const char *comment = "";
    RgbColor led2_color{};
    std::array<KnobMacro, kKnobCount> knobs{};
    std::array<DeviceChannelSettings, kMaxDevices * kChannelsPerDevice * 2> channel_settings{};
};

struct PatchSettings {
    uint8_t device_count = 1;
    uint8_t first_midi_channel = 1;
};

struct HardwareSettings {
    uint16_t modulation_activity_threshold = 28;
    uint16_t modulation_idle_timeout_ms = 2000;
};

struct ControlConfiguration {
    PatchSettings patch{};
    HardwareSettings hardware{};
    uint8_t page_count = 0;
    std::array<ControlPage, kMaxPages> pages{};
};

/*
 * Resolve an assignment to a MIDI channel. The page/editor stores both the
 * device and A-F Neo Trinity channel explicitly; this helper applies the chain layout.
 * MIDI channel values returned here are zero-based for midi::Message.
 */
constexpr uint8_t ResolveMidiChannel(const PatchSettings &patch,
                                     const ParameterAssignment &assignment) {
    return static_cast<uint8_t>(
        (patch.first_midi_channel - 1) +
        assignment.device_index * kChannelsPerDevice +
        (assignment.neo_channel / 2));
}

constexpr uint8_t ResolveAssignmentCc(const ParameterAssignment &assignment) {
    return static_cast<uint8_t>(assignment.base_cc +
        ((assignment.neo_channel % 2) ? kAlternateNeoChannelCcOffset : 0));
}

constexpr bool IsValidAssignment(const PatchSettings &patch,
                                 const ParameterAssignment &assignment) {
    return patch.device_count > 0 &&
           patch.device_count <= kMaxDevices &&
           patch.first_midi_channel > 0 &&
           patch.first_midi_channel + patch.device_count * kChannelsPerDevice <= 17 &&
           assignment.device_index < patch.device_count &&
           assignment.neo_channel < 6 &&
           assignment.base_cc <= kMidiCcMax &&
           ResolveMidiChannel(patch, assignment) < 16 &&
           ResolveAssignmentCc(assignment) <= kMidiCcMax;
}

} // namespace kastle2::neo_trinity

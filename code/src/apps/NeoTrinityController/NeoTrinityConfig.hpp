/*
 * Neo Trinity Controller configuration model.
 *
 * The browser editor JSON is the source of truth. A future build/export step
 * converts that JSON into this fixed-size representation; firmware does not
 * parse JSON at runtime.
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
constexpr uint8_t kRightSideCcOffset = 20;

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
    CV_QUANTIZER_SCALE
};

enum class Side : uint8_t { LEFT, RIGHT };
enum class ModSource : uint8_t { PITCH_MOD, TIMBRE_MOD, MODE_MOD };

struct RgbColor {
    uint8_t red = 0;
    uint8_t green = 0;
    uint8_t blue = 0;
};

/*
 * One row in a knob macro. device_index is zero-based (A = 0).
 * local_channel is zero-based (the three channels within that device).
 * base_cc is the LEFT-side CC; RIGHT uses base_cc + kRightSideCcOffset.
 *
 * Aliases/comments are retained in the generated configuration for traceability
 * and future UI/diagnostic use. They are not needed by the MIDI hot path.
 */
struct ParameterAssignment {
    ParameterKind kind = ParameterKind::CUSTOM;
    uint8_t device_index = 0;
    uint8_t local_channel = 0;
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

struct ControlPage {
    const char *id = "";
    const char *name = "";
    const char *alias = "";
    const char *comment = "";
    RgbColor led2_color{};
    std::array<KnobMacro, kKnobCount> knobs{};
};

struct ModulationRoute {
    bool enabled = false;
    ModSource source = ModSource::PITCH_MOD;
    uint8_t target_knob = 0; // zero-based physical knob
    uint8_t depth = 127;     // normalized modulation amount
};

struct PatchSettings {
    uint8_t device_count = 1;
    uint8_t first_midi_channel = 1;
};

struct HardwareSettings {
    std::array<Side, kKnobCount> knob_sides{};
    bool voice_mode_startup_enabled = false;
    uint16_t modulation_activity_threshold = 28;
    uint16_t modulation_idle_timeout_ms = 2000;
    std::array<ModulationRoute, 3> modulation_routes{};
};

struct ControlConfiguration {
    PatchSettings patch{};
    HardwareSettings hardware{};
    uint8_t page_count = 0;
    std::array<ControlPage, kMaxPages> pages{};
};

/*
 * Resolve an assignment to a MIDI channel. The page/editor stores both the
 * device and local channel explicitly; this helper applies the chain layout.
 * MIDI channel values returned here are zero-based for midi::Message.
 */
constexpr uint8_t ResolveMidiChannel(const PatchSettings &patch,
                                     const ParameterAssignment &assignment) {
    return static_cast<uint8_t>(
        (patch.first_midi_channel - 1) +
        assignment.device_index * kChannelsPerDevice +
        assignment.local_channel);
}

constexpr bool IsValidAssignment(const PatchSettings &patch,
                                 const ParameterAssignment &assignment) {
    return patch.device_count > 0 &&
           patch.device_count <= kMaxDevices &&
           assignment.device_index < patch.device_count &&
           assignment.local_channel < kChannelsPerDevice &&
           assignment.base_cc <= kMidiCcMax &&
           ResolveMidiChannel(patch, assignment) < 16 &&
           (assignment.base_cc + kRightSideCcOffset) <= kMidiCcMax;
}

} // namespace kastle2::neo_trinity

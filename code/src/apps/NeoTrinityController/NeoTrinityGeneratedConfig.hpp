#pragma once

// Generated from Neo Trinity Control Page Editor schema v4. Do not edit by hand.
#include "NeoTrinityConfig.hpp"

namespace kastle2::neo_trinity {
inline ControlConfiguration MakeGeneratedConfiguration() {
    ControlConfiguration c{};
    c.patch.device_count = 1;
    c.patch.first_midi_channel = 1;
    c.hardware.modulation_activity_threshold = 28;
    c.hardware.modulation_idle_timeout_ms = 2000;
    c.page_count = 1;
    { // Page 1: Default
        auto &page = c.pages[0];
        page.id = "default";
        page.name = "Default";
        page.alias = "Default";
        page.comment = "";
        page.led2_color = {48, 112, 196};
        { // Knob 1
            auto &macro = page.knobs[0];
            macro.alias = "Mode selection";
            macro.comment = "";
            macro.assignment_count = 1;
            macro.assignments[0] = {ParameterKind::MODE_SELECT, 0, 0, 3, "Mode selection", "", ""};
        }
        { // Knob 2
            auto &macro = page.knobs[1];
            macro.alias = "Mute";
            macro.comment = "";
            macro.assignment_count = 1;
            macro.assignments[0] = {ParameterKind::MUTE, 0, 0, 4, "Mute", "", ""};
        }
        { // Knob 3
            auto &macro = page.knobs[2];
            macro.alias = "Mode-specific parameter";
            macro.comment = "";
            macro.assignment_count = 1;
            macro.assignments[0] = {ParameterKind::MODE_PARAMETER, 0, 0, 12, "Mode-specific parameter", "", ""};
        }
        { // Knob 4
            auto &macro = page.knobs[3];
            macro.alias = "Bipolar";
            macro.comment = "";
            macro.assignment_count = 1;
            macro.assignments[0] = {ParameterKind::BIPOLAR, 0, 0, 5, "Bipolar", "", ""};
        }
        { // Knob 5
            auto &macro = page.knobs[4];
            macro.alias = "Rate";
            macro.comment = "";
            macro.assignment_count = 1;
            macro.assignments[0] = {ParameterKind::RATE, 0, 0, 2, "Rate", "", ""};
        }
        { // Knob 6
            auto &macro = page.knobs[5];
            macro.alias = "Attenuversion";
            macro.comment = "";
            macro.assignment_count = 1;
            macro.assignments[0] = {ParameterKind::ATTENUVERSION, 0, 0, 7, "Attenuversion", "", ""};
        }
    }
    return c;
}
} // namespace kastle2::neo_trinity

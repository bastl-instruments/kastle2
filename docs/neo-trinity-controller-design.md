# Neo Trinity Controller

## Feature and Architecture Design Document

**Repository:** `ciwat/kastle2`  
**Branch:** `feature/neo-trinity-controller-v2`  
**Firmware application:** `NeoTrinityController`

## 1. Overview

Neo Trinity Controller is a configurable Kastle 2 firmware application for controlling a Bastl Neo Trinity through MIDI. It provides six assignable macro controls, optional CV-style modulation from Kastle 2 control sources, page-based parameter layouts, per-destination Neo Trinity mode settings, and a browser-based editor that packages configuration data with the firmware UF2.

The design separates the configurable control surface from the firmware's MIDI dispatch logic. Pages describe what each physical macro controls; assignments describe the destination and parameter behavior; the firmware resolves those assignments into MIDI messages.

## 2. Physical controls

### Six macro controls

The six physical macro potentiometers (POT_1–POT_6) are the primary user controls. Each can have multiple assignments on the active page, allowing one knob to address more than one configured destination or parameter.

Assignments are evaluated and sent by the firmware on the UI loop. Values are read from the hardware ADC and converted to the MIDI CC range of 0–127 before dispatch, subject to any configured parameter-specific handling.

### Seventh potentiometer

POT_7 controls the controller's internal low-frequency oscillator. Its frequency range is approximately 0.05–10 Hz. The LFO is available as an internal modulation source; its current rate is also indicated by the LED 3 blink rate.

### CV-style modulation inputs

The controller can use six Kastle 2 analog sources as modulation inputs:

- Pitch 1
- Pitch 2
- Parameter 1
- Parameter 2
- Mode
- Reset

The implementation detects activity by comparing each input against its previous value. A source becomes active when its change reaches the configured threshold (currently 28 ADC units) and remains active until it has been idle for approximately two seconds.

A matching active input modulates its corresponding macro value before the macro's assignments are dispatched. The attenuverter calculation is centered around the ADC midpoint: the macro position determines modulation depth and polarity, while the incoming source supplies the changing control signal. When the source is inactive, the unmodulated macro value is used.

This is a one-to-one modulation arrangement: each input corresponds to one macro. It is not a multi-source summing bus.

## 3. Pages and navigation

A configuration can contain multiple pages (up to 16). Each page defines its own name/alias/comment, LED 2 color, six macro assignment sets, and channel settings.

Page navigation uses the SHIFT and MODE controls:

- MODE advances to the next page.
- A SHIFT tap returns to the previous page.
- SHIFT+MODE advances to the next page.
- The SHIFT+MODE chord is consumed as a chord rather than also triggering the SHIFT-tap action.

Page changes invalidate assignment caches so that the new page's values and settings are sent to the Neo Trinity. LED 1 provides brief page-change feedback.

## 4. MIDI destinations and routing

The Neo Trinity's six logical destinations are represented as three MIDI channel pairs:

| Destination | MIDI channel group | CC behavior |
| --- | --- | --- |
| A | First channel | Base CC |
| B | First channel | Base CC + 20 |
| C | Second channel | Base CC |
| D | Second channel | Base CC + 20 |
| E | Third channel | Base CC |
| F | Third channel | Base CC + 20 |

This paired arrangement lets the configuration address the paired Neo Trinity outputs while retaining a consistent parameter assignment model. The firmware resolves the selected destination to its MIDI channel and applies the +20 CC offset for the paired destination where appropriate.

## 5. Assignment model

Each of the six macros can contain up to eight assignments. An assignment specifies a destination and a parameter kind. The firmware supports these parameter categories:

- **CUSTOM** — send a configured CC value.
- **MODE_SELECT** — select LFO, ENV, or CV mode.
- **MUTE** — control mute behavior.
- **MODE_PARAMETER** — send the parameter associated with the destination's current mode.
- **BIPOLAR** — bipolar parameter handling.
- **RATE** — rate parameter handling.
- **ATTENUVERSION** — attenuverter parameter handling.
- **LFO_SHAPE** and **ENV_SHAPE** — mode-specific shape controls.
- **CV_QUANTIZER_SCALE** — CV quantizer scale.
- **TRIG_GENERATOR_MODE_SELECT** and **TRIG_GENERATOR_VALUE** — trigger-generator mode and value controls.

### Assignable mode selection

MODE_SELECT is an assignment type and can be placed on any of the six macro knobs; it is not reserved to a dedicated physical knob. The knob's 0–127 value is divided into three bands, which are translated to categorical mode values:

| Knob range | Mode | Categorical value |
| --- | --- | ---: |
| 0–42 | LFO | 21 |
| 43–85 | ENV | 63 |
| 86–127 | CV | 106 |

Mode is stored per configured destination channel. When a MODE_SELECT assignment changes a channel's mode, the firmware invalidates the cached values for that channel's other mode-dependent assignments so they are resent using the new mode.

MODE_PARAMETER resolves to the appropriate parameter CC for the active mode: CC 12 for LFO, CC 15 for ENV, and CC 18 for CV (with the paired-destination offset applied where relevant).

## 6. Per-channel settings

Each configured device/output channel can store:

- Whether mode should be sent when applying page settings.
- The selected mode (LFO, ENV, or CV).
- Rate.
- Mode parameter.

When a page is applied, the firmware sends the configured mode and mode parameter when enabled, and sends the rate to the corresponding destination CC. The paired destinations use the +20 CC offset. This provides page-level initialization of destination state independently of subsequent macro movement.

## 7. LED feedback

The three LEDs provide status and interaction feedback:

- **LED 1:** normally off; briefly lights white after page navigation.
- **LED 2:** displays the active page's configured RGB color when the flash configuration is loaded. It displays red when the flash configuration reports a load/validation fault.
- **LED 3:** blinks at the internal LFO rate and indicates the current mode using color: blue for LFO, green for ENV, and red/green for CV.

LED 2's red fault indication is a firmware status signal, not a way to inspect arbitrary RGB configuration values.

## 8. Audio behavior

The application currently implements stereo audio passthrough: each input sample is copied to its corresponding output sample. The controller's primary function is MIDI control; this audio path preserves the incoming audio signal.

## 9. Configuration editor and UF2 packaging

The browser-based Neo Trinity editor creates the configuration payload and packages it into a UF2 alongside the compiled firmware.

The editor provides page and assignment editing, serializes the configuration in the firmware's expected binary format, and reports validation/packaging diagnostics. The current merge implementation emits a contiguous UF2 address range. Any gaps between the firmware blocks and configuration region are represented by zero-filled blocks so that the generated image does not rely on sparse block ordering to reach the reserved configuration address.

The editor checks the serialized firmware and configuration data, including the K2NT magic bytes, payload placement, block coverage, and payload consistency. These checks validate the generated UF2 data; they do not by themselves prove that a particular device successfully programmed or loaded the configuration.

## 10. Flash configuration format and loading

The reserved user-data region begins at `USER_DATA_SECTION_BEGIN`, currently `0x10080000`. The firmware reserves 64 KiB at that address for the controller configuration.

The configuration uses a small header followed by a serialized payload:

| Header field | Size | Purpose |
| --- | ---: | --- |
| Magic (`K2NT`) | 4 bytes | Identifies the configuration |
| Version | 2 bytes | Binary format version |
| Header size | 2 bytes | Header length |
| Payload size | 4 bytes | Number of payload bytes |
| Payload CRC32 | 4 bytes | Integrity check for the payload |

The current format is version 2; the loader accepts versions 1 and 2. The loader validates the header, payload CRC, and configuration structure before using the flash configuration. If loading or validation fails, the application retains the compiled-in fallback configuration.

Configuration strings are stored as NUL-terminated strings in the flash payload and referenced through the memory-mapped flash region. The loader uses a static scratch configuration while validating and constructing the loaded configuration, avoiding reliance on a large stack allocation.

## 11. USB CDC diagnostics

When USB CDC is connected, the firmware sends a one-time flash diagnostic containing the reserved configuration address, the first bytes read from that address, and the configuration load status. This is intended to distinguish a programming/placement problem from a header, CRC, or payload validation problem.

The status values are:

| Value | Meaning |
| ---: | --- |
| 0 | Loaded |
| 1 | Missing magic |
| 2 | Invalid header |
| 3 | Invalid CRC |
| 4 | Invalid payload |

The diagnostic reports what the running firmware reads from flash. It is more direct evidence of the device's programmed contents than inspecting the UF2 in the browser editor, though successful compilation, flashing, and hardware behavior still need to be verified independently.

## 12. Design constraints and principles

- **Configuration-driven controls:** page data and assignments determine macro behavior rather than hard-coding each knob's purpose.
- **Direct control first:** the six macro knobs provide direct parameter control; modulation is applied as an optional layer to the corresponding macro.
- **Single-source modulation:** each analog modulation input is paired with one macro; no multi-source summing bus is part of the current design.
- **Per-destination mode state:** mode and mode-dependent settings are tracked for each configured destination channel.
- **Safe fallback:** invalid or absent flash configuration leaves the compiled-in configuration available.
- **Explicit image validation:** the editor checks the serialized UF2/configuration image, while device-side diagnostics check what the firmware actually reads from flash.

## 13. Verification status

The design and implementation include editor-side UF2 checks and firmware-side USB CDC flash diagnostics. These are diagnostic mechanisms, not proof that the complete workflow has passed on hardware.

Before treating the feature set as hardware-verified, confirm:

1. The firmware builds successfully for the target.
2. The browser editor produces a UF2 with the expected contiguous address coverage and K2NT payload.
3. The target programs the resulting UF2.
4. The USB CDC diagnostic reports the expected flash bytes and a loaded status.
5. Page changes, MIDI destinations, mode changes, direct macro control, CV modulation, LFO behavior, LED feedback, and audio passthrough behave as intended on the device.

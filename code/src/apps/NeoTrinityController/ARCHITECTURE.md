# Neo Trinity Controller firmware architecture

## Configuration contract

The browser editor JSON is the configuration source of truth. The firmware consumes a generated, fixed-size C++ configuration (NeoTrinityConfig.hpp); it does not parse JSON on the microcontroller.

The configuration is divided into four independent layers:

1. **Patch settings** — device count and first MIDI channel. Each Neo Trinity occupies three consecutive MIDI channels.
2. **Control pages** — each page has identity, name, descriptive metadata, LED 2 RGB color, and six knob macros.
3. **Knob macros** — each macro has an alias/comment and an ordered list of parameter assignments. Each assignment carries parameter identity/label, destination device, local channel, base CC, alias, and comment.
4. **Hardware settings** — persistent L/R side per physical knob, VOICE startup state, and modulation activity threshold/idle timeout. Physical patchbay-to-knob mapping is fixed in firmware and is not configurable.

A page is a control surface layout, not a device bank. The destination device is selected independently for every parameter assignment. The old fixed bank index and global three-bit channel mask are therefore not part of the new routing model.

## Runtime signal path

For each physical knob 1–6:

1. Read the ADC value and normalize it to MIDI 0–127.
2. Resolve the active page's macro for that knob.
3. Apply the corresponding physical patchbay input to the knob's effective value when that input is active.
4. Iterate the macro's parameter assignments.
5. Resolve the target MIDI channel from device index and local channel.
6. Select the side-specific CC and send the same normalized value to every assignment.
7. Use a per-assignment/per-channel value cache to avoid redundant MIDI messages.

The configured CC is the LEFT-side CC. RIGHT-side routing uses the existing Neo Trinity convention of base_cc + 20. This convention should remain a named configuration constant, not be scattered through the send logic. Assignment validation must reject a CC whose right-side counterpart would exceed 127.

The assignment list is intentionally ordered. Duplicate parameter destinations are permitted; the firmware sends each configured assignment in order.

## VOICE override

VOICE is a runtime global override and does not mutate the selected page or saved L/R preferences.

- In normal mode, each knob uses its own persistent L/R side selection.
- In VOICE mode, ordinary assignments are emitted to both side CC variants.
- A MODE_PARAMETER assignment uses the established paired behavior: CV quantizer scale on LEFT and ENV shape on RIGHT.
- A MODE_SELECT assignment selects the existing CV/ENV pair rather than applying the normal three-way mode selection.

This keeps VOICE semantics explicit and localized to parameter dispatch. It must not rewrite the page's macro data.

## Button gestures

| Gesture | Action |
|---|---|
| SHIFT tap/release, with no knob movement and no MODE chord | Previous control page |
| SHIFT + MODE | Next control page |
| SHIFT + turn knob 1–6 | Change that knob's persistent L/R side |
| MODE tap/release, without SHIFT | Toggle VOICE override |

SHIFT is a modifier, not a separate global L/R toggle. At SHIFT press, firmware snapshots all six knob positions. Movement beyond the gesture threshold changes only the corresponding knob's side. Any knob movement consumes the SHIFT tap so it cannot also change page.

The SHIFT+MODE chord takes precedence over SHIFT+knob gestures and advances the page once. The chord is edge-triggered/debounced so holding both buttons cannot advance repeatedly.

MODE tap toggles VOICE. SHIFT+MODE advances a page; SHIFT tap moves to the previous page. MODE is no longer used for channel-mask or overlay assignment.

## LEDs

- LED 2 displays the active page's configured RGB color continuously, except for brief gesture feedback if desired.
- LED 1 may indicate VOICE state or another global runtime state; page identity belongs to LED 2.
- LED 3 retains the existing Neo Trinity mode/LFO indication unless a later UI specification changes it.

LED 2 now displays the active page's configured RGB color.

## Patchbay modulation

Each physical macro knob has a corresponding patchbay modulation input. The association is fixed by physical order in firmware and is not part of the browser configuration:

| Macro knob | Patchbay input |
|---|---|
| 1 | PITCH_1 |
| 2 | PITCH_2 |
| 3 | PARAM_1 |
| 4 | PARAM_2 |
| 5 | MODE |
| 6 | RESET |

The six inputs are read independently. When an input is active, its attenuverter behavior modifies the effective value of the macro at the same index. Modulation is applied before macro dispatch, so every parameter assignment in that macro receives the same modulated value. Modulation never changes the macro's assignment list or destination routing. There is no configurable source-to-knob route table.

The existing activity policy is retained: an input becomes active after a change of at least 28 ADC units and becomes inactive after 2000 ms without another qualifying change. The centered attenuverter calculation is retained. The browser editor does not need to expose the physical mapping or idle timeout.

## Memory and validation constraints

The firmware representation is fixed-size:
- up to 5 Neo Trinity devices;
- up to 16 control pages;
- 6 macros per page;
- up to 8 parameter assignments per macro.

These limits should be checked by the JSON-to-C++ exporter. The browser may retain richer comments/labels, but generated firmware data must fit the fixed arrays. MIDI channel resolution, device index, local channel, CC range, and right-side CC offset must be validated before compilation.

## Migration from the existing controller

The runtime has now removed the fixed bank index, global channel mask, per-knob channel-mask overlays, and RESET-driven mask-offset gesture. Page assignments are the only MIDI destination model: each assignment resolves to one explicit device and local channel, and each physical knob independently selects LEFT or RIGHT. VOICE fans assignments to both sides (with the special CV-left / ENV-right behavior for MODE_PARAMETER). The old overlay and RESET mask behavior is intentionally retired.

1. Add a default one-page configuration equivalent to the current six direct controls.
2. Replace fixed knob send calls with the macro dispatcher and per-assignment cache.
3. Replace bank/arrangement gestures with page cycling and per-knob SHIFT+turn side selection. (Implemented.)
4. Replace global side mode with the VOICE override. (Implemented.)
5. Drive LED 2 from the active page color. (Implemented.)
6. Apply the six fixed physical patchbay inputs to their corresponding macro values before dispatch. (Implemented.)
7. Add a JSON-to-C++ export step and compile-time validation.

The retired bank/channel-mask/overlay/RESET implementation is not retained as a fallback. Patchbay modulation is positional and fixed in firmware; there is no source-to-target route configuration.

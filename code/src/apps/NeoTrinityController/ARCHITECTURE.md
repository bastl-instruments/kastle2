# Neo Trinity Controller firmware architecture

## Configuration contract

The single-page browser editor is the configuration source of truth. JSON is the portable patch format for importing, exporting, and sharing configurations without connecting to hardware. The editor's local Commit action validates and snapshots the current in-memory patch; subsequent edits invalidate that snapshot. Firmware export serializes only the committed snapshot into a K2NT binary block and merges it with the selected controller firmware UF2. This local commit is not a Git commit and is lost when the page is refreshed. A generated fixed-size C++ configuration remains compiled into the application as the recovery/default configuration. The microcontroller does not parse JSON.

The configuration is divided into three independent layers:

1. **Patch settings** — device count and first MIDI channel. Each Neo Trinity occupies three consecutive MIDI channels.
2. **Control pages** — each page has identity, name, descriptive metadata, LED 2 color from the fixed eight-color palette, and six knob macros.
3. **Knob macros** — each macro has an alias/comment and an ordered list of parameter assignments. Each assignment carries parameter identity/label, destination device, explicit Neo Trinity channel A–F, base CC, alias, and comment. Firmware resolves the A–F channel to a MIDI channel and CC offset.

A page is a control surface layout, not a device bank. The destination device is selected independently for every parameter assignment. The old fixed bank index and global three-bit channel mask are therefore not part of the new routing model.

## Runtime signal path

For each physical knob 1–6:

1. Read the ADC value and normalize it to MIDI 0–127.
2. Resolve the active page's macro for that knob.
3. Apply the corresponding physical patchbay input to the knob's effective value when that input is active.
4. Iterate the macro's parameter assignments.
5. Resolve the target MIDI channel from device index and A–F Neo Trinity channel.
6. Resolve the CC from the assignment base CC and A–F channel pair.
7. Send the same normalized value to every assignment and cache by assignment/MIDI channel.

Neo Trinity channels A/B share the device's first MIDI channel, C/D share its second, and E/F share its third. A/C/E use the assignment's base CC; B/D/F use base CC + 20. The editor displays the resolved MIDI channel and CC, while the exported configuration retains the device, A–F channel, and base CC. For `MODE_PARAMETER`, the firmware chooses base CC 12, 15, or 18 according to the active LFO/ENV/CV mode before applying the B/D/F offset.
The assignment list is intentionally ordered. Duplicate parameter destinations are permitted; the firmware sends each configured assignment in order.

## Explicit Neo Trinity channel selection

Each parameter assignment selects exactly one Neo Trinity output channel A–F. Firmware does not fan an assignment out to a paired channel and has no runtime L/R override. The channel selection is part of the page configuration, so changing pages changes the active routing map without a separate side-selection gesture.
## Button gestures

| Gesture | Action |
|---|---|
| SHIFT tap/release | Previous control page |
| SHIFT + MODE | Next control page |

Page selection wraps around. SHIFT+MODE takes precedence over the SHIFT tap and advances the page once. There is no SHIFT+knob side-selection gesture and MODE tap does not toggle a routing override.

## LEDs

- LED 2 displays the active page's configured preset color continuously. Only the fixed Blue, Purple, Teal, Orange, Pink, Green, Amber, and Slate palette is accepted by the editor and flash parser.
- LED 1 is normally off and gives brief white feedback during page navigation; page identity belongs to LED 2.
- LED 3 retains the existing Neo Trinity mode/LFO indication unless a later UI specification changes it.

LED 2 displays the active page's configured preset color.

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

These limits are checked by the editor before local commit and again during binary serialization. The browser may retain richer comments/labels, but generated firmware data must fit the fixed arrays. MIDI channel resolution, device index, A–F channel, base CC, and the B/D/F +20 CC offset must be validated before compilation.

## K2NT flash configuration format

The controller reserves the first 64 KiB of the Kastle 2 user-data region for its configuration. The XIP address is `0x10080000`; the corresponding physical flash offset is `0x00080000`. This is within the board's 8 MiB flash and is separate from the 512 KiB firmware region.

The K2NT v1 block is little-endian:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | ASCII magic `K2NT` |
| 4 | 2 | Format version (1) |
| 6 | 2 | Header size (16) |
| 8 | 4 | Payload size in bytes |
| 12 | 4 | CRC32 of payload (IEEE/ZIP polynomial) |
| 16 | variable | Payload |

Payload begins with device count, first MIDI channel, page count, and one reserved zero byte. Each page stores four length-prefixed UTF-8 strings (ID, name, alias, comment), RGB bytes, then six knob records. Each knob stores alias and comment strings, an assignment count, and that many assignment records. An assignment stores parameter-kind, device index, A–F channel index, base CC, then parameter label, alias, and comment strings. Each string is encoded as one unsigned byte of UTF-8 byte length (maximum 127), the bytes, and a NUL terminator. Parameter-kind values follow the `ParameterKind` enum order in `NeoTrinityConfig.hpp`.

Strings are referenced directly from the flash XIP mapping after validation, so the decoder does not need a separate large RAM string pool. The parser checks the magic, version, header size, payload bounds, CRC, string termination, enum values, page/assignment limits, and routing validity before replacing the active configuration. Any failure leaves the compiled fallback configuration intact.

The unified editor requires a matching base firmware UF2 from the `Build Neo Trinity Controller` GitHub Actions workflow. After the user commits the patch locally, the page serializes that committed configuration, pads it to 4 KiB flash-sector boundaries, inserts it at `0x10080000`, fills address gaps, regenerates UF2 block numbering, validates the merged file, and downloads one configured firmware UF2. JSON import/export remains an optional patch-exchange feature; it is not required for firmware generation. Do not use a firmware UF2 built for a different application or hardware revision.

The reserved block is a logical allocation within the shared `USER_DATA` region. Other applications that use the same region must not write over the first 64 KiB when this controller firmware is installed.

## Migration from the existing controller

The runtime has removed the fixed bank index, global channel mask, per-knob channel-mask overlays, RESET-driven mask-offset gesture, per-knob L/R state, and VOICE side fan-out. Each assignment now targets one explicit device and one Neo Trinity output A–F. The editor and firmware resolve that output to a MIDI channel and CC.

1. Add a default one-page configuration equivalent to the current six direct controls.
2. Replace fixed knob send calls with the macro dispatcher and per-assignment cache. (Implemented.)
3. Replace bank/arrangement gestures with page cycling. (Implemented.)
4. Replace side-selection and VOICE fan-out with explicit A–F assignment routing. (Implemented.)
5. Drive LED 2 from the active page color. (Implemented.)
6. Apply the six fixed physical patchbay inputs to their corresponding macro values before dispatch. (Implemented.)
7. Add a single-page editor with local commit, patch JSON import/export, and configured UF2 generation. (Implemented.)

The retired bank/channel-mask/overlay/RESET and runtime L/R/VOICE routing behaviors are not retained as fallbacks. Patchbay modulation remains positional and fixed in firmware; there is no source-to-target route configuration.

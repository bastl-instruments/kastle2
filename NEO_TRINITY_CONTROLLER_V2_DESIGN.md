# Neo Trinity Controller v2 — design specification

Status: design baseline; implementation not yet started  
Branch: `neo-trinity-controller-v2`  
Hardware: Bastl Kastle 2 + 1999 expander + Neo Trinity

## 1. Purpose and scope

Version 2 replaces the earlier generic seven-slot CC model with seven physical-control mappings that follow the Kastle 2 faceplate. Each physical control has an independent Neo Trinity destination, channel mask, side-selection mode, and modulation configuration.

The application has two operating modes and three pages:

- **DIRECT** — all seven physical controls transmit their mapped parameter values.
- **MODULATION** — each physical control's mapped parameter is driven by its own optional modulation configuration.
- **ROUTING** — configures the mapping for the seven physical controls. This is a page, not a third operating mode.

MODE cycles pages. SHIFT toggles DIRECT/MODULATION. Holding SHIFT and turning a physical knob selects that control for editing. The selected physical control is global across pages and is retained when leaving and returning to ROUTING.

## 2. Physical control identity

The seven mapping indices must match the Kastle 2 faceplate, in this exact order:

| Index | Faceplate label |
|---:|---|
| 1 | Pitch Mod |
| 2 | Timbre Mod |
| 3 | LFO Mod |
| 4 | Env |
| 5 | Pitch |
| 6 | Timbre |
| 7 | LFO |

The firmware must use these labels in comments, documentation, debug output, and any UI legend. Avoid describing these as generic Slot 1–7 in user-facing material.

## 3. Selection interaction

- Hold SHIFT and turn any physical knob to select its corresponding control index.
- Selection is edge/movement based: a knob must move while SHIFT is held; simply holding SHIFT must not change selection.
- On selection, LED 1 (Mode LED) briefly flashes as acknowledgement.
- LED 2 immediately displays the selected control's current channel mask.
- The selected control remains selected after SHIFT is released and across page changes.
- Releasing SHIFT restores the normal function of the physical controls on the current page.
- Selection must not inadvertently change the selected control's direct value, routing parameters, or modulation settings. Use a selection-only gesture and suppress the corresponding pot edit for that gesture.

Implementation note: use a movement threshold with a captured pot baseline while SHIFT is held. Avoid repeatedly selecting the same knob due to ADC noise. Do not require the knob to be moved to an extreme.

## 4. Per-control mapping state

Each of the seven physical controls owns:

- Channel mask: CH1, CH2, CH3, or any combination.
- Side mode: LEFT, RIGHT, or VOICE.
- Destination: a semantic parameter identifier, not a hard-coded CC alone.
- Modulation enabled flag.
- Modulation source: LFO, sequencer, input envelope follower, or random.
- Modulation offset and depth.
- Last transmitted value/cache, tracked independently by MIDI channel and CC.

The destination is stored semantically (for example, RATE or ENV_SHAPE). At send time, resolve the semantic destination into the correct CC or CC set using the current channel mask, side mode, and Neo Trinity channel-side mode configuration. This avoids stale or invalid CC assignments when routing configuration changes.

## 5. ROUTING page

The selected control is edited on this page. SHIFT+Turn selects which physical control is being edited; it does not consume a dedicated knob position.

### 5.1 Pitch Mod (physical knob 1): side-routing mode

Pitch Mod selects one of three side-routing modes:

| Mode | LED 1 temporary indication | Target |
|---|---|---|
| LEFT (L) | Red blink | A, C, E for selected MIDI channels |
| RIGHT (R) | Green blink | B, D, F for selected MIDI channels |
| VOICE | White blink | A/B, C/D, E/F pairs for selected MIDI channels |

The mode is stored independently for each physical control. The selected control's route mask is shown on LED 2.

### 5.2 Voice mode semantics

Selecting VOICE immediately configures every selected Neo Trinity pair as a CV/ENV pair:

- Left member (A, C, E): CV mode, via its mode CC (CC03).
- Right member (B, D, F): ENV mode, via its mode CC (CC23).

The selected physical control then has dual control of the selected pair. Common destinations are sent to both sides using their respective CCs. Mode-specific destinations are resolved to the relevant side:
- ENV SHAPE → right/ENV member.
- CV QUANTIZER SCALE SELECT → left/CV member.

VOICE is a configuration action, not a reversible snapshot. Switching from VOICE to LEFT or RIGHT changes only which side the physical control addresses. It does not restore a previous mode or undo the CV/ENV pair. A user may subsequently change the addressed side's mode with Timbre Mod.

### 5.3 Timbre Mod (physical knob 2): Neo Trinity side mode

In LEFT or RIGHT mode, Timbre Mod selects exactly one of:

- LFO
- ENV
- CV

The selected mode is sent to the relevant side on every MIDI channel in the selected control's channel mask. The mode state belongs to the Neo Trinity channel side, not to an individual Kastle control. Other controls routed to the same channel side must therefore use the updated mode when determining valid destinations.

Timbre Mod does not change any channel pair currently configured by VOICE mode. In VOICE mode, it is ignored for mode-setting purposes; the CV/ENV pairing remains intact.

The numeric CC values representing LFO, ENV, and CV must be verified against the Neo Trinity's supported firmware behavior before implementation. The 1999 manual documents the mode CC numbers but not, in the table, all enumerated values.

### 5.4 LFO Mod (physical knob 3): channel mask

LFO Mod selects the MIDI channel mask for the selected physical control:

- CH1 → A/B
- CH2 → C/D
- CH3 → E/F
- CH1+CH2, CH1+CH3, CH2+CH3, or all three.

LED 2 displays this mask. The existing route-color convention is retained:
- Red = CH1
- Green = CH2
- Blue = CH3
- Yellow = CH1+CH2
- Magenta = CH1+CH3
- Cyan = CH2+CH3
- White = all three

### 5.5 Env (physical knob 4): semantic destination selector

Env cycles through only the destinations valid for the selected control's current configuration. The selector must skip unavailable parameters. Destination resolution must account for:
- selected MIDI channel mask;
- LEFT, RIGHT, or VOICE side mode;
- current Neo Trinity mode (LFO, ENV, or CV) on each addressed side.

Valid destination sets:

| Configuration | Destinations |
|---|---|
| LEFT or RIGHT + LFO | RATE, ATTENUVERSION, BIPOLAR, MUTE, LFO SHAPE |
| LEFT or RIGHT + ENV | RATE, ATTENUVERSION, BIPOLAR, MUTE, ENV SHAPE |
| LEFT or RIGHT + CV | RATE, ATTENUVERSION, BIPOLAR, MUTE, CV QUANTIZER SCALE |
| VOICE (CV/ENV pair) | RATE, ATTENUVERSION, BIPOLAR, MUTE, ENV SHAPE, CV QUANTIZER SCALE |

For VOICE, common parameters are sent to both members of each selected pair using the side-specific CCs. ENV SHAPE is sent to the right/ENV member; CV QUANTIZER SCALE is sent to the left/CV member.

LED 1 cycles through a color-spectrum feedback animation while the destination is being changed, then returns to its normal mode indication. The animation is transient and must not obscure the selected routing mask on LED 2.

If a channel mask contains multiple channels with different side modes, the destination list must contain only parameters valid across the entire selected set, unless the implementation explicitly supports per-channel partial routing and clearly indicates which channels are skipped. Preferred behavior: intersection of valid destination sets, so one knob movement has predictable behavior on every selected channel.

### 5.6 CC resolution

Use semantic destination identifiers and a lookup table derived from the official Bastl 1999 manual. Do not use a generic contiguous CC range.

For each Neo Trinity MIDI channel:

| Semantic destination | A/C/E (left) | B/D/F (right) |
|---|---:|---:|
| RATE | 02 | 22 |
| MODE | 03 | 23 |
| MUTE | 04 | 24 |
| BIPOLAR | 05 | 25 |
| ATTENUVERSION | 07 | 27 |
| LFO SHAPE | 12 | 32 |
| ENV SHAPE | 15 | 35 |
| CV QUANTIZER SCALE SELECT | 18 | 38 |

The CC assignments repeat for MIDI channels 1, 2, and 3; the MIDI channel determines whether the target pair is A/B, C/D, or E/F.

Do not use CC01 for the right-side RATE parameter. CC01 is documented as the mod-wheel control for the B/D/F RATE knob; the right-side parameter CC is CC22 (and equivalent CC22 on MIDI channels 2 and 3).

Other documented CCs include LFO smoothing/sync, ENV retrigger/slew, CV quantizer on/off, CV range/smoothing, and common controls such as resetable, quantize triggers, sequence length, and trigger-generator settings. They are not part of the current Env destination list.

CC00 is bank change and CC64 is sustain. CC11/31 are trigger-generator value commands that regenerate a sequence on each new CC; they must not be treated as ordinary continuous destinations.

## 6. DIRECT page

In DIRECT operating mode, each of the seven physical knobs controls its own configured semantic destination. Each mapping resolves to one or more CC messages based on its channel mask and side mode.

- LEFT: send to A/C/E for selected channels.
- RIGHT: send to B/D/F for selected channels.
- VOICE: send common destinations to both sides and mode-specific destinations to their appropriate member.

Changing the selected control with SHIFT+Turn is available on this page as well, but does not change the direct performance behavior of any knob after SHIFT is released.

When a destination, channel mask, side mode, or Neo Trinity side mode changes, invalidate only the affected output cache entries and resend the current physical control value to the newly resolved destination(s).

## 7. MODULATION page

SHIFT+Turn selects the physical control whose modulation configuration is being edited. The selected control persists across pages.

For the selected control:

| Physical knob | Function |
|---|---|
| Pitch Mod (1) | Modulation enable/disable |
| Timbre Mod (2) | Source selection |
| LFO Mod (3) | Offset |
| Env (4) | LFO rate |
| Pitch (5) | Modulation depth |
| Timbre (6) | Unchanged/reserved |
| LFO (7) | Unchanged/reserved |

Sources remain LFO, sequencer, input envelope follower, and random. Source selection uses a temporary colored LED 1 blink to identify the chosen source.

When modulation is disabled for the selected control, LED 1's normal MODULATION indication turns off. It remains off until another control is selected or modulation is re-enabled. Selecting another control must display that control's own enabled/disabled state. LED 1 returns to the overall operating-mode indication after temporary source/selection feedback.

Modulation is independently enabled per physical control. Disabled controls transmit their unmodulated direct physical value (rather than freezing at a stale modulation value). Enabled controls apply their configured source, offset, and depth to that control's mapped destination.

The existing one-source-per-control design is retained. No source summing, multi-source bus, or cross-modulation.

## 8. LED responsibilities and overlays

- **LED 1 (Mode LED):** baseline DIRECT/MODULATION state, plus transient feedback overlays for selection, L/R/VOICE choice, destination editing, and modulation source selection. After each transient, restore the baseline state. In MODULATION mode, the selected control's modulation-disabled state suppresses the normal mode light until selection changes or modulation is enabled.
- **LED 2 (routing RGB):** always represents the selected physical control's channel mask.
- **LED 3 (page):** red = DIRECT page, green = MODULATION page, blue = ROUTING page.

Transient LED 1 feedback must be time-bounded and non-blocking. It must not interfere with MIDI scheduling or button responsiveness.

## 9. State and persistence

The selected physical control and all seven mapping configurations are runtime state. Persistence is a separate future enhancement unless explicitly added to the implementation scope. Until persistence is implemented, document that settings reset at power cycle.

Neo Trinity side modes are external synthesizer state. The controller should track the last mode it has sent, but it cannot assume that the Neo Trinity has not been changed manually or by another controller. Provide a clear reassertion strategy when entering Voice mode or changing a side mode.

## 10. MIDI scheduling and safety

- Never send MIDI from the audio interrupt.
- Use the UI loop for change detection, output scheduling, and rate limiting.
- Cache by (MIDI channel, CC), not merely by channel or control.
- Clamp CC values to 0–127 and avoid sending unchanged values.
- Keep semantic destination resolution separate from source/value calculation.
- Avoid sending event/command CCs as continuous modulation.
- Do not allow overlapping physical mappings to share a cache incorrectly.
- On a route or destination change, invalidate and resend only affected destinations.

## 11. Validation plan

1. Confirm SHIFT+Turn selects all seven faceplate controls without changing their parameter values.
2. Confirm selection persists across page changes and LED 2 follows the selected control.
3. Confirm L/R/VOICE selection feedback and restoration of the baseline Mode LED.
4. Confirm Voice sends the correct CV/ENV mode CCs for every selected channel.
5. Confirm changing Voice to L/R does not undo the CV/ENV configuration.
6. Confirm Timbre Mod changes only selected channel sides and has no effect on Voice-configured pairs.
7. Confirm Env destination lists change correctly for LFO, ENV, CV, and Voice configurations.
8. Confirm each semantic destination resolves to the correct side-specific CC and MIDI channel.
9. Confirm channel-mask combinations send to exactly the selected channels.
10. Confirm each of the seven DIRECT controls independently controls its configured destination.
11. Confirm modulation enable/disable, source, offset, depth, and LFO rate are independent per physical control.
12. Confirm LED overlays are temporary and the baseline indications are restored correctly.
13. Test multiple Neo Trinity controls sharing a channel, including mode changes that alter valid destination lists.

## 12. Authoritative reference

Bastl Instruments, *1999 User Manual*, especially:
- pp. 12–14: MIDI channel and CV/Gate pair behavior, mode behavior, RATE CC behavior.
- pp. 21–26: complete MIDI input CC tables for channels A/B, C/D, and E/F.

Manual: https://bastl-instruments.com/content/files/manual-1999-web.pdf

The 1999 manual establishes CC numbers and functions. It does not fully specify every mode CC enumerated value or every Neo Trinity firmware-version-specific behavior. Verify those values against Neo Trinity documentation or controlled hardware tests before coding mode changes.

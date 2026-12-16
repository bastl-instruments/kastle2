# Neo Trinity Controller — implementation notes

This is a standalone Kastle 2 application for controlling a Bastl Neo Trinity through the Bastl 1999 expander.

## Agreed architecture

- Two operating modes: **DIRECT** and **MODULATION**.
- DIRECT sends the selected Kastle control value as MIDI CC.
- MODULATION uses exactly one selected Kastle modulation source for the selected destination.
- One source per destination. No modulation bus, source summing, or cross-modulation.
- Destination and routing configuration are shared by DIRECT and MODULATION; changing operating mode must not reset them.
- Route to Neo Trinity pair groups independently or in combination:
  - MIDI channel 1 → A/B
  - MIDI channel 2 → C/D
  - MIDI channel 3 → E/F
- Use an RGB LED to show the route mask:
  - red = CH1; green = CH2; blue = CH3
  - yellow = CH1+2; magenta = CH1+3; cyan = CH2+3; white = all three
- Modulation sources in scope: LFO, sequencer, input envelope follower, random.

## Kastle 2 framework findings

- The app is a subclass of `kastle2::App`; entry point follows `code/src/apps/Template`.
- `Kastle2::base.GetLfo()`, `GetSequencer()`, and `GetInputEnvelopeFollower()` expose the relevant native source objects.
- `Kastle2::hw.SetLed(Hardware::Led, r, g, b)` supports direct RGB indication.
- `Kastle2::midi.Send(&message)` queues an explicit-channel message. The message constructor takes a zero-based MIDI channel (0–15). This avoids changing the global MIDI input channel when broadcasting to multiple Neo Trinity pairs.
- Base's default outgoing knob CCs are 15, 17, 23, 18, 14, 16, 22. The app must disable those outputs while it owns the controls.
- The template's default app ID is 0xFF (no app-specific EEPROM identity). A unique community app ID must be selected before release.

## Neo Trinity / 1999 MIDI mapping

The implementation must use the official 1999 user manual's MIDI input table, not the earlier provisional mapping.

For each MIDI channel, the A/C/E-side channel uses:
- CC01: partner B/D/F RATE (mod wheel)
- CC02: A/C/E RATE
- CC03–11: mode, mute, bipolar, resetable, attenuversion, quantize triggers, sequence length, trigger-generator mode, trigger-generator value
- CC12–21: LFO shape, LFO smoothing, LFO sync, ENV shape, ENV retrigger, ENV slew, CV quantizer scale, CV quantizer on/off, CV range, CV smoothing

The B/D/F-side channel uses:
- CC22: B/D/F RATE
- CC23–31: mode, mute, bipolar, resetable, attenuversion, quantize triggers, sequence length, trigger-generator mode, trigger-generator value
- CC32–41: LFO shape, LFO smoothing, LFO sync, ENV shape, ENV retrigger, ENV slew, CV quantizer scale, CV quantizer on/off, CV range, CV smoothing

Channel assignment is CH1=A/B, CH2=C/D, CH3=E/F. CC00 is a bank change on any channel and must not be treated as a normal modulation destination. CC64 is sustain pedal and must also be excluded from the general destination list.

Important: the official table states that CC11/31 trigger-generator value regenerates the sequence on every new CC. This destination should be treated as an event/command, not a continuously modulated parameter.

## Implementation guardrails

- Do not send MIDI from the audio interrupt.
- Use the UI loop for change detection, output scheduling, and rate limiting.
- Keep per-channel/per-CC output caches; do not use the Handler's single-channel CC cache as a multi-channel cache.
- Clamp outgoing CC values to 0–127.
- Avoid sending unchanged values.
- Keep source calculation separate from MIDI routing.
- Do not bundle proprietary samples, artwork, or assets from other Bastl apps.

## UI layout still to settle

A three-page layout was previously suggested but not confirmed:
1. DIRECT page
2. MODULATION page
3. ROUTING / destination setup page

Suggested earlier knob roles were only sketches, not user-approved assignments. Do not treat them as final until confirmed. The physical UI should retain the agreed two operating modes; a routing/configuration page, if used, is a setup page rather than a third operating mode.

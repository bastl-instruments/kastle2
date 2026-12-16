# Neo Trinity Controller v2 — CC and destination reference

This file is the implementation lookup reference for semantic destination resolution. It is derived from the Bastl 1999 User Manual, MIDI Input Tables, pp. 21–26.

## MIDI pair/channel correspondence

| MIDI channel | Left member | Right member |
|---:|---|---|
| 1 | A | B |
| 2 | C | D |
| 3 | E | F |

## Common destinations

| Semantic ID | Left CC | Right CC | Available in |
|---|---:|---:|---|
| RATE | 02 | 22 | LFO, ENV, CV, VOICE |
| MODE | 03 | 23 | L/R mode setting; not an Env destination |
| MUTE | 04 | 24 | LFO, ENV, CV, VOICE |
| BIPOLAR | 05 | 25 | LFO, ENV, CV, VOICE |
| ATTENUVERSION | 07 | 27 | LFO, ENV, CV, VOICE |

## Mode-specific destinations

| Semantic ID | Left CC | Right CC | Valid mode |
|---|---:|---:|---|
| LFO_SHAPE | 12 | 32 | LFO |
| ENV_SHAPE | 15 | 35 | ENV |
| CV_QUANTIZER_SCALE | 18 | 38 | CV |

## Current Env destination policy

| Side mode | Neo Trinity mode | Valid Env destinations |
|---|---|---|
| LEFT | LFO | RATE, ATTENUVERSION, BIPOLAR, MUTE, LFO_SHAPE |
| LEFT | ENV | RATE, ATTENUVERSION, BIPOLAR, MUTE, ENV_SHAPE |
| LEFT | CV | RATE, ATTENUVERSION, BIPOLAR, MUTE, CV_QUANTIZER_SCALE |
| RIGHT | LFO | RATE, ATTENUVERSION, BIPOLAR, MUTE, LFO_SHAPE |
| RIGHT | ENV | RATE, ATTENUVERSION, BIPOLAR, MUTE, ENV_SHAPE |
| RIGHT | CV | RATE, ATTENUVERSION, BIPOLAR, MUTE, CV_QUANTIZER_SCALE |
| VOICE | CV/ENV pair | RATE, ATTENUVERSION, BIPOLAR, MUTE, ENV_SHAPE, CV_QUANTIZER_SCALE |

For VOICE, common destinations resolve to both left and right CCs. ENV_SHAPE resolves only to the right/ENV member. CV_QUANTIZER_SCALE resolves only to the left/CV member.

## Excluded or deferred CCs

- CC00: bank change; global behavior on any MIDI channel.
- CC01: mod-wheel mapping for B/D/F RATE, not the B/D/F RATE parameter CC.
- CC06/26: RESETABLE.
- CC08/28: QUANTIZE TRIGS.
- CC09/29: SEQUENCE LENGTH.
- CC10/30: trigger-generator mode selection.
- CC11/31: trigger-generator value; generates/regenerates on every new CC, so not a continuous destination.
- CC13/33: LFO smoothing.
- CC14/34: LFO sync.
- CC16/36: ENV retrigger.
- CC17/37: ENV slew.
- CC19/39: CV quantizer on/off.
- CC20/40: CV range.
- CC21/41: CV smoothing.
- CC64: sustain pedal.

The CC numbers repeat on MIDI channels 1, 2, and 3; only the MIDI channel changes the A/B, C/D, or E/F target pair.

## Important verification item

The manual identifies CC03/23 as the mode controls but does not list the numerical values for LFO, ENV, and CV in the CC table. Do not guess those values. Verify from Neo Trinity firmware/documentation or controlled MIDI tests before implementing mode switching.

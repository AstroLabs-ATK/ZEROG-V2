# Character rack (ZERO-G only; no MPC version, as agreed)

`include/zerog/charrack.h`. Chain: **Leveler -> Tube -> Iron -> Tape -> Comp**. Zero latency, stereo, one amount knob per stage plus a selector,
a latching enable with a 12 ms crossfade, bit-exact when off. 308 checks pass in the suite (this rack is the `K*` rows), also under ASan/UBSan.

| Stage | Amount does | Selector | Measured | Origin |
|---|---|---|---|---|
| Leveler | threshold -4 to -30 dB, 3:1, auto makeup | Fast / Normal / Slow tail (1.5 / 5 / 12 s) | 57 ms to half release; short burst 4 % left after 0.5 s, long burst 74 % | own, behaviour from published LA-2A figures |
| Tube | drive 4 x a^2 (amount 1 = 5 % THD at -12 dBFS) | Nova, Saturn, Ollie, Jellybean, Honeybun | THD 3-7 % on all five; folded 21 kHz line -91 dBc at 9 kHz drive | OlliEQ `tube.h` (MIT, copied unchanged) |
| Iron | bends the band below the corner; wet and drive both rise | corner 40 / 80 / 160 Hz | 1 kHz untouched (3rd -52 dBc); 40 Hz 3rd -19 dBc | own |
| Tape | emphasis, drive, bump, HF loss that follows level | 15 ips (60 Hz bump) / 30 ips (120 Hz) | bump +2.0 / +1.9 dB; 8 kHz loses 5.8 dB more than 1 kHz as level rises 24 dB | own, behaviour from published descriptions |
| Comp | threshold 0 to -30 dB, auto makeup | Glue 2:1 auto / Punch 4:1 / Squash 8:1 | net gain within 0.7 dB of the ratio formula; 100 Hz 3rd below -130 dBc | OlliEQ `comp.h` (MIT, copied unchanged) |

Host cost (one core, 48 kHz, amount 1, loud noise): Leveler 0.17 %, Tube 0.43 %, Iron 0.08 %, Tape 0.16 %, Comp 0.20 %, whole rack about 1.0-1.6 %
(timer noise between runs). On silent input the same stages cost 0.06-0.38 % after the denormal fix. Host numbers only; the Vita is unmeasured.

Not checked: no listening; the 3:1 leveler ratio, Tape emphasis/bump size and Iron's 0.5 gain scaling are estimates; the Tube colours inherit OlliEQ's
statement that they are fitted models; no transformer, supply sag or frequency response in the tube stage. Not built: a limiter stage (the ZERO-G output limiter already ends the chain).

## Tube oversampling (added after the first Vita run)
`Tube::setOversample(1|2|4)`, default 2 (`CharRack::setTubeOversample`). Vita B5 (2026-11-29): the 4x Tube cost 23.8 % of a core at 333 MHz,
17.8 % at 444 MHz, about half the character rack. Host cost ratio 1x : 2x : 4x = 0.053 : 0.206 : 0.444 % (PC; Vita 2x/1x not yet measured).
Worst non-harmonic (alias) line, amount 1, 0.25 amplitude, PC, dBc:

| fundamental | 1x | 2x | 4x |
|---|---|---|---|
| 5 kHz | -48 | -71 | -72 |
| 7 kHz | -36 | -75 | -103 |
| 9 kHz | -27 | -67 | -91 |
| 11-13 kHz | -27 | -54 | -77 to -86 |
| 15-17 kHz | -27 | -48 | -67 to -76 |

2x is clean below about 10 kHz fundamentals and about -48 dBc worst case above 15 kHz. 1x aliases heavily (-27 dBc from 9 kHz) and is only a
cheap-and-dirty mode. Changing the setting clears the tube filter state: do it while the slot is off. Whether the 2x aliasing is audible is untested.

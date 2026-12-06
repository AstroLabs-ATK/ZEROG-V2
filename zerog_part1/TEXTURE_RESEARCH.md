# Texture accuracy review: what the references say, what changed, what is still a guess

I searched for published figures behind each effect and compared them with what I built. Only what a source states is
marked as sourced. Everything else is marked as my estimate.

## Wobble (wow and flutter)
Sourced:
* Wow is speed variation below about 4 Hz, flutter above; listeners are most sensitive near 4 Hz, which is why the standard
  weighting curve (IEC 386 / DIN 45507 / AES6) peaks there and falls about 6 dB per octave either side. ([Wikipedia: wow and flutter
  measurement](https://en.wikipedia.org/wiki/Wow_and_flutter_measurement), [AES standard summary](https://aes.org/publications/standards/preview.cfm?ID=15))
* Good decks: a cassette deck spec of 0.04 % (NAB/WRMS) and 0.07 % (DIN 45507) is typical of a premium unit
  ([Harman Kardon HK300XM spec](https://support.harmankardon.com/no/no/home-audio/tape-players-recorders/tape-players-recorders-cassette/HK300XM-.html)); pro machines about 0.02 %.
* Record then replay on different machines is roughly twice one pass (Wikipedia, same page).
Built: wow = 3 poles at 1 Hz (97.6 % of its pitch power below 4 Hz), flutter = band 5-12 Hz (91 % of its power in 4-40 Hz);
amount 1 = 0.40 % wow + 0.12 % flutter, unweighted RMS pitch deviation.
Reading it against the specs: the specs are **weighted**; my numbers are **unweighted**, so they are not directly comparable. As
a guide, amount 0.1 is 0.04 % unweighted, near a good deck; amount 1 is a very worn machine. The 4 ms centre delay is my choice.
Not verified: no weighted measurement was made on the output. A weighting filter in the test would settle this; offered as a follow-up.

## Dropout
Sourced:
* Dropouts come mainly from a momentary increase in head-to-tape spacing; the loss grows with frequency
  (spacing loss, [patent background](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/4670340); [AES 1967 dropout audibility paper](https://aes2.org/publications/elibrary-page/?id=1108)).
* Audibility rises with duration, depth and repetition rate; annoyance sets in at roughly 15-20 % beyond the
  threshold (same AES abstract). Another AES abstract notes dropout duration depends on the recorded wavelength.
Changed this session: the high-frequency loss inside a dip now scales with the dip depth (a deeper dip means more spacing, so more loss).
Still a guess: the rate (0.2-5 per second), the 6-70 ms length and the 24 dB maximum depth; the 4 kHz corner of the HF loss.
The real spacing-loss law is linear in dB with frequency; mine is a one-pole blend, so it is shaped, not exact.

## Noise Bed
Sourced: tape hiss is broadband noise from the oxide particles ([HyperPhysics](https://hyperphysics.gsu.edu/hbase/audio/tape4.html));
its level is a roughly constant floor, and noise reduction exists because it is most audible in quiet passages
([Sound On Sound](https://www.soundonsound.com/techniques/tape-noise-reduction)). That supports the Duck mode (noise rises when the signal is quiet).
Not found: a published spectral shape for cassette hiss after the replay equalisation. The Hiss (high-passed white) and Tape (pink, low-passed
at 9 kHz) spectra are my approximations and are marked as such. Follow mode (noise tracks the signal) is a creative choice, not a tape behaviour.

## Vinyl
Sourced:
* Surface noise is hiss plus clicks and crackle; crackle is a dense random click process; clicks can reach about 2,000 a second on a damaged
  record, where only the strongest are heard as separate events ([Moliner and Valimaki, DAFx 2022](https://arxiv.org/pdf/2206.06259)).
* Gramophone noise is quasi-periodic: it repeats once per disc revolution (same paper). That is why my pops are stored on one revolution
  (1.8 s at 33 1/3 rpm, 1.33 s at 45 rpm) and come back in the same place each turn, with a small level change.
* A Poisson click process is the usual synthesis approach (example: [FolioDSP vinyl noise](https://foliodsp.pages.dev/components/color/vinyl-noise)).
Still a guess: the crackle rate (20-400 a second per channel), the log-normal click amplitudes, the 0.25 ms click shape, rumble level.
Not built: record warp / eccentricity (a 0.56 Hz pitch wobble); use Wobble's slow wow for it.

## Worn
No published reference used. Design from first principles: two-pole roll-off 18 kHz to 3.5 kHz, slow corner drift (6 % RMS), low-cut, 12 % x^2 term.
All numbers are estimates.

## Grain Stutter
No reference used; the overlapped-Hann loop is a standard granular technique. Slice lengths (40/80/160 ms) and repeat counts (2-6) are my choices.

## Character rack
* Leveler: sourced figures for the LA-2A opto cell: about 10 ms attack, about 60 ms to half release, then a slow tail of roughly 1-15 s depending on
  how long and how hard the level was held ([UA history](https://help.uaudio.com/hc/en-us/articles/215779663), [Wikipedia](https://en.wikipedia.org/wiki/LA-2A_Leveling_Amplifier), [Mixdown](https://mixdownmag.com.au/features/gear-icons-la2a/)).
  Measured on the model: 57 ms to half release after a 0.5 s burst; after a 10 s burst 74 % of the reduction is still there 0.5 s later,
  against 4 % after a 0.1 s burst. The slow-tail time constants (1.5 / 5 / 12 s for Fast / Normal / Slow) and the 3:1 ratio are my choices; the real cell's ratio changes with level.
* Tape: published behaviour is that the highs are pre-emphasised so they saturate first, and the high-frequency loss grows with level and relaxes on decay
  ([SOS review of a tape emulator](https://www.soundonsound.com/reviews/spl-machine-head), [US5596646 patent description](https://patents.google.com/patent/US5596646)); head bump about 60 Hz at 15 ips and 120 Hz at 30 ips
  ([Rupert Neve 542 manual text](https://www.zzounds.com/item--RND542)). All of that is built. The bump size (+2 dB), the 3 kHz emphasis corner and the
  18 kHz to 6 kHz level-dependent roll-off are my estimates.
* Tube: the five colours are OlliEQ's Koren triode fits; measured here: 5 % THD at amount 1 for a -12 dBFS sine on every colour, Nova 3rd-harmonic led (+19.8 dB over 2nd),
  Honeybun 2nd led (-57 dB for the 3rd).
* Iron and Comp: Iron is my own low-band saturator (no published source used). Comp is OlliEQ's GLASS compressor, unchanged.

## Found while checking: denormals
Silent input made some filters 7-12 times slower, because their decaying states became denormal numbers (Tube 7.0 %, Tape 4.1 %, Iron 2.1 % of a core
on silence, against 0.4 / 0.14 / 0.06 % after the fix). Fixed here with a 1e-25 offset and state flushing. I did **not** check whether the MPC plugins in the SDK
have the same problem; the ARM core may or may not flush denormals. Worth a silent-input CPU test on the hardware for Aurora, Zenith and the compressors.

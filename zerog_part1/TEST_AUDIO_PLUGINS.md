# Three new apps: ZERO-G TEST, ZERO-G AUDIO, ZERO-G PLUGINS

None of these has been built by CI or run on a Vita yet. Build them with the updated `.github/workflows/vita.yml`, read the logs, and run them yourself.
All three are unsafe homebrew (they need unsafe mode, like the other ZERO-G apps).

## ZERO-G TEST (ZEROGTST1)
Hold SELECT and press left/right to change page. Hold SELECT + START for 1 s to quit.
- Buttons and sticks: every button lights while pressed and stays marked once seen. Triangle measures both sticks at rest for 5 s (hands off).
  Limits (6 and 14 counts off centre) are rules of thumb, not a Sony specification.
- Touch: front and back panel points, and the most points seen at once.
- Motion: accelerometer and gyro numbers. Lay it flat and still, the gyro should read close to zero.
- Screen colours: solid colours, grey and colour ramps, grid, checker. Cross next, Circle previous.
- Pixel finder: a crosshair with a gap in the middle. D-pad moves 1 px (hold R for 10), L changes the background,
  Cross marks a dark dot, Square marks a stuck-bright pixel, Triangle removes marks near the cursor.
  The list is saved at once to `ux0:data/zerog_hud/pixels.txt`.
- Pixel exerciser: EXPERIMENTAL and unproven on an OLED. Hold Cross 2 s to start, colour changes twice a second, stops after 3 minutes, Circle stops it.
  Flashing colours can trigger people who are sensitive to flashing lights.

Dead pixels cannot be repaired by software. The HUD plugin can lighten the four neighbours of each dark dot in `pixels.txt`
(Concealment row in the HUD app, 960x544 frames only). That makes the dot less noticeable; it does not remove it. Stuck-bright pixels get no concealment.

## ZERO-G AUDIO (ZEROGAUD1)
L or R changes page.
- Output: tones (left only, right only, both, a polarity pair, a 12 s sweep from 20 Hz to 20 kHz, pink and white noise). The level starts at -24 dBFS and is
  limited to -6 dBFS. Turn the headphone volume down first anyway.
- Input: listens to the built-in mic or a headset mic (the Vita has no line input). Shows peak and RMS, a 32-band spectrum, clipping, DC offset, noise floor,
  crest factor, pitch with note name and cents, and possible 50/60 Hz mains hum. The mic gain is unknown, so the numbers are not calibrated sound levels.

## ZERO-G PLUGINS (ZEROGPLG1)
- Plugins tab: lists every plugin line in the live taiHEN config with a short description where known. Cross toggles; hold START 1.5 s to apply.
  Only `.suprx` lines outside `*KERNEL` can be switched. Kernel plugins, `henkaku*` and lines you commented yourself are locked.
  "Off" is a line prefixed with `# zerog-off: `, so it is exactly reversible.
- Profiles tab: Cross stages a profile, hold Square saves the current set into the selected profile (or the last row creates a new one, 8 at most),
  hold SELECT 1 s deletes. Profiles live in `ux0:data/zerog_plugins/profiles.txt`. The first run creates "Clean" and "All on".
- Every apply first writes a backup to `ur0:data/zerog_plugins/backup`. Hold Square 1.5 s on the Plugins tab to undo the last apply.
  If a plugin set ever stops the Vita booting normally, hold L at power-on to skip plugins, then undo.
- Changes take effect after a reboot.

Not included on purpose: an A/B switch for the FX plugin, because it risks the kernel-plugin crash that is still unconfirmed.

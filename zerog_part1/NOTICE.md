# Notices

- `HalfbandOversampler4`: structure and coefficients from `plugins/OlliEQ/src/tube.h` in the user's MPC Plugin SDK project (MIT). Original source of the coefficients is not documented there.
- Everything else in this folder was written for this project.
- `include/zerog/vendor/olli_tube.h` and `olli_comp.h`: unchanged copies of `plugins/OlliEQ/src/tube.h` and `comp.h` from the user's MPC Plugin SDK project (MIT, SPDX header kept). tube.h uses published Koren triode parameters (see its header).
- `fastTanh` in `charrack.h`: the rational tanh from `plugins/VISE/src/vise.h` (MIT).
- Voss-McCartney pink noise (NoiseBed Tape): a published algorithm, re-implemented here; no code taken.
- `vita/usb/upstream/`: unmodified copy of psvita-usb-audio-midi (MIT, Intermynd Instruments), commit 71a850b4d153a4645a520eb6ae868649478636da; licence and notices kept in that folder. No code from the GPLv3 vita-udcd-uvc/vitastream project is used.

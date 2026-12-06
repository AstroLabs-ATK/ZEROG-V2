# ZERO-G LAB and ZERO-G CAL

**State: the calibration maths is tested on a PC (`make test`, CB1-CB23). The app and the plugin were only syntax-checked against vita-headers. Nothing has been built with VitaSDK or run on a Vita.**
LAB (`ZEROGLAB1`, unsafe homebrew) replaces ZERO-G TEST and ZERO-G AUDIO. CAL is a plugin (`zgcal.suprx`). If a plugin ever stops the Vita starting: hold L while powering on.

## Pages (hold Select + left/right to change page; Select + Start for 1 s quits)
1. Buttons and sticks (5 s rest test, drift class). 2. Touch (front 6, back 4 points is what the panels report). 3. Motion (accelerometer, tilt in degrees, gyro bars with peak hold).
4. Screen colours. 5. Pixel finder (writes `ux0:data/zerog_hud/pixels.txt`). 6. Pixel exerciser (experimental). 7. Audio output tones. 8. Audio input listener.
9. **Stick calibration.** 10. **Motion calibration.** 11. **Screen setup.**

## Stick calibration
Cross: hands off for 5 s (rest centre and wander), then roll both sticks round the edge for 8 s (measured range). Square saves and turns it on, Circle discards.
The CAL plugin then maps each axis: rest position becomes 128, a deadzone of the worst wander + 2 counts (3 to 24) becomes exactly 128, and the measured edges become 0 and 255.
Settings that are not plausible (centre far from 128, range too narrow) are refused, and a damaged `cal.bin` means no correction.

## Motion calibration
Lay it flat and still, Cross, 5 s. The gyro bias is saved only if it stayed still (wander under 0.02 rad/s); the accelerometer level offset (x, y) only if gravity was on z (flat). Only angular velocity and acceleration are corrected;
the system's own orientation (quaternion, matrices) is not.

## Screen setup
Test patterns (near-black steps, near-white steps, gradient, neutral greys, colour bars) and a switch for the system's colour-space mode (default / high contrast, runtime only).
**Honest limit:** the Vita has no gamma, white-point or per-channel control, and without a colour meter nothing here can be measured, only judged by eye. A software correction of every frame would cost the CPU/GPU time games need, so it was not built. Brightness is the system setting.

## ZERO-G CAL (plugin)
Install `zgcal.suprx` to `ur0:tai/` and add `ur0:tai/zgcal.suprx` under `*ALL` in your taiHEN config (or per game). It hooks the SceCtrl read functions (8 variants) and the SceMotion state calls, rereads `ux0:data/zerog_cal/cal.bin` about every 5 s, and skips the LAB app so LAB keeps seeing raw values.
**Unverified:** that these hooks attach on your firmware (a failed hook just means no correction), and that games use these calls rather than another path.

## Also changed
ZERO-G SPACE: right stick up/down is an analog forward/back throttle and left/right shrinks/grows; buttons still work.

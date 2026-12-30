# JE-8086 for Android (AAP / aap-core)

JE-8086 also builds as an [AAP](https://github.com/atsushieno/aap-core)
(AOSP Audio Plugin) instrument for Android, reusing the exact same engine as
the MPC plugin (`src/dsp/je8086_engine.cpp` + vendored gearmulator). The MPC
build is unchanged; the Android app lives under `android/`.

## What works

- Stereo audio output in any AAP host/DAW. The engine renders 44.1 kHz
  int16; the wrapper converts to float and linearly resamples when the host
  sample rate differs.
- MIDI2 (UMP) input down-converted to the channel messages the engine
  accepts: notes, CC (including bank select), program change, pitch bend,
  channel/poly pressure. Program change picks a sound from the current bank,
  as on MPC.
- All 180 JP-8000 parameters (`jp8000_params.h`) exposed through the AAP
  parameters extension and applied with `eng_set()`.
- State save/restore through the AAP state extension, using the engine's own
  `state` JSON (bank, preset, gain, edit part and the full sound image).
- ABIs: `arm64-v8a` and `x86_64` (the ESP JIT needs AArch64 or x86-64; there
  is no 32-bit ARM backend). Android 10 (API 29) or later.
- aap-core **0.12.3** from Maven Central
  (`org.androidaudioplugin:androidaudioplugin:0.12.3`, prefab native lib),
  `AudioPluginService.V4`, extensions BOM `0.12.3`.

## ROM placement (no ROM included)

The app creates, on first launch:

```
Android/data/org.bodriodroid.je8086/files/je8086/roms/
Android/data/org.bodriodroid.je8086/files/je8086/banks/
```

Copy your own JP-8000 ROM (the eight OS update files `_00001.mid` to
`_00008.mid`, or a full ROM `.bin`) into `roms/`, and any extra banks
(`.syx .mid .pat .pfm .j8k`) into `banks/`, over USB or with a file
manager. Opening the JE-8086 app shows the exact paths and how many files
are in `roms/`. After copying, remove the plugin from the host track and
add it again so the engine rescans. Favourites are kept in
`je8086/favourites.dat` next to those folders.

## Building

Requires Android SDK 37, NDK 29.0.14206865 and CMake 3.31.5 (the versions
aap-core 0.12.3 itself uses), JDK 17+.

```
cd android
gradle assembleDebug      # or open android/ in Android Studio
```

There is no Gradle wrapper checked in yet; use a local Gradle 9.x or
Android Studio, which will offer to create one. The native build reuses the
repository root `CMakeLists.txt` with `JE8086_BUILD_TESTS=OFF`; when the MPC
wrapper is absent, `engine.h` comes from the minimal shim in
`android/app/src/main/cpp/shim/`.

## Known limitations (first port)

- No custom GUI yet: hosts show their generic parameter UI. The MPC
  touchscreen skin is not ported.
- No sample-accurate MIDI timing: events are applied at the start of each
  audio block (JR timestamps are ignored).
- No host tempo/transport sync yet (arpeggiator and synced effects run at
  the patch tempo; `eng_song_pos` is not fed).
- SysEx from the host is not forwarded to the engine.
- Parameter enum labels are not exposed yet (values are plain numbers).
- Not yet tested on a real device with a ROM: this port was verified by
  compilation/syntax and CI-style checks only. Audio, ROM loading and host
  compatibility still need on-device testing.

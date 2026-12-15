# Stompbox Rack

A free-form guitar pedalboard, as a VST3 plugin and a standalone app. Put pedals anywhere, patch them
with cables, split and merge paths, and load Neural Amp Modeler captures and impulse responses.

## Pedals

| Block | What it does |
|---|---|
| Gate | Noise gate with hysteresis |
| Compressor | FET-style feedback compressor; ratios 4, 8, 12, 20 and "All" |
| Feedback | Blooms a harmonic of the note you hold |
| Skyline | 10-band graphic EQ, 31 Hz to 16 kHz, 15 dB either way, with Level. Double click a slider to flatten it |
| Amp | Neural Amp Modeler capture with gain, three-band EQ and volume |
| Cab | Speaker impulse response with low and high cut |

### Drives, in three stages

Stack them left to right: low gain, then overdrive, then a boost for solos.

| Stage | Pedal | In the style of | Controls |
|---|---|---|---|
| 1 | Clearwater | Timmy | Gain, Bass (before clipping), Treble, Level, clip mode |
| 1 | Bluebird | Bluesbreaker | Gain, Tone, Level |
| 1 | Gilded | Klon | Gain, Treble, Level; keeps a clean signal blended in |
| 2 | Greenline | Tube Screamer | Drive, Tone, Level |
| 2 | Open Road | Nobels ODR-1 | Drive, Spectrum, Level, Bass cut |
| 2 | Daybreak | Morning Glory | Drive, Tone, Level, Hot |
| 3 | Clean Boost | | Boost to 24 dB, Tone, Low cut |
| 3 | Treble Boost | | Boost to 30 dB, Range |
| 3 | Solo Boost | | Boost, Mids, Focus, Tone |

These are original, simplified models of well-known circuit families, not copies of particular
products, and the product names belong to their owners. The drives are 4x oversampled.

### Delays

| Pedal | Sound | Controls |
|---|---|---|
| Tape Echo | Warm, saturating, with flutter; pitch and reverse | Time, Feedback, Mix, Drive, Tone, Flutter, Width, Pitch, Low and High cut |
| Twin Lines | Clean stereo; right side same, dotted, triplet, half or ping-pong | Time, Feedback, Mix, Low and High cut, Cross, Mod, Duck |
| Ember | Dark bucket-brigade style; runs away near the top of Feedback | Time, Feedback, Mix, Tone, Grit, Wobble, Speed |
| Stardust | Repeats that climb an octave (or two, a fifth, or down) each time | Time, Feedback, Mix, Sparkle, Interval, Low and High cut, Mod |

On the three newer delays the dry signal stays at full until the last quarter of Mix.

### Reverbs

| Pedal | Sound | Controls |
|---|---|---|
| Reverb | Room, hall, plate or an impulse response | Space, Pre-delay, Decay, Tone, Low cut, Mix, Freeze |
| Cloudbank | Wide, drifting wash to about 25 s, with octave-up shimmer | Mix, Decay, Shimmer, Pre-delay, Tone, Low cut, Drift, Freeze |

### Modulation

| Pedal | Sound | Controls |
|---|---|---|
| Tidepool | Chorus: one voice, three voices or stereo | Rate, Depth, Level, Voices |
| Jetstream | Flanger; turn Feedback left of centre for the hollow version | Rate, Depth, Manual, Feedback, Mix |
| Whirlpool | Two-notch phaser | Rate, Depth, Resonance, Manual, Mix |
| Lantern | Lopsided, throbbing vibe; Blend fully up for vibrato | Rate, Depth, Blend |
| Shiver | Tremolo, smooth to choppy, optionally panning | Rate, Depth, Shape, Spread |
| Double Take | Widens one guitar into two (needs a stereo output) | Spread, Drift, Mix |

These are original designs with their own tuning.

### Tempo sync

Every delay, and every modulation except Double Take, has **Sync**. Pick a note value and it follows
the DAW's tempo. In the standalone app, or a host with no tempo, set it with the pedal's **Tempo**
knob. A delay note longer than two seconds is halved until it fits. A modulation makes one sweep per
note, from 4 bars down to 1/16.

## Using the board

- Drag a pedal by its body. Drag from one jack to another pedal to patch it.
- Hover a cable and click the cross to remove it (or right-click it).
- Right-click empty board to add a pedal there. Drop an unplugged pedal on a cable to splice it in.
- Drag empty board to pan, scroll to zoom, **Fit** to see everything.
- Parallel paths are summed, and are time-aligned automatically.
- Click the display on an amp, cab or reverb to load a file or browse TONE3000.

## Standalone audio: ASIO

Open **Options > Audio/MIDI Settings** and set **Audio device type** to **ASIO**, then pick your
interface's own driver (not ASIO4ALL or Realtek, unless you have nothing else). Choose the input pair your
guitar is on; the Input pedal's source then picks the side. Buffer size is set there or in the driver's
control panel: 64 or 128 samples is a good start. Unmute the input if it says it is muted.

## Tuner

**Tuner** on the toolbar, or a footswitch assigned to it under **MIDI**. It listens to the guitar before
any pedal, on the input the Input pedal is set to, and mutes the rig while it is open (there is a switch
to leave the sound on). The reference pitch can be set from 420 to 460 Hz. Closing the window always
closes the tuner.

## MIDI control

In the standalone, first tick your controller under **Options > Audio/MIDI Settings**. In a DAW, route a
MIDI track to the plugin.

**Pedals.** Right click any knob, switch, selector or footswitch and choose **MIDI learn**, then move
the control on your controller. An amber dot marks what is assigned. These assignments are saved with
the preset, so save the preset afterwards. One controller switch can work several pedals.

- Knobs and selectors take a CC. Set what the controller's two ends mean from the same menu, which
  also lets an expression pedal work backwards or over part of the travel.
- Switches take a CC, note or program change. They flip on each press; choose **Follow the
  controller** if your footswitch latches.

**Whole rig.** The **MIDI** button assigns tap tempo, previous preset, next preset, mute and tuner. These are
kept for all presets.

**Presets.** **<** and **>** step through the presets in `Documents/Stompbox Rack/Presets`, in name
order, and program change 1 loads the first, 2 the second and so on. Start names with numbers to set
the order. Delay and reverb tails are cut when the preset changes.

**Tap.** Tap the toolbar button, or a footswitch assigned to it, twice or more. Delays start following
the tapped tempo; modulations follow it if their Sync is on. A DAW's own tempo takes priority.

## TONE3000

Browsing uses [TONE3000](https://www.tone3000.com)'s select flow: TONE3000 opens inside the plugin
window, you pick a tone there, and its files come back to the board. Powered by TONE3000. **Open in
my browser** does the same in your normal web browser, which also happens if the Microsoft Edge
WebView2 runtime is missing. The in-plugin browser keeps its cookies in
`%APPDATA%/Stompbox Rack/Browser`, so it stays signed in.

1. Create an account on tone3000.com, then a **publishable** key (`t3k_pub_...`) under Settings, API Keys.
2. Click an amp, cab or reverb display, choose **Browse TONE3000**, and paste the key once.

Downloads go to `Documents/Stompbox Rack/Library`, each with a note naming its creator and licence.

Before sharing this plugin with others, read the TONE3000 API terms and design requirements
(https://www.tone3000.com/api/terms). Commercial use needs an agreement with them.

## Build

```
build.cmd        plugin, standalone app and checks
dsp-test.cmd     pedal tests only (no JUCE needed), writes demos/*.wav
```

Needs Visual Studio 2022, a JUCE 7 checkout (`../sonobus/deps/juce` by default, or `-DJUCE_DIR=...`) and:

```
git clone --depth 1 --branch v0.6.2 https://github.com/sdatkinson/NeuralAmpModelerCore third_party/NeuralAmpModelerCore
git clone https://gitlab.com/libeigen/eigen third_party/eigen
git -C third_party/eigen checkout bc3b39870ecb690a623a3f49149a358b95c5781d
```

And the Microsoft.Web.WebView2 package (1.0.4370.26) from nuget.org, unzipped into `third_party/webview2`.

ASIO needs Steinberg's ASIO SDK (`../sonobus/ASIO-SDK_2.3.4_2025-10-15/ASIOSDK` by default, or
`-DASIO_SDK_DIR=...`); without it the build leaves ASIO out. The SDK is GPL v3 or Steinberg's own licence.

JUCE is GPL or commercially licensed, NeuralAmpModelerCore is MIT, Eigen is MPL-2.0 and the WebView2
SDK has its own licence in `third_party/webview2`.

## Sharing

```
build.cmd
python installer/package.py
```

This fills `dist/` with a program zip, a source zip and, if Inno Setup 6 is installed, a setup program.
The build is shared under the GPL (version 3), so give the source zip to anyone you give the program to.
Tester notes are in `installer/README.txt`.

## Limits

- Knobs are not DAW automation parameters; drive them with MIDI CC instead.
- No MIDI clock sync.
- In impulse mode the reverb uses Pre-delay, Mix and Freeze only.
- Only mono NAM models.
- Levels and knob ranges have not been tuned by ear.
- The fuzz pedal was removed. Presets that had it still load, with its cables joined up.

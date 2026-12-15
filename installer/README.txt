STOMPBOX RACK (test version)

A free-form guitar pedalboard for Windows, as a standalone app and a VST3 plugin. Put pedals anywhere,
patch them with cables, and load Neural Amp Modeler captures and speaker impulse responses.

This is an early build shared for feedback. It comes with no warranty.
Turn your monitors or headphones down the first time: drives, the Feedback pedal and runaway delays
can get loud.


INSTALLING

Needs 64-bit Windows 10 or 11.

The installer is not code signed, so Windows may say "Windows protected your PC". If you trust the
person who gave it to you, choose "More info", then "Run anyway".

Without the installer: run "Stompbox Rack.exe" from anywhere, and copy the "Stompbox Rack.vst3" folder
into C:\Program Files\Common Files\VST3 if you want it in your DAW.


FIRST RUN (standalone app)

1. Options > Audio/MIDI Settings. Set "Audio device type" to ASIO and pick your interface's driver.
   Without an ASIO driver, Windows Audio works, with more delay.
2. Choose the input your guitar is on, and untick "Mute audio input".
3. On the Input pedal, pick Input 1, Input 2 or Stereo.
4. A buffer of 128 samples is a good start.


AMPS AND CABS

No amp captures or impulse responses are included. Click the display on the Amp or Cab pedal to open a
file of your own, or to browse TONE3000.

Browsing TONE3000 needs your own free account at https://www.tone3000.com and a "publishable" API key
(it starts with t3k_pub_), created under Settings, API Keys. Paste it once. Never paste a secret key.
Downloaded tones keep their creator's licence; do not pass the files on.

Powered by TONE3000 - https://www.tone3000.com


USING IT

- Drag a pedal by its body. Drag from one jack to another pedal to patch it.
- Right click empty board, or use "+ Add pedal".
- Right click a knob or footswitch for MIDI learn. The MIDI button has footswitches for tap tempo,
  presets, mute and the tuner.
- Presets are saved in Documents\Stompbox Rack\Presets.


FEEDBACK

Tell the person who gave you this: what you played through, what sounded good or wrong, what confused
you, and anything that crashed.


LICENCE

Stompbox Rack is free software under the GNU General Public License, version 3 (LICENSE.txt). You may
use, study, change and share it under those terms. The complete source code is in
StompboxRack-source.zip, which is supplied alongside this program; ask for it if you did not get it.
It includes other people's work, listed in THIRD-PARTY.txt.

ASIO is a trademark and software of Steinberg Media Technologies GmbH.
VST is a registered trademark of Steinberg Media Technologies GmbH.
Product and company names belong to their owners. Stompbox Rack is not affiliated with or endorsed by
any of them.

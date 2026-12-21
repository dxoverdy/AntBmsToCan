# Panel simulator

Builds the front panel on a Mac (or Linux) from the **real, unmodified `src/Ui.cpp`**, plays a
scripted tour of key presses through it, and renders what the 128x64 OLED would show as
`docs/panel/*.png` stills and `docs/panel/tour.gif`.

## Rebuild the images

```sh
tools/panel-sim/build.sh
```

Needs a C++17 compiler (`c++`) and Python 3 with Pillow (`pip install pillow`; or point
`PYTHON=` at a venv that has it).  Frames and the simulator binary go in `tools/panel-sim/build/`
(git-ignored).  Run it again after changing `Ui.cpp` and the pictures follow.

## How it works

- `shim/` - minimal host versions of `Arduino.h`, `WiFi.h`, `IPAddress.h`, `Preferences.h`,
  `esp_timer.h` and `Adafruit_SH110X.h`.  The display shim draws into a 1-bit framebuffer exactly
  as Adafruit_GFX does with its classic 5x7 font (`sim/glcdfont.h`, copied from the library).
  `millis()` is a simulated clock.
- `sim/Stubs.cpp` - stand-ins for the inverter, RS485 bus, dispatch, clock sync, Ethernet bridge
  and Modbus TCP, answering like a healthy SMILE-B3 install (made-up serial number).  Register
  writes are kept so read-backs succeed.  `src/Settings.cpp` and `src/AlphaText.cpp` are the real
  files.
- `sim/main.cpp` - the tour: key presses, simulated time, and a snapshot (with a caption and how
  long to show it) after each step.  Edit it to change what the GIF shows; a third argument to
  `snap()` names a PNG still.
- `render.py` - scales each frame 3x into an OLED-style bezel; the GIF adds the caption.

Nothing here talks to hardware or the network.

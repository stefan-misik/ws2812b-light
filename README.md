# WS2812b Christmas Lights

A Christmas lights controller for WS2812B addressable LEDs, with custom hardware,
firmware, animations, and music. The project includes separate implementations for
the ATtiny85 and STM32G070, along with desktop tools for previewing animations and
songs.

## Features

- Multiple animation styles
- Control using board buttons or an IR remote, with supported remote mappings defined
  in the firmware.
- Buzzer playback of Christmas songs
- Persistent settings using an external I²C EEPROM on the STM32 board.
- KiCad hardware designs, FreeCAD enclosure files, and desktop preview tools.

## Hardware

<p align="center">
  <img src="hw/ws2812b_bb.png" width="60%" alt="Christmas lights controller hardware">
  <img src="hw/ws2812b_bb_arm.png" width="60%" alt="Christmas lights controller hardware, alternate design">
</p>

The KiCad projects are in [hw/att85](hw/att85/) and [hw/stm32g0](hw/stm32g0/).
Enclosure and other mechanical models are in [mech](mech/). The STM32 board's debug
connector pinout is documented in the [STM32 firmware README](fw/stm32g0/README.md).

## Results

<p float="left">
  <img src="media/rainbow.gif" width="40%" alt="Rainbow animation">
  <img src="media/retro.gif" width="40%" alt="Retro animation">
  <img src="media/sparks.gif" width="40%" alt="Sparks animation">
  <img src="media/twinkle.gif" width="40%" alt="Twinkle animation">
</p>

## Project layout

| Directory | Contents |
| --- | --- |
| [fw/att85](fw/att85/) | ATtiny85 firmware |
| [fw/stm32g0](fw/stm32g0/) | STM32G070 firmware and drivers |
| [fw/shared](fw/shared/) | Shared LED, music, and song definitions |
| [fw/tests](fw/tests/) | Host-side Catch2 test project |
| [tool](tool/) | Animation preview and song tools |
| [hw](hw/) | KiCad board and schematic projects |
| [mech](mech/) | Mechanical designs |

## Building the firmware

Each target has its own Makefile; there is no top-level build. The examples below
start from the repository root. They require GNU Make, a Unix-like shell, and Python
available as `python` for song generation.

### STM32G070

Install the ARM GNU toolchain (`arm-none-eabi-*`). The STM32CubeG0 vendor files are
not checked into the repository. Download the version used by the project once,
using Git and a network connection:

```sh
cd fw/stm32g0/vendor
sh download.sh
```

From the repository root, build a debug or release image:

```sh
cd fw/stm32g0
make -j8 -O DBG=no   # release
# or make -j8 -O DBG=yes   # debug
```

The ELF and HEX files are written to `_build/release/` or `_build/debug/`. The
debug build uses a different flash offset; see the linker configuration before
programming a device.

### ATtiny85

Install the AVR GNU toolchain (`avr-*`), then build from the repository root:

```sh
cd fw/att85
make -j8 -O
```

The ELF, HEX, and disassembly files are written to `_build/`. Programming the
device additionally requires a suitable programmer and AVRDUDE; check the
programmer and fuse settings in the Makefile before using its programming targets.

### Songs

Both firmware builds generate song includes from the `.tune` sources in
[fw/shared/songs](fw/shared/songs/). Edit the `.tune` files or
[compose.py](fw/shared/songs/compose.py), rather than the generated `.inc` files.
The firmware `clean` targets also remove these shared generated includes.

## Desktop tools

### Animation preview

The animation preview runs the STM32 animation code on the desktop. It requires a
native C++20 compiler, Python 3.10 or newer with development headers and libraries,
[pybind11](https://pybind11.readthedocs.io/), and Tkinter. Build the Python extension
and start the GUI from the repository root:

```sh
cd tool
make -j8 -O DBG=yes PYTHON=python
python animation_test.py
```

Use the same Python interpreter for the build and the preview; set `PYTHON` to its
path if it is not the default. The `-a` option selects an initial animation slot.

### Song preview

The song tool prints the sequence for a `.tune` file and can render a WAV file.
It uses the Python standard library and does not require the animation extension:

```sh
cd tool
python song_player.py jingle_bells -o jingle_bells.wav
```

Pass a song name from [fw/shared/songs](fw/shared/songs/) or a `.tune` path; use
`--help` for tempo and volume options.

## Host tests

Install a native C++20 compiler and Catch2 v3 headers and libraries, then build and
run the test executable from the repository root:

```sh
cd fw/tests
make -j8 -O
./_build/tests.exe
```

## License

This project is distributed under the [MIT License](LICENSE).

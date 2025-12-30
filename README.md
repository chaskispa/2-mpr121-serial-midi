MPR121 Dual Sensor → USB MIDI (mocoLUFA / HIDUINO)
==================================================

Arduino sketch that turns **two MPR121 capacitive sensors** into a **USB MIDI class-compliant controller** using **mocoLUFA / HIDUINO**.

Each electrode sends **MIDI Note On / Note Off**.\
Includes software debounce, automatic sensor reconnection, and sensitivity tuning for **6 mm polycarbonate overlays**.

Only the `.ino` file is provided. No libraries are bundled.

* * * * *

Requirements
------------

### Hardware

-   Arduino with **ATmega32u4**

    -   Arduino Uno **with HIDUINO**

    -   Arduino Leonardo / Micro

-   2 × **MPR121**

-   Shared I²C bus

-   Capacitive electrodes

-   Non-conductive overlay (tested with 6 mm polycarbonate)

### Firmware

-   **mocoLUFA** or **HIDUINO**\
    (Arduino must enumerate as **USB MIDI class-compliant**)

> Standard USB-Serial firmware will NOT work as MIDI without external bridge software.

* * * * *

Required Libraries (not included)
---------------------------------

Install via **Arduino Library Manager**:

### Adafruit MPR121

-   Name: `Adafruit MPR121`

-   Author: Adafruit

-   Repo:\
    <https://github.com/adafruit/Adafruit_MPR121>

### MIDI Library

-   Name: `MIDI Library`

-   Author: FortySevenEffects

-   Repo:\
    <https://github.com/FortySevenEffects/arduino_midi_library>

* * * * *

Build Modes
-----------

At the top of the sketch:

`#define USE_MIDI 1`

| Value | Mode |
| --- | --- |
| `0` | Serial debug (115200) |
| `1` | USB MIDI (no Serial output) |

* * * * *

MIDI Configuration
------------------

`const uint8_t MIDI_CH   = 1;    // 1--16
const uint8_t MIDI_VEL  = 100;
const uint8_t NOTE_BASE = 36;   // C2`

### Note Mapping

| Sensor | Electrodes | Notes |
| --- | --- | --- |
| Sensor 1 | 0--11 | NOTE_BASE → NOTE_BASE+11 |
| Sensor 2 | 0--11 | NOTE_BASE+12 → NOTE_BASE+23 |

* * * * *

Behavior
--------

-   Hardware touch detection via MPR121

-   40 ms software debounce

-   Single NoteOn per touch, NoteOff on release

-   No repeated notes while held

-   Automatic reconnection if a sensor is unplugged

* * * * *

Sensitivity Tuning
------------------

Configured for thick overlays:

-   Low touch/release thresholds

-   Increased global CDC

-   Aggressive CDT values

-   Optional brief autoconfiguration, then locked off

Adjust in code if noise appears.

* * * * *

Debug Mode
----------

Compile with:

`#define USE_MIDI 0`

Provides:

-   Touch / release logs

-   Capacitance delta values

-   MPR121 register dump

Used for calibration and installation testing only.

* * * * *

Compatibility
-------------

Recognized as **USB MIDI device** by:

-   macOS

-   Windows

-   Linux

Works with:

-   Ableton Live

-   Max / Max for Live

-   TouchDesigner

-   Resolume

-   MIDI-OX

* * * * *

Status
------

-   Stable

-   Installation-ready

-   No external software bridge required

-   Designed for long-running deployments

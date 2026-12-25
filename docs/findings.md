# Findings and limits

What this phone's hardware can do, measured on one UMIDIGI A9 Pro (MediaTek MT6771). Another phone of the same model may differ a little. Guesses are marked as guesses. Which chip does what is in the [hardware notes](hardware.md).

## At a glance

| Part | Android | Linux here | What sets the limit |
|---|---|---|---|
| Graphics | 640 MHz | 698 MHz | The chip's clock source stops at about 703 MHz |
| Processor | 1807 MHz | 1807 MHz | Android's own table; more was not tried |
| Memory | not measured | 3200 MT/s | Already at its top level |
| Screen | 55.55 Hz | 55.55 Hz | The timing the bootloader sets |
| USB | 2.0 | 2.0 | How the port is built |
| Start | not measured | about 30 s | 50 s on the first evening |

## Graphics speed

MediaTek's tables for this chip family go up to 800 MHz. Android stops at 640 MHz on this phone.

**What works.** 698 MHz with the voltage from Android's table (768.75 mV) and the graphics memory supply at 925 mV. In a fixed drawing job the time fell from 129.3 to 118.5 ms, about 8 %. Two heavy jobs at once for 45 seconds, 30 rounds, gave exactly the same pictures as at 640 MHz, and the phone reached 46 °C.

**What does not.** Everything from 710 MHz up. The clock source, MFGPLL, was tested directly while the graphics chip ran from another clock:

| Asked for | Result |
|---|---|
| 698, 700, 702 MHz | accepted |
| 710, 720, 730, 743 MHz | refused, the register keeps its old value |
| 750, 760, 800 MHz with another divider | refused |
| 400, 450 MHz with a divider of 8 | accepted, although the source runs faster there than for 800 |

The last row matters: the source can run that fast. What is refused is the speed that would reach the graphics chip.

Android changes this clock through a second unit, the frequency hopping controller. That unit takes 743 and 800 MHz and reports them as reached, but the setting really in use (register `0x248`) follows only to about 703 MHz and stays there. The drawing job confirms it: 118.5 ms at "743 MHz", the same as at 698.

**Voltage is not the cause.** The supply was at the 793.75 mV of the 743 MHz step during these tests. More voltage would not move the limit.

**Likely explanation, not proven:** a limit set in the chip at the factory, when chips are sorted into speed grades. The place where it is stored was not found.

**Why it matters.** When a speed is refused, Linux leaves the graphics chip on a 26 MHz crystal and still reports the speed it asked for. Drawing then takes about 20 times as long, and the desktop can lose its picture. Check speeds with the chip's own frequency meter, not with what Linux reports.

## Heat

- Under full load without control the chip reached 103 °C. The kernel's own heat control limited nothing; `speed-guard` holds about 70 °C.
- The screen's backlight at full brightness is the largest single heater: about 0.7 of 1.5 W while the phone does nothing.

## Battery

Draw from the battery with the screen dark:

| State | Draw |
|---|---|
| At first | about 660 mA |
| Wi-Fi power saving on, one busy program fixed | about 365 to 400 mA |
| Idle cores powered down, panel asleep | about 270 mA |
| Deep sleep, Wi-Fi and Bluetooth off | about 150 mA |

Wi-Fi accounts for about 70 mA and Bluetooth for about 20. The Cosmo Communicator, a device with the same chip, is reported at 85 mA in deep sleep, so there may be more to gain.

Switching processor cores off saves nothing measurable, and they do not come back until a restart.

## Memory

The phone has 3.5 GB usable, shared with the graphics chip. A second screen used to fill it, for three reasons:

- **Leftovers of the shell's engine.** Flutter shares its textures with the compositor, so they survive when the engine stops with the screen. The compositor now keeps a list of what the engine made and deletes it.
- **One layer over the whole desk.** Fading the lock screen in on two screens took a layer as large as both together, at the density of the sharper one. Each screen now fades by itself.
- **The graphics driver's reuse of buffers.** See [graphics](../graphics/README.md).

In the worst case, asleep and locked with a second screen, graphics memory stayed at 2140 MB. Now it peaks at 967 MB.

## Storage

A Micron chip with 64 GB, UFS 2.1. Under the name are the same NAND cells as in eMMC, but UFS reads and writes at the same time and takes many orders at once.

The chip reports its own wear in steps of 10 %. On this phone, on 25 December 2026: 30 to 40 % of its life used by one estimate, 20 to 30 % by the other, and a normal state. The first two days with Linux, with a whole system copied and many tests, wrote 41 GB. That is a small part of what such a chip takes, but worth watching if you build things on the phone.

    sudo cat /sys/bus/platform/devices/11270000.ufs/health_descriptor/life_time_estimation_*

When NAND wears out it usually turns read-only, which is what the [rescue card](rescue.md) is for.

## Screen

The panel runs at 55.55 Hz, which is the bootloader's setting and not a fault in Linux. 60 Hz would need a data link about 8 % faster. That has not been tried.

## How to measure

- **Real clock speeds:** the chip has a frequency meter that counts any internal clock against the 26 MHz crystal. The graphics clock is number 9.
- **Graphics:** draw a fixed picture several times, note the time, and compare a checksum of the result with one from a safe speed. Wrong checksums show errors long before they are visible.
- **Battery:** use `charge_counter` over several minutes with the cable's supply paused. The USB current reading only has steps of 50 mA.

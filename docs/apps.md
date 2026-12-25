# The phone's own apps

They are small Python programs in [`system/usr/local/bin`](../system/usr/local/bin), with the heavy parts in C in [`apps/`](../apps). The names, stations, satellites and messages in the pictures are examples.

None of them sends anything over the internet, and the ones that listen stop as soon as their window is not shown.

<table>
<tr><td width="240"><img src="../screenshots/unseen.webp" alt="Unseen"></td><td>

### Unseen

Everything around the phone that has no picture, as a landscape. Magnetism, the Wi-Fi's strength, light, and every Bluetooth device nearby are hills; moving the phone makes waves.

Nothing is stored. A hill says that something is there, not where it is: Bluetooth has no direction, so each device gets a fixed place of its own.

</td></tr>
<tr><td><img src="../screenshots/hotter.webp" alt="Hot and Cold"></td><td>

### Hot and Cold

Finds a lost Bluetooth device by how loud it is. Pick it from the list and walk about: the triangle fills and changes from blue to red. The line below shows the last seconds.

The device has to be switched on and not in use by another phone. AirPods change their address all the time and are recognised by their kind instead.

</td></tr>
<tr><td><img src="../screenshots/sky.webp" alt="Sky"></td><td>

### Sky

The satellites above you, by system, with how well each is heard and whether it is used. "Turn with me" turns the map with the phone, once the compass has been set up in Phone Test.

It needs the [GPS step](gps.md). If your compass should point to true north, start it with `SKY_NORTH` set to the local declination in degrees.

</td></tr>
<tr><td><img src="../screenshots/radio.webp" alt="Radio"></td><td>

### Radio

FM through the phone's own receiver. Turn the wheel, or let it scan: that takes a few seconds, and it collects the stations' names. The star keeps a station, and "Band" shows the whole band at once.

The cable of wired headphones is the antenna. The sound can still go to the speaker or to Bluetooth headphones.

</td></tr>
<tr><td><img src="../screenshots/usb-shapes.webp" alt="USB Shapes"></td><td>

### USB Shapes

Decides what a computer sees at the other end of the cable:

- **Keyboard and trackpad.** Works before a computer has started, for example in its firmware settings.
- **USB stick.** Offers an image from the folder `Disks`, to install a system on another computer, or an empty one to carry files.
- **MIDI pads.** Sixteen of them, for music programs.

</td></tr>
</table>

### Also there

| App | What it does |
|:--|:--|
| **Heat Painter** | Move the phone over a surface, and it paints how warm it is. The small camera follows the movement while the thermometer measures one spot after the other |
| **Ridges** | Shows live what the fingerprint sensor sees, with a microscope mode for things that conduct, such as coins |
| **Camera** | Front camera and a small one on the back, with a timer and brightness by a tap |
| **Thermometer** | The sensor beside the cameras. It reads a hand a few degrees too low |
| **History** | Past notifications. Under the gear: how long they are kept, and which apps may only whisper |
| **Phone Test** | Goes through every part of the phone and asks whether it works. Also sets up the compass |
| **AOD Art, Lock screen clock** | The always-on display's pictures, and the clock |

### Making another

`endfield.py` in [`system/usr/local/lib/a9`](../system/usr/local/lib/a9) holds the look: colours, plates with cut corners, buttons and rows. `hot-cold` is the shortest complete example. Icons come from [`apps/icons/make.py`](../apps/icons/make.py), which puts any single-colour symbol onto the dark plate.

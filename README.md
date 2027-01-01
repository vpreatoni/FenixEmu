# FenixEmu

A Siemens Fenix3 ECU emulator: a USB-C dongle plus a desktop app.

It sends diagnostic frames to a genuine Actia XR25 diagnostic bag, as the ECU would. You can change any byte or bit while the frames are being sent and watch how the XR25 reacts, which makes it possible to work out what each byte means and which ones produce fault codes.

![FenixEmu dongle, top view](docs/dongle_top.png)

## Features

- **Live frame editor:** every byte can be edited in hex, decimal or binary, with an Auto mode that steps the value every 500 ms.
- **Capture replay:** plays back recorded XR25 frames, with a slider, looping, and a button to copy any frame to the editor.
- **Adjustable frames:** 10 to 90 bytes long (39 by default), sent at 1, 10, 15 or 30 Hz.
- **ISO 9141 mode:** a raw 10400 baud terminal for the K line, with L and K line level indicators.
- **12 V output:** boosted from USB by the dongle.

## Repository layout

| Path | Contents |
|---|---|
| [`PCB/`](PCB) | KiCad 9 project, with its symbols, footprints and 3D models |
| [`PCB/fab/`](PCB/fab) | BOM and component placement (CPL) files for JLCPCB |
| [`PCB/datasheets/`](PCB/datasheets) | Datasheets of the main ICs |
| [`QtApp/FenixEmu/`](QtApp/FenixEmu) | Qt 6 desktop app (C++, CMake) |

## Hardware

The dongle plugs straight into a USB-C port. An FTDI chip is required because the XR25 link runs at 62500 baud, a non-standard rate that the FT232R generates exactly (3 MHz / 48).

| Part | Function |
|---|---|
| FT232RL | USB to serial |
| TPS61088 | 5 V to 12 V boost converter |
| MMBT3904 + 1N4148WS | XR25 output, open collector |
| L9637D | ISO 9141 / KWP2000 transceiver (K and L lines) |

The board has 2 layers and is 17 mm wide. It **must be made 0.8 mm thick**, so that the USB-C plug fits over its edge.

### Terminal block (J2)

| Pin | Label | Function |
|---|---|---|
| 1 | GND | Ground |
| 2 | XR25 | XR25 data output |
| 3 | L | L line input |
| 4 | K | K line, bidirectional |
| 5 | +12V | 12 V output, always on |

The names are printed on the bottom of the board:

![FenixEmu dongle, bottom view](docs/dongle_bottom.png)

The XR25 and K outputs are both driven by the same TX signal, so connect only the one you are using.

### LEDs

| LED | Meaning |
|---|---|
| TX (green) | Sending data |
| RX (yellow) | Receiving data |
| +12V OK (red) | 12 V output is on |

## Building the app

You need Qt 6.5 or later, CMake 3.19 or later, and a C++ compiler. The easiest way is to open `QtApp/FenixEmu/CMakeLists.txt` in Qt Creator and build it. From a terminal:

```sh
cd QtApp/FenixEmu
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

If CMake cannot find Qt, add `-DCMAKE_PREFIX_PATH=<path to your Qt kit>` to the first `cmake` command.

### Windows

The app uses FTDI's D2XX driver. Nothing extra is needed to build it, since `ftd2xx.dll` is loaded when the app runs. Windows Update normally installs the driver when you plug in the dongle. If it doesn't, get it from [ftdichip.com](https://ftdichip.com/drivers/d2xx-drivers/).

### Linux

The app uses libftdi 1.5 or later. On Debian or Ubuntu:

```sh
sudo apt install build-essential cmake pkg-config libftdi1-dev libusb-1.0-0-dev
```

To use the dongle without root, run this from the repository root to install the udev rule, then unplug the dongle and plug it back in:

```sh
sudo cp QtApp/FenixEmu/linux/60-fenixemu-ftdi.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
```

## Using the app

![FenixEmu app, XR25 mode tab](docs/app_xr25.png)

1. Connect GND and XR25 on the dongle to the diagnostic bag, and plug the dongle into the PC.
2. Select the adapter under **Port** and click **Connect**. If it isn't listed, click **Refresh**.
3. In the **XR25 mode** tab, set the frame length and the send rate.
4. Click **Start**. Any change you make to a byte is sent straight away.

### Editing bytes

Bytes 0 and 1 are the frame header, so they are fixed. For each of the others, choose how to edit it:

- **Hex / Dec:** type a value or step it. With **Auto** on, one step up or down keeps it moving in that direction.
- **Bin:** toggle single bits, or set or clear all eight. **Auto** counts in Gray code, so only one bit changes at a time.

The frame and its settings are saved when you close the app.

### Replaying a capture

Click **Open file...** and choose a raw binary capture (`.x25` or `.bin`). The app detects the frame length and whether `FF` bytes are doubled in the file. Use the slider to move through the frames, and **Copy to editor** to start editing from the current one.

### ISO 9141 mode

This tab sends and receives raw bytes, as hex or text, at 10400 baud. It does not implement the KWP2000 protocol: there is no initialisation sequence, checksum or automatic reply.

## XR25 frame format

| Item | Value |
|---|---|
| Serial format | 62500 baud, 8N1 |
| Line level | Open collector, idles low |
| Header | `FF 00` |
| `FF` in the data | Sent twice (`FF FF`), so it can't be mistaken for a header |
| Checksum | None |

For example, the frame `FF 00 12 FF 34` is sent as `FF 00 12 FF FF 34`. The app doubles the `FF` bytes for you, and the frame length it shows does not count the extra ones.

## Disclaimer

This is an independent project for education and for maintaining old vehicles. It is not affiliated with or endorsed by Renault, ACTIA or Siemens. All trademarks belong to their owners.

Use it at your own risk. The author is not responsible for any damage to your diagnostic bag, PC, vehicle or anything else that results from using this hardware or software.

## License

Released under the [MIT License](LICENSE).

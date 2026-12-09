# Custom firmware for the Seeed Studio IoT Button for AWS

Arduino firmware that replaces the stock AWS firmware and reports button presses to Home Assistant over MQTT.
Unofficial: not connected to Seeed Studio or AWS. It can leave your button unusable; use it at your own risk.

**Hardware:** Realtek RTL8720DN, Winbond 25Q32 (4 MB) flash, board marked `AWS 8720 v1.3`.

| Component side | Back, with the programming pads |
|---|---|
| <img src="docs/board-front.jpg" alt="Component side of the board" width="300"> | <img src="docs/board-back.jpg" alt="Back of the board" width="300"> |

## Features

- Setup network with a captive page on first boot; you choose a button password there
- Single, double and long press as Home Assistant device triggers (MQTT discovery), acknowledged by the broker
- Deep sleep, woken by the button or a report timer (1 to 1440 minutes; tested at 60)
- Battery percentage and voltage, signal strength and wake reason as Home Assistant sensors
- Settings page on your network, with download and upload of the settings as YAML
- **Optimize channel choice** (try the last Wi-Fi channel first) and an optional fixed IP address
- Firmware update from a file or from the latest GitHub release
- Factory reset by holding the button
- Optional debug log over MQTT

**Tried on hardware** (`v0.9.0-beta.2` and `beta.3`): serial flash keeping the settings, deep sleep and both wake sources,
acknowledged publish, debug log, update from a GitHub release and from a file, and automatic rollback. With the
channel option, joining Wi-Fi took 2 s instead of 6 s. Battery readings agree with a multimeter within
about 1 to 3 %, and a 4 hour timer interval woke the button on time, repeatedly.

**Not yet tested:** fixed address, `flash.sh restore`, the update page's progress spinner. Sleep current has not been
measured.

## Using the button

| Action | Result |
|---|---|
| Press | single |
| Two presses within 0.6 s | double |
| Hold 1 to 7 s | long |
| Hold 7 to 20 s (light turns blue) | settings page |
| Hold 20 to 30 s (light turns red) | factory reset |

| Light | Meaning |
|---|---|
| White | press registered, connecting |
| Green | the broker has acknowledged the press |
| Red | Wi-Fi or MQTT failed |
| Blinking blue | settings page is open |
| Purple | installing an update |

Timer reports stay dark. Green means the broker has the message, not that an automation ran.

On first boot, join the open `AWSButton-xxxx` network. Later the settings page asks for the button password
(any user name). It is plain HTTP, so use `http://`, and settings are stored unencrypted in flash.

A fixed address applies to reports only: the settings page always uses DHCP, so a mistyped address cannot lock
you out.

## Battery

The sense pin (PB2, enabled by PA25) sees half the cell voltage. The firmware reports `battery` (percent),
`battery_mv` and the raw `battery_pin_mv` on `awsbutton/<id>/state`.

What the stock firmware does, from disassembling it:

- It converts the ADC reading with the calibration in the chip's eFuse (offset at `0x1D0`, gain at `0x1D2`). The
  Arduino core does the same, so no extra calibration is needed.
- It looks for a per-unit calibration at flash `0x1F0000`; on the unit examined that area is blank.
- It scales the reading differently on older production batches: see below.
- It turns the pin voltage straight into percent, and the same steps are used here:

| Pin | Cell | Percent |
|---|---|---|
| up to 1750 mV | up to 3.50 V | 0 |
| to 1800 mV | to 3.60 V | 5 |
| to 1840 mV | to 3.68 V | 10 |
| above | above | +5 for every 10 mV at the pin |
| 2015 mV and up | 4.03 V and up | 100 |

The factor of two rests on those thresholds and a single multimeter check (2.93 V read as 3.03 V), so treat the
volts as approximate. The value is measured while Wi-Fi is on. With USB connected it reflects the charger: a board
without a cell reads about 4.1 V.

### Older production batches

**This firmware does not handle them.** Only a newer unit (date code `2007`) has been tested, and everything here
about older ones comes from reading the stock firmware.

**Which one do you have?** The stock firmware keeps an identity block at flash `0x200000`. The 32-bit word at
`0x200010` is the address of the device identifier (flash is mapped at `0x08000000`), and characters 7 to 10 of that
text are a date code, apparently year and month. `2003` or lower means an older batch. This prints only the code from
your stock backup:

```sh
python3 -c "d=open('stock-1.bin','rb').read(); a=int.from_bytes(d[0x200010:0x200014],'little')-0x08000000; print(d[a+6:a+10])"
```

Without a backup, look at `battery_pin_mv` with USB connected: about 2050 on a newer board, and probably about 1400
on an older one, which would then show as 0 % and under 3 V.

**What differs:** only the battery scaling, as far as the stock code shows. Where a newer board uses the pin voltage
as it is, an older one first converts it (`pin` in mV):

- normally: `v = 1650 * (pin - 5) / 1140`
- with a per-unit calibration at flash `0x1F0000`: `v = 1650 * (pin + 325 - b) / (k - b)`. The block is the words
  `0x00656867`, `0x67657673`, `k`, `b`, and is used only if `k` is from 1401 to 1549.

The percent steps above then apply to `v`, and the cell voltage is `2 * v`, so about 2.9 times the pin voltage.

Supporting these would mean applying that conversion in `button/battery.h`. This firmware leaves both flash areas
alone, so it could pick the right one by itself. If you have an older board, please open an issue with your date code,
`battery_pin_mv` and a multimeter reading of the cell.

## Debug log

Tick **Send debug log over MQTT** on the settings page. The button then publishes its own messages, retained, to
`awsbutton/<id>/log` after each report, after a failed update check or update, and when the settings page closes.
`<id>` is the end of the MAC address, as in the setup network's name. A report that fails keeps its log in flash and
sends it to `awsbutton/<id>/log_failed` next time; the settings page shows it too.

The log holds network names and addresses, never passwords. Bootloader and driver messages are not included, and a
crash or hang loses the log: those need the serial cable. Turn it off when not needed, it costs battery.

## Updating

Open the settings page (hold 7 s), then either

- **Check GitHub for update**, which shows the installed and latest versions and an **Install** button. The button
  needs internet access, and the repository and its release must be public.
- **Install from a file**: choose a `.bin` from a release or from `build/button/`.

Nothing updates by itself. An older version is refused unless you tick force. Releases are not signed: the download
is checked against GitHub's certificate and the release's SHA-256, so the protection is your GitHub account. A file
you upload is only checked to be firmware for this button.

The new image goes into the slot that is not running and is made bootable only after it has been read back and
verified, so an interrupted update leaves the old firmware.

**Automatic rollback:** a freshly installed firmware is on trial until it gets a report acknowledged or serves the
settings page. If it starts three times without that, the next start goes back to the previous firmware. A watchdog
restarts it if it hangs. Two limits: a network or broker outage right after an update can also cause a rollback,
and a firmware that dies before the check at the top of `setup()` still needs the serial cable.

To try it, build a deliberately hanging image with `TEST_HANG=1 ./build.sh`, upload `build/broken/` from the
settings page with force ticked, and wait a few minutes. On hardware it was back on the previous firmware after
about three minutes.

## Build

Needs `arduino-cli` and `python3`.

```sh
./build.sh            # builds the button sketch into build/button/
./build.sh pin_test   # hardware test: lights, button, battery pin, sleep
```

**Where updates come from** is fixed when the firmware is built; it is not a setting on the button. `build.sh` takes
the GitHub repository from the clone's `origin` remote, so a fork updates from its own releases (it needs GitHub
Actions enabled and a pushed tag to have any). Without a GitHub remote it falls back to this repository. To choose
another:

```sh
UPDATE_REPO=owner/name ./build.sh
```

The first run installs Realtek's AmebaD 3.1.9 board package into `.arduino/`. Always build with this script, not
the Arduino IDE: it patches the prebuilt low-power image so the button and the timer can wake the chip.

## Tests

`tests/run.sh` checks the version rules, the image check, the MQTT client and the slot switching (with power cuts) on a PC (needs gcc and python3).

## Releases

Pushing a tag builds the firmware on GitHub and publishes it with its SHA-256:

```sh
git tag v0.1.0 && git push origin v0.1.0
```

Tags must look like `v1.2.3`, `v1.2.3-beta` or `v1.2.3-rc.2`; a beta counts as older than its final release. The tag is the firmware version: it shows on the settings page, in the serial log
and on the Home Assistant device. Local builds use `git describe`.

To flash a released image by serial, save it as `build/button/km0_km4_image2.bin` and run `flash.sh install button`.

## Flash

Serial, **3.3 V logic**, 115200 baud. The pads are on the back of the board, next to the USB connector.

<img src="docs/programming-pads.jpg" alt="Programming pads: GND, TX, RX, EN from left to right" width="500">

With the back facing you and USB at the top, from left to right:

| Pad | Chip pin | Connect to the serial adapter |
|---|---|---|
| GND | | GND |
| TX | PA7 | RX |
| RX | PA8 | TX |
| EN | CHIP_EN | nothing; tap to GND to reset |

### Programming the chip

1. Wire the adapter as in the table above. Close any serial terminal before flashing.
2. Connect the **TX pad to GND** (a wire, or a resistor of about 380 ohm).
3. Restart the chip, either way:
   - **Power:** remove all power (USB-C and battery), then connect it again, or
   - **EN:** with the board powered, briefly short the **EN pad to GND**.
4. **Disconnect TX from GND.** Keep the adapter's TX and RX wires connected.
5. The chip is now in download mode: the console prints `#Flash Download Start`, then repeats byte `0x15`.
6. Run the flash command below.
7. When it has finished, restart the chip again (power or EN), with TX **not** tied to GND.

If you see a normal boot log (`Flash ID:...`), TX was not low when the chip started: repeat from step 2.
If flashing stops with an error, repeat from a full power-off. The download mode is in the chip's ROM, so a failed
write can be retried.

`python3 flash_watch.py button` can do step 6 and the logging for you: start it first, then do steps 2 to 4. It
waits for the banner, flashes, and logs the serial output to `build/flash.log`.

### Flash tool and commands

The flasher is `ltchiptool` with AmebaD support from the unmerged
[pull request #98](https://github.com/libretiny-eu/ltchiptool/pull/98) (commit `a992959`).

**Back up the stock firmware first** and keep the file private: it holds your button's AWS private key.

```sh
ltchiptool flash read realtek-ambd stock-1.bin -d /dev/ttyUSB0 -b 115200
```

Then build, enter download mode again, and flash:

```sh
./flash.sh install button
./flash.sh restore        # back to stock, rewrites both slots (untested)
```

Set `STOCK`, `LTCHIPTOOL` or `PORT` if yours are elsewhere. `install` keeps the stock bootloaders.

## Pins

| Chip pin | Arduino pin (BW16) | Use |
|---|---|---|
| PA14 | D10 | Button, active low, wake |
| PA26 / PA15 | D8 / D9 | RGB LED data / clock (APA102 style) |
| PA12 | D12 | RGB LED power |
| PA13 | D11 | Blue LED |
| PA25 | D7 | Battery measurement enable |
| PB2 | D5 | Battery voltage (ADC) |

## Notes for developers

- The stock bootloader starts slot 2 (`0x206000`) if its image signature is valid, otherwise slot 1 (`0x6000`).
- `sys_reset()` only arms a 50 ms watchdog and returns. Use `restart()` from `guard.h`.
- The hardware watchdog allows at most 8 s.
- `WiFiServer.available()`, `WiFiClient.available()` and `WiFiUDP.parsePacket()` block.
- `INPUT` enables a pull-down.
- Static RAM is tight; allocate large buffers only while needed.

## License

[MIT](LICENSE) for the code in this repository. Built images also contain Realtek's board package, including
prebuilt binaries, which keeps its own terms.

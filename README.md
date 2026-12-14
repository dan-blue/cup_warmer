# Cup warmer

Build with `./compile.sh`, flash with `./flash.sh`, then run `./monitor.sh`.
Join the open **Cup-Warmer** Wi-Fi network.
Open `http://192.168.4.1/` or the address printed in the serial boot log.
Anyone within Wi-Fi range can connect and tune the controller.

To use your existing 2.4 GHz Wi-Fi, run `bash scripts/run-idf.sh menuconfig`
and enter your router's SSID and password under **Cup warmer Wi-Fi**. Save,
rebuild, and flash. Open the **LAN dashboard** URL printed by `./monitor.sh`
from a device on the same network. The ESP uses DHCP and retries automatically
after a disconnect. The direct **Cup-Warmer** network also stays available.
Anyone who can reach the dashboard on the LAN can change the gains.

Router credentials are stored in your local `sdkconfig` and firmware image.
Keep them out of shared `sdkconfig.defaults` when using `save-defconfig`.

The dashboard graphs the 180 most recent pairs of cup and base temperatures.
Select **Download CSV** below the graph to save those samples in chronological
order. Each row contains an approximate UTC timestamp based on the browser's
clock and ESP uptime, the cup temperature (probe 1), and the base temperature
(probe 2), both in °C. Failed readings leave the temperature columns blank.
Missing readings appear as gaps. Use **Turn on** or **Turn off** below the
graph to control the Peltier independently of the selected mode. The ESP
starts with output off after each reboot. Temperature logging continues
while the output is off. Heating and cooling use the base probe for
feedback. The optional cup probe supplies a comparison reading and calibration
data. Removing it leaves base control active. The controller stops both modes
on a base probe failure or raw base temperature at or above the shutoff limit
(default 95 °C), and requires a valid base reading below the restart limit
(default 85 °C) to resume.

Select **Heating** or **Cooling**, enter the target estimated cup temperature
for that mode and select **Apply settings**. Heating drives the Peltier forward;
cooling reverses polarity after one idle control interval on a mode switch.
The two PI loops regulate the estimated cup and the raw base. The base target
is limited to 0–85 °C. The dashboard shows the signed drive direction as a
mode and a duty percentage. Power is an estimate based on duty magnitude.

Each mode has its own calibration: estimated cup °C = base °C × multiplier +
offset °C. With multiplier 1, enter the observed cup-minus-base difference
for a manual offset. Alternatively, attach the cup probe and run the selected
mode with a representative mug and fill level. **Calibrate heating/cooling**
uses valid, untripped pairs for that mode in the 180-sample graph window.
It needs 10 pairs. It fits a straight line across at least 2 °C of base
variation and uses the average difference when the line falls outside the
allowed calibration range or the base varies less. Review its RMS error and compare the estimate
against fresh cup readings before relying on it; thermal lag can change the
relationship during warm-up or cooldown. **Apply settings** activates the fit.
Settings reset at boot to heating, targets of 70 °C (heat) and 15 °C (cool),
multipliers of 1 and offsets of −20 °C for heating and +20 °C for cooling.
With those offsets, the 0–85 °C base target limits correspond to an estimated
cup target ceiling of 65 °C in heating and a floor of 20 °C in cooling.

Under **Heat gained by the water**, enter the mass of the water in grams.
The dashboard fits temperature against time over the latest 30–60 seconds
in the same mode. Net water power in watts is the mass × 4.184 J/(g·°C) ×
temperature change in °C/s. It prefers the measured cup temperature and labels
the base-derived estimate when the cup probe is absent. For comparison, enter
the measured average PSU output watts over the displayed interval. This ratio
tracks energy stored in or removed from the water; heat absorbed by the mug
and heat exchanged with the room also affect the result. At steady temperature
net water power approaches zero even while the Peltier consumes power.

## Original alarm clock display demo

The following notes describe the earlier display firmware and its wiring.

ESP-IDF demo firmware for an ESP32-C6 development board and the Waveshare
2.13-inch e-Paper HAT **V4**, black/white, 250 x 122 pixels (ASIN B07P9T64BK).
Tested by building with ESP-IDF v6.1; physical display operation still needs
verification on the connected board.

At boot, the display performs one full refresh showing **ALARM CLOCK**, a large
static **07:30**, and **DEMO READY**. This is a display test, not a running clock.
The panel then enters deep sleep and retains the image. Press the ESP32 RESET
button to rerun the demo. Brief flashing during the full refresh is normal.

## Wiring (4-wire SPI)

The numbers below are interpreted as **ESP32 GPIO numbers**, not header positions
or Arduino-style D-pin aliases. Check the devboard pinout if its labels use aliases.

| Display | ESP32-C6 |
| --- | --- |
| VCC | 3V3 |
| GND | GND |
| DIN / MOSI | GPIO23 |
| CLK / SCK | GPIO18 |
| CS | GPIO19 |
| DC | GPIO20 |
| RST | GPIO21 |
| BUSY | GPIO22 |

Select the display board's **4-line SPI** setting. The demo uses SPI2 at 1 MHz,
mode 0, with a separate DC signal and no MISO. Pin definitions are at the top of
`main/epaper.c`. This initialization is for **V4**; older revisions and color
panels may need different drivers.

DIN was moved from GPIO9 to GPIO23; move the physical DIN wire to the pin labeled
23 as well. A BUSY timeout is logged after 15 seconds; check the
BUSY wire, common ground, power, and display revision. The firmware does not
retry refreshes in a loop.

## Build

Activate your ESP-IDF installation. On this machine:

```sh
source ~/.espressif/tools/activate_idf_v6.1.sh
```

For an installation from source, use `source /path/to/esp-idf/export.sh` instead.
From the repository root:

```sh
idf.py build
```

`sdkconfig.defaults` selects `esp32c6` for a fresh checkout. If an existing local
configuration targets another chip, run `idf.py set-target esp32c6` first.

## Flash and monitor

Connect the board and substitute its serial port:

```sh
idf.py -p /dev/ttyUSB0 flash monitor
```

Native USB connections may appear as `/dev/ttyACM0`. The default log console is
UART; use the board's USB-to-UART connector for logs, or select USB Serial/JTAG
under **Component config > ESP System Settings > Channel for console output**
in `idf.py menuconfig` when using native USB. Exit the monitor with `Ctrl+]`.

## Configuration

```sh
idf.py menuconfig
idf.py save-defconfig
```

Commit intentional shared settings in `sdkconfig.defaults`. Generated local
`sdkconfig`, build output, and downloaded managed components are ignored. Commit
`dependencies.lock` if managed dependencies are added later.

`main/main.c` runs the demo, `main/epaper.c` handles the panel, and
`main/demo_image.c` draws a landscape image into the 4,000-byte portrait RAM
buffer (including row padding). The image uses an embedded bitmap alphabet and
seven-segment digits, with no downloaded dependencies.

Display register sequence: [Waveshare V4 reference driver](https://github.com/waveshareteam/e-Paper/blob/master/RaspberryPi_JetsonNano/c/lib/e-Paper/EPD_2in13_V4.c).
Its license is preserved in `THIRD_PARTY_NOTICES.md`.

Reference: [Espressif's ESP32-C6 getting-started guide](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/get-started/linux-macos-start-project.html).

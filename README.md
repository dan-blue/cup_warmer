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
clock and ESP uptime, the cup and base temperatures in °C, and signed PWM duty
in percent. Positive duty heats, negative duty cools, and 0 means output off.
Failed readings leave the corresponding temperature cells blank.
Missing readings appear as gaps. Use **Turn on** or **Turn off** below the
graph to control the Peltier independently of the selected mode. The ESP
starts with output off after each reboot. Temperature logging continues
while the output is off. Heating and cooling use the base probe for
feedback. The optional cup probe provides data for comparisons, logging and
the displayed thermal model. The base probe alone determines PWM.
Both modes stop on a base probe failure or when the raw base reaches the
shutoff limit (default 88 °C, maximum 90 °C). To resume, the base must read
below the restart limit (default 85 °C).

Select **Heating** or **Cooling**, enter the base temperature target
for that mode and select **Apply settings**. Heating drives the Peltier forward;
cooling reverses polarity after one idle control interval on a mode switch.
A single PI loop regulates the plate temperature. The base target
is capped at 85 °C or 1 °C below the shutoff setting, whichever is lower.
The dashboard shows the signed drive direction as a
mode and a duty percentage. Power is an estimate based on duty magnitude.

Each mode independently fits the cup's temperature change from paired probe
readings. The model learns plate-to-cup transfer and a nonlinear room-loss
term. The dashboard displays the fitted equation, the measured cup-minus-base
difference and the prediction error. Room temperature is assumed to be 22 °C.
A fit needs at least six 30-second paired intervals with enough variation to
distinguish the two effects. While the cup probe is present, its reading also
corrects the estimate gradually. The fitted model keeps predicting if the probe
is unplugged. Learning is stored in RAM and starts over on reboot.

Until a fit is available, the estimate approaches base °C × multiplier +
offset °C with a two-minute time constant.
With multiplier 1, enter the observed cup-minus-base difference
for a manual offset. Alternatively, attach the cup probe and run the selected
mode with a representative mug and fill level. **Calibrate heating/cooling**
uses valid, untripped pairs for that mode in the 180-sample graph window.
It requires two continuous minutes at the same target and mode, with both
temperatures varying by at most 0.75 °C. It sets the multiplier to 1 and
uses the mean cup-minus-base difference as the offset. Apply settings to
activate it. The default base targets are 85 °C for heating and 15 °C for
cooling. The estimated cup offsets default to −20 °C and +20 °C respectively.
Settings reset on reboot.

Under **Heat gained by the water**, enter the mass of the water in grams.
The dashboard fits temperature against time over the latest 30–60 seconds
in the same mode. Net water power in watts is the mass × 4.184 J/(g·°C) ×
temperature change in °C/s. It prefers the measured cup temperature and labels
the base-derived estimate when the cup probe is absent. For comparison, enter
the measured average PSU output watts over the displayed interval. This ratio
tracks energy stored in or removed from the water; heat absorbed by the mug
and heat exchanged with the room also affect the result. At steady temperature
net water power approaches zero even while the Peltier consumes power.

## E-paper status display

The Waveshare 2.13-inch black-and-white e-Paper HAT **V4** shows the measured
base temperature in large digits beside the base target. **CUP PROBE** shows
the optional probe reading. With that probe disconnected, **CUP EST** shows
the model estimate when available. Only the base reading controls output.
The header pairs heating or cooling mode with the output state. The bottom
bar shows PWM duty as a percentage of full drive.
The first control sample triggers a full refresh. Later changes appear after
a minimum three-minute interval between refreshes, with a daily refresh if the
values stay constant. The panel sleeps between updates. The web dashboard
continues to show live readings.

The display firmware uses the 1500 KiB factory app partition. Use the full
`./flash.sh` command to update the partition table along with the firmware.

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

`main/status_display.c` reads the latest control sample in a separate task.
`main/epaper.c` drives the panel, and `main/demo_image.c` draws the landscape
status image into the 4,000-byte portrait buffer, including row padding.

Display register sequence: [Waveshare V4 reference driver](https://github.com/waveshareteam/e-Paper/blob/master/RaspberryPi_JetsonNano/c/lib/e-Paper/EPD_2in13_V4.c).
Its license is preserved in `THIRD_PARTY_NOTICES.md`.

Reference: [Espressif's ESP32-C6 getting-started guide](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/get-started/linux-macos-start-project.html).

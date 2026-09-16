# Goetheplatz MVG e-paper display

This Zephyr application shows realtime MVG departures for Goetheplatz on the
240 x 416 WeAct Studio GDEY037T03 e-paper module. It uses the same ESP32-S3
wiring and UC8253 driver as `10_demo_epaper`.

The screen shows six departures, including the line, destination, scheduled
clock time, minutes remaining, realtime state, and delay. With no Wi-Fi
credentials it renders a deterministic fixture, which is also available as the
`mvg_epaper` browser preview in `iot/lvgl-devenv`.

## Wiring

| E-paper signal | ESP32-S3 GPIO |
| --- | ---: |
| BUSY | 3 |
| RESET | 46 |
| D/C | 9 |
| CS | 10 |
| MOSI | 11 |
| SCLK | 12 |
| VCC | 3V3 |
| GND | GND |

Use 3.3 V, not the board's 5 V input pin.

## Configure Wi-Fi

Keep credentials out of Git:

```bash
cd introduction-to-zephyr/workspace/apps/13_mvg_epaper
cp secrets.conf.example secrets.conf
$EDITOR secrets.conf
```

`secrets.conf` is loaded automatically and is ignored by Git. An empty SSID
keeps the app in demo mode.

## Build

From `zephyr-esp32-devcontainer`:

```bash
just exec 'cd introduction-to-zephyr/workspace/apps/13_mvg_epaper && just build'
```

The app connects to Wi-Fi, obtains an IPv4 address, synchronizes time using
SNTP, validates `www.mvg.de` with its CA chain, and refreshes the MVG JSON feed
every 60 seconds. Change `CONFIG_MVG_REFRESH_SECONDS` in `prj.conf` or an extra
configuration file to adjust that interval.

The display driver currently performs full panel updates. Keep
`CONFIG_LV_Z_VDB_SIZE` below 100: the pinned Zephyr LVGL adapter uses tiled
flush blanking transitions to trigger the physical e-paper refresh.

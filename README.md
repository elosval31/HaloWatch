# HaloWatch (customized build)

Watch firmware for the **Waveshare ESP32-S3-Touch-AMOLED-1.75C** (ESP32-S3R8, 32 MB flash, 8 MB OPI PSRAM), using the custom **Halo** UI library (`Halo/`). Based on upstream HaloWatch, extended here with NTP clock sync, live weather, a daily alarm with its own volume, stopwatch and timer pages, Always-On and screen-timeout settings, battery indicator and low-battery warning, and Wi-Fi duty cycling.

## Toolchain (pin the core version!)

- **ESP32 Arduino core: `esp32:esp32@3.3.11` is required.** Core `4.0.0-cn` fails to compile Halo with `fatal error: soc/gdma_channel.h: No such file or directory`. Installing `3.3.11` via `arduino-cli core install esp32:esp32@3.3.11` replaces the active core used by both `arduino-cli` and Arduino IDE.
- `arduino-cli` (bundled in Arduino IDE on this machine):
  `D:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe`
  Use `--config-file "$USERPROFILE/.arduinoIDE/arduino-cli.yaml"` (board index uses the Espressif China mirror).
- Python 3 for music packing (`pyserial` and `imageio-ffmpeg` recommended — `tools/halo_music.py` falls back to `imageio-ffmpeg` automatically if `ffmpeg` is not on `PATH`).

## Compile and upload

Target board native USB port is usually `COM12` (check with `[System.IO.Ports.SerialPort]::GetPortNames()`). **FQBN** (verified on this setup):

```
esp32:esp32:esp32s3:UploadSpeed=921600,USBMode=hwcdc,CDCOnBoot=cdc,MSCOnBoot=default,DFUOnBoot=default,UploadMode=default,CPUFreq=240,FlashMode=qio,FlashSize=32M,PartitionScheme=app5M_fat24M_32MB,DebugLevel=none,PSRAM=opi,LoopCore=1,EventsCore=1,EraseFlash=none,JTAGAdapter=default,ZigbeeMode=default
```

From Git Bash in this folder (adjust `CLI` if `arduino-cli` is on `PATH`):

```bash
CLI="/d/Program Files/Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe"
CFG="$USERPROFILE/.arduinoIDE/arduino-cli.yaml"
FQBN="esp32:esp32:esp32s3:UploadSpeed=921600,USBMode=hwcdc,CDCOnBoot=cdc,MSCOnBoot=default,DFUOnBoot=default,UploadMode=default,CPUFreq=240,FlashMode=qio,FlashSize=32M,PartitionScheme=app5M_fat24M_32MB,DebugLevel=none,PSRAM=opi,LoopCore=1,EventsCore=1,EraseFlash=none,JTAGAdapter=default,ZigbeeMode=default"

"$CLI" compile --config-file "$CFG" --fqbn "$FQBN" --library "$PWD/Halo" --output-dir build .
"$CLI" upload  --config-file "$CFG" --fqbn "$FQBN" --input-dir build -p COM12 .
```

The `app5M_fat24M_32MB` partition scheme (`large_fat_32MB.csv`) puts `ffat` at `0x910000`, matching `tools/halo_music.py`. Firmware uploads only touch the app partition, so music is not erased by reflashing the app. If upload cannot open or auto-reset the board, hold **BOOT**, replug USB, release **BOOT**, and retry `upload`.

## Music for the player

Tracks are listed in `assets/music.conf` (add any `.mp3`/`.m4a`/`.wav`/`.ogg` files there) and packed raw into the `ffat` flash partition at `0x910000`:

```bash
python tools/halo_music.py . --flash --port COM12
```

(`--port` and `ffmpeg` are auto-detected when omitted, as long as the board is plugged in and `pyserial` + `imageio-ffmpeg` are installed.) `--flash` uses `esptool` from the Arduino ESP32 core (`esptool_py`).

## Wi-Fi, time, and smoothness

- **2.4 GHz Wi-Fi only** (ESP32-S3 has no 5 GHz radio). Two timezones are supported in Settings: Zhuhai (`UTC+8`) and Santo Domingo (`UTC-4`), synced by NTP (`ntp.aliyun.com`, `time1.cloud.tencent.com`, `pool.ntp.org`). There is no RTC chip: after a full power loss time is `--:--` until Wi-Fi syncs (normally within ~10–15 s of boot).
- **Wi-Fi duty cycle:** to avoid Wi-Fi memory-bus spikes causing QSPI display DMA underflows (visible small band flickers while scrolling) and to save battery, Wi-Fi connects briefly on boot (and every 15 minutes) to sync time and weather, then **turns the radio off** (`WIFI_OFF`) until the next window. Clock accuracy between windows is within milliseconds.
- **Credentials:** initial defaults come from `wifi_creds.h` (gitignored — copy from `wifi_creds.example.h`). They are seeded into NVS on first boot. After that you can manage saved networks **without re-flashing**:
  - `wifi` — show mode, connection status, clock, and saved network indices
  - `wifi add <SSID> <password>` — add a network (or update its password, up to 6 networks) and connect to it
  - `wifi del <index>` — remove a saved network
  - `wifi on` — keep Wi-Fi connected continuously (for debugging); `wifi off` — radio off now and resume the 15-minute cycle

## Features and Settings

- **Watch face:** 24-hour or 12-hour clock (toggle in Settings), date, seconds beside the clock, a city label above the weather pill (follows the selected location), and a top status row with Wi-Fi status icon (green when connected, dim when radio off) and battery icon + % + gold charging bolt (lit only while charging). Battery turns green on USB, red at ≤20%. **Tapping the clock** cycles the location among the 3 saved cities (Zhuhai → Dongguan → Santo Domingo), updating the timezone/local time, city label and face weather pill together (saved to flash). Tapping the city label or weather pill opens Weather; swiping up opens the gallery (5 cards, no More button).
- **Gallery cards:**
  - **Stopwatch** — page 0 Stopwatch (start/pause/resume, lap while running, reset, hundredths) and page 1 Countdown Timer (`±1m`/`±10s` steppers, `1m`/`3m`/`5m`/`10m` presets that start immediately, start/pause, reset). Timer keeps CPU awake to finish on time even if you leave the screen and rings the speaker chime with a `Timer / Done` overlay.
  - **Alarm** — one daily alarm (`± Hour` / `± Min`, `On`/`Off` toggle, `Test` button, `Vol` pill + left-edge volume arc, full `Alarm volume` screen with `+`/`−` buttons). Chime at alarm volume, tap or 60 s to stop. Alarm volume (set on the Alarm screen via `Vol` or the left-edge arc) is independent of music volume and saved to flash.
  - **Music** — player for the 4 tracks in flash (IMA ADPCM on ES8311 speaker).
  - **Weather** — 3 pages: Zhuhai, Dongguan, Santo Domingo (live Open-Meteo, city-local hourly times).
  - **Settings** (also in order):
    1. `Display` — brightness slider
    2. `Clock format` — tap to toggle 24-hour / 12-hour on face and top arc clock (saved)
    3. `Timezone` — tap to cycle Zhuhai (UTC+8) / Dongguan (UTC+8) / Santo Domingo (UTC−4), same as tapping the clock (saved)
    4. `Always On` — switch between dim clock when idle vs screen turning dark (saved)
    5. `Dim after` — idle timeout picker: `15 s`, `30 s`, `1 min`, `2 min`, `5 min`, `Never` (saved)
    6. `Battery` — charge level and 24-hour history
    7. `Power` — Sleep (dark light-sleep, wakes by touch/BOOT/motion) or Power Off (tap twice within 3 s; saves settings to flash, silences audio and shuts down AXP2101 rails — press **PWR** to power back on)
- **Low-battery alert:** at ≤15% on battery (not on USB/charging), the watch wakes and chimes `Battery low` with the level for 5 s (tap to stop sooner). Re-arms after charge reaches ≥20% or USB power.
- Low-battery and timeout settings apply on battery and on USB; on USB power the board does not light-sleep (keeps USB port alive for flashing). Physical **BOOT** button dims the screen dark immediately; **PWR** locks/unlocks touch.

## Useful serial commands (115200 on COM12)

Note: opening `COM12` on native USB-Serial/JTAG resets the board. Do not assert DTR/RTS lines from custom scripts (`dsrdtr=False, rtscts=False`).

| Command | Effect |
|---|---|
| `time` / `time <epoch>` | Print local clock / set clock manually (fallback) |
| `wifi`, `wifi add S P`, `wifi del N`, `wifi on/off` | Wi-Fi status, saved networks, manage networks, force on/off |
| `alarm`, `alarm HH:MM`, `alarm on/off/test/stop`, `alarm vol N` | Alarm status, time, toggle, sound test, volume (0–10) |
| `sw`, `sw start/pause/lap/reset` | Stopwatch status / control |
| `timer`, `timer N`, `timer stop` | Timer status, start N-second timer, stop |
| `wx` | Print live weather per city and request refresh (next Wi-Fi window) |
| `aod on\|off`, `idle N` | Always On toggle / idle timeout seconds (`0` = never); saved to flash |
| `open N`, `back`, `face` | Open gallery card (`0` Stopwatch, `1` Alarm, `2` Music, `3` Weather, `4` Settings), back, watch face |
| `shot`, `sys` | Full 466×466 screenshot over serial (`SHOT 466 466` header + RGB565) / system stats |

## Project layout

| Path | What it is |
|---|---|
| `HaloWatch.ino` | Main sketch: gallery, clock/NTP + Wi-Fi duty cycle manager, settings screens wiring, loop |
| `Halo/` | Halo UI library (QSPI CO5300 display driver, touch, 2-core frame engine, fonts/shapes, list/nav/audio/power) |
| `face.h`, `weather.h`, `alarm.h`, `stopwatch.h`, `player.h`, `music.h`, `settings.h`, `display.h`, `battery.h`, `power.h` | App screens and features (included by `HaloWatch.ino`) |
| `src/halo_assets.*` | Generated fonts and icons (`python3 tools/halo_assets.py` to regenerate from `assets/halo.conf`) |
| `tools/halo_music.py`, `tools/halo_assets.py` | Flash music packer / asset generator |
| `assets/` | Icon PNGs, `halo.conf`, `music.conf`, source music tracks |
| `wifi_creds.h` | Local Wi-Fi defaults (gitignored; template in `wifi_creds.example.h`) |
| `build/` | Compiled firmware (`HaloWatch.ino.bin`, merged image) and packed music image |

# Firmware (ESP-IDF)

Target: **esp32s3**. Requires ESP-IDF 5.x or 6.x.

```bash
source "$HOME/.espressif/tools/activate_idf_v6.0.sh"   # or your install
cd firmware
idf.py set-target esp32s3
idf.py build
idf.py app-flash -p PORT
```

P0 (in `main/main.c` today) is the blinds countdown plus one GPIO 4 start/pause button.

P1 will split input / hand state / log out of this file. Do not grow `main.c` into the full dealer console.

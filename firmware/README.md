# Firmware (ESP-IDF)

Target: **esp32s3**. Requires ESP-IDF 5.x or 6.x.

```bash
source "$HOME/.espressif/tools/activate_idf_v6.0.sh"   # or your install
cd firmware
idf.py set-target esp32s3
idf.py build
idf.py app-flash -p PORT
```

P0 (blinds countdown) has been replaced by the P1 dealer console in this tree:

- GPIO 4 short: Check / Call (or start the hand while waiting for a deal)
- GPIO 5 short: Fold (only when facing a bet)
- GPIO 6 short: Bet / Raise
- GPIO 5 **long press**: undo last action, with an I2S beep (MAX98357A on 13/14/21)


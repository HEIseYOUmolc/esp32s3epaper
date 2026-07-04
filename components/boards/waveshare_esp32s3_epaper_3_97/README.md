# Waveshare ESP32-S3-ePaper-3.97 Board Pack

This component provides a local ESP Board Manager board definition for the
Waveshare ESP32-S3-ePaper-3.97 board.

The board pack currently exposes the e-Paper SPI bus and control GPIO resources.
ESP Board Manager 0.6.0 does not provide a native `display_epaper` device type,
so the e-Paper refresh driver should use these board resources from application
code or a later custom device adapter.

Use:

```powershell
idf.py bmgr -l
idf.py bmgr -b waveshare_esp32s3_epaper_3_97
```

Then build the project normally.

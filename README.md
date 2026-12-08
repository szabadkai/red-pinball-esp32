# Red's Briar Pinball (ESP32-S3)

A 60 Hz 360° circular gothic pinball & brick-breaker adventure starring Little Red Riding Hood for the **LILYGO T-Encoder-Pro** (ESP32-S3R8, 1.2" 390×390 round AMOLED).

Spin the rotary bezel to sweep Red's curved paddle around the circular playfield, rack up pentatonic bumper combos across brambles, mushrooms, wisps, wolves, crows, living trees, and wild boars, collect power-ups (*Multi-Orb, Wide Cape, Fireball, Extra Heart*), and battle three 48×48 center bosses (**The Tollkeeper**, **The Bell Widow**, and **Alpha Wolf**).

## Hardware
- **Board**: LILYGO T-Encoder-Pro (ESP32-S3R8, 16 MB Flash, 8 MB OPI PSRAM)
- **Display**: 1.2" 390×390 round QSPI AMOLED (auto-detects **CO5300** + CST816D or **SH8601** + CHSC5816)
- **Pipeline**: `195×195` double-buffered internal-SRAM pixel-art canvas, 2× nearest-neighbor ping-pong DMA upscaled on Core 0 at 80 MHz QSPI (**locked 60.0 FPS**)
- **Audio**: Onboard piezo buzzer (GPIO 17) with escalating pentatonic combo notes

## Controls
- **Rotate Knob**: Sweep Red's curved 360° paddle rail around the arena
- **Press Knob / Tap Screen**: Serve orb / Power Slam (reflects boss projectiles & boosts ball speed)

## Build & Flash (`arduino-cli`)
Clone into a folder matching the `.ino` sketch name:
```bash
git clone https://github.com/szabadkai/red-pinball-esp32.git red_pinball_esp32
```

Compile and upload (requires `esp32:esp32` Arduino core):
```bash
FQBN="esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,CPUFreq=240,FlashMode=qio,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,UploadSpeed=921600"
arduino-cli compile --fqbn "$FQBN" red_pinball_esp32
arduino-cli upload -p /dev/cu.usbmodem* --fqbn "$FQBN" red_pinball_esp32
```

# M5GFX for M5Stack Roller72

M5GFX supports M5Stack Roller72 on ESP32-S3 as `board_M5Roller72` (board ID 37).
The built-in display is a 135x240 ST7789V2 panel connected to the SPI bus with
SCLK, MOSI and CS, plus DC and RST control lines. The board has no touch
controller, and its display configuration disables panel pixel readback
(`readable = false`).

## Display setup

At `setRotation(0)` the logical display is 240x135. Even rotations (0, 2, 4 and
6) give 240x135, and odd rotations (1, 3, 5 and 7) give 135x240. Read `width()`
and `height()` after selecting a rotation so that drawing stays within the
current surface.

The board setup controls the LCD power enable on GPIO45 and the active-low PWM
backlight on GPIO7. During initialization M5GFX turns the backlight off while
the panel is initialized and the initial frame is prepared, including the clear
when requested. It waits for that frame to be sent, then restores the requested
brightness.

Board detection recognizes Roller72 through its internal I2C devices and panel
ID. To skip detection and always initialize Roller72, set `fixed_board` before
calling `init()`:

```cpp
#include <M5GFX.h>

M5GFX display;

void setup()
{
  m5gfx::detect_config_t config;
  config.fixed_board = m5gfx::board_t::board_M5Roller72;
  display.setDetectConfig(config);

  if (!display.init())
  {
    return;
  }

  display.setRotation(0);
  display.fillScreen(TFT_BLACK);
}

void loop()
{
}
```

`fixed_board` is never saved to NVS. Use `getBoard()` after `init()` to read the
active board.

## Desktop simulation

The M5GFX SDL backend supports Roller72 as a 240x135 window titled `M5Roller72`.
Build with `-DLGFX_SDL` and either use the `fixed_board` setting above or define
`-DM5GFX_BOARD=board_M5Roller72`. The desktop backend exposes the Roller72 board
identity and logical geometry for drawing and layout checks; it does not model
the hardware pins, panel timing or backlight.

## Peripherals

The internal I2C bus uses SDA GPIO1 and SCL GPIO2. Roller72 sensors on that bus
are the BMI270 at address 0x68, INA226 monitors at 0x40 and 0x41, and HUSB238 at
0x08. Grove Port A uses SDA GPIO15 and SCL GPIO14, with its 5V rail switched by
GPIO21. The user buttons are KEY1 on GPIO0, KEY2 on GPIO5 and KEY3 on GPIO6;
GPIO0 is also the BOOT strapping pin.

## Verification status

The board ID, pin map, display configuration, rotation geometry and SDL desktop
simulation are source-verified and host-tested. This guide does not claim
hardware verification of the physical screen orientation, color reproduction
or backlight behavior.

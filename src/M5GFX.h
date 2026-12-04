// Copyright (c) M5Stack. All rights reserved.
// Licensed under the MIT license. See LICENSE file in the project root for full license information.

#ifndef __M5GFX_H__
#define __M5GFX_H__

// If you want to use a set of functions to handle SD/SPIFFS/HTTP,
//  please include <SD.h>,<SPIFFS.h>,<HTTPClient.h> before <M5GFX.h>
// #include <SD.h>
// #include <SPIFFS.h>
// #include <HTTPClient.h>

#ifdef setFont
#undef setFont
#endif

#ifndef M5GFX_PORTA_DEFAULT_SDA
 #if defined ( ARDUINO )
  #define M5GFX_PORTA_DEFAULT_SDA SDA
 #elif defined (CONFIG_IDF_TARGET_ESP32S3) || defined (CONFIG_IDF_TARGET_ESP32C6)
  #define M5GFX_PORTA_DEFAULT_SDA 2
 #elif defined (CONFIG_IDF_TARGET_ESP32C3)
  #define M5GFX_PORTA_DEFAULT_SDA 1
  #elif defined (CONFIG_IDF_TARGET_ESP32P4)
  #define M5GFX_PORTA_DEFAULT_SDA 53
 #else
  #define M5GFX_PORTA_DEFAULT_SDA 21
 #endif
#endif

#ifndef M5GFX_PORTA_DEFAULT_SCL
 #if defined ( ARDUINO )
  #define M5GFX_PORTA_DEFAULT_SCL SCL
 #elif defined (CONFIG_IDF_TARGET_ESP32S3) || defined (CONFIG_IDF_TARGET_ESP32C6)
  #define M5GFX_PORTA_DEFAULT_SCL 1
 #elif defined (CONFIG_IDF_TARGET_ESP32C3)
  #define M5GFX_PORTA_DEFAULT_SCL 0
  #elif defined (CONFIG_IDF_TARGET_ESP32P4)
  #define M5GFX_PORTA_DEFAULT_SCL 54
 #else
  #define M5GFX_PORTA_DEFAULT_SCL 22
 #endif
#endif

#define LGFX_USE_V1
#include "lgfx/v1/gitTagVersion.h"
#include "lgfx/v1/platforms/device.hpp"
#include "lgfx/v1/platforms/common.hpp"
#include "lgfx/v1/lgfx_filesystem_support.hpp"
#include "lgfx/v1/LGFXBase.hpp"
#include "lgfx/v1/LGFX_Sprite.hpp"
#include "lgfx/v1/LGFX_Button.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>
#include <memory>

#if defined (CONFIG_IDF_TARGET_ESP32P4)
namespace lgfx
{
inline namespace v1
{
  struct Panel_DSI;
}
}
#endif

namespace m5gfx
{
  using namespace lgfx;

  /// Board detection settings. Pass them to M5GFX::setDetectConfig() before the
  /// first init(); once a board is set up, init() returns early and does not use them.
  struct detect_config_t
  {
    /// Used when detection identifies the family but not the member. If this board
    /// is a possible member it is set up; otherwise detection fails and the member
    /// is reported by getCandidateBoard(). Not used when the board is confirmed or
    /// nothing is detected.
    board_t fallback_board = board_t::board_unknown;
    /// Skips detection and sets up this board. init() fails if the board is not
    /// supported on this chip (getFixedBoard() stays unknown) or its display setup
    /// fails (getFixedBoard() still reports it). Never saved to NVS.
    /// On SDL it takes precedence over M5GFX_BOARD.
    board_t fixed_board = board_t::board_unknown;
  };
//----------------------------------------------------------------------------

  namespace ili9341_colors  // Color definitions for backwards compatibility with old sketches
  {
    #ifdef ILI9341_BLACK
    #undef ILI9341_BLACK
    #undef ILI9341_NAVY
    #undef ILI9341_DARKGREEN
    #undef ILI9341_DARKCYAN
    #undef ILI9341_MAROON
    #undef ILI9341_PURPLE
    #undef ILI9341_OLIVE
    #undef ILI9341_LIGHTGREY
    #undef ILI9341_DARKGREY
    #undef ILI9341_BLUE
    #undef ILI9341_GREEN
    #undef ILI9341_CYAN
    #undef ILI9341_RED
    #undef ILI9341_MAGENTA
    #undef ILI9341_YELLOW
    #undef ILI9341_WHITE
    #undef ILI9341_ORANGE
    #undef ILI9341_GREENYELLOW
    #undef ILI9341_PINK
    #endif

    #ifdef BLACK
    #undef BLACK
    #undef NAVY
    #undef DARKGREEN
    #undef DARKCYAN
    #undef MAROON
    #undef PURPLE
    #undef OLIVE
    #undef LIGHTGREY
    #undef DARKGREY
    #undef BLUE
    #undef GREEN
    #undef CYAN
    #undef RED
    #undef MAGENTA
    #undef YELLOW
    #undef WHITE
    #undef ORANGE
    #undef GREENYELLOW
    #undef PINK
    #endif

    static constexpr int ILI9341_BLACK       = 0x0000;      /*   0,   0,   0 */
    static constexpr int ILI9341_NAVY        = 0x000F;      /*   0,   0, 128 */
    static constexpr int ILI9341_DARKGREEN   = 0x03E0;      /*   0, 128,   0 */
    static constexpr int ILI9341_DARKCYAN    = 0x03EF;      /*   0, 128, 128 */
    static constexpr int ILI9341_MAROON      = 0x7800;      /* 128,   0,   0 */
    static constexpr int ILI9341_PURPLE      = 0x780F;      /* 128,   0, 128 */
    static constexpr int ILI9341_OLIVE       = 0x7BE0;      /* 128, 128,   0 */
    static constexpr int ILI9341_LIGHTGREY   = 0xD69A;      /* 211, 211, 211 */
    static constexpr int ILI9341_DARKGREY    = 0x7BEF;      /* 128, 128, 128 */
    static constexpr int ILI9341_BLUE        = 0x001F;      /*   0,   0, 255 */
    static constexpr int ILI9341_GREEN       = 0x07E0;      /*   0, 255,   0 */
    static constexpr int ILI9341_CYAN        = 0x07FF;      /*   0, 255, 255 */
    static constexpr int ILI9341_RED         = 0xF800;      /* 255,   0,   0 */
    static constexpr int ILI9341_MAGENTA     = 0xF81F;      /* 255,   0, 255 */
    static constexpr int ILI9341_YELLOW      = 0xFFE0;      /* 255, 255,   0 */
    static constexpr int ILI9341_WHITE       = 0xFFFF;      /* 255, 255, 255 */
    static constexpr int ILI9341_ORANGE      = 0xFDA0;      /* 255, 180,   0 */
    static constexpr int ILI9341_GREENYELLOW = 0xB7E0;      /* 180, 255,   0 */
    static constexpr int ILI9341_PINK        = 0xFE19;      /* 255, 192, 203 */
    static constexpr int ILI9341_BROWN       = 0x9A60;      /* 150,  75,   0 */
    static constexpr int ILI9341_GOLD        = 0xFEA0;      /* 255, 215,   0 */
    static constexpr int ILI9341_SILVER      = 0xC618;      /* 192, 192, 192 */
    static constexpr int ILI9341_SKYBLUE     = 0x867D;      /* 135, 206, 235 */
    static constexpr int ILI9341_VIOLET      = 0x915C;      /* 180,  46, 226 */

    static constexpr int BLACK       = 0x0000;      /*   0,   0,   0 */
    static constexpr int NAVY        = 0x000F;      /*   0,   0, 128 */
    static constexpr int DARKGREEN   = 0x03E0;      /*   0, 128,   0 */
    static constexpr int DARKCYAN    = 0x03EF;      /*   0, 128, 128 */
    static constexpr int MAROON      = 0x7800;      /* 128,   0,   0 */
    static constexpr int PURPLE      = 0x780F;      /* 128,   0, 128 */
    static constexpr int OLIVE       = 0x7BE0;      /* 128, 128,   0 */
    static constexpr int LIGHTGREY   = 0xD69A;      /* 211, 211, 211 */
    static constexpr int DARKGREY    = 0x7BEF;      /* 128, 128, 128 */
    static constexpr int BLUE        = 0x001F;      /*   0,   0, 255 */
    static constexpr int GREEN       = 0x07E0;      /*   0, 255,   0 */
    static constexpr int CYAN        = 0x07FF;      /*   0, 255, 255 */
    static constexpr int RED         = 0xF800;      /* 255,   0,   0 */
    static constexpr int MAGENTA     = 0xF81F;      /* 255,   0, 255 */
    static constexpr int YELLOW      = 0xFFE0;      /* 255, 255,   0 */
    static constexpr int WHITE       = 0xFFFF;      /* 255, 255, 255 */
    static constexpr int ORANGE      = 0xFDA0;      /* 255, 180,   0 */
    static constexpr int GREENYELLOW = 0xB7E0;      /* 180, 255,   0 */
    static constexpr int PINK        = 0xFE19;      /* 255, 192, 203 */
    static constexpr int BROWN       = 0x9A60;      /* 150,  75,   0 */
    static constexpr int GOLD        = 0xFEA0;      /* 255, 215,   0 */
    static constexpr int SILVER      = 0xC618;      /* 192, 192, 192 */
    static constexpr int SKYBLUE     = 0x867D;      /* 135, 206, 235 */
    static constexpr int VIOLET      = 0x915C;      /* 180,  46, 226 */
  }

  namespace tft_command
  {
#ifdef TFT_DISPOFF
    #undef TFT_DISPOFF
    #undef TFT_DISPON
    #undef TFT_SLPIN
    #undef TFT_SLPOUT
#endif

    static constexpr int TFT_DISPOFF = 0x28;
    static constexpr int TFT_DISPON  = 0x29;
    static constexpr int TFT_SLPIN   = 0x10;
    static constexpr int TFT_SLPOUT  = 0x11;
  }

  class M5GFX : public lgfx::LGFX_Device
  {
  protected:
    static M5GFX* _instance;
    static board_t _detected_board;

    struct DisplayState
    {
      const lgfx::IFont *gfxFont;
      lgfx::TextStyle style;
      lgfx::FontMetrics metrics;
      int32_t cursor_x, cursor_y;
    };

    std::shared_ptr<lgfx::ITouch> _touch_last;
#if defined ( ESP_PLATFORM )
    std::shared_ptr<lgfx::IBus> _bus_last;
    std::shared_ptr<lgfx::ILight> _light_last;
#if defined ( CONFIG_IDF_TARGET_ESP32P4 )
    lgfx::Panel_DSI* _dsi_panel = nullptr;
#endif
#endif
    // Declared after the bus and the light so it is destroyed first: the panel destructor
    // may still use both (Panel_DSI turns the LCD off before stopping its video stream).
    std::shared_ptr<lgfx::Panel_Device> _panel_last;
    std::vector<DisplayState> _displayStateStack;
    board_t _board_candidate = board_t::board_unknown;
    detect_config_t _detect_config;
    bool _detect_started = false;
    board_t _fixed_board = board_t::board_unknown;
    uint8_t _buffer_count = 1;

    bool init_impl(bool use_reset, bool use_clear) override;
    bool _init_adopted_panel(bool use_clear);
    bool _adopt_detected_parts(lgfx::IBus* bus, lgfx::Panel_Device* panel_part,
                               lgfx::ILight* light, lgfx::ITouch* touch
#if defined ( CONFIG_IDF_TARGET_ESP32P4 )
                             , lgfx::Panel_DSI* dsi_panel = nullptr
#endif
                              );
    void _set_backlight(lgfx::ILight* bl);
    void _set_pwm_backlight(int16_t pin, uint8_t ch, uint32_t freq = 12000, bool invert = false, uint8_t offset = 0);

  public:
    M5GFX(void);

    using LGFXBase::drawBitmap;

    static M5GFX* getInstance(void) { return _instance; }
    /// Candidate from the last init() when no board was adopted: a weak guess,
    /// provisional member, or family representative rejected by fallback_board; board_unknown otherwise.
    /// The guessed board is not set up.
    board_t getCandidateBoard(void) const { return _board_candidate; }
    /// Board accepted from detect_config_t::fixed_board by the last init(), even if
    /// its display setup failed; board_unknown otherwise.
    board_t getFixedBoard(void) const { return _fixed_board; }
    /// Stores the settings for the next detection. See detect_config_t.
    void setDetectConfig(const detect_config_t& config);
    /// Returns the stored settings, as requested.
    const detect_config_t& getDetectConfig(void) const { return _detect_config; }
    /// Sets the frame buffer count requested for a detected panel (currently Panel_DSI only).
    /// Must be called before init(); clamped to 1..3.
    void setBufferCount(uint8_t count) { _buffer_count = std::max<uint8_t>(1, std::min<uint8_t>(count, 3)); }
    /// Returns the requested frame buffer count. The allocated count is getBufferCount() of the panel;
    /// cast getPanel() to lgfx::Panel_DSI* only when the board is known to use a DSI panel.
    uint8_t getBufferCount(void) const { return _buffer_count; }
    /// Select the buffer later drawing writes into. false when this is not the detected DSI panel
    /// or the index is out of range. Does not change which buffer is shown.
    bool setDrawBufferIndex(size_t index);
    /// Select the buffer the panel scans. Returns false when this is not the detected DSI panel,
    /// before a successful init, when index is out of range, when switching to another buffer while
    /// refresh notice is unbound, on draw_bitmap failure (shown buffer record unchanged, though
    /// pending wait count may be cleared and draw buffer may be written back), or when waiting for
    /// the refresh notice times out (~100 ms; request accepted and recorded with pending range
    /// written back before waiting when index is also the draw buffer — call again with the same
    /// index and no intervening call for another valid index, even a failed one, to finish waiting).
    /// When initialized and notice-bound, with no intervening call for another valid index between
    /// setVisibleBufferIndex() and getVisibleBufferIndex(), a valid getVisibleBufferIndex()
    /// (!= static_cast<size_t>(-1)) equal to index distinguishes timeout from no-change failure;
    /// if waiting is abandoned, synchronization is lost and it is unknown when the previous buffer
    /// is no longer scanned. Not safe from an ISR.
    /// A raw write to the draw buffer (getBuffer()) must be passed to display(x, y, w, h) before showing that buffer. A raw write to another buffer must make that buffer the draw buffer first, then call display.
    /// Do not call esp_lcd_dpi_panel_register_event_callbacks() on the panel handle while using
    /// setVisibleBufferIndex(): it replaces the internal callback and causes waits to time out.
    /// IDF without on_frame_buf_complete (5.5.0-5.5.4, 6.0.0-6.0.2), built for ESP32-P4 rev3+,
    /// delivers the notice from VSYNC, so the previous buffer may still be scanned.
    bool setVisibleBufferIndex(size_t index);
    /// Recorded index of the buffer selected for scanning on the detected DSI panel, or
    /// static_cast<size_t>(-1) when this is not the detected DSI panel or before a successful init.
    /// Reflects the recorded selection, not a hardware readback of the buffer currently scanned.
    size_t getVisibleBufferIndex(void) const;

    void progressBar(int x, int y, int w, int h, uint8_t val);
    void pushState(void);
    void popState(void);

    /// draw RGB565 format image.
    [[deprecated("use pushImage")]] 
    void drawBitmap(int16_t x, int16_t y, int16_t w, int16_t h, const void *data)
    {
      pushImage(x, y, w, h, (const rgb565_t*)data);
    }

    /// draw RGB565 format image, with transparent color.
    [[deprecated("use pushImage")]] 
    void drawBitmap(int16_t x, int16_t y, int16_t w, int16_t h, const void *data, uint16_t transparent)
    {
      pushImage(x, y, w, h, (const rgb565_t*)data, transparent);
    }

    bool setResolution( uint16_t logical_width  = 0
                      , uint16_t logical_height = 0
                      , float refresh_rate      = 0
                      , uint16_t output_width   = 0
                      , uint16_t output_height  = 0
                      , uint_fast8_t scale_w    = 0
                      , uint_fast8_t scale_h    = 0
                      , uint32_t pixel_clock    = 74250000
                      )
    {
      (void)logical_width;
      (void)logical_height;
      (void)refresh_rate;
      (void)output_width;
      (void)output_height;
      (void)scale_w;
      (void)scale_h;
      (void)pixel_clock;
#if defined (__M5GFX_M5ATOMDISPLAY__) || defined (__M5GFX_M5MODULEDISPLAY__)
      auto board = getBoard();
      if (board == board_t::board_M5AtomDisplay || board == board_t::board_M5ModuleDisplay)
      {
#if defined (SDL_h_)
#else
        bool res = ((lgfx::Panel_M5HDMI*)panel())->setResolution
          ( logical_width
          , logical_height
          , refresh_rate
          , output_width
          , output_height
          , scale_w
          , scale_h
          , pixel_clock
          );
        setRotation(getRotation());
        return res;
#endif
      }
#endif
      return false;
    }

    using lgfx::LGFX_Device::init;

    // init_without_reset() skips the initial reset. Board detection may still
    // promote its final retry to reset after repeated identification failures.

    bool init(lgfx::Panel_Device* panel)
    {
      setPanel(panel);
      return LGFX_Device::init_impl(true, true);
    }
  };


  class M5Canvas : public lgfx::LGFX_Sprite
  {
  public:
    M5Canvas() : LGFX_Sprite() {}
    M5Canvas(LovyanGFX* parent) : LGFX_Sprite(parent) { _psram = true; }

    void* frameBuffer(uint8_t) { return getBuffer(); }
  };

//----------------------------------------------------------------------------
}

using namespace m5gfx::ili9341_colors;
using namespace m5gfx::tft_command;
using M5GFX = m5gfx::M5GFX;
using M5Canvas = m5gfx::M5Canvas;
using RGBColor = m5gfx::bgr888_t;

#endif

#ifdef USE_M5_FONT_CREATOR
using EncodeRange = lgfx::EncodeRange;
#endif

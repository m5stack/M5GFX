#pragma once

#include "Panel_HasBuffer.hpp"

#if defined(CONFIG_IDF_TARGET_ESP32S3)
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace lgfx { inline namespace v1 {

  // The framebuffer stores panel color codes. Set the EPD mode before drawing:
  // changing it before refresh does not re-quantize pixels or pending rows.
  // Image and pixel streams use calibrated dithering except in epd_fastest.
  // Color-keyed rows and draws without dithering buffers use nearest matching.
  // ARGB blending dithers changed spans and preserves unchanged background
  // pixels without leaking error across them. Rectangle copies move the
  // stored panel codes without re-quantization.
  // epd_fastest, individual pixels, writeFillRectPreclipped and writeBlock
  // use standard six-color nearest matching without dithering
  // (fillRectAlpha goes through writeImage).
  struct Panel_PV61522 : public Panel_HasBuffer
  {
    Panel_PV61522(int slave_cs, int route);
    ~Panel_PV61522() override;
    bool init(bool use_reset) override;
    color_depth_t setColorDepth(color_depth_t) override;
    void setRotation(uint_fast8_t r) override;
    // Pixel drawing only changes PSRAM. Only panel I/O claims the shared SPI route.
    void beginTransaction() override {}
    void endTransaction() override {}
    void setInvert(bool invert) override { _invert = invert; }
    void setSleep(bool) override {} // POF at the end of every synchronous refresh.
    void setPowerSave(bool) override {}
    void waitDisplay() override;
    bool displayBusy() override { return _refreshing.load(); }
    void display(uint_fast16_t, uint_fast16_t, uint_fast16_t, uint_fast16_t) override;
    bool refresh();
    // Read the panel's TCN75A through the PV61522.
    bool readTemperature(float& celsius);
    // JP2 uses raw SPI. The display D/C signal on G12 goes to JP3.
    // Call around the entire EXT transaction (including use of shared RESET/BUSY).
    // Returns false when the route is owned. End it on the task that acquired it.
    bool beginExternal();
    bool endExternal();
    bool externalTransfer(const uint8_t* tx, size_t tx_len, uint8_t* rx, size_t rx_len);

    void writeFillRectPreclipped(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h, uint32_t color) override;
    void writeImage(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h, pixelcopy_t* pc, bool dma) override;
    void writeImageARGB(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h, pixelcopy_t* pc) override;
    void copyRect(uint_fast16_t dst_x, uint_fast16_t dst_y, uint_fast16_t w, uint_fast16_t h, uint_fast16_t src_x, uint_fast16_t src_y) override;
    void writePixels(pixelcopy_t* pc, uint32_t count, bool dma) override;
    void readRect(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h, void* dst, pixelcopy_t* pc) override;
    uint32_t readCommand(uint_fast16_t, uint_fast8_t, uint_fast8_t) override { return 0; }
    uint32_t readData(uint_fast8_t, uint_fast8_t) override { return 0; }

  private:
    enum select_t { none = 0, master = 1, slave = 2, both = 3 };
    size_t _get_buffer_length() const override { return size_t(_cfg.panel_width / 2) * _cfg.panel_height; }
    void put(uint_fast16_t x, uint_fast16_t y, uint8_t color);
    uint8_t get_code(uint_fast16_t x, uint_fast16_t y);
    void put_raw(uint_fast16_t x, uint_fast16_t y, uint8_t color);
    int fs_max_dim() const;
    bool fs_is_active() const;
    bool fs_row_fallback() const;
    int fs_col() const;
    void put_nearest_chunk(uint_fast16_t x, uint_fast16_t y, const swap565_t* colors, uint32_t mask, uint32_t count);
    void writeImageDirect(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h, pixelcopy_t* pc);
    void fs_sync_mode();
    void fs_reset();
    void fs_finalize_open_row();
    void fs_finish();
    void fs_emit_row(int origin_x, int logical_y, const swap565_t* row,
                     const swap565_t* up, const swap565_t* dn, int w, int scan_y,
                     bool has_left = false, bool has_right = false);
    void fs_process_row(int y, bool has_next);
    bool fs_begin(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h, bool width_known);
    bool fs_feed_chunk(int x, int y, const swap565_t* colors, uint32_t mask, uint32_t count);
    bool beginPanel();
    void endPanel(uint32_t restore_clock = 0);
    void select(select_t target);
    void command(select_t target, uint8_t cmd, const uint8_t* data, size_t length);
    bool waitLevel(bool high, uint32_t timeout_ms);
    bool handshake(uint8_t cmd, const uint8_t* data, size_t len, uint32_t timeout_ms);
    bool transfer();
    void sendHalf(select_t target, size_t offset);
    int _slave_cs, _route;
    SemaphoreHandle_t _lock = nullptr;
    std::atomic<bool> _refreshing{false};
    bool _external = false;
    struct fs_state_t {
      int x = 0;          // Column, or -1 - column during nearest-color fallback.
      int y = 0;          // Current local row within the active stream.
      int width = 0;      // Row width, or 0 until the first scanline ends.
      int origin_x = 0;   // Active stream logical origin x.
      int origin_y = -1;  // Active stream logical origin y; <0 when inactive.
      epd_mode_t mode = (epd_mode_t)0;
    };
    int16_t* _fs_row = nullptr;
    swap565_t* _fs_lines = nullptr;
    fs_state_t _fs;
  };

} }
#endif

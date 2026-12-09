#pragma once

#include "Panel_HasBuffer.hpp"

#if defined(CONFIG_IDF_TARGET_ESP32S3)
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace lgfx { inline namespace v1 {

  struct Panel_PV61522 : public Panel_HasBuffer
  {
    Panel_PV61522(int slave_cs, int route);
    ~Panel_PV61522() override;
    bool init(bool use_reset) override;
    color_depth_t setColorDepth(color_depth_t) override;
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
    void writePixels(pixelcopy_t* pc, uint32_t count, bool dma) override;
    void readRect(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h, void* dst, pixelcopy_t* pc) override;
    uint32_t readCommand(uint_fast16_t, uint_fast8_t, uint_fast8_t) override { return 0; }
    uint32_t readData(uint_fast8_t, uint_fast8_t) override { return 0; }

  private:
    enum select_t { none = 0, master = 1, slave = 2, both = 3 };
    size_t _get_buffer_length() const override { return size_t(_cfg.panel_width / 2) * _cfg.panel_height; }
    void put(uint_fast16_t x, uint_fast16_t y, uint8_t color);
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
  };

} }
#endif

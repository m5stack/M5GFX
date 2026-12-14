#ifndef LGFX_V1_IMPLEMENTATION
#error "Include this file from lgfx_v1_panel.cpp"
#endif
#include "Panel_PV61522.hpp"

#if defined(CONFIG_IDF_TARGET_ESP32S3)
#include "../Bus.hpp"
#include "../platforms/common.hpp"
#include <esp_log.h>

namespace lgfx { inline namespace v1 {
  namespace {
    // Wire codes 0, 1, 2, 3, 5, 6. Code 4 is reserved.
    constexpr swap565_t pv_colors[] = {
      {0,0,0}, {255,255,255}, {255,255,0}, {255,0,0}, {0,0,0}, {0,0,255}, {0,255,0}
    };
    uint8_t pv_color_code(swap565_t c)
    {
      const int r = c.R8(), g = c.G8(), b = c.B8();
      int best = INT32_MAX;
      uint8_t result = 0;
      for (uint8_t i = 0; i < 7; ++i) {
        if (i == 4) continue;
        int dr = r - pv_colors[i].R8(), dg = g - pv_colors[i].G8(), db = b - pv_colors[i].B8();
        int distance = dr*dr + dg*dg + db*db;
        if (distance < best) { best = distance; result = i; }
      }
      return result;
    }
  }

  Panel_PV61522::Panel_PV61522(int slave_cs, int route) : _slave_cs(slave_cs), _route(route)
  {
    _epd_mode = epd_mode_t::epd_quality;
    _auto_display = false;
    setColorDepth(swap565_t::depth);
  }

  Panel_PV61522::~Panel_PV61522()
  {
    if (_lock) vSemaphoreDelete(_lock);
    // Panel_HasBuffer owns _buf.
  }

  color_depth_t Panel_PV61522::setColorDepth(color_depth_t)
  {
    return _read_depth = _write_depth = swap565_t::depth;
  }

  bool Panel_PV61522::init(bool)
  {
    if (_cfg.panel_width != 1200 || _cfg.panel_height != 1600) return false;
    if (!_lock) _lock = xSemaphoreCreateMutex();
    if (!_buf) _buf = static_cast<uint8_t*>(heap_alloc_psram(_get_buffer_length()));
    if (!_lock || !_buf) return false;
    memset(_buf, 0x11, _get_buffer_length());
    gpio_hi(_cfg.pin_cs);
    gpio_hi(_slave_cs);
    pinMode(_cfg.pin_cs, pin_mode_t::output);
    pinMode(_slave_cs, pin_mode_t::output);
    gpio_lo(_route);
    pinMode(_route, pin_mode_t::output);
    pinMode(_cfg.pin_busy, pin_mode_t::input);
    setRotation(_rotation);
    setWindow(0, 0, _width - 1, _height - 1);
    return Panel_Device::init(false);
  }

  void Panel_PV61522::put(uint_fast16_t x, uint_fast16_t y, uint8_t code)
  {
    _rotate_pos(x, y);
    auto& pair = _buf[size_t(y) * (_cfg.panel_width / 2) + x / 2];
    pair = (x & 1) ? ((pair & 0xf0) | code) : ((pair & 0x0f) | (code << 4));
  }

  void Panel_PV61522::writeFillRectPreclipped(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w,
                                               uint_fast16_t h, uint32_t rawcolor)
  {
    if (!w || !h) return;
    uint_fast16_t xe = x + w - 1, ye = y + h - 1;
    _rotate_pos(x, y, xe, ye);
    const uint8_t code = pv_color_code(swap565_t(rawcolor));
    const size_t first = (x + 1) / 2, end = (xe + 1) / 2;
    for (; y <= ye; ++y) {
      auto row = _buf + size_t(y) * (_cfg.panel_width / 2);
      if (x & 1) row[x / 2] = (row[x / 2] & 0xf0) | code;
      memset(row + first, code * 0x11, end - first);
      if (!(xe & 1)) row[xe / 2] = (row[xe / 2] & 0x0f) | (code << 4);
    }
  }

  void Panel_PV61522::writeImage(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h,
                                  pixelcopy_t* pc, bool)
  {
    swap565_t colors[32];
    const auto start = pc->src_x32;
    for (uint_fast16_t row = 0; row < h; ++row) {
      for (uint_fast16_t col = 0; col < w;) {
        const uint32_t count = std::min<uint32_t>(32, w - col);
        uint32_t pos = 0;
        while (pos < count) {
          auto end = pc->fp_copy(colors, pos, count, pc);
          for (; pos < end; ++pos) put(x + col + pos, y + row, pv_color_code(colors[pos]));
          if (pos < count) pos = pc->fp_skip(pos, count, pc);
        }
        col += count;
      }
      pc->src_x32 = start;
      ++pc->src_y;
    }
  }

  void Panel_PV61522::writePixels(pixelcopy_t* pc, uint32_t count, bool)
  {
    swap565_t colors[32];
    while (count) {
      const uint32_t n = std::min<uint32_t>(32, count);
      pc->fp_copy(colors, 0, n, pc);
      for (uint32_t i = 0; i < n; ++i) {
        put(_xpos, _ypos, pv_color_code(colors[i]));
        if (++_xpos > _xe) {
          _xpos = _xs;
          if (++_ypos > _ye) _ypos = _ys;
        }
      }
      count -= n;
    }
  }

  void Panel_PV61522::readRect(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h,
                                void* dst, pixelcopy_t* pc)
  {
    swap565_t colors[32];
    auto prev = pc->src_data;
    pc->src_data = colors;
    uint32_t out = 0;
    for (uint_fast16_t row = 0; row < h; ++row) {
      for (uint_fast16_t col = 0; col < w;) {
        const uint32_t count = std::min<uint32_t>(32, w - col);
        for (uint32_t i = 0; i < count; ++i) {
          uint_fast16_t px = x + col + i, py = y + row;
          _rotate_pos(px, py);
          uint8_t pair = _buf[size_t(py) * (_cfg.panel_width / 2) + px / 2];
          colors[i] = pv_colors[(px & 1) ? (pair & 15) : (pair >> 4)];
        }
        pc->src_x32 = 0;
        out = pc->fp_copy(dst, out, out + count, pc);
        col += count;
      }
    }
    pc->src_data = prev;
  }

  bool Panel_PV61522::beginExternal()
  {
    if (!_lock || xSemaphoreTake(_lock, 0) != pdTRUE) return false;
    gpio_hi(_cfg.pin_cs);
    gpio_hi(_slave_cs);
    gpio_hi(_route);
    _external = true;
    return true;
  }

  bool Panel_PV61522::endExternal()
  {
    if (!_lock || xSemaphoreGetMutexHolder(_lock) != xTaskGetCurrentTaskHandle() || !_external) return false;
    gpio_hi(_cfg.pin_cs);
    gpio_hi(_cfg.pin_rst);
    gpio_lo(_route);
    _external = false;
    xSemaphoreGive(_lock);
    return true;
  }

  bool Panel_PV61522::externalTransfer(const uint8_t* tx, size_t tx_len, uint8_t* rx, size_t rx_len)
  {
    if (!_lock || xSemaphoreGetMutexHolder(_lock) != xTaskGetCurrentTaskHandle() || !_external
     || (tx_len && !tx) || (rx_len && !rx)) return false;
    _bus->beginTransaction();
    gpio_lo(_cfg.pin_cs);
    if (tx_len) _bus->writeBytes(tx, tx_len, true, false);
    _bus->wait();
    bool ok = true;
    if (rx_len) {
      _bus->beginRead();
      ok = _bus->readBytes(rx, rx_len, false);
      _bus->endRead();
    }
    _bus->wait();
    gpio_hi(_cfg.pin_cs);
    _bus->endTransaction();
    return ok;
  }

  bool Panel_PV61522::beginPanel()
  {
    if (!_lock || xSemaphoreTake(_lock, 0) != pdTRUE) return false;
    gpio_hi(_cfg.pin_cs);
    gpio_hi(_slave_cs);
    gpio_lo(_route);
    return true;
  }

  void Panel_PV61522::endPanel(uint32_t restore_clock)
  {
    _bus->wait();
    select(none);
    _bus->endTransaction();
    if (restore_clock) _bus->setClock(restore_clock);
    xSemaphoreGive(_lock);
  }

  void Panel_PV61522::select(select_t target)
  {
    if (target & master) gpio_lo(_cfg.pin_cs); else gpio_hi(_cfg.pin_cs);
    if (target & slave) gpio_lo(_slave_cs); else gpio_hi(_slave_cs);
  }

  void Panel_PV61522::command(select_t target, uint8_t cmd, const uint8_t* data, size_t length)
  {
    select(target);
    _bus->writeCommand(cmd, 8);
    if (length) _bus->writeBytes(data, length, true, false);
    _bus->wait();
    select(none);
  }

  bool Panel_PV61522::waitLevel(bool high, uint32_t timeout_ms)
  {
    const auto start = millis();
    while (gpio_in(_cfg.pin_busy) != high) {
      if (millis() - start >= timeout_ms) return false;
      task_delay(1);
    }
    return true;
  }

  bool Panel_PV61522::handshake(uint8_t cmd, const uint8_t* data, size_t length, uint32_t timeout_ms)
  {
    if (!waitLevel(true, 1000)) return false;
    command(both, cmd, data, length);
    return waitLevel(false, 500) && waitLevel(true, timeout_ms);
  }

  void Panel_PV61522::sendHalf(select_t target, size_t offset)
  {
    const size_t stride = _cfg.panel_width / 2;
    select(target);
    _bus->writeCommand(0x10, 8); // DTM
    for (unsigned y = 0; y < _cfg.panel_height; ++y) {
      _bus->writeBytes(_buf + y * stride + offset, stride / 2, true, false);
    }
    _bus->wait();
    select(none);
  }

  bool Panel_PV61522::transfer()
  {
    // GDEB0709E01 vendor sequence. TRES is the timing-controller setting,
    // while each DTM receives 300 bytes on each of the 1600 physical rows.
    static constexpr struct { select_t target; uint8_t cmd, len, data[9]; } setup[] = {
      {master, 0x74, 9, {0xc0,0x1e,0x1e,0xce,0xce,0xce,0x15,0x15,0x55}},
      {both,   0xf0, 6, {0x49,0x55,0x13,0x5d,0x05,0x10}},
      {both,   0x00, 2, {0xdf,0x69}}, {both, 0x50, 1, {0xf7}},
      {both,   0x60, 2, {0x03,0x03}}, {both, 0x86, 1, {0x10}},
      {both,   0xe3, 1, {0x22}},      {both, 0xe0, 1, {0x01}},
      {both,   0x61, 4, {0x04,0xb0,0x03,0x20}},
      {master, 0x01, 6, {0x0f,0x00,0x28,0x2c,0x28,0x38}},
      {master, 0xb6, 1, {0x07}},      {master, 0x06, 2, {0xe8,0x28}},
      {master, 0xb7, 1, {0x01}},      {master, 0x05, 2, {0xe8,0x28}},
      {master, 0xb0, 1, {0x01}},      {master, 0xb1, 1, {0x02}},
    };
    rst_control(true);  delay(24);
    rst_control(false); delay(20);
    rst_control(true);  delay(24);
    if (!waitLevel(true, 3000)) return false;
    for (const auto& reg : setup) command(reg.target, reg.cmd, reg.data, reg.len);
    sendHalf(master, 0);
    sendHalf(slave, _cfg.panel_width / 4);
    if (!handshake(0x04, nullptr, 0, 10000)) return false;
    delay(30);
    const uint8_t refresh = 1, power_off = 0;
    return handshake(0x12, &refresh, 1, 120000) && handshake(0x02, &power_off, 1, 30000);
  }

  bool Panel_PV61522::refresh()
  {
    if (!beginPanel()) return false;
    _refreshing.store(true);
    _bus->beginTransaction();
    bool ok = transfer();
    _refreshing.store(false);
    endPanel();
    if (!ok) ESP_LOGE("PV61522", "BUSY handshake timed out");
    return ok;
  }

  void Panel_PV61522::waitDisplay()
  {
    while (_refreshing.load()) task_delay(1);
  }

  void Panel_PV61522::display(uint_fast16_t, uint_fast16_t, uint_fast16_t, uint_fast16_t)
  {
    refresh();
  }

  bool Panel_PV61522::readTemperature(float& celsius)
  {
    if (!beginPanel()) return false;
    // R42/TSW selects the TCN75A temperature register at 0x48. R43/TSR
    // reads it over the panel's dedicated I2C pins. Keep master CS low for
    // both result bytes and use the specified 1 MHz sensor SPI clock.
    const auto old_clock = _bus->getClock();
    _bus->setClock(1000000);
    _bus->beginTransaction();
    bool ok = waitLevel(true, 3000);
    if (ok) {
      const uint8_t pointer[] = {0x40, 0, 0};
      command(master, 0x42, pointer, sizeof pointer);
      // These I2C transfers may finish before software samples BUSY low.
      delay(20);
      ok = waitLevel(true, 1000);
    }
    if (ok) {
      select(master);
      _bus->writeCommand(0x43, 8);
      _bus->wait();
      delay(20);
      ok = waitLevel(true, 1000);
      if (ok) {
        uint8_t raw[2];
        _bus->beginRead();
        ok = _bus->readBytes(raw, sizeof raw, false);
        _bus->endRead();
        if (ok) celsius = static_cast<int16_t>((raw[0] << 8) | raw[1]) / 256.0f;
      }
    }
    endPanel(old_clock);
    return ok;
  }
} }
#endif

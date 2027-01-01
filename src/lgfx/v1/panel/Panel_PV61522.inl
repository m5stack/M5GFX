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
#include "Panel_PV61522_dither.inl"
  }

  Panel_PV61522::Panel_PV61522(int slave_cs, int route) : _slave_cs(slave_cs), _route(route)
  {
    _epd_mode = epd_mode_t::epd_quality;
    _fs.mode = _epd_mode;
    _auto_display = false;
    setColorDepth(swap565_t::depth);
  }

  Panel_PV61522::~Panel_PV61522()
  {
    if (_fs_row) heap_free(_fs_row);
    if (_fs_lines) heap_free(_fs_lines);
    if (_lock) vSemaphoreDelete(_lock);
    // Panel_HasBuffer owns _buf.
  }

  color_depth_t Panel_PV61522::setColorDepth(color_depth_t)
  {
    return _read_depth = _write_depth = swap565_t::depth;
  }

  int Panel_PV61522::fs_max_dim() const
  {
    return _cfg.panel_width > _cfg.panel_height ? _cfg.panel_width : _cfg.panel_height;
  }

  bool Panel_PV61522::fs_is_active() const
  {
    return _fs.origin_y >= 0;
  }

  bool Panel_PV61522::fs_row_fallback() const
  {
    return _fs.x < 0;
  }

  int Panel_PV61522::fs_col() const
  {
    return _fs.x < 0 ? -1 - _fs.x : _fs.x;
  }

  void Panel_PV61522::setRotation(uint_fast8_t r)
  {
    fs_finish();
    Panel_HasBuffer::setRotation(r);
    setWindow(0, 0, _width - 1, _height - 1);
  }

  bool Panel_PV61522::init(bool)
  {
    if (_cfg.panel_width != 1200 || _cfg.panel_height != 1600) return false;
    if (!_lock) _lock = xSemaphoreCreateMutex();
    if (!_buf) _buf = static_cast<uint8_t*>(heap_alloc_psram(_get_buffer_length()));
    if (!_lock || !_buf) return false;
    memset(_buf, 0x11, _get_buffer_length());
    const int max_dim = fs_max_dim();
    if (!_fs_row) _fs_row = static_cast<int16_t*>(heap_alloc_psram(sizeof(int16_t) * (size_t(max_dim) + 2) * 3));
    if (!_fs_lines) _fs_lines = static_cast<swap565_t*>(heap_alloc_psram(sizeof(swap565_t) * 3 * size_t(max_dim)));
    if (!_fs_row || !_fs_lines) {
      ESP_LOGW("PV61522", "Dithering buffer allocation failed; using nearest-color rendering");
      if (_fs_row) { heap_free(_fs_row); _fs_row = nullptr; }
      if (_fs_lines) { heap_free(_fs_lines); _fs_lines = nullptr; }
    }
    fs_reset();
    _fs.mode = _epd_mode;
    gpio_hi(_cfg.pin_cs);
    gpio_hi(_slave_cs);
    pinMode(_cfg.pin_cs, pin_mode_t::output);
    pinMode(_slave_cs, pin_mode_t::output);
    gpio_lo(_route);
    pinMode(_route, pin_mode_t::output);
    pinMode(_cfg.pin_busy, pin_mode_t::input);
    setRotation(_rotation);
    return Panel_Device::init(false);
  }

  uint8_t Panel_PV61522::get_code(uint_fast16_t x, uint_fast16_t y)
  {
    _rotate_pos(x, y);
    const uint8_t pair = _buf[size_t(y) * (_cfg.panel_width / 2) + x / 2];
    return (x & 1) ? (pair & 15) : (pair >> 4);
  }

  void Panel_PV61522::put_raw(uint_fast16_t x, uint_fast16_t y, uint8_t code)
  {
    pv_write_half(_buf[size_t(y) * (_cfg.panel_width / 2) + x / 2], (x & 1) != 0, code);
  }

  void Panel_PV61522::put(uint_fast16_t x, uint_fast16_t y, uint8_t code)
  {
    _rotate_pos(x, y);
    put_raw(x, y, code);
  }

  void Panel_PV61522::put_nearest_chunk(uint_fast16_t x, uint_fast16_t y,
                                        const swap565_t* colors, uint32_t mask, uint32_t count)
  {
    for (uint32_t i = 0; i < count; ++i) {
      if ((mask >> i) & 1u) put(x + i, y, pv_nearest_wire(colors[i]));
    }
  }

  void Panel_PV61522::writeImageDirect(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w,
                                       uint_fast16_t h, pixelcopy_t* pc)
  {
    swap565_t colors[32];
    const auto start = pc->src_x32;
    for (uint_fast16_t row = 0; row < h; ++row) {
      const uint_fast16_t ly = y + row;
      for (uint_fast16_t col = 0; col < w;) {
        const uint_fast16_t count = std::min<uint_fast16_t>(32, w - col);
        const uint_fast16_t lx = x + col;
        const uint32_t mask = pv_fetch_chunk(pc, colors, count);
        put_nearest_chunk(lx, ly, colors, mask, count);
        col += count;
      }
      pc->src_x32 = start;
      ++pc->src_y;
    }
  }

  void Panel_PV61522::fs_sync_mode()
  {
    if (_fs.mode == _epd_mode) return;
    fs_finish();
    _fs.mode = _epd_mode;
  }

  void Panel_PV61522::fs_reset()
  {
    _fs.x = 0;
    _fs.y = 0;
    _fs.width = 0;
    _fs.origin_x = 0;
    _fs.origin_y = -1;
  }

  void Panel_PV61522::fs_finalize_open_row()
  {
    if (!fs_is_active() || fs_row_fallback() || _fs.width != 0) return;
    const int w = _fs.x;
    if (w <= 0) return;
    _fs.width = w;
    if (_fs.y > 0) fs_process_row(_fs.y - 1, true);
    _fs.x = 0;
    ++_fs.y;
  }

  void Panel_PV61522::fs_finish()
  {
    if (!fs_is_active()) { fs_reset(); return; }
    if (fs_row_fallback()) { fs_reset(); return; }
    if (_fs.width == 0) fs_finalize_open_row();
    if (_fs.width > 0) {
      if (_fs.y > 0) fs_process_row(_fs.y - 1, false);
      if (_fs.x > 0) fs_process_row(_fs.y, false);
    }
    fs_reset();
  }

  void Panel_PV61522::fs_emit_row(int origin_x, int logical_y, const swap565_t* row,
                                  const swap565_t* up, const swap565_t* dn, int w, int scan_y,
                                  bool has_left, bool has_right)
  {
    if (w <= 0) return;
    pv_fs_rows_t ctx;
    ctx.row = row;
    ctx.up = up;
    ctx.dn = dn;
    ctx.width = w;
    ctx.has_left = has_left;
    ctx.has_right = has_right;
    uint_fast16_t pxa = static_cast<uint_fast16_t>(origin_x);
    uint_fast16_t pya = static_cast<uint_fast16_t>(logical_y);
    _rotate_pos(pxa, pya);
    uint_fast16_t qxa = 0, qya = 0, qxb = 1, qyb = 0;
    _rotate_pos(qxa, qya);
    _rotate_pos(qxb, qyb);
    const int sx = static_cast<int>(qxb) - static_cast<int>(qxa);
    const int sy = static_cast<int>(qyb) - static_cast<int>(qya);
    const size_t out_stride = _cfg.panel_width / 2;
    switch (_fs.mode) {
      case epd_mode_t::epd_quality:
        pv_fs_process_row<pv_quality_policy, diffusion_full>(_buf, out_stride, pxa, pya, sx, sy, ctx, scan_y, _fs_row);
        break;
      case epd_mode_t::epd_text:
        pv_fs_process_row<pv_text_policy, diffusion_simple>(_buf, out_stride, pxa, pya, sx, sy, ctx, scan_y, _fs_row);
        break;
      case epd_mode_t::epd_fast:
        pv_fs_process_row<pv_fast_policy, diffusion_simple>(_buf, out_stride, pxa, pya, sx, sy, ctx, scan_y, _fs_row);
        break;
      default:
        break;
    }
  }

  void Panel_PV61522::fs_process_row(int y, bool has_next)
  {
    // Only finish can submit the current, incomplete row. Until then a short
    // span may still be followed by another chunk of the same scanline.
    const bool partial = y == _fs.y;
    const int w = partial ? _fs.x : _fs.width;
    if (w <= 0) return;
    // Clear only the active width when starting a stream (y == 0) or flushing
    // a narrower partial row without inheriting prior error or text neighbors.
    if (partial || y == 0) memset(_fs_row, 0, sizeof(int16_t) * (size_t(w) + 2) * 3);
    const bool isolated = !has_next && (partial || y == 0);
    const int scan_y = isolated ? _fs.origin_y + y : y;
    const int stride = fs_max_dim();
    const swap565_t* row = _fs_lines + size_t(y % 3) * stride;
    const swap565_t* up = (!partial && y > 0) ? _fs_lines + size_t((y - 1) % 3) * stride : nullptr;
    const swap565_t* dn = has_next ? _fs_lines + size_t((y + 1) % 3) * stride : nullptr;
    fs_emit_row(_fs.origin_x, _fs.origin_y + y, row, up, dn, w, scan_y);
  }

  bool Panel_PV61522::fs_begin(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h,
                               bool width_known)
  {
    if (!_fs_row || !_fs_lines || !w || !h) return false;
    if (static_cast<int>(x) + static_cast<int>(w) > _width
     || static_cast<int>(y) + static_cast<int>(h) > _height
     || static_cast<int>(w) > fs_max_dim()) return false;
    fs_reset();
    _fs.origin_x = x;
    _fs.origin_y = y;
    _fs.width = width_known ? w : 0;
    return true;
  }

  bool Panel_PV61522::fs_feed_chunk(int x, int y, const swap565_t* colors, uint32_t mask, uint32_t count)
  {
    if (!fs_is_active() || !_fs_row || !_fs_lines || !count) return false;
    const bool fallback = fs_row_fallback();
    const int col = fs_col();
    const int lx = x - _fs.origin_x;
    const int ly = y - _fs.origin_y;
    if (ly != _fs.y || lx != col) return false;
    const int max_dim = fs_max_dim();
    const int width = _fs.width;
    if (width > 0) {
      if (col + static_cast<int>(count) > width) return false;
    } else {
      if (_fs.origin_x + col + static_cast<int>(count) > _width
       || col + static_cast<int>(count) > max_dim) return false;
    }
    if (!fallback && mask == pv_full_mask(static_cast<uint_fast16_t>(count))) {
      swap565_t* slot = _fs_lines + size_t(_fs.y % 3) * max_dim;
      memcpy(slot + col, colors, sizeof(swap565_t) * count);
      _fs.x += count;
      if (_fs.x == width) {
        if (_fs.y > 0) fs_process_row(_fs.y - 1, true);
        _fs.x = 0;
        ++_fs.y;
      }
      return true;
    }
    if (!fallback) {
      // Degrade only this row to zero diffusion; keep transparent pixels untouched.
      if (col > 0) {
        const swap565_t* slot = _fs_lines + size_t(_fs.y % 3) * max_dim;
        for (int i = 0; i < col; ++i) {
          put(_fs.origin_x + i, _fs.origin_y + _fs.y, pv_nearest_wire(slot[i]));
        }
      }
      if (_fs.y > 0) fs_process_row(_fs.y - 1, false);
      _fs.x = -1 - col;
    }
    put_nearest_chunk(static_cast<uint_fast16_t>(x), static_cast<uint_fast16_t>(y), colors, mask, count);
    const int ncol = col + static_cast<int>(count);
    if (width > 0 && ncol == width) {
      fs_reset();
      return true;
    }
    _fs.x = -1 - ncol;
    return true;
  }

  void Panel_PV61522::writeFillRectPreclipped(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w,
                                               uint_fast16_t h, uint32_t rawcolor)
  {
    if (!w || !h) return;
    fs_sync_mode();
    if (_epd_mode != epd_mode_t::epd_fastest) fs_finish();
    const swap565_t color(rawcolor);
    const uint8_t code = pv_nearest_wire(color);
    uint_fast16_t xe = x + w - 1, ye = y + h - 1;
    _rotate_pos(x, y, xe, ye);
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
    fs_sync_mode();
    if (!w || !h) return;
    if (_epd_mode == epd_mode_t::epd_fastest || !_fs_row || !_fs_lines) {
      writeImageDirect(x, y, w, h, pc);
      return;
    }
    // A one-row call can be a horizontal chunk even after a multi-row image.
    // Once the first row ends, declared and inferred widths behave alike.
    bool continued = false;
    if (fs_is_active()) {
      if (!_fs.width && static_cast<int>(x) == _fs.origin_x && static_cast<int>(y) == _fs.origin_y + _fs.y + 1) {
        fs_finalize_open_row();
      }
      const int col = fs_col();
      const int limit = _fs.width ? _fs.width : _width - _fs.origin_x;
      if (static_cast<int>(x) == _fs.origin_x + col && static_cast<int>(y) == _fs.origin_y + _fs.y) {
        continued = h == 1 ? col + static_cast<int>(w) <= limit : col == 0 && static_cast<int>(w) == _fs.width;
      }
    }
    if (!continued) {
      fs_finish();
      if (!fs_begin(x, y, w, h, h > 1)) {
        writeImageDirect(x, y, w, h, pc);
        return;
      }
    }
    const auto start = pc->src_x32;
    for (uint_fast16_t row = 0; row < h; ++row) {
      const uint_fast16_t ly = y + row;
      if (row > 0 && !fs_is_active()) {
        if (!fs_begin(x, ly, w, h - row, true)) {
          writeImageDirect(x, ly, w, h - row, pc);
          return;
        }
      }
      for (uint_fast16_t col = 0; col < w;) {
        const uint_fast16_t count = std::min<uint_fast16_t>(32, w - col);
        const uint_fast16_t lx = x + col;
        const uint32_t mask = pv_fetch_chunk(pc, colors, count);
        if (!fs_is_active()
         || !fs_feed_chunk(static_cast<int>(lx), static_cast<int>(ly), colors, mask, count)) {
          put_nearest_chunk(lx, ly, colors, mask, count);
        }
        col += count;
      }
      pc->src_x32 = start;
      ++pc->src_y;
    }
  }

  void Panel_PV61522::writePixels(pixelcopy_t* pc, uint32_t count, bool)
  {
    // Clipping can leave an empty window or an unsigned end coordinate of -1.
    if (_xe < _xs || _ye < _ys || _xe >= _width || _ye >= _height) return;
    swap565_t colors[32];
    fs_sync_mode();
    const bool can_stream = (_epd_mode != epd_mode_t::epd_fastest) && _fs_row && _fs_lines;
    while (count) {
      const uint_fast16_t lx = static_cast<uint_fast16_t>(_xpos);
      const uint_fast16_t ly = static_cast<uint_fast16_t>(_ypos);
      const uint_fast16_t fw = static_cast<uint_fast16_t>(_xe - _xs + 1);
      const uint32_t row_remaining = static_cast<uint32_t>(_xe - _xpos + 1);
      uint32_t n = std::min<uint32_t>(32, count);
      if (n > row_remaining) n = row_remaining;
      bool ready = false;
      if (can_stream) {
        if (fs_is_active() && !_fs.width
         && static_cast<int>(lx) == _fs.origin_x
         && static_cast<int>(ly) == _fs.origin_y + _fs.y + 1) {
          fs_finalize_open_row();
        }
        if (fs_is_active()) {
          const int col = fs_col();
          if (static_cast<int>(lx) == _fs.origin_x + col
           && static_cast<int>(ly) == _fs.origin_y + _fs.y) {
            const int width = _fs.width;
            const int limit = width > 0 ? width : fs_max_dim();
            if ((col != 0 || width == 0 || static_cast<int>(fw) == width)
             && col + static_cast<int>(n) <= limit) ready = true;
          }
          if (!ready) fs_finish();
        }
        if (!fs_is_active() && static_cast<int>(lx) == static_cast<int>(_xs)) {
          const int rem_h = static_cast<int>(_ye - _ypos + 1);
          if (fs_begin(_xs, _ypos, fw, static_cast<uint_fast16_t>(rem_h), true)) ready = true;
        }
      }
      const uint32_t mask = pv_fetch_chunk(pc, colors, n);
      if (!(ready && fs_feed_chunk(static_cast<int>(lx), static_cast<int>(ly), colors, mask, n))) {
        if (fs_is_active() && ready) fs_finish();
        put_nearest_chunk(lx, ly, colors, mask, n);
      }
      _xpos += static_cast<int32_t>(n);
      if (_xpos > _xe) {
        _xpos = _xs;
        if (++_ypos > _ye) _ypos = _ys;
      }
      count -= n;
    }
  }

  void Panel_PV61522::copyRect(uint_fast16_t dst_x, uint_fast16_t dst_y, uint_fast16_t w,
                                uint_fast16_t h, uint_fast16_t src_x, uint_fast16_t src_y)
  {
    if (!w || !h || (dst_x == src_x && dst_y == src_y)) return;
    fs_finish();
    // Move panel codes directly. Logical traversal order preserves overlapping
    // regions under rotation and mirroring, including shared half-bytes.
    for (uint_fast16_t row = 0; row < h; ++row) {
      const auto dy = dst_y > src_y ? h - 1 - row : row;
      for (uint_fast16_t col = 0; col < w; ++col) {
        const auto dx = dst_x > src_x ? w - 1 - col : col;
        put(dst_x + dx, dst_y + dy, get_code(src_x + dx, src_y + dy));
      }
    }
  }

  void Panel_PV61522::writeImageARGB(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w,
                                      uint_fast16_t h, pixelcopy_t* pc)
  {
    if (!w || !h) return;
    fs_sync_mode();
    fs_finish();
    const bool can_dither = (_epd_mode != epd_mode_t::epd_fastest) && _fs_row && _fs_lines
                         && static_cast<int>(x) + static_cast<int>(w) <= _width
                         && static_cast<int>(w) <= fs_max_dim();
    const auto start = pc->src_x32;
    swap565_t scratch[32];
    for (uint_fast16_t row = 0; row < h; ++row) {
      const uint_fast16_t ly = y + row;
      if (can_dither && static_cast<int>(y) + static_cast<int>(row) < _height) {
        // Use two idle scanline slots for the blend and its original background.
        // Dither only contiguous changed spans so unchanged/transparent pixels
        // remain intact and do not leak quantization error into neighbors.
        auto blended = _fs_lines;
        auto background = reinterpret_cast<uint8_t*>(_fs_lines + fs_max_dim());
        for (uint_fast16_t i = 0; i < w; ++i) {
          background[i] = get_code(x + i, ly);
          blended[i] = pv_colors[background[i]];
        }
        pc->fp_copy(blended, 0, w, pc);
        uint_fast16_t i = 0;
        while (i < w) {
          while (i < w && blended[i].raw == pv_colors[background[i]].raw) ++i;
          if (i >= w) break;
          const uint_fast16_t span_x = i;
          while (i < w && blended[i].raw != pv_colors[background[i]].raw) ++i;
          const int sw = static_cast<int>(i - span_x);
          memset(_fs_row, 0, sizeof(int16_t) * (size_t(sw) + 2) * 3);
          fs_emit_row(static_cast<int>(x) + static_cast<int>(span_x), static_cast<int>(ly),
                      blended + span_x, nullptr, nullptr, sw, static_cast<int>(ly),
                      span_x > 0, i < w);
        }
      } else {
        for (uint_fast16_t col = 0; col < w;) {
          const uint32_t count = std::min<uint32_t>(32, w - col);
          for (uint32_t i = 0; i < count; ++i) scratch[i] = pv_colors[get_code(x + col + i, ly)];
          pc->fp_copy(scratch, 0, count, pc);
          put_nearest_chunk(x + col, ly, scratch, pv_full_mask(count), count);
          col += count;
        }
      }
      pc->src_x32 = start;
      ++pc->src_y;
    }
  }

  void Panel_PV61522::readRect(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h,
                                void* dst, pixelcopy_t* pc)
  {
    fs_sync_mode();
    fs_finish();
    swap565_t colors[32];
    auto prev = pc->src_data;
    pc->src_data = colors;
    uint32_t out = 0;
    for (uint_fast16_t row = 0; row < h; ++row) {
      for (uint_fast16_t col = 0; col < w;) {
        const uint32_t count = std::min<uint32_t>(32, w - col);
        for (uint32_t i = 0; i < count; ++i) {
          colors[i] = pv_colors[get_code(x + col + i, y + row)];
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
    fs_finish();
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

#ifndef LGFX_V1_IMPLEMENTATION
#error "Include this file from Panel_PV61522.inl"
#endif
// PV61522 palette, colour compensation, text protection and error diffusion.
// Included inside the private anonymous namespace of Panel_PV61522.inl.
    // Wire codes 0,1,2,3,5,6 (code 4 reserved) for readback decoding.
    constexpr swap565_t pv_colors[] = {
      {0,0,0}, {255,255,255}, {255,255,0}, {255,0,0}, {0,0,0}, {0,0,255}, {0,255,0}
    };
    // Zero-diffusion six-color palette in panel code order 0,1,2,3,5,6.
    constexpr uint8_t pv_std_colors[6][3] = {
      {0,0,0}, {255,255,255}, {255,255,0}, {255,0,0}, {0,0,255}, {0,255,0}
    };
    constexpr uint8_t pv_std_wire[6] = { 0, 1, 2, 3, 5, 6 };

    // Calibrated six-ink palette in K,W,R,G,B,Y order (8-bit byte domain).
    constexpr uint8_t pv_pal8[6][3] = {
      { 24, 18, 25}, {255,255,255}, {159, 34, 25},
      { 81,114, 83}, { 18, 98,197}, {255,255, 45}
    };
    // Palette index -> PV61522 wire code.
    constexpr uint8_t pv_pal_wire[6] = { 0, 1, 3, 6, 5, 2 };

    // Linear score coefficients 2*p and squared norms generated from pv_pal8.
    constexpr int pv_coef(int i, int ch) { return 2 * pv_pal8[i][ch]; }
    constexpr int pv_norm2(int i) {
      return pv_pal8[i][0] * pv_pal8[i][0] + pv_pal8[i][1] * pv_pal8[i][1]
           + pv_pal8[i][2] * pv_pal8[i][2];
    }
    static_assert(pv_norm2(0) == 1525 && pv_norm2(1) == 195075
               && pv_norm2(2) == 27062 && pv_norm2(3) == 26446
               && pv_norm2(4) == 48737 && pv_norm2(5) == 132075,
                  "unexpected calibrated palette norms");

    // Continuous cyan/magenta lobe mapping and local correction parameters.
    // Percentages sum to 100; gate/ramp thresholds are in the 8-bit domain.
    constexpr int kCyMixG = 55, kCyMixB = 20, kCyMixW = 25;
    constexpr int kMgMixR = 46, kMgMixB = 39, kMgMixW = 15;
    constexpr int kMapChromaLo = 96, kMapChromaHi = 208;
    constexpr int kMapBrightLo = 176, kMapBrightHi = 232;
    constexpr int kMapHueLo = 220, kMapHueHi = 244;
    constexpr int kMapBalLo = 220, kMapBalHi = 248;

    // Near-neutral midtone compensation.
    constexpr int kGrayOffR = 2, kGrayOffG = -2, kGrayOffB = 2;
    constexpr int kGrayChromaLo = 6, kGrayChromaHi = 16;
    constexpr int kGrayDarkLo = 32, kGrayDarkHi = 80;
    constexpr int kGrayHighLo = 208, kGrayHighHi = 240;

    // Both ink penalties fade out as chroma rises from 4 to 36.
    // The black ink penalty also ramps up with source luma from 88 to 144
    // and retains full luma weight at and above 144.
    constexpr int kQualityChromaLo = 4, kQualityChromaHi = 36;
    constexpr int kQualityGreenPenalty = 40, kQualityChromaPenalty = 32;
    constexpr int kQualityBlackLo = 88, kQualityBlackHi = 144;
    constexpr int kQualityBlackPenalty = 16384;

    // Continuous cool correction for mid/missing-brightness magenta.
    constexpr int kMgMxLo = 112, kMgMxHi = 160;
    constexpr int kMgChromaHi = 96;
    constexpr int kMgChromaLo = 32;
    constexpr int kMgBalLo = 160, kMgBalHi = 215;
    constexpr int kMgRDrop = 16, kMgBAdd = 5;
    constexpr int kMgFastDamp = 48;
    static_assert(kCyMixG + kCyMixB + kCyMixW == 100, "cyan ink mix must be 100");
    static_assert(kMgMixR + kMgMixB + kMgMixW == 100, "magenta ink mix must be 100");

    inline int pv_clamp(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }

    // Zero-diffusion original nearest-color matcher. Searches panel codes
    // 0,1,2,3,5,6 in order and returns the first minimum squared-RGB distance.
    uint8_t pv_match_original(int r, int g, int b)
    {
      int best_d = INT32_MAX;
      uint8_t best = 0;
      for (int i = 0; i < 6; ++i) {
        const int dr = r - pv_std_colors[i][0];
        const int dg = g - pv_std_colors[i][1];
        const int db = b - pv_std_colors[i][2];
        const int d = dr * dr + dg * dg + db * db;
        if (d < best_d) { best_d = d; best = pv_std_wire[i]; }
      }
      return best;
    }

    inline int pv_smooth(int t);
    inline int pv_ramp(int x, int lo, int hi);

    // Byte-domain unweighted linear palette score (epd_quality).
    // Expanded form of 2*p.c - |p|^2 for the six fixed palette entries,
    // sharing common terms; strict '>' keeps the first entry in palette
    // index order (K,W,R,G,B,Y) on equal scores.
    // Near-neutral chroma (c < kQualityChromaHi) folds both ink penalties
    // into the same linear scores instead of running a second 6-way loop.
    inline uint8_t pv_match_quality(int r, int g, int b, int c,
                                    int br, int bg, int bb)
    {
      const int rg = r + g;
      const int x50 = pv_coef(0, 2) * b;
      int s0 = pv_coef(0, 0) * r + pv_coef(0, 1) * g + x50 - pv_norm2(0);
      const int s1 = pv_coef(1, 0) * (rg + b) - pv_norm2(1);
      int s2 = pv_coef(2, 0) * r + pv_coef(2, 1) * g + x50 - pv_norm2(2);
      int s3 = pv_coef(3, 0) * r + pv_coef(3, 1) * g + pv_coef(3, 2) * b - pv_norm2(3);
      int s4 = pv_coef(4, 0) * r + pv_coef(4, 1) * g + pv_coef(4, 2) * b - pv_norm2(4);
      int s5 = s1 - (pv_coef(1, 2) - pv_coef(5, 2)) * b + (pv_norm2(1) - pv_norm2(5));
      if (c < kQualityChromaHi) {
        const int ramp = c > kQualityChromaLo ? ((c - kQualityChromaLo) << 3) : 0;
        const int sw = pv_smooth(256 - ramp);
        const int pc = sw * kQualityChromaPenalty;
        const int pg = sw * kQualityGreenPenalty;
        const int yb = (54 * br + 183 * bg + 19 * bb + 128) >> 8;
        const int kw = pv_smooth(pv_ramp(yb, kQualityBlackLo, kQualityBlackHi));
        s0 -= (sw * kw * kQualityBlackPenalty) >> 16;
        s2 -= pc;
        s3 -= pg;
        s4 -= pc;
        s5 -= pc;
      }
      int best_s = s0;
      uint8_t best = 0;
      if (s1 > best_s) { best_s = s1; best = 1; }
      if (s2 > best_s) { best_s = s2; best = 2; }
      if (s3 > best_s) { best_s = s3; best = 3; }
      if (s4 > best_s) { best_s = s4; best = 4; }
      if (s5 > best_s) { best = 5; }
      return best;
    }

    // Read-only lookup tables generated offline to stay C++11 compatible.
    // pv_fast_lut[(r4 << 8) | (g4 << 4) | b4]: nearest pv_pal8 index for the
    //   4-bit cube samples c4 = (n << 4) + 8, squared RGB distance, first
    //   minimum in palette index order K,W,R,G,B,Y (strict '<').
    // pv_smooth_lut[t]: floor(t * t * (768 - 2 * t) / 65536), t = 0..256.
    // pv_rcp_lut[d - 2]: ceil(2^32 / d), d = 2..255.
// pv_fast_lut[4096]
    const uint8_t pv_fast_lut[4096] = {
      0, 0, 0, 0, 0, 0, 0, 0, 4, 4, 4, 4, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0,
      4, 4, 4, 4, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 4, 4, 4, 4, 4, 4, 4, 4, 4,
      0, 0, 0, 0, 0, 0, 0, 4, 4, 4, 4, 4, 4, 4, 4, 4, 0, 0, 0, 0, 0, 3, 3, 4,
      4, 4, 4, 4, 4, 4, 4, 4, 0, 0, 0, 0, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4,
      0, 0, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 0, 3, 3, 3, 3, 3, 3, 4,
      4, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      4, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      4, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0,
      4, 4, 4, 4, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0, 4, 4, 4, 4, 4, 4, 4, 4,
      0, 0, 0, 0, 0, 0, 0, 4, 4, 4, 4, 4, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 3, 4,
      4, 4, 4, 4, 4, 4, 4, 4, 0, 0, 0, 0, 0, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4,
      0, 0, 0, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 0, 3, 3, 3, 3, 3, 3, 3,
      4, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      4, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 4, 4, 4, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0, 4, 4, 4, 4, 4, 4, 4, 4,
      0, 0, 0, 0, 0, 0, 0, 0, 4, 4, 4, 4, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 3,
      4, 4, 4, 4, 4, 4, 4, 4, 0, 0, 0, 0, 0, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4,
      0, 0, 0, 0, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 0, 0, 3, 3, 3, 3, 3, 3,
      4, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4,
      0, 0, 0, 0, 0, 0, 0, 0, 4, 4, 4, 4, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0,
      4, 4, 4, 4, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4,
      0, 0, 0, 0, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 0, 0, 0, 3, 3, 3, 3, 3,
      3, 4, 4, 4, 4, 4, 4, 4, 0, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0,
      3, 4, 4, 4, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 3, 3, 4, 4, 4, 4, 4, 4, 4,
      0, 0, 0, 0, 0, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 0, 0, 0, 3, 3, 3, 3, 3,
      3, 4, 4, 4, 4, 4, 4, 4, 0, 0, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 3, 4, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 3, 3, 4, 4, 4, 4, 4, 4, 4,
      0, 0, 0, 0, 0, 0, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 0, 0, 0, 0, 3, 3, 3, 3,
      3, 3, 4, 4, 4, 4, 4, 4, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4,
      2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 3, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 3, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 1, 1,
      2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 4, 4, 4, 4, 4, 4, 2, 2, 2, 2, 2, 2, 3, 3,
      3, 3, 4, 4, 4, 4, 4, 4, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4,
      2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 2, 2, 3, 3, 3, 3, 3, 3,
      3, 3, 4, 4, 4, 4, 4, 4, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 3, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 3, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 3, 3, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 1, 1, 1,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2,
      2, 3, 4, 4, 4, 4, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 4, 4, 4, 4, 4, 4,
      2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 2, 2, 2, 2, 2, 3, 3, 3,
      3, 3, 3, 4, 4, 4, 4, 4, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4,
      2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 2, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 3, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 3, 3, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 3, 3, 4, 4, 1, 1, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1,
      5, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 3, 3, 3,
      3, 3, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 4, 4, 4, 4, 4,
      2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 4, 4, 4, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2,
      3, 3, 3, 4, 4, 4, 4, 4, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4,
      2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 2, 2, 2, 2, 3, 3, 3, 3,
      3, 3, 3, 3, 4, 4, 4, 4, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4,
      2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 3, 3, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 3, 3, 4, 1, 1, 1, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1,
      5, 5, 3, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 3, 3,
      3, 3, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1,
      2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 4, 4, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2,
      2, 2, 3, 3, 4, 4, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 4,
      2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 2, 2, 2, 2, 2, 2, 3, 3,
      3, 3, 3, 3, 4, 4, 4, 4, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4,
      2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 2, 2, 3, 3, 3, 3, 3, 3,
      3, 3, 3, 3, 4, 4, 4, 4, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 1, 1, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 3, 3, 1, 1, 1, 1, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1,
      5, 5, 5, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 3,
      3, 3, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1,
      5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2,
      2, 2, 2, 2, 4, 4, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 4, 4, 4, 4,
      2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 4, 4, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2,
      2, 3, 3, 3, 4, 4, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 4, 4, 4,
      2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 2, 2, 2, 2, 2, 3, 3, 3,
      3, 3, 3, 3, 3, 4, 4, 4, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4,
      2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 2, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 3, 3, 1, 1, 1, 1, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 1,
      5, 5, 5, 5, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5,
      3, 3, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1,
      5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5,
      5, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 4, 4, 4,
      2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 4, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2,
      2, 2, 2, 2, 3, 4, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4,
      2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2,
      3, 3, 3, 3, 3, 4, 4, 4, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 4, 1, 1,
      2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 2, 2, 2, 3, 3, 3, 3, 3,
      3, 3, 3, 3, 1, 1, 1, 1, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 1,
      5, 5, 5, 5, 5, 3, 3, 3, 3, 3, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5,
      3, 3, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1,
      5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5,
      5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1,
      2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2,
      2, 2, 2, 2, 2, 2, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 4, 4, 4,
      2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2,
      2, 2, 3, 3, 3, 3, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 1, 1, 1,
      2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 1, 1, 1, 2, 2, 2, 2, 2, 2, 3, 3,
      3, 3, 3, 3, 1, 1, 1, 1, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 1,
      5, 5, 5, 5, 5, 5, 3, 3, 3, 3, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5,
      5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1,
      5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5,
      5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1,
      5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2,
      2, 2, 2, 2, 2, 2, 2, 4, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 4, 4,
      2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2,
      2, 2, 2, 2, 2, 3, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 1, 1, 1,
      2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2,
      2, 3, 3, 3, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 1, 1, 1, 1, 1,
      2, 2, 2, 2, 2, 5, 3, 3, 3, 3, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5,
      5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1,
      5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5,
      5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1,
      5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5,
      5, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2,
      2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 4, 2, 2, 2, 2, 2, 2, 2, 2,
      2, 2, 2, 2, 2, 2, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1,
      2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2,
      2, 2, 2, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 1, 1, 1, 1, 1,
      2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 1, 1, 1, 1, 1, 1, 2, 5, 5, 5, 5, 5, 5, 5,
      5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1,
      5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5,
      5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1,
      5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5,
      5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1,
      2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2,
      2, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1,
      2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2,
      2, 2, 2, 2, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1,
      2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 5,
      5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1,
      5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5,
      5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1,
      5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5,
      5, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1,
      5, 5, 5, 5, 5, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1
    };
    const uint16_t pv_smooth_lut[257] = {
      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2,
      2, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7, 7, 8, 9, 9, 10,
      11, 11, 12, 13, 13, 14, 15, 16, 16, 17, 18, 19, 20, 20, 21, 22,
      23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38,
      40, 41, 42, 43, 44, 45, 46, 48, 49, 50, 51, 53, 54, 55, 56, 58,
      59, 60, 61, 63, 64, 65, 67, 68, 69, 71, 72, 74, 75, 76, 78, 79,
      81, 82, 83, 85, 86, 88, 89, 90, 92, 93, 95, 96, 98, 99, 101, 102,
      104, 105, 107, 108, 110, 111, 113, 114, 116, 117, 119, 120, 122, 123, 125, 126,
      128, 129, 130, 132, 133, 135, 136, 138, 139, 141, 142, 144, 145, 147, 148, 150,
      151, 153, 154, 156, 157, 159, 160, 162, 163, 165, 166, 167, 169, 170, 172, 173,
      175, 176, 177, 179, 180, 181, 183, 184, 186, 187, 188, 190, 191, 192, 194, 195,
      196, 197, 199, 200, 201, 202, 204, 205, 206, 207, 209, 210, 211, 212, 213, 214,
      216, 217, 218, 219, 220, 221, 222, 223, 224, 225, 226, 227, 228, 229, 230, 231,
      232, 233, 234, 235, 235, 236, 237, 238, 239, 239, 240, 241, 242, 242, 243, 244,
      245, 245, 246, 246, 247, 248, 248, 249, 249, 250, 250, 251, 251, 251, 252, 252,
      253, 253, 253, 254, 254, 254, 254, 255, 255, 255, 255, 255, 255, 255, 255, 255,
      256
    };
    const uint32_t pv_rcp_lut[254] = {
      2147483648u, 1431655766u, 1073741824u, 858993460u, 715827883u, 613566757u, 536870912u, 477218589u,
      429496730u, 390451573u, 357913942u, 330382100u, 306783379u, 286331154u, 268435456u, 252645136u,
      238609295u, 226050911u, 214748365u, 204522253u, 195225787u, 186737709u, 178956971u, 171798692u,
      165191050u, 159072863u, 153391690u, 148102321u, 143165577u, 138547333u, 134217728u, 130150525u,
      126322568u, 122713352u, 119304648u, 116080198u, 113025456u, 110127367u, 107374183u, 104755300u,
      102261127u, 99882961u, 97612894u, 95443718u, 93368855u, 91382283u, 89478486u, 87652394u,
      85899346u, 84215046u, 82595525u, 81037119u, 79536432u, 78090315u, 76695845u, 75350304u,
      74051161u, 72796056u, 71582789u, 70409300u, 69273667u, 68174085u, 67108864u, 66076420u,
      65075263u, 64103990u, 63161284u, 62245903u, 61356676u, 60492498u, 59652324u, 58835169u,
      58040099u, 57266231u, 56512728u, 55778797u, 55063684u, 54366675u, 53687092u, 53024288u,
      52377650u, 51746594u, 51130564u, 50529028u, 49941481u, 49367441u, 48806447u, 48258060u,
      47721859u, 47197443u, 46684428u, 46182445u, 45691142u, 45210183u, 44739243u, 44278014u,
      43826197u, 43383509u, 42949673u, 42524429u, 42107523u, 41698712u, 41297763u, 40904451u,
      40518560u, 40139882u, 39768216u, 39403370u, 39045158u, 38693400u, 38347923u, 38008561u,
      37675152u, 37347542u, 37025581u, 36709123u, 36398028u, 36092163u, 35791395u, 35495598u,
      35204650u, 34918434u, 34636834u, 34359739u, 34087043u, 33818641u, 33554432u, 33294321u,
      33038210u, 32786010u, 32537632u, 32292988u, 32051995u, 31814573u, 31580642u, 31350127u,
      31122952u, 30899046u, 30678338u, 30460761u, 30246249u, 30034737u, 29826162u, 29620465u,
      29417585u, 29217465u, 29020050u, 28825284u, 28633116u, 28443493u, 28256364u, 28071682u,
      27889399u, 27709467u, 27531842u, 27356480u, 27183338u, 27012373u, 26843546u, 26676816u,
      26512144u, 26349493u, 26188825u, 26030105u, 25873297u, 25718368u, 25565282u, 25414008u,
      25264514u, 25116768u, 24970741u, 24826401u, 24683721u, 24542671u, 24403224u, 24265352u,
      24129030u, 23994231u, 23860930u, 23729102u, 23598722u, 23469767u, 23342214u, 23216040u,
      23091223u, 22967740u, 22845571u, 22724695u, 22605092u, 22486740u, 22369622u, 22253717u,
      22139007u, 22025474u, 21913099u, 21801865u, 21691755u, 21582751u, 21474837u, 21367997u,
      21262215u, 21157475u, 21053762u, 20951060u, 20849356u, 20748635u, 20648882u, 20550083u,
      20452226u, 20355296u, 20259280u, 20164166u, 20069941u, 19976593u, 19884108u, 19792477u,
      19701685u, 19611723u, 19522579u, 19434242u, 19346700u, 19259944u, 19173962u, 19088744u,
      19004281u, 18920561u, 18837576u, 18755316u, 18673771u, 18592933u, 18512791u, 18433337u,
      18354562u, 18276457u, 18199014u, 18122225u, 18046082u, 17970575u, 17895698u, 17821442u,
      17747799u, 17674763u, 17602325u, 17530479u, 17459217u, 17388532u, 17318417u, 17248865u,
      17179870u, 17111424u, 17043522u, 16976156u, 16909321u, 16843010u
    };

    inline uint8_t pv_match_lite(int r, int g, int b)
    {
      return pv_fast_lut[((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4)];
    }

    // Smooth ramps (0..256) so non-matching pixels keep the original path.
    inline int pv_ramp(int x, int lo, int hi)
    {
      if (x <= lo) return 0;
      if (x >= hi) return 256;
      return ((x - lo) * 256) / (hi - lo);
    }

    inline int pv_smooth(int t) { return pv_smooth_lut[t]; }

    inline int pv_div_rcp(int num, int d)
    {
      return static_cast<int>((static_cast<uint64_t>(num) * pv_rcp_lut[d - 2]) >> 32);
    }

    constexpr int pv_mix3(int w0, int c0, int w1, int c1, int w2, int c2)
    {
      return (w0 * c0 + w1 * c1 + w2 * c2 + 50) / 100;
    }

    constexpr int pv_cy_full[3] = {
      pv_mix3(kCyMixG, pv_pal8[3][0], kCyMixB, pv_pal8[4][0], kCyMixW, pv_pal8[1][0]),
      pv_mix3(kCyMixG, pv_pal8[3][1], kCyMixB, pv_pal8[4][1], kCyMixW, pv_pal8[1][1]),
      pv_mix3(kCyMixG, pv_pal8[3][2], kCyMixB, pv_pal8[4][2], kCyMixW, pv_pal8[1][2]),
    };
    constexpr int pv_mg_full[3] = {
      pv_mix3(kMgMixR, pv_pal8[2][0], kMgMixB, pv_pal8[4][0], kMgMixW, pv_pal8[1][0]),
      pv_mix3(kMgMixR, pv_pal8[2][1], kMgMixB, pv_pal8[4][1], kMgMixW, pv_pal8[1][1]),
      pv_mix3(kMgMixR, pv_pal8[2][2], kMgMixB, pv_pal8[4][2], kMgMixW, pv_pal8[1][2]),
    };

    inline int pv_gray_weight(int r, int g, int b, int c)
    {
      if (c >= kGrayChromaHi) return 0;
      const int l = (54 * r + 183 * g + 19 * b + 128) >> 8;
      if (l <= kGrayDarkLo || l >= kGrayHighHi) return 0;
      int wc = 256;
      if (c > kGrayChromaLo) {
        wc = pv_smooth(((kGrayChromaHi - c) * 256) / (kGrayChromaHi - kGrayChromaLo));
      }
      int wl = 256;
      if (l < kGrayDarkHi) wl = pv_smooth(pv_ramp(l, kGrayDarkLo, kGrayDarkHi));
      if (l > kGrayHighLo) {
        wl = (wl * (256 - pv_smooth(pv_ramp(l, kGrayHighLo, kGrayHighHi)))) >> 8;
      }
      return (wc * wl) >> 8;
    }

    inline int pv_magenta_weight(int mx, int mn, int c)
    {
      int w = pv_smooth(pv_ramp(mx, kMgMxLo, kMgMxHi));
      w = (w * pv_smooth(pv_ramp(c, kMgChromaLo, kMgChromaHi))) >> 8;
      if (!w) return 0;
      const int bal = pv_div_rcp(mn * 256 + (mx >> 1), mx);
      w = (w * pv_smooth(pv_ramp(bal, kMgBalLo, kMgBalHi))) >> 8;
      return w;
    }

    enum pv_lobe_t { pv_lobe_none = 0, pv_lobe_cyan = 1, pv_lobe_magenta = 2 };

    inline pv_lobe_t pv_map_lobe(int br, int bg, int bb, int mx, int c,
                           int& tr, int& tg, int& tb, int& gate_out)
    {
      gate_out = 0;
      if (mx <= kMapBrightLo || c <= kMapChromaLo) return pv_lobe_none;
      pv_lobe_t lobe;
      int dir, hi, lo;
      const int gblo = bg < bb ? bg : bb;
      if (gblo > br) {
        lobe = pv_lobe_cyan; lo = gblo; hi = bg > bb ? bg : bb; dir = lo - br;
      } else {
        const int rblo = br < bb ? br : bb;
        if (rblo > bg) { lobe = pv_lobe_magenta; lo = rblo; hi = br > bb ? br : bb; dir = lo - bg; }
        else return pv_lobe_none;
      }
      if (dir * 256 < c * kMapHueLo) return pv_lobe_none;
      if (lo * 256 < hi * kMapBalLo) return pv_lobe_none;
      int gate = pv_smooth(pv_ramp(c, kMapChromaLo, kMapChromaHi));
      gate = (gate * pv_smooth(pv_ramp(mx, kMapBrightLo, kMapBrightHi))) >> 8;
      if (!gate) return pv_lobe_none;
      int u = pv_div_rcp(dir * 256 + (c >> 1), c);
      if (u > 256) u = 256;
      gate = (gate * pv_smooth(pv_ramp(u, kMapHueLo, kMapHueHi))) >> 8;
      int bal = pv_div_rcp(lo * 256 + (hi >> 1), hi);
      if (bal > 256) bal = 256;
      gate = (gate * pv_smooth(pv_ramp(bal, kMapBalLo, kMapBalHi))) >> 8;
      if (!gate) return pv_lobe_none;
      if (lobe == pv_lobe_cyan) {
        tr = (gate * pv_cy_full[0] + (256 - gate) * br + 128) >> 8;
        tg = (gate * pv_cy_full[1] + (256 - gate) * bg + 128) >> 8;
        tb = (gate * pv_cy_full[2] + (256 - gate) * bb + 128) >> 8;
        return pv_lobe_cyan;
      }
      tr = (gate * pv_mg_full[0] + (256 - gate) * br + 128) >> 8;
      tg = (gate * pv_mg_full[1] + (256 - gate) * bg + 128) >> 8;
      tb = (gate * pv_mg_full[2] + (256 - gate) * bb + 128) >> 8;
      gate_out = gate;
      return pv_lobe_magenta;
    }

    inline uint8_t pv_match_lobe(pv_lobe_t lobe, int r, int g, int b)
    {
      const int s1 = pv_coef(1, 0) * (r + g + b) - pv_norm2(1);
      const int s4 = pv_coef(4, 0) * r + pv_coef(4, 1) * g + pv_coef(4, 2) * b - pv_norm2(4);
      if (lobe == pv_lobe_cyan) {
        const int s3 = pv_coef(3, 0) * r + pv_coef(3, 1) * g + pv_coef(3, 2) * b - pv_norm2(3);
        int best_s = s1;
        uint8_t best = 1;
        if (s3 > best_s) { best_s = s3; best = 3; }
        if (s4 > best_s) { best = 4; }
        return best;
      }
      const int s2 = pv_coef(2, 0) * r + pv_coef(2, 1) * g + pv_coef(2, 2) * b - pv_norm2(2);
      int best_s = s1;
      uint8_t best = 1;
      if (s2 > best_s) { best_s = s2; best = 2; }
      if (s4 > best_s) { best = 4; }
      return best;
    }

    template <bool QUALITY>
    inline void pv_apply(int br, int bg, int bb,
                          int32_t qr, int32_t qg, int32_t qb,
                          uint8_t& idx, int32_t& e0, int32_t& e1, int32_t& e2)
    {
      const int mx = br > bg ? (br > bb ? br : bb) : (bg > bb ? bg : bb);
      const int mn = br < bg ? (br < bb ? br : bb) : (bg < bb ? bg : bb);
      const int c = mx - mn;
      int tr = 0, tg = 0, tb = 0;
      int mg_gate = 0;
      const pv_lobe_t lobe = pv_map_lobe(br, bg, bb, mx, c, tr, tg, tb, mg_gate);
      int ar = br, ag = bg, ab = bb;
      if (lobe) {
        ar = tr; ag = tg; ab = tb;
      } else if (c < kGrayChromaHi) {
        const int gw = pv_gray_weight(br, bg, bb, c);
        if (gw) {
          ar = pv_clamp(br + ((gw * kGrayOffR) >> 8));
          ag = pv_clamp(bg + ((gw * kGrayOffG) >> 8));
          ab = pv_clamp(bb + ((gw * kGrayOffB) >> 8));
        }
      }
      if (lobe != pv_lobe_cyan && br > bg && bb > bg) {
        int mw = pv_magenta_weight(mx, br < bb ? br : bb, c);
        if (lobe == pv_lobe_magenta) mw = (mw * (256 - mg_gate)) >> 8;
        if (mw) {
          ar = pv_clamp(ar - ((mw * kMgRDrop) >> 8));
          ab = pv_clamp(ab + ((mw * kMgBAdd) >> 8));
          if (QUALITY) {
            const int keep = 256 - ((mw * kMgFastDamp) >> 8);
            qr = (qr * keep) >> 8;
            qg = (qg * keep) >> 8;
            qb = (qb * keep) >> 8;
          }
        }
      }
      const int r = pv_clamp(ar + qr);
      const int g = pv_clamp(ag + qg);
      const int b = pv_clamp(ab + qb);
      const int best = lobe ? pv_match_lobe(lobe, r, g, b)
                            : (QUALITY ? pv_match_quality(r, g, b, c, br, bg, bb) : pv_match_lite(r, g, b));
      idx = static_cast<uint8_t>(best);
      e0 = r - pv_pal8[best][0];
      e1 = g - pv_pal8[best][1];
      e2 = b - pv_pal8[best][2];
    }

    inline int pv_light(swap565_t c)
    {
      const int r = c.R8(), g = c.G8(), b = c.B8();
      return r > g ? (r > b ? r : b) : (g > b ? g : b);
    }

    // Text protection: exact black/white plus near-neutral (chroma<=16)
    // high-contrast (range>=96) 4-neighbor thin-line edges.
    inline bool pv_text_protect(const swap565_t* up, const swap565_t* row, const swap565_t* dn,
                         int x, int width, bool has_left, bool has_right,
                         int br, int bg, int bb, bool& use_white)
    {
      if (br == 0 && bg == 0 && bb == 0) { use_white = false; return true; }
      if (br == 255 && bg == 255 && bb == 255) { use_white = true; return true; }
      const int mx = br > bg ? (br > bb ? br : bb) : (bg > bb ? bg : bb);
      const int mn = br < bg ? (br < bb ? br : bb) : (bg < bb ? bg : bb);
      if (mx - mn > 16) return false;
      int lmn = mx, lmx = mx;
      if (x > 0 || has_left) {
        const int l = pv_light(row[x - 1]);
        if (l < lmn) lmn = l;
        if (l > lmx) lmx = l;
      }
      if (x + 1 < width || has_right) {
        const int l = pv_light(row[x + 1]);
        if (l < lmn) lmn = l;
        if (l > lmx) lmx = l;
      }
      if (up) {
        const int l = pv_light(up[x]);
        if (l < lmn) lmn = l;
        if (l > lmx) lmx = l;
      }
      if (dn) {
        const int l = pv_light(dn[x]);
        if (l < lmn) lmn = l;
        if (l > lmx) lmx = l;
      }
      if (lmx - lmn < 96) return false;
      use_white = mx >= 128;
      return true;
    }

    struct pv_fs_rows_t {
      const swap565_t* up;
      const swap565_t* row;
      const swap565_t* dn;
      int width;
      bool has_left;
      bool has_right;
    };

    struct pv_quality_policy {
      static inline bool match(const pv_fs_rows_t&, int, int br, int bg, int bb,
                               int32_t qr, int32_t qg, int32_t qb,
                               uint8_t& idx, int32_t& e0, int32_t& e1, int32_t& e2)
      {
        pv_apply<true>(br, bg, bb, qr, qg, qb, idx, e0, e1, e2);
        return false;
      }
    };

    struct pv_fast_policy {
      static inline bool match(const pv_fs_rows_t&, int, int br, int bg, int bb,
                               int32_t qr, int32_t qg, int32_t qb,
                               uint8_t& idx, int32_t& e0, int32_t& e1, int32_t& e2)
      {
        pv_apply<false>(br, bg, bb, qr, qg, qb, idx, e0, e1, e2);
        return false;
      }
    };

    struct pv_text_policy {
      static inline bool match(const pv_fs_rows_t& ctx, int x, int br, int bg, int bb,
                               int32_t qr, int32_t qg, int32_t qb,
                               uint8_t& idx, int32_t& e0, int32_t& e1, int32_t& e2)
      {
        bool use_white = false;
        if (pv_text_protect(ctx.up, ctx.row, ctx.dn, x, ctx.width, ctx.has_left, ctx.has_right, br, bg, bb, use_white)) {
          idx = use_white ? 1 : 0;
          e0 = e1 = e2 = 0;
          return true;
        }
        pv_apply<false>(br, bg, bb, qr, qg, qb, idx, e0, e1, e2);
        return false;
      }
    };

    // Single-row int16 serpentine error-diffusion core.
    // diffusion_full: 4-tap (7h+3b+5u+a)/16 (epd_quality).
    // diffusion_simple: 2-tap (3h+5u)>>3 (epd_fast/epd_text).
    // Isolated rows split error between the next two pixels in scan order.
    enum pv_diffusion_t { diffusion_full, diffusion_simple, diffusion_horizontal };

    template <pv_diffusion_t MODE>
    inline int32_t pv_fs_diffuse(int32_t h, int32_t b, int32_t u, int32_t a)
    {
      if (MODE == diffusion_horizontal) return (h + b) / 2;
      if (MODE == diffusion_full) return (7 * h + 3 * b + 5 * u + a) / 16;
      return (3 * h + 5 * u) >> 3;
    }

    inline uint8_t pv_nearest_wire(swap565_t c)
    {
      return pv_match_original(c.R8(), c.G8(), c.B8());
    }

    inline uint32_t pv_full_mask(uint_fast16_t count)
    {
      return count >= 32 ? 0xFFFFFFFFu : ((1u << count) - 1u);
    }

    inline void pv_write_code(uint8_t* dst, int x, uint8_t code);

    template <typename Policy, pv_diffusion_t MODE, bool REVERSE>
    void pv_fs_scan_row(uint8_t* panel, size_t stride, int px0, int py0, int sx, int sy,
                        const pv_fs_rows_t& rows, int16_t* err)
    {
      const int w = rows.width;
      if (w <= 0) return;
      const int xstep = REVERSE ? -1 : 1;
      const int xend = REVERSE ? -1 : w;
      int x = REVERSE ? w - 1 : 0;
      int16_t* q = err + 3 + (REVERSE ? static_cast<size_t>(x) * 3 : 0);
      const int qstep = REVERSE ? -3 : 3;
      const int row_step = sy * static_cast<int>(stride);
      const int dst_step = row_step * xstep;
      const int px_step = sx * xstep;
      int px = px0 + x * sx;
      int py = py0 + x * sy;
      uint8_t* dst_row = panel + size_t(py) * stride;
      int32_t h0 = 0, h1 = 0, h2 = 0;
      int32_t b0 = 0, b1 = 0, b2 = 0;
      while (true) {
        const int u0 = q[0], u1 = q[1], u2 = q[2];
        int a0 = 0, a1 = 0, a2 = 0;
        if (MODE == diffusion_full) {
          a0 = q[qstep]; a1 = q[qstep + 1]; a2 = q[qstep + 2];
        }
        const int32_t qr = pv_fs_diffuse<MODE>(h0, b0, u0, a0);
        const int32_t qg = pv_fs_diffuse<MODE>(h1, b1, u1, a1);
        const int32_t qb = pv_fs_diffuse<MODE>(h2, b2, u2, a2);
        const swap565_t c = rows.row[x];
        uint8_t idx;
        int32_t e0, e1, e2;
        const bool iso = Policy::match(rows, x, c.R8(), c.G8(), c.B8(), qr, qg, qb, idx, e0, e1, e2);
        pv_write_code(dst_row, px, pv_pal_wire[idx]);
        if (iso) {
          q[0] = q[1] = q[2] = 0;
          b0 = b1 = b2 = 0;
          h0 = h1 = h2 = 0;
        } else {
          q[0] = static_cast<int16_t>(e0);
          q[1] = static_cast<int16_t>(e1);
          q[2] = static_cast<int16_t>(e2);
          if (MODE == diffusion_horizontal) {
            b0 = h0; b1 = h1; b2 = h2;
          } else {
            b0 = u0; b1 = u1; b2 = u2;
          }
          h0 = e0; h1 = e1; h2 = e2;
        }
        x += xstep;
        if (x == xend) break;
        q += qstep;
        dst_row += dst_step;
        px += px_step;
      }
    }

    template <typename Policy, pv_diffusion_t MODE>
    void pv_fs_process_row(uint8_t* panel, size_t stride, int px0, int py0, int sx, int sy,
                           const pv_fs_rows_t& rows, int y, int16_t* err)
    {
      if (!rows.up && !rows.dn) {
        if (y & 1) pv_fs_scan_row<Policy, diffusion_horizontal, true>(panel, stride, px0, py0, sx, sy, rows, err);
        else       pv_fs_scan_row<Policy, diffusion_horizontal, false>(panel, stride, px0, py0, sx, sy, rows, err);
      } else if (!(y & 1)) {
        pv_fs_scan_row<Policy, MODE, false>(panel, stride, px0, py0, sx, sy, rows, err);
      } else {
        pv_fs_scan_row<Policy, MODE, true>(panel, stride, px0, py0, sx, sy, rows, err);
      }
    }

    inline void pv_write_half(uint8_t& pair, bool odd, uint8_t code)
    {
      pair = odd ? ((pair & 0xf0) | code) : ((pair & 0x0f) | (code << 4));
    }

    inline void pv_write_code(uint8_t* dst, int x, uint8_t code)
    {
      pv_write_half(dst[x >> 1], (x & 1) != 0, code);
    }

    // Fetch a row chunk while preserving transparency gaps for per-pixel fallback.
    uint32_t pv_fetch_chunk(pixelcopy_t* pc, swap565_t* colors, uint32_t count)
    {
      uint32_t mask = 0;
      uint32_t pos = 0;
      while (pos < count) {
        const uint32_t end = pc->fp_copy(colors, pos, count, pc);
        for (uint32_t i = pos; i < end; ++i) mask |= 1u << i;
        pos = end;
        if (pos < count) {
          if (!pc->fp_skip) break;
          const uint32_t next = pc->fp_skip(pos, count, pc);
          if (next <= pos) break;
          pos = next;
        }
      }
      return mask;
    }

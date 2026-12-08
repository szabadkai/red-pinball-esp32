#include "gfx_canvas.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <string.h>

static constexpr float PI_F = 3.14159265f;
static constexpr float TWO_PI_F = 6.28318530f;

static constexpr int TRIG_N = 512;
static constexpr int TRIG_MASK = TRIG_N - 1;
static float g_sinLut[TRIG_N];

static inline float fastSin(float rad) {
    int idx = (int)(rad * (TRIG_N / TWO_PI_F));
    return g_sinLut[idx & TRIG_MASK];
}

static inline float fastCos(float rad) {
    int idx = (int)(rad * (TRIG_N / TWO_PI_F)) + (TRIG_N >> 2);
    return g_sinLut[idx & TRIG_MASK];
}

static const uint8_t FONT5X7[64][5] = {
    {0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x5F,0x00,0x00},
    {0x00,0x07,0x00,0x07,0x00}, {0x14,0x7F,0x14,0x7F,0x14},
    {0x24,0x2A,0x7F,0x2A,0x12}, {0x23,0x13,0x08,0x64,0x62},
    {0x36,0x49,0x55,0x22,0x50}, {0x00,0x05,0x03,0x00,0x00},
    {0x00,0x1C,0x22,0x41,0x00}, {0x00,0x41,0x22,0x1C,0x00},
    {0x14,0x08,0x3E,0x08,0x14}, {0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00}, {0x08,0x08,0x08,0x08,0x08},
    {0x00,0x60,0x60,0x00,0x00}, {0x20,0x10,0x08,0x04,0x02},
    {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00},
    {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31},
    {0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39},
    {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E},
    {0x00,0x36,0x36,0x00,0x00}, {0x00,0x56,0x36,0x00,0x00},
    {0x08,0x14,0x22,0x41,0x00}, {0x14,0x14,0x14,0x14,0x14},
    {0x00,0x41,0x22,0x14,0x08}, {0x02,0x01,0x51,0x09,0x06},
    {0x32,0x49,0x79,0x41,0x3E}, {0x7E,0x11,0x11,0x11,0x7E},
    {0x7F,0x49,0x49,0x49,0x36}, {0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C}, {0x7F,0x49,0x49,0x49,0x41},
    {0x7F,0x09,0x09,0x09,0x01}, {0x3E,0x41,0x49,0x49,0x7A},
    {0x7F,0x08,0x08,0x08,0x7F}, {0x00,0x41,0x7F,0x41,0x00},
    {0x20,0x40,0x41,0x3F,0x01}, {0x7F,0x08,0x14,0x22,0x41},
    {0x7F,0x40,0x40,0x40,0x40}, {0x7F,0x02,0x0C,0x02,0x7F},
    {0x7F,0x04,0x08,0x10,0x7F}, {0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06}, {0x3E,0x41,0x51,0x21,0x5E},
    {0x7F,0x09,0x19,0x29,0x46}, {0x46,0x49,0x49,0x49,0x31},
    {0x01,0x01,0x7F,0x01,0x01}, {0x3F,0x40,0x40,0x40,0x3F},
    {0x1F,0x20,0x40,0x20,0x1F}, {0x3F,0x40,0x38,0x40,0x3F},
    {0x63,0x14,0x08,0x14,0x63}, {0x07,0x08,0x70,0x08,0x07},
    {0x61,0x51,0x49,0x45,0x43}, {0x00,0x7F,0x41,0x41,0x00},
    {0x02,0x04,0x08,0x10,0x20}, {0x00,0x41,0x41,0x7F,0x00},
    {0x04,0x02,0x01,0x02,0x04}, {0x40,0x40,0x40,0x40,0x40},
};

static inline uint16_t darken50BE(uint16_t dstBE) {
    uint16_t d = (uint16_t)((dstBE << 8) | (dstBE >> 8));
    d = (uint16_t)((d >> 1) & 0x7BEF);
    return (uint16_t)((d << 8) | (d >> 8));
}

static inline uint16_t blend50BE(uint16_t dstBE, uint16_t srcBE) {
    uint16_t d = (uint16_t)((dstBE << 8) | (dstBE >> 8));
    uint16_t s = (uint16_t)((srcBE << 8) | (srcBE >> 8));
    uint16_t out = (uint16_t)(((d & 0xF7DE) >> 1) + ((s & 0xF7DE) >> 1));
    return (uint16_t)((out << 8) | (out >> 8));
}

static inline uint32_t hash2d(int x, int y) {
    uint32_t h = (uint32_t)(x * 374761393 + y * 668265263);
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

bool GfxCanvas::begin() {
    for (int i = 0; i < TRIG_N; ++i) {
        g_sinLut[i] = sinf((float)i * TWO_PI_F / (float)TRIG_N);
    }

    size_t fbBytes = CANVAS_W * CANVAS_H * sizeof(uint16_t);
    _fb[0] = (uint16_t*)heap_caps_malloc(fbBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    _fb[1] = (uint16_t*)heap_caps_malloc(fbBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!_fb[0]) _fb[0] = (uint16_t*)heap_caps_malloc(fbBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!_fb[1]) _fb[1] = (uint16_t*)heap_caps_malloc(fbBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    _bg = (uint16_t*)heap_caps_malloc(fbBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!_bg) _bg = (uint16_t*)heap_caps_malloc(fbBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    if (!_fb[0] || !_fb[1] || !_bg) return false;

    Serial.printf("[GFX] 195x195 buffers: fb0=%s fb1=%s bg=%s\n",
                  esp_ptr_internal(_fb[0]) ? "SRAM" : "PSRAM",
                  esp_ptr_internal(_fb[1]) ? "SRAM" : "PSRAM",
                  esp_ptr_internal(_bg)    ? "SRAM" : "PSRAM");

    const int R = CANVAS_R;
    const int R2 = R * R;
    for (int y = 0; y < CANVAS_H; ++y) {
        int dy = y - CANVAS_CY;
        int rem = R2 - dy * dy;
        if (rem < 0) {
            _rowSpanMin[y] = CANVAS_W;
            _rowSpanMax[y] = 0;
        } else {
            int dx = (int)sqrtf((float)rem);
            int x0 = CANVAS_CX - dx;
            int x1 = CANVAS_CX + dx;
            if (x0 < 0) x0 = 0;
            if (x1 >= CANVAS_W) x1 = CANVAS_W - 1;
            _rowSpanMin[y] = (uint16_t)x0;
            _rowSpanMax[y] = (uint16_t)x1;
        }
    }

    buildPinballTableBackground();
    memcpy(_fb[0], _bg, fbBytes);
    memcpy(_fb[1], _bg, fbBytes);
    _backIdx = 0;
    _cur = _fb[0];
    return true;
}

void GfxCanvas::buildPinballTableBackground() {
    memset(_bg, 0, CANVAS_W * CANVAS_H * sizeof(uint16_t));

    // Gothic velvet-plum & antique-brass circular pinball table!
    for (int y = 0; y < CANVAS_H; ++y) {
        int x0 = _rowSpanMin[y];
        int x1 = _rowSpanMax[y];
        if (x0 > x1) continue;
        float dy = (float)(y - CANVAS_CY);

        for (int x = x0; x <= x1; ++x) {
            float dx = (float)(x - CANVAS_CX);
            float dist = sqrtf(dx * dx + dy * dy);
            float ang = atan2f(dy, dx);
            if (ang < 0) ang += TWO_PI_F;

            uint32_t h = hash2d(x, y);

            // Base midnight-plum tabletop radial gradient
            float t = dist / 86.0f;
            if (t > 1.0f) t = 1.0f;
            uint8_t r = (uint8_t)(30 - t * 18);
            uint8_t g = (uint8_t)(20 - t * 11);
            uint8_t b = (uint8_t)(42 - t * 22);

            // Subtle gothic compass star rays in the playfield
            if (dist > 14.0f && dist < 76.0f) {
                float ray = fabsf(sinf(ang * 4.0f));
                if (ray < 0.032f) {
                    r += 10; g += 8; b += 14;
                }
            }

            // Center gothic medallion floor (r < 24)
            if (dist < 24.0f) {
                float ct = 1.0f - dist / 24.0f;
                r += (uint8_t)(ct * 16);
                g += (uint8_t)(ct * 8);
                b += (uint8_t)(ct * 14);
                // Subtle checkered inlaid diamond floor
                if (((x + y) & 3) == 0 && ((x - y) & 3) == 0) {
                    r += 8; g += 6; b += 10;
                }
            }

            // Concentric antique-brass pinball scoring rings
            if (fabsf(dist - 24.5f) < 0.8f || fabsf(dist - 50.5f) < 0.8f) {
                r = 82; g = 64; b = 46;
            }

            // Red's curved paddle rail track groove (r = 78..85)
            if (dist >= 77.5f && dist <= 85.5f) {
                r = 12; g = 10; b = 18;
                if (fabsf(dist - 81.5f) < 0.65f) {
                    // Subtle brass guide rail right under the paddle
                    r = 56; g = 40; b = 34;
                }
            }

            // Dark outer pinball drain gutter (r > 85.5)
            if (dist > 85.5f) {
                r = 7; g = 6; b = 12;
                if (dist >= 92.5f && dist <= 96.5f) {
                    // 24 antique-bronze bezel ticks echoing the physical encoder wheel
                    float tickPhase = fmodf(ang * 24.0f / TWO_PI_F, 1.0f);
                    if (tickPhase < 0.085f || tickPhase > 0.915f) {
                        r = 74; g = 56; b = 48;
                    } else if (dist >= 95.5f) {
                        r = 36; g = 24; b = 30;
                    }
                }
            } else if ((h & 0x3F) == 0) {
                // Fine starlight / velvet grain sparkle
                r += 6; g += 5; b += 8;
            }

            _bg[y * CANVAS_W + x] = rgb565BE(r, g, b);
        }
    }
}

void GfxCanvas::restoreBackground(int shakeX, int shakeY) {
    if (shakeX == 0 && shakeY == 0) {
        memcpy(_cur, _bg, CANVAS_W * CANVAS_H * sizeof(uint16_t));
        return;
    }
    memset(_cur, 0, CANVAS_W * CANVAS_H * sizeof(uint16_t));
    for (int y = 0; y < CANVAS_H; ++y) {
        int sy = y - shakeY;
        if (sy < 0 || sy >= CANVAS_H) continue;
        int x0 = _rowSpanMin[y];
        int x1 = _rowSpanMax[y];
        if (x0 > x1) continue;
        int sx0 = x0 - shakeX;
        int sx1 = x1 - shakeX;
        if (sx0 < 0) { x0 -= sx0; sx0 = 0; }
        if (sx1 >= CANVAS_W) { x1 -= (sx1 - (CANVAS_W - 1)); }
        int cnt = x1 - x0 + 1;
        if (cnt > 0) {
            memcpy(&_cur[y * CANVAS_W + x0], &_bg[sy * CANVAS_W + sx0], (size_t)cnt * sizeof(uint16_t));
        }
    }
}

void GfxCanvas::putPixel(int x, int y, uint16_t colBE) {
    if ((unsigned)x >= CANVAS_W || (unsigned)y >= CANVAS_H) return;
    if (x < _rowSpanMin[y] || x > _rowSpanMax[y]) return;
    _cur[y * CANVAS_W + x] = colBE;
}

void GfxCanvas::putPixelBlend50(int x, int y, uint16_t colBE) {
    if ((unsigned)x >= CANVAS_W || (unsigned)y >= CANVAS_H) return;
    if (x < _rowSpanMin[y] || x > _rowSpanMax[y]) return;
    uint16_t& dst = _cur[y * CANVAS_W + x];
    dst = blend50BE(dst, colBE);
}

void GfxCanvas::fillRect(int x, int y, int w, int h, uint16_t colBE) {
    int y0 = y < 0 ? 0 : y;
    int y1 = (y + h > CANVAS_H) ? CANVAS_H : (y + h);
    for (int ry = y0; ry < y1; ++ry) {
        int rx0 = x;
        int rx1 = x + w - 1;
        if (rx0 < _rowSpanMin[ry]) rx0 = _rowSpanMin[ry];
        if (rx1 > _rowSpanMax[ry]) rx1 = _rowSpanMax[ry];
        if (rx0 > rx1) continue;
        uint16_t* row = &_cur[ry * CANVAS_W];
        for (int rx = rx0; rx <= rx1; ++rx) row[rx] = colBE;
    }
}

void GfxCanvas::fillCircle(int cx, int cy, int r, uint16_t colBE) {
    int r2 = r * r;
    int y0 = cy - r; if (y0 < 0) y0 = 0;
    int y1 = cy + r; if (y1 >= CANVAS_H) y1 = CANVAS_H - 1;
    for (int y = y0; y <= y1; ++y) {
        int dy = y - cy;
        int rem = r2 - dy * dy;
        if (rem < 0) continue;
        int dxMax = (int)sqrtf((float)rem);
        int x0 = cx - dxMax;
        int x1 = cx + dxMax;
        if (x0 < _rowSpanMin[y]) x0 = _rowSpanMin[y];
        if (x1 > _rowSpanMax[y]) x1 = _rowSpanMax[y];
        uint16_t* row = &_cur[y * CANVAS_W];
        for (int x = x0; x <= x1; ++x) row[x] = colBE;
    }
}

void GfxCanvas::drawCircleRing(int cx, int cy, int r, int thickness, uint16_t colBE) {
    if (r <= 0 || thickness <= 0) return;
    int steps = (int)(r * 6.6f) + 12;
    float dAng = TWO_PI_F / (float)steps;
    int rIn = r - thickness / 2;
    int rOut = rIn + thickness - 1;
    if (rIn < 0) rIn = 0;
    for (int i = 0; i < steps; ++i) {
        float a = dAng * i;
        float ca = fastCos(a);
        float sa = fastSin(a);
        for (int rr = rIn; rr <= rOut; ++rr) {
            putPixel(cx + (int)(ca * rr + 0.5f), cy + (int)(sa * rr + 0.5f), colBE);
        }
    }
}

void GfxCanvas::drawLine(int x0, int y0, int x1, int y1, uint16_t colBE, bool dashed) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    int step = 0;
    while (true) {
        if (!dashed || ((step >> 1) & 1) == 0) {
            putPixel(x0, y0, colBE);
        }
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
        step++;
    }
}

void GfxCanvas::fillEllipseShadow(int cx, int cy, int rx, int ry) {
    if (rx <= 0 || ry <= 0) return;
    int y0 = cy - ry; if (y0 < 0) y0 = 0;
    int y1 = cy + ry; if (y1 >= CANVAS_H) y1 = CANVAS_H - 1;
    float invRx2 = 1.0f / (float)(rx * rx);
    float invRy2 = 1.0f / (float)(ry * ry);
    for (int y = y0; y <= y1; ++y) {
        float fy = (float)(y - cy);
        float termY = fy * fy * invRy2;
        if (termY >= 1.0f) continue;
        int dxMax = (int)sqrtf((1.0f - termY) / invRx2);
        int x0 = cx - dxMax; if (x0 < _rowSpanMin[y]) x0 = _rowSpanMin[y];
        int x1 = cx + dxMax; if (x1 > _rowSpanMax[y]) x1 = _rowSpanMax[y];
        uint16_t* row = &_cur[y * CANVAS_W];
        for (int x = x0; x <= x1; ++x) row[x] = darken50BE(row[x]);
    }
}

void GfxCanvas::drawArcThick(float rInner, float rOuter, float angStart, float angEnd, uint16_t colBE) {
    float span = angEnd - angStart;
    if (span <= 0.001f) return;
    if (span > TWO_PI_F) span = TWO_PI_F;
    float rMid = 0.5f * (rInner + rOuter);
    int steps = (int)(span * rMid * 1.35f) + 2;
    int radSteps = (int)(rOuter - rInner) + 1;
    if (radSteps < 1) radSteps = 1;
    float dAng = span / (float)steps;
    float dRad = (rOuter - rInner) / (float)radSteps;
    for (int i = 0; i <= steps; ++i) {
        float a = angStart + dAng * i;
        float ca = fastCos(a);
        float sa = fastSin(a);
        for (int k = 0; k <= radSteps; ++k) {
            float r = rInner + dRad * k;
            putPixel(CANVAS_CX + (int)(ca * r + 0.5f), CANVAS_CY + (int)(sa * r + 0.5f), colBE);
        }
    }
}

void GfxCanvas::drawArcBlend50(float rInner, float rOuter, float angStart, float angEnd, uint16_t colBE) {
    float span = angEnd - angStart;
    if (span <= 0.001f) return;
    if (span > TWO_PI_F) span = TWO_PI_F;
    float rMid = 0.5f * (rInner + rOuter);
    int steps = (int)(span * rMid * 1.15f) + 2;
    int radSteps = (int)(rOuter - rInner) + 1;
    if (radSteps < 1) radSteps = 1;
    float dAng = span / (float)steps;
    float dRad = (rOuter - rInner) / (float)radSteps;
    for (int i = 0; i <= steps; ++i) {
        float a = angStart + dAng * i;
        float ca = fastCos(a);
        float sa = fastSin(a);
        for (int k = 0; k <= radSteps; ++k) {
            float r = rInner + dRad * k;
            putPixelBlend50(CANVAS_CX + (int)(ca * r + 0.5f), CANVAS_CY + (int)(sa * r + 0.5f), colBE);
        }
    }
}

void GfxCanvas::drawSprite(SpriteId id, uint8_t frameIdx, int centerX, int centerY,
                           int scale, bool flipX, bool whiteFlash, bool redTint) {
    const SpriteSheet& sh = SPRITE_SHEETS[id];
    if (frameIdx >= sh.frameCount) frameIdx = 0;

    const FrameBBox& bb = sh.frames[frameIdx];
    const uint8_t* framePix = sh.pixels + ((size_t)frameIdx * sh.w * sh.h);
    const uint16_t* pal = sh.palette;

    int dstW = sh.w * scale;
    int dstH = sh.h * scale;
    int topLeftX = centerX - (dstW >> 1);
    int topLeftY = centerY - (dstH >> 1);

    const uint16_t flashCol = rgb565BE(255, 250, 240);
    const uint16_t tintCol  = rgb565BE(255, 70, 70);

    if (scale == 1) {
        for (int sy = bb.y0; sy <= bb.y1; ++sy) {
            int py = topLeftY + sy;
            if ((unsigned)py >= CANVAS_H) continue;
            int mn = _rowSpanMin[py], mx = _rowSpanMax[py];
            uint16_t* row = &_cur[py * CANVAS_W];
            const uint8_t* srcRow = framePix + sy * sh.w;
            if (!flipX) {
                for (int sx = bb.x0; sx <= bb.x1; ++sx) {
                    uint8_t idx = srcRow[sx];
                    if (idx == 0) continue;
                    int px = topLeftX + sx;
                    if (px >= mn && px <= mx) {
                        uint16_t col = whiteFlash ? flashCol : pal[idx];
                        if (!whiteFlash && redTint) col = blend50BE(col, tintCol);
                        row[px] = col;
                    }
                }
            } else {
                int flipBase = topLeftX + sh.w - 1;
                for (int sx = bb.x0; sx <= bb.x1; ++sx) {
                    uint8_t idx = srcRow[sx];
                    if (idx == 0) continue;
                    int px = flipBase - sx;
                    if (px >= mn && px <= mx) {
                        uint16_t col = whiteFlash ? flashCol : pal[idx];
                        if (!whiteFlash && redTint) col = blend50BE(col, tintCol);
                        row[px] = col;
                    }
                }
            }
        }
        return;
    }

    for (int sy = bb.y0; sy <= bb.y1; ++sy) {
        const uint8_t* srcRow = framePix + sy * sh.w;
        int pyBase = topLeftY + sy * scale;
        if (pyBase + scale <= 0 || pyBase >= CANVAS_H) continue;
        for (int sx = bb.x0; sx <= bb.x1; ++sx) {
            uint8_t idx = srcRow[sx];
            if (idx == 0) continue;
            uint16_t col = whiteFlash ? flashCol : pal[idx];
            if (!whiteFlash && redTint) col = blend50BE(col, tintCol);
            int drawSx = flipX ? (sh.w - 1 - sx) : sx;
            int pxBase = topLeftX + drawSx * scale;
            for (int dy = 0; dy < scale; ++dy) {
                int py = pyBase + dy;
                if ((unsigned)py >= CANVAS_H) continue;
                int mn = _rowSpanMin[py], mx = _rowSpanMax[py];
                uint16_t* row = &_cur[py * CANVAS_W];
                for (int dx = 0; dx < scale; ++dx) {
                    int px = pxBase + dx;
                    if (px >= mn && px <= mx) row[px] = col;
                }
            }
        }
    }
}

void GfxCanvas::drawText(int x, int y, const char* txt, uint16_t colBE, int scale, bool shadow) {
    const uint16_t shadowCol = rgb565BE(8, 6, 12);
    int cx = x;
    while (*txt) {
        char ch = *txt++;
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
        if (ch < 32 || ch > 95) ch = ' ';
        const uint8_t* glyph = FONT5X7[ch - 32];
        for (int col = 0; col < 5; ++col) {
            uint8_t bits = glyph[col];
            if (!bits) continue;
            for (int row = 0; row < 7; ++row) {
                if (bits & (1 << row)) {
                    int px = cx + col * scale;
                    int py = y + row * scale;
                    if (scale == 1) {
                        if (shadow) putPixel(px + 1, py + 1, shadowCol);
                        putPixel(px, py, colBE);
                    } else {
                        if (shadow) fillRect(px + scale, py + scale, scale, scale, shadowCol);
                        fillRect(px, py, scale, scale, colBE);
                    }
                }
            }
        }
        cx += 6 * scale;
    }
}

void GfxCanvas::drawTextCentered(int cx, int y, const char* txt, uint16_t colBE, int scale, bool shadow) {
    int len = (int)strlen(txt);
    if (len == 0) return;
    int w = len * 6 * scale - scale;
    drawText(cx - w / 2, y, txt, colBE, scale, shadow);
}

void GfxCanvas::drawHeart(int cx, int cy, uint16_t colBE) {
    static const uint8_t HEART[6] = {
        0b0110110, 0b1111111, 0b1111111, 0b0111110, 0b0011100, 0b0001000
    };
    int ox = cx - 3, oy = cy - 3;
    for (int r = 0; r < 6; ++r) {
        for (int c = 0; c < 7; ++c) {
            if (HEART[r] & (1 << (6 - c))) putPixel(ox + c, oy + r, colBE);
        }
    }
}

#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "pin_config.h"
#include "sprites_data.h"

static inline constexpr uint16_t rgb565BE(uint8_t r, uint8_t g, uint8_t b) {
    uint16_t v = ((uint16_t)(r & 0xF8) << 8) | ((uint16_t)(g & 0xFC) << 3) | (b >> 3);
    return (uint16_t)((v << 8) | (v >> 8));
}

class GfxCanvas {
public:
    bool begin();

    uint16_t* backBuffer() { return _fb[_backIdx]; }
    void swapBuffers() { _backIdx = 1 - _backIdx; _cur = _fb[_backIdx]; }

    void restoreBackground(int shakeX, int shakeY);
    void putPixel(int x, int y, uint16_t colBE);
    void putPixelBlend50(int x, int y, uint16_t colBE);
    void fillRect(int x, int y, int w, int h, uint16_t colBE);
    void fillCircle(int cx, int cy, int r, uint16_t colBE);
    void drawCircleRing(int cx, int cy, int r, int thickness, uint16_t colBE);
    void drawLine(int x0, int y0, int x1, int y1, uint16_t colBE, bool dashed = false);
    void fillEllipseShadow(int cx, int cy, int rx, int ry);

    void drawArcThick(float rInner, float rOuter, float angStart, float angEnd, uint16_t colBE);
    void drawArcBlend50(float rInner, float rOuter, float angStart, float angEnd, uint16_t colBE);

    void drawSprite(SpriteId id, uint8_t frameIdx, int centerX, int centerY,
                    int scale, bool flipX, bool whiteFlash = false, bool redTint = false);

    void drawText(int x, int y, const char* txt, uint16_t colBE, int scale = 1, bool shadow = true);
    void drawTextCentered(int cx, int y, const char* txt, uint16_t colBE, int scale = 1, bool shadow = true);
    void drawHeart(int cx, int cy, uint16_t colBE);

private:
    void buildPinballTableBackground();

    uint16_t* _fb[2] = {nullptr, nullptr};
    uint16_t* _cur = nullptr;
    uint16_t* _bg = nullptr;
    int _backIdx = 0;

    uint16_t _rowSpanMin[CANVAS_H];
    uint16_t _rowSpanMax[CANVAS_H];
};

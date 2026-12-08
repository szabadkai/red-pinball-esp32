#pragma once
#include <stdint.h>

// Auto-generated lossless indexed sprite sheets for Red's Briar Pinball

enum SpriteId : uint8_t {
    SPR_RED = 0,
    SPR_BRAMBLE = 1,
    SPR_MUSHROOM = 2,
    SPR_WISP = 3,
    SPR_WOLF = 4,
    SPR_CROW = 5,
    SPR_TREE = 6,
    SPR_BOAR = 7,
    SPR_TOLLKEEPER = 8,
    SPR_BELL_WIDOW = 9,
    SPR_WOLF_BOSS = 10,
    SPR_COUNT = 11
};

enum AnimId : uint8_t {
    ANIM_IDLE = 0,
    ANIM_RUN = 1,
    ANIM_ATTACK = 2,
    ANIM_SPECIAL = 3,
    ANIM_HIT = 4,
    ANIM_DEATH = 5,
    ANIM_COUNT = 6
};

struct AnimRange { uint8_t first; uint8_t count; };
struct FrameBBox { uint8_t x0, y0, x1, y1; uint16_t durationMs; };
struct SpriteSheet {
    uint8_t w;
    uint8_t h;
    uint8_t frameCount;
    uint8_t palCount;
    const uint16_t* palette;
    const uint8_t* pixels;
    const FrameBBox* frames;
    AnimRange anims[ANIM_COUNT];
};

extern const SpriteSheet SPRITE_SHEETS[SPR_COUNT];

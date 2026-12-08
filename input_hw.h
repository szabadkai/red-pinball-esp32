#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "display_qspi.h"

enum class TouchType : uint8_t {
    NONE     = 0,
    CST816D  = 1,
    CHSC5816 = 2
};

enum class SfxId : uint8_t {
    NONE = 0,
    PADDLE,
    POWER_SLAM,
    BUMPER,
    BRICK_BREAK,
    BOSS_HIT,
    POWERUP,
    BALL_LOST,
    STAGE_CLEAR,
    BOSS_WARN,
    GAME_OVER,
    START
};

struct InputState {
    int32_t encoderDelta; // Quadrature half-steps (+CW, -CCW), 2 = 1 detent

    bool btnDown;
    bool btnJustPressed;
    bool btnJustReleased;
    uint32_t btnHoldMs;

    bool touchDown;
    bool touchJustPressed;
    bool touchJustReleased;
    int16_t touchX;
    int16_t touchY;
};

class InputHardware {
public:
    struct ToneStep { uint16_t freq; uint16_t durMs; uint8_t duty; };

    PanelDriver begin();
    void poll(InputState& out);
    void playSfx(SfxId sfx, int comboStep = 0);
    void updateAudio();
    TouchType touchType() const { return _touchType; }
    uint8_t touchChipId() const { return _chipId; }

private:
    bool readCst816(bool& down, int16_t& x, int16_t& y);
    bool readChsc5816(bool& down, int16_t& x, int16_t& y);

    TouchType _touchType = TouchType::NONE;
    uint8_t _chipId = 0;

    bool _prevBtnRaw = false;
    bool _btnStable = false;
    uint32_t _btnDebounceMs = 0;
    uint32_t _btnPressStartMs = 0;

    bool _prevTouchDown = false;
    int16_t _lastTouchX = 195;
    int16_t _lastTouchY = 195;
    uint32_t _lastTouchPollMs = 0;

    ToneStep _dynSeq[6];
    const ToneStep* _sfxSeq = nullptr;
    uint8_t _sfxLen = 0;
    uint8_t _sfxIdx = 0;
    uint32_t _sfxNextMs = 0;
    uint8_t _sfxPrio = 0;
};

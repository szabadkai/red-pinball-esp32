#include "input_hw.h"
#include "pin_config.h"
#include <Arduino.h>
#include <Wire.h>

static portMUX_TYPE g_encMux = portMUX_INITIALIZER_UNLOCKED;
static volatile int32_t g_encAccum = 0;
static volatile uint8_t g_encPrev = 0;
static volatile bool g_touchIrq = false;

static const int8_t QUAD_LUT[16] = {
     0, -1, +1,  0,
    +1,  0,  0, -1,
    -1,  0,  0, +1,
     0, +1, -1,  0
};

static void IRAM_ATTR isrEncoder() {
    uint8_t curr = (uint8_t)((digitalRead(KNOB_DATA_A) << 1) | digitalRead(KNOB_DATA_B));
    int8_t d = QUAD_LUT[(g_encPrev << 2) | curr];
    if (d != 0) g_encAccum += d;
    g_encPrev = curr;
}

static void IRAM_ATTR isrTouch() {
    g_touchIrq = true;
}

// Musical pentatonic scale for escalating pinball bumper combos!
static const uint16_t COMBO_NOTES[10] = {
    523, 587, 659, 784, 880, 1046, 1175, 1318, 1568, 1760
};

static const InputHardware::ToneStep SFX_PADDLE[] = {
    {330, 22, 22}, {440, 24, 18}
};
static const InputHardware::ToneStep SFX_POWER_SLAM[] = {
    {523, 25, 28}, {784, 30, 28}, {1175, 48, 26}
};
static const InputHardware::ToneStep SFX_BOSS_HIT[] = {
    {220, 45, 34}, {311, 40, 28}, {196, 60, 26}
};
static const InputHardware::ToneStep SFX_POWERUP[] = {
    {659, 38, 22}, {880, 38, 24}, {1175, 45, 24}, {1568, 75, 26}
};
static const InputHardware::ToneStep SFX_BALL_LOST[] = {
    {330, 75, 28}, {247, 85, 28}, {175, 130, 26}
};
static const InputHardware::ToneStep SFX_STAGE_CLEAR[] = {
    {523, 55, 22}, {659, 55, 24}, {784, 55, 24}, {1046, 70, 26}, {1318, 130, 26}
};
static const InputHardware::ToneStep SFX_BOSS_WARN[] = {
    {185, 105, 32}, {0, 35, 0}, {165, 110, 34}, {0, 35, 0}, {131, 180, 36}
};
static const InputHardware::ToneStep SFX_GAMEOVER[] = {
    {392, 110, 26}, {349, 110, 26}, {311, 120, 26}, {262, 240, 24}
};
static const InputHardware::ToneStep SFX_START[] = {
    {523, 45, 22}, {659, 45, 22}, {1046, 95, 24}
};

static bool i2cProbe(uint8_t addr) {
    Wire.beginTransmission(addr);
    return Wire.endTransmission() == 0;
}

PanelDriver InputHardware::begin() {
    pinMode(KNOB_DATA_A, INPUT_PULLUP);
    pinMode(KNOB_DATA_B, INPUT_PULLUP);
    pinMode(KNOB_KEY, INPUT_PULLUP);

    g_encPrev = (uint8_t)((digitalRead(KNOB_DATA_A) << 1) | digitalRead(KNOB_DATA_B));
    g_encAccum = 0;
    attachInterrupt(digitalPinToInterrupt(KNOB_DATA_A), isrEncoder, CHANGE);
    attachInterrupt(digitalPinToInterrupt(KNOB_DATA_B), isrEncoder, CHANGE);

    // 10-bit LEDC supports ~78Hz..39kHz cleanly on ESP32-S3
    pinMode(BUZZER_DATA, OUTPUT);
    ledcAttach(BUZZER_DATA, 2000, 10);
    ledcWrite(BUZZER_DATA, 0);

    pinMode(TOUCH_INT, INPUT_PULLUP);
    pinMode(TOUCH_RST, OUTPUT);
    digitalWrite(TOUCH_RST, HIGH);
    delay(50);
    digitalWrite(TOUCH_RST, LOW);
    delay(15);
    digitalWrite(TOUCH_RST, HIGH);
    delay(220);

    Wire.begin(IIC_SDA, IIC_SCL, 400000);
    Wire.setTimeOut(20);

    PanelDriver detectedPanel = PanelDriver::CO5300;
    if (i2cProbe(CST816_ADDR)) {
        _touchType = TouchType::CST816D;
        detectedPanel = PanelDriver::CO5300;
        Wire.beginTransmission(CST816_ADDR);
        Wire.write(0xA7);
        if (Wire.endTransmission(false) == 0 && Wire.requestFrom((uint8_t)CST816_ADDR, (uint8_t)1) == 1) {
            _chipId = Wire.read();
        }
        Wire.beginTransmission(CST816_ADDR);
        Wire.write(0xFA); Wire.write(0x40);
        Wire.endTransmission();
        Wire.beginTransmission(CST816_ADDR);
        Wire.write(0xFE); Wire.write(0x01);
        Wire.endTransmission();
        Serial.printf("[TOUCH] CST816D @ 0x15 (chipId=0x%02X) -> CO5300\n", _chipId);
    } else if (i2cProbe(CHSC5816_ADDR)) {
        _touchType = TouchType::CHSC5816;
        detectedPanel = PanelDriver::SH8601;
        Serial.println("[TOUCH] CHSC5816 @ 0x2E -> SH8601");
    } else {
        _touchType = TouchType::CST816D;
        detectedPanel = PanelDriver::CO5300;
        Serial.println("[TOUCH] Defaulting to CO5300 + CST816D");
    }

    attachInterrupt(digitalPinToInterrupt(TOUCH_INT), isrTouch, FALLING);
    return detectedPanel;
}

bool InputHardware::readCst816(bool& down, int16_t& x, int16_t& y) {
    Wire.beginTransmission(CST816_ADDR);
    Wire.write(0x01);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((uint8_t)CST816_ADDR, (uint8_t)6) != 6) return false;
    (void)Wire.read();
    uint8_t fingers = Wire.read();
    uint8_t xh = Wire.read(), xl = Wire.read();
    uint8_t yh = Wire.read(), yl = Wire.read();
    down = (fingers > 0 && fingers <= 2);
    if (down) {
        x = (int16_t)(((xh & 0x0F) << 8) | xl);
        y = (int16_t)(((yh & 0x0F) << 8) | yl);
    }
    return true;
}

bool InputHardware::readChsc5816(bool& down, int16_t& x, int16_t& y) {
    Wire.beginTransmission(CHSC5816_ADDR);
    Wire.write(0x20); Wire.write(0x00); Wire.write(0x00); Wire.write(0x2C);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((uint8_t)CHSC5816_ADDR, (uint8_t)8) != 8) return false;
    uint8_t buf[8];
    for (int i = 0; i < 8; ++i) buf[i] = Wire.read();
    if (buf[0] == 0xFF && buf[1] == 0) { down = false; return true; }
    down = (buf[1] > 0);
    if (down) {
        x = (int16_t)(((buf[5] & 0x0F) << 8) | buf[2]);
        y = (int16_t)(((buf[5] >> 4) << 8) | buf[3]);
    }
    return true;
}

void InputHardware::poll(InputState& out) {
    uint32_t now = millis();

    portENTER_CRITICAL(&g_encMux);
    out.encoderDelta = g_encAccum;
    g_encAccum = 0;
    portEXIT_CRITICAL(&g_encMux);

    bool rawDown = (digitalRead(KNOB_KEY) == LOW);
    if (rawDown != _prevBtnRaw) { _prevBtnRaw = rawDown; _btnDebounceMs = now; }
    bool prevStable = _btnStable;
    if ((now - _btnDebounceMs) >= 20) _btnStable = rawDown;
    out.btnDown = _btnStable;
    out.btnJustPressed = (_btnStable && !prevStable);
    out.btnJustReleased = (!_btnStable && prevStable);
    if (out.btnJustPressed) _btnPressStartMs = now;
    out.btnHoldMs = _btnStable ? (now - _btnPressStartMs) : 0;

    bool irq = g_touchIrq;
    if (irq) g_touchIrq = false;

    bool shouldRead = irq || (digitalRead(TOUCH_INT) == LOW) ||
                      (_prevTouchDown && (now - _lastTouchPollMs >= 16)) ||
                      (now - _lastTouchPollMs >= 50);

    bool curDown = _prevTouchDown;
    int16_t tx = _lastTouchX, ty = _lastTouchY;
    if (shouldRead) {
        _lastTouchPollMs = now;
        bool ok = (_touchType == TouchType::CST816D)
            ? readCst816(curDown, tx, ty)
            : ((irq || digitalRead(TOUCH_INT) == LOW) ? readChsc5816(curDown, tx, ty) : (curDown = false, true));
        if (!ok) curDown = false;
        if (curDown) { _lastTouchX = tx; _lastTouchY = ty; }
    }

    out.touchDown = curDown;
    out.touchJustPressed = (curDown && !_prevTouchDown);
    out.touchJustReleased = (!curDown && _prevTouchDown);
    out.touchX = _lastTouchX;
    out.touchY = _lastTouchY;
    _prevTouchDown = curDown;
}

void InputHardware::playSfx(SfxId sfx, int comboStep) {
    const ToneStep* seq = nullptr;
    uint8_t len = 0;
    uint8_t prio = 1;

    if (sfx == SfxId::BUMPER || sfx == SfxId::BRICK_BREAK) {
        int idx = comboStep;
        if (idx < 0) idx = 0;
        if (idx > 9) idx = 9;
        uint16_t f = COMBO_NOTES[idx];
        if (sfx == SfxId::BUMPER) {
            _dynSeq[0] = {f, 24, 24};
            _dynSeq[1] = {(uint16_t)(f * 5 / 4), 28, 20};
            seq = _dynSeq; len = 2; prio = 2;
        } else {
            _dynSeq[0] = {f, 26, 24};
            _dynSeq[1] = {(uint16_t)(f * 3 / 2), 38, 22};
            seq = _dynSeq; len = 2; prio = 3;
        }
    } else {
        switch (sfx) {
            case SfxId::PADDLE:      seq = SFX_PADDLE;      len = 2; prio = 2; break;
            case SfxId::POWER_SLAM:  seq = SFX_POWER_SLAM;  len = 3; prio = 4; break;
            case SfxId::BOSS_HIT:    seq = SFX_BOSS_HIT;    len = 3; prio = 4; break;
            case SfxId::POWERUP:     seq = SFX_POWERUP;     len = 4; prio = 5; break;
            case SfxId::BALL_LOST:   seq = SFX_BALL_LOST;   len = 3; prio = 5; break;
            case SfxId::STAGE_CLEAR: seq = SFX_STAGE_CLEAR; len = 5; prio = 6; break;
            case SfxId::BOSS_WARN:   seq = SFX_BOSS_WARN;   len = 5; prio = 6; break;
            case SfxId::GAME_OVER:   seq = SFX_GAMEOVER;    len = 4; prio = 7; break;
            case SfxId::START:       seq = SFX_START;       len = 3; prio = 6; break;
            default: return;
        }
    }

    if (_sfxSeq && prio < _sfxPrio) return;
    _sfxSeq = seq;
    _sfxLen = len;
    _sfxIdx = 0;
    _sfxPrio = prio;
    _sfxNextMs = 0;
    updateAudio();
}

void InputHardware::updateAudio() {
    if (!_sfxSeq) return;
    uint32_t now = millis();
    if (_sfxNextMs != 0 && (int32_t)(now - _sfxNextMs) < 0) return;

    if (_sfxIdx >= _sfxLen) {
        ledcWrite(BUZZER_DATA, 0);
        _sfxSeq = nullptr;
        _sfxPrio = 0;
        return;
    }

    const ToneStep& st = _sfxSeq[_sfxIdx++];
    if (st.freq == 0 || st.duty == 0) {
        ledcWrite(BUZZER_DATA, 0);
    } else {
        ledcChangeFrequency(BUZZER_DATA, st.freq, 10);
        ledcWrite(BUZZER_DATA, (uint32_t)st.duty * 4u);
    }
    _sfxNextMs = now + st.durMs;
}

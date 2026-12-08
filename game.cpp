#include "game.h"
#include "pin_config.h"
#include <Arduino.h>
#include <Preferences.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static constexpr float PI_F = 3.14159265f;
static constexpr float TWO_PI_F = 6.28318530f;

// Logical 195x195 circular arena geometry (crisp 2x -> 390x390 AMOLED)
static constexpr float PADDLE_BASE_R = 80.5f;
static constexpr float PADDLE_SLAM_DR = 5.5f;
static constexpr float BALL_RADIUS = 3.8f;
static constexpr float DRAIN_RADIUS = 95.5f;

// 42 quadrature half-steps (~21 detents) = 1 full 360° wheel loop
static constexpr float RAD_PER_ENC_STEP = TWO_PI_F / 42.0f;

static Preferences g_prefs;

static inline float wrapPi(float a) {
    while (a > PI_F) a -= TWO_PI_F;
    while (a < -PI_F) a += TWO_PI_F;
    return a;
}

static inline float angleDiff(float a, float b) {
    return wrapPi(a - b);
}

static inline float randFloat(float lo, float hi) {
    return lo + ((float)random(0, 10000) / 10000.0f) * (hi - lo);
}

static uint8_t evalAnimFrame(SpriteId id, AnimId anim, float tSec, bool loop) {
    const SpriteSheet& sh = SPRITE_SHEETS[id];
    const AnimRange& ar = sh.anims[anim];
    if (ar.count <= 1) return ar.first;

    uint32_t totalMs = 0;
    for (uint8_t i = 0; i < ar.count; ++i) totalMs += sh.frames[ar.first + i].durationMs;
    if (totalMs == 0) return ar.first;

    uint32_t ms = (uint32_t)(tSec * 1000.0f);
    if (loop) ms %= totalMs;
    else if (ms >= totalMs) return (uint8_t)(ar.first + ar.count - 1);

    uint32_t acc = 0;
    for (uint8_t i = 0; i < ar.count; ++i) {
        acc += sh.frames[ar.first + i].durationMs;
        if (ms < acc) return (uint8_t)(ar.first + i);
    }
    return (uint8_t)(ar.first + ar.count - 1);
}

float RedPinballGame::currentPaddleHalfSpan() const {
    return (_wideTimer > 0.0f) ? 0.58f : 0.42f;
}

bool RedPinballGame::isTargetRequired(const Target& t) const {
    if (!t.active || t.dying) return false;
    // Mushrooms are pinball bumpers — stage clears once all foes/brambles/bosses fall!
    return t.kind != TargetKind::MUSHROOM;
}

void RedPinballGame::begin(InputHardware* input) {
    _input = input;
    g_prefs.begin("redpinball", false);
    _bestScore = g_prefs.getInt("best", 0);
    _paddleAngle = PI_F * 0.5f;
    _paddleTargetAngle = _paddleAngle;
    setupTitleDemo();
}

void RedPinballGame::saveBestScore() {
    if (_score > _bestScore) {
        _bestScore = _score;
        g_prefs.putInt("best", _bestScore);
    }
}

void RedPinballGame::setupTitleDemo() {
    _state = State::TITLE;
    memset(_balls, 0, sizeof(_balls));
    memset(_targets, 0, sizeof(_targets));
    memset(_shots, 0, sizeof(_shots));
    memset(_drops, 0, sizeof(_drops));
    memset(_rings, 0, sizeof(_rings));
    memset(_particles, 0, sizeof(_particles));
    memset(_floats, 0, sizeof(_floats));

    // Cozy decorative pinball ring on title screen
    for (int i = 0; i < 4; ++i) {
        addTarget(TargetKind::MUSHROOM, 26.0f, i * (TWO_PI_F / 4.0f) + 0.4f, 0.25f);
    }
    for (int i = 0; i < 6; ++i) {
        addTarget((i & 1) ? TargetKind::WISP : TargetKind::BRAMBLE, 48.0f, i * (TWO_PI_F / 6.0f), -0.18f);
    }
    // Live bouncing demo orb!
    _balls[0].active = true;
    _balls[0].x = 0.0f;
    _balls[0].y = 62.0f;
    _balls[0].speed = 76.0f;
    _balls[0].vx = 36.0f;
    _balls[0].vy = -66.0f;
    for (int k = 0; k < 6; ++k) { _balls[0].trailX[k] = _balls[0].x; _balls[0].trailY[k] = _balls[0].y; }
}

void RedPinballGame::startNewGame() {
    _lives = 4;
    _score = 0;
    _wideTimer = 0.0f;
    _slamTimer = 0.0f;
    _slamCooldown = 0.0f;
    _hurtFlash = 0.0f;
    _screenShake = 0.0f;
    _paddleTargetAngle = _paddleAngle;

    loadStage(1);
    if (_input) _input->playSfx(SfxId::START);
}

void RedPinballGame::addTarget(TargetKind kind, float orbitR, float angle, float orbitSpeed) {
    int slot = -1;
    for (int i = 0; i < MAX_TARGETS; ++i) {
        if (!_targets[i].active) { slot = i; break; }
    }
    if (slot < 0) return;

    Target& t = _targets[slot];
    memset(&t, 0, sizeof(t));
    t.active = true;
    t.kind = kind;
    t.orbitR = orbitR;
    t.angle = wrapPi(angle);
    t.orbitSpeed = orbitSpeed;
    t.x = cosf(t.angle) * t.orbitR;
    t.y = sinf(t.angle) * t.orbitR;

    float loopScale = 1.0f + (float)((_stage - 1) / 6) * 0.35f;

    switch (kind) {
        case TargetKind::BRAMBLE:
            t.sprite = SPR_BRAMBLE; t.hitRadius = 10.0f; t.maxHp = 1.0f; break;
        case TargetKind::MUSHROOM:
            t.sprite = SPR_MUSHROOM; t.hitRadius = 10.5f; t.maxHp = 999.0f; break;
        case TargetKind::WISP:
            t.sprite = SPR_WISP; t.hitRadius = 10.0f; t.maxHp = 1.0f; break;
        case TargetKind::WOLF:
            t.sprite = SPR_WOLF; t.hitRadius = 11.5f; t.maxHp = 2.0f; break;
        case TargetKind::CROW:
            t.sprite = SPR_CROW; t.hitRadius = 9.5f; t.maxHp = 1.0f; break;
        case TargetKind::TREE:
            t.sprite = SPR_TREE; t.hitRadius = 12.0f; t.maxHp = 3.0f; break;
        case TargetKind::BOAR:
            t.sprite = SPR_BOAR; t.hitRadius = 12.0f; t.maxHp = 3.0f; break;
        case TargetKind::BOSS_TOLL:
            t.sprite = SPR_TOLLKEEPER; t.hitRadius = 19.0f; t.maxHp = roundf(12.0f * loopScale); t.attackTimer = 2.6f; break;
        case TargetKind::BOSS_WIDOW:
            t.sprite = SPR_BELL_WIDOW; t.hitRadius = 19.0f; t.maxHp = roundf(16.0f * loopScale); t.attackTimer = 2.4f; break;
        case TargetKind::BOSS_WOLF:
            t.sprite = SPR_WOLF_BOSS; t.hitRadius = 20.0f; t.maxHp = roundf(20.0f * loopScale); t.attackTimer = 2.1f; break;
    }
    t.hp = t.maxHp;
}

void RedPinballGame::loadStage(int stage) {
    _stage = stage;
    memset(_balls, 0, sizeof(_balls));
    memset(_targets, 0, sizeof(_targets));
    memset(_shots, 0, sizeof(_shots));
    memset(_drops, 0, sizeof(_drops));
    memset(_rings, 0, sizeof(_rings));
    memset(_particles, 0, sizeof(_particles));
    memset(_floats, 0, sizeof(_floats));

    int pattern = ((stage - 1) % 6) + 1;
    bool isBoss = false;

    if (pattern == 1) {
        snprintf(_stageTitle, sizeof(_stageTitle), "BRIAR RING");
        // 3 bouncy Mushroom bumpers in center + 7 Brambles + 2 Wisps around ring
        for (int i = 0; i < 3; ++i) {
            addTarget(TargetKind::MUSHROOM, 19.0f, i * (TWO_PI_F / 3.0f), 0.22f);
        }
        for (int i = 0; i < 9; ++i) {
            TargetKind k = (i == 2 || i == 6) ? TargetKind::WISP : TargetKind::BRAMBLE;
            addTarget(k, 45.0f, i * (TWO_PI_F / 9.0f), -0.18f);
        }
    } else if (pattern == 2) {
        snprintf(_stageTitle, sizeof(_stageTitle), "WOLF PACK");
        for (int i = 0; i < 3; ++i) {
            addTarget(TargetKind::MUSHROOM, 18.0f, i * (TWO_PI_F / 3.0f) + 0.5f, -0.25f);
        }
        for (int i = 0; i < 5; ++i) {
            addTarget(TargetKind::WOLF, 40.0f, i * (TWO_PI_F / 5.0f), 0.35f);
        }
        for (int i = 0; i < 6; ++i) {
            TargetKind k = (i == 0 || i == 3) ? TargetKind::WISP : TargetKind::BRAMBLE;
            addTarget(k, 56.0f, i * (TWO_PI_F / 6.0f), -0.22f);
        }
    } else if (pattern == 3) {
        snprintf(_stageTitle, sizeof(_stageTitle), "TOLLKEEPER");
        isBoss = true;
        addTarget(TargetKind::BOSS_TOLL, 0.0f, 0.0f, 0.0f);
        for (int i = 0; i < 6; ++i) {
            TargetKind k = (i == 0 || i == 3) ? TargetKind::MUSHROOM :
                           (i == 2) ? TargetKind::WISP : TargetKind::BRAMBLE;
            addTarget(k, 43.0f, i * (TWO_PI_F / 6.0f), 0.42f);
        }
    } else if (pattern == 4) {
        snprintf(_stageTitle, sizeof(_stageTitle), "CROW SPIRAL");
        for (int i = 0; i < 4; ++i) {
            addTarget(TargetKind::TREE, 24.0f, i * (TWO_PI_F / 4.0f), -0.20f);
        }
        for (int i = 0; i < 8; ++i) {
            TargetKind k = (i == 1 || i == 5) ? TargetKind::WISP :
                           (i & 1) ? TargetKind::MUSHROOM : TargetKind::CROW;
            addTarget(k, 49.0f, i * (TWO_PI_F / 8.0f), 0.52f);
        }
    } else if (pattern == 5) {
        snprintf(_stageTitle, sizeof(_stageTitle), "BELL WIDOW");
        isBoss = true;
        addTarget(TargetKind::BOSS_WIDOW, 0.0f, 0.0f, 0.0f);
        for (int i = 0; i < 7; ++i) {
            TargetKind k = (i == 0 || i == 4) ? TargetKind::MUSHROOM :
                           (i == 2) ? TargetKind::WISP : TargetKind::BRAMBLE;
            addTarget(k, 45.0f, i * (TWO_PI_F / 7.0f), -0.46f);
        }
    } else {
        snprintf(_stageTitle, sizeof(_stageTitle), "ALPHA WOLF");
        isBoss = true;
        addTarget(TargetKind::BOSS_WOLF, 0.0f, 0.0f, 0.0f);
        for (int i = 0; i < 6; ++i) {
            TargetKind k = (i == 0 || i == 3) ? TargetKind::MUSHROOM :
                           (i == 1 || i == 4) ? TargetKind::BOAR :
                           (i == 2) ? TargetKind::WISP : TargetKind::WOLF;
            addTarget(k, 46.0f, i * (TWO_PI_F / 6.0f), 0.48f);
        }
    }

    _stageBannerTimer = 2.0f;
    _state = State::SERVING;
    spawnServeBall();

    if (isBoss && _input) _input->playSfx(SfxId::BOSS_WARN);
}

void RedPinballGame::spawnServeBall() {
    memset(_balls, 0, sizeof(_balls));
    Ball& b = _balls[0];
    b.active = true;
    float r = PADDLE_BASE_R - 7.5f;
    b.x = cosf(_paddleAngle) * r;
    b.y = sinf(_paddleAngle) * r;
    b.speed = fminf(108.0f, 80.0f + (_stage - 1) * 3.5f);
    b.vx = 0.0f;
    b.vy = 0.0f;
    for (int k = 0; k < 6; ++k) { b.trailX[k] = b.x; b.trailY[k] = b.y; }
}

void RedPinballGame::launchServeBall() {
    Ball& b = _balls[0];
    if (!b.active) return;
    // Launch inward with slight subtle offset (or wheel spin bias!) so it immediately hits bumpers
    float aimAng = wrapPi(_paddleAngle + PI_F + fmaxf(-0.35f, fminf(0.35f, _paddleAngVel * 0.06f)) + 0.06f);
    b.vx = cosf(aimAng) * b.speed;
    b.vy = sinf(aimAng) * b.speed;
    b.paddleIgnore = 0.14f;
    b.idleTimer = 0.0f;
    b.bounceCombo = 0;
    _state = State::PLAYING;
    if (_input) _input->playSfx(SfxId::PADDLE);
}

void RedPinballGame::spawnExtraBalls(int count, float originX, float originY) {
    float baseSpeed = fminf(108.0f, 82.0f + (_stage - 1) * 3.5f);
    for (int n = 0; n < count; ++n) {
        for (int i = 0; i < MAX_BALLS; ++i) {
            if (!_balls[i].active) {
                Ball& b = _balls[i];
                memset(&b, 0, sizeof(b));
                b.active = true;
                b.x = originX;
                b.y = originY;
                b.speed = baseSpeed;
                float a = randFloat(0.0f, TWO_PI_F);
                b.vx = cosf(a) * b.speed;
                b.vy = sinf(a) * b.speed;
                for (int k = 0; k < 6; ++k) { b.trailX[k] = b.x; b.trailY[k] = b.y; }
                break;
            }
        }
    }
}

void RedPinballGame::spawnPowerDrop(float x, float y, bool guaranteed) {
    if (!guaranteed && random(0, 100) >= 24) return;
    for (int i = 0; i < MAX_DROPS; ++i) {
        if (!_drops[i].active) {
            PowerDrop& d = _drops[i];
            d.active = true;
            d.angle = atan2f(y, x);
            d.radius = sqrtf(x * x + y * y);
            if (d.radius < 10.0f) { d.radius = 10.0f; d.angle = randFloat(0.0f, TWO_PI_F); }
            d.speed = 32.0f;
            int roll = (int)random(0, 100);
            if (_lives < MAX_LIVES && roll < 16) d.kind = PowerKind::EXTRA_HEART;
            else if (roll < 50) d.kind = PowerKind::MULTI_ORB;
            else if (roll < 76) d.kind = PowerKind::WIDE_CAPE;
            else d.kind = PowerKind::FIREBALL;
            return;
        }
    }
}

void RedPinballGame::addShockRing(float x, float y, float maxR, uint16_t colBE) {
    for (int i = 0; i < MAX_RINGS; ++i) {
        if (!_rings[i].active) {
            _rings[i].active = true;
            _rings[i].x = x;
            _rings[i].y = y;
            _rings[i].r = 5.0f;
            _rings[i].maxR = maxR;
            _rings[i].colBE = colBE;
            return;
        }
    }
}

void RedPinballGame::addParticles(float x, float y, int count, uint16_t colBE, float speed, uint8_t sz) {
    for (int c = 0; c < count; ++c) {
        for (int i = 0; i < MAX_PARTICLES; ++i) {
            if (!_particles[i].active) {
                float a = randFloat(0.0f, TWO_PI_F);
                float sp = randFloat(speed * 0.35f, speed);
                _particles[i].active = true;
                _particles[i].x = x;
                _particles[i].y = y;
                _particles[i].vx = cosf(a) * sp;
                _particles[i].vy = sinf(a) * sp;
                _particles[i].maxLife = randFloat(0.20f, 0.46f);
                _particles[i].life = _particles[i].maxLife;
                _particles[i].colBE = colBE;
                _particles[i].size = sz;
                break;
            }
        }
    }
}

void RedPinballGame::addFloatText(float x, float y, const char* txt, uint16_t colBE) {
    for (int i = 0; i < MAX_FLOATS; ++i) {
        if (!_floats[i].active) {
            _floats[i].active = true;
            _floats[i].x = x;
            _floats[i].y = y;
            _floats[i].vy = -18.0f;
            _floats[i].life = 0.70f;
            _floats[i].colBE = colBE;
            strncpy(_floats[i].text, txt, sizeof(_floats[i].text) - 1);
            _floats[i].text[sizeof(_floats[i].text) - 1] = '\0';
            return;
        }
    }
}

void RedPinballGame::triggerPowerSlam() {
    if (_slamCooldown > 0.0f) return;
    _slamTimer = 0.20f;
    _slamCooldown = 0.28f;
    _redAnimTime = 0.0f;

    float halfSpan = currentPaddleHalfSpan();
    bool slammed = false;

    // Immediate pinball flipper-kick on any ball near the paddle face!
    for (int i = 0; i < MAX_BALLS; ++i) {
        Ball& b = _balls[i];
        if (!b.active) continue;
        float br = sqrtf(b.x * b.x + b.y * b.y);
        float ba = atan2f(b.y, b.x);
        float da = angleDiff(ba, _paddleAngle);
        if (br >= (PADDLE_BASE_R - 17.0f) && br <= (PADDLE_BASE_R + 5.0f) && fabsf(da) <= (halfSpan + 0.14f)) {
            float u = da / halfSpan;
            if (u < -1.0f) u = -1.0f;
            if (u > 1.0f) u = 1.0f;
            float reflAng = wrapPi(ba + PI_F - u * 0.78f);
            float spd = fminf(128.0f, b.speed * 1.28f);
            b.vx = cosf(reflAng) * spd;
            b.vy = sinf(reflAng) * spd;
            b.fireTimer = 3.2f;
            b.paddleIgnore = 0.14f;
            b.idleTimer = 0.0f;
            b.bounceCombo = 0;
            // Nudge cleanly inside the thrusted paddle
            float nr = PADDLE_BASE_R - PADDLE_SLAM_DR - BALL_RADIUS - 1.5f;
            b.x = cosf(ba) * nr;
            b.y = sinf(ba) * nr;
            slammed = true;

            _score += 25;
            _screenShake = 2.8f;
            addShockRing(b.x, b.y, 20.0f, rgb565BE(255, 210, 85));
            addParticles(b.x, b.y, 12, rgb565BE(255, 130, 55), 75.0f, 2);
            addFloatText(b.x, b.y - 6.0f, "SLAM!", rgb565BE(255, 225, 95));
        }
    }

    if (_input) {
        _input->playSfx(slammed ? SfxId::POWER_SLAM : SfxId::PADDLE);
    }
}

void RedPinballGame::update(float dt, const InputState& in) {
    if (dt > 0.05f) dt = 0.05f;
    _clock += dt;
    _redAnimTime += dt;

    // 1. Rotary Encoder Wheel -> silky instant 360° paddle orbit!
    if (in.encoderDelta != 0) {
        _paddleTargetAngle = wrapPi(_paddleTargetAngle + (float)in.encoderDelta * RAD_PER_ENC_STEP);
    }

    float diff = angleDiff(_paddleTargetAngle, _paddleAngle);
    float step = diff * fminf(1.0f, dt * 32.0f);
    if (fabsf(diff) < 0.002f) {
        _paddleAngle = _paddleTargetAngle;
        _paddleAngVel = 0.0f;
    } else {
        _paddleAngle = wrapPi(_paddleAngle + step);
        _paddleAngVel = step / dt;
    }

    if (fabsf(_paddleAngVel) > 0.4f) {
        float vx = -sinf(_paddleAngle) * _paddleAngVel;
        if (fabsf(vx) > 0.15f) _redFacingLeft = (vx < 0.0f);
    }

    if (_slamTimer > 0.0f) _slamTimer -= dt;
    if (_slamCooldown > 0.0f) _slamCooldown -= dt;
    if (_wideTimer > 0.0f) _wideTimer -= dt;
    if (_hurtFlash > 0.0f) _hurtFlash -= dt;
    if (_stageBannerTimer > 0.0f) _stageBannerTimer -= dt;
    if (_screenShake > 0.0f) {
        _screenShake -= dt * 16.0f;
        if (_screenShake < 0.0f) _screenShake = 0.0f;
    }

    // Update shockwave rings
    for (int i = 0; i < MAX_RINGS; ++i) {
        if (!_rings[i].active) continue;
        _rings[i].r += dt * 95.0f;
        if (_rings[i].r >= _rings[i].maxR) _rings[i].active = false;
    }

    // Update particles
    float drag = powf(0.05f, dt);
    for (int i = 0; i < MAX_PARTICLES; ++i) {
        Particle& p = _particles[i];
        if (!p.active) continue;
        p.life -= dt;
        if (p.life <= 0.0f) { p.active = false; continue; }
        p.x += p.vx * dt;
        p.y += p.vy * dt;
        p.vx *= drag;
        p.vy *= drag;
    }

    // Update float texts
    for (int i = 0; i < MAX_FLOATS; ++i) {
        FloatText& f = _floats[i];
        if (!f.active) continue;
        f.life -= dt;
        if (f.life <= 0.0f) { f.active = false; continue; }
        f.y += f.vy * dt;
    }

    // Orbit targets
    for (int i = 0; i < MAX_TARGETS; ++i) {
        Target& t = _targets[i];
        if (!t.active) continue;
        t.animTimer += dt;
        if (t.hitFlash > 0.0f) t.hitFlash -= dt;
        if (t.bumperPop > 0.0f) t.bumperPop -= dt;
        if (t.dying) {
            if (t.animTimer > 0.45f) t.active = false;
            continue;
        }
        if (t.orbitR > 0.5f && t.orbitSpeed != 0.0f) {
            t.angle = wrapPi(t.angle + t.orbitSpeed * dt);
            t.x = cosf(t.angle) * t.orbitR;
            t.y = sinf(t.angle) * t.orbitR;
        }
    }

    // === STATE: TITLE (Interactive live pinball demo!) ===
    if (_state == State::TITLE) {
        // Auto-bounce demo ball inside rim
        Ball& b = _balls[0];
        if (b.active) {
            b.x += b.vx * dt;
            b.y += b.vy * dt;
            float r = sqrtf(b.x * b.x + b.y * b.y);
            if (r > PADDLE_BASE_R - 4.0f) {
                float nx = -b.x / r, ny = -b.y / r;
                float dot = b.vx * nx + b.vy * ny;
                if (dot < 0.0f) {
                    b.vx -= 2.0f * dot * nx;
                    b.vy -= 2.0f * dot * ny;
                    addParticles(b.x, b.y, 5, rgb565BE(255, 215, 110), 40.0f, 1);
                }
                b.x = -nx * (PADDLE_BASE_R - 4.2f);
                b.y = -ny * (PADDLE_BASE_R - 4.2f);
            }
            for (int i = 0; i < MAX_TARGETS; ++i) {
                Target& t = _targets[i];
                if (!t.active) continue;
                float dx = b.x - t.x, dy = b.y - t.y;
                float d2 = dx * dx + dy * dy;
                float minD = t.hitRadius + BALL_RADIUS;
                if (d2 < minD * minD && d2 > 0.01f) {
                    float d = sqrtf(d2);
                    float nx = dx / d, ny = dy / d;
                    b.x = t.x + nx * (minD + 0.5f);
                    b.y = t.y + ny * (minD + 0.5f);
                    float dot = b.vx * nx + b.vy * ny;
                    if (dot < 0.0f) {
                        b.vx -= 2.0f * dot * nx;
                        b.vy -= 2.0f * dot * ny;
                    }
                    t.bumperPop = 0.20f;
                    addShockRing(t.x, t.y, 18.0f, rgb565BE(255, 215, 100));
                }
            }
            for (int k = 5; k > 0; --k) { b.trailX[k] = b.trailX[k - 1]; b.trailY[k] = b.trailY[k - 1]; }
            b.trailX[0] = b.x; b.trailY[0] = b.y;
        }
        if (in.btnJustPressed || in.touchJustPressed) startNewGame();
        return;
    }

    // === STATE: GAME OVER ===
    if (_state == State::GAME_OVER) {
        if (in.btnJustPressed || in.touchJustPressed) startNewGame();
        return;
    }

    // === STATE: STAGE CLEAR ===
    if (_state == State::STAGE_CLEAR) {
        _stageClearTimer -= dt;
        if (_stageClearTimer <= 0.0f) {
            loadStage(_stage + 1);
        }
        return;
    }

    // === STATE: SERVING ===
    if (_state == State::SERVING) {
        float r = PADDLE_BASE_R - 7.5f;
        _balls[0].x = cosf(_paddleAngle) * r;
        _balls[0].y = sinf(_paddleAngle) * r;
        for (int k = 0; k < 6; ++k) { _balls[0].trailX[k] = _balls[0].x; _balls[0].trailY[k] = _balls[0].y; }
        if (in.btnJustPressed || in.touchJustPressed) {
            launchServeBall();
        }
        return;
    }

    // === STATE: PLAYING ===
    if (in.btnJustPressed || in.touchJustPressed) {
        triggerPowerSlam();
    }

    // Boss attack AI (Tollkeeper / Bell Widow / Alpha Wolf)
    for (int i = 0; i < MAX_TARGETS; ++i) {
        Target& t = _targets[i];
        if (!t.active || t.dying) continue;
        bool isBoss = (t.kind == TargetKind::BOSS_TOLL || t.kind == TargetKind::BOSS_WIDOW || t.kind == TargetKind::BOSS_WOLF);
        if (!isBoss) continue;

        t.attackTimer -= dt;
        t.telegraphing = (t.attackTimer < 0.65f);
        if (t.attackTimer <= 0.0f) {
            t.telegraphing = false;
            t.animTimer = 0.0f;
            int shotCount = (t.kind == TargetKind::BOSS_TOLL) ? 3 :
                            (t.kind == TargetKind::BOSS_WIDOW) ? 4 : 3;
            t.attackTimer = (t.kind == TargetKind::BOSS_WOLF) ? 2.4f : 2.9f;
            float baseAng = wrapPi(_paddleAngle + randFloat(-0.35f, 0.35f));
            uint16_t sc = (t.kind == TargetKind::BOSS_TOLL) ? rgb565BE(255, 195, 75) :
                          (t.kind == TargetKind::BOSS_WIDOW) ? rgb565BE(205, 105, 255) :
                          rgb565BE(255, 75, 75);
            for (int s = 0; s < shotCount; ++s) {
                float a = wrapPi(baseAng + s * (TWO_PI_F / (float)shotCount));
                for (int k = 0; k < MAX_SHOTS; ++k) {
                    if (!_shots[k].active) {
                        _shots[k].active = true;
                        _shots[k].reflected = false;
                        _shots[k].x = cosf(a) * 18.0f;
                        _shots[k].y = sinf(a) * 18.0f;
                        float sp = 42.0f;
                        _shots[k].vx = cosf(a) * sp;
                        _shots[k].vy = sinf(a) * sp;
                        _shots[k].colBE = sc;
                        _shots[k].life = 3.5f;
                        break;
                    }
                }
            }
            addShockRing(0.0f, 0.0f, 34.0f, sc);
        }
    }

    // Update Power-Up drops drifting radially outward to Red's paddle
    float halfSpan = currentPaddleHalfSpan();
    for (int i = 0; i < MAX_DROPS; ++i) {
        PowerDrop& d = _drops[i];
        if (!d.active) continue;
        d.radius += d.speed * dt;
        if (d.radius >= (PADDLE_BASE_R - 6.0f) && d.radius <= (PADDLE_BASE_R + 6.0f)) {
            if (fabsf(angleDiff(d.angle, _paddleAngle)) <= (halfSpan + 0.14f)) {
                d.active = false;
                float px = cosf(d.angle) * d.radius;
                float py = sinf(d.angle) * d.radius;
                _score += 50;
                if (d.kind == PowerKind::MULTI_ORB) {
                    spawnExtraBalls(2, px * 0.7f, py * 0.7f);
                    addFloatText(px, py - 8.0f, "MULTI ORB!", rgb565BE(95, 240, 245));
                    addParticles(px, py, 14, rgb565BE(95, 240, 245), 70.0f, 2);
                } else if (d.kind == PowerKind::WIDE_CAPE) {
                    _wideTimer = 12.0f;
                    addFloatText(px, py - 8.0f, "WIDE CAPE!", rgb565BE(255, 215, 85));
                    addParticles(px, py, 14, rgb565BE(255, 215, 85), 70.0f, 2);
                } else if (d.kind == PowerKind::FIREBALL) {
                    for (int b = 0; b < MAX_BALLS; ++b) if (_balls[b].active) _balls[b].fireTimer = 7.5f;
                    addFloatText(px, py - 8.0f, "FIRE ORB!", rgb565BE(255, 95, 65));
                    addParticles(px, py, 14, rgb565BE(255, 95, 65), 70.0f, 2);
                } else {
                    if (_lives < MAX_LIVES) _lives++;
                    addFloatText(px, py - 8.0f, "+1 HEART!", rgb565BE(110, 245, 130));
                    addParticles(px, py, 14, rgb565BE(110, 245, 130), 70.0f, 2);
                }
                if (_input) _input->playSfx(SfxId::POWERUP);
                continue;
            }
        }
        if (d.radius > DRAIN_RADIUS) d.active = false;
    }

    // Update Boss Shots (Red's curved paddle REFLECTS them right back at the Boss!!)
    for (int i = 0; i < MAX_SHOTS; ++i) {
        BossShot& s = _shots[i];
        if (!s.active) continue;
        s.life -= dt;
        s.x += s.vx * dt;
        s.y += s.vy * dt;
        float r = sqrtf(s.x * s.x + s.y * s.y);
        if (s.life <= 0.0f || r > DRAIN_RADIUS) { s.active = false; continue; }

        if (!s.reflected) {
            float sa = atan2f(s.y, s.x);
            if (r >= (PADDLE_BASE_R - 7.0f) && r <= (PADDLE_BASE_R + 5.0f) &&
                fabsf(angleDiff(sa, _paddleAngle)) <= (halfSpan + 0.10f)) {
                // Parry & reflect right back toward the boss!
                s.reflected = true;
                s.vx = -cosf(sa) * 108.0f;
                s.vy = -sinf(sa) * 108.0f;
                s.colBE = rgb565BE(255, 245, 150);
                _score += 35;
                addParticles(s.x, s.y, 10, rgb565BE(255, 235, 130), 65.0f, 2);
                addFloatText(s.x, s.y - 6.0f, "PARRY!", rgb565BE(255, 235, 130));
                if (_input) _input->playSfx(SfxId::POWER_SLAM);
            }
        } else {
            // Check reflected shot hitting center Boss!
            for (int j = 0; j < MAX_TARGETS; ++j) {
                Target& t = _targets[j];
                if (!t.active || t.dying) continue;
                bool isBoss = (t.kind == TargetKind::BOSS_TOLL || t.kind == TargetKind::BOSS_WIDOW || t.kind == TargetKind::BOSS_WOLF);
                if (!isBoss) continue;
                float dx = s.x - t.x, dy = s.y - t.y;
                if (dx * dx + dy * dy < (t.hitRadius + 4.0f) * (t.hitRadius + 4.0f)) {
                    s.active = false;
                    t.hp -= 2.0f;
                    t.hitFlash = 0.20f;
                    _screenShake = 3.5f;
                    _score += 80;
                    addShockRing(t.x, t.y, 28.0f, rgb565BE(255, 225, 95));
                    addParticles(t.x, t.y, 14, rgb565BE(255, 215, 95), 80.0f, 2);
                    addFloatText(t.x, t.y - 16.0f, "-2 PARRY!", rgb565BE(255, 225, 95));
                    if (t.hp <= 0.0f) {
                        t.dying = true; t.animTimer = 0.0f;
                        _score += 500;
                        addParticles(t.x, t.y, 26, rgb565BE(255, 210, 80), 95.0f, 2);
                    }
                    if (_input) _input->playSfx(SfxId::BOSS_HIT);
                    break;
                }
            }
        }
    }

    // 3x Sub-stepped 180Hz Ball Physics!
    constexpr int SUBSTEPS = 3;
    float subDt = dt / (float)SUBSTEPS;
    float curPaddleR = PADDLE_BASE_R - ((_slamTimer > 0.0f) ? PADDLE_SLAM_DR : 0.0f);

    for (int bi = 0; bi < MAX_BALLS; ++bi) {
        Ball& b = _balls[bi];
        if (!b.active) continue;
        if (b.fireTimer > 0.0f) b.fireTimer -= dt;
        if (b.paddleIgnore > 0.0f) b.paddleIgnore -= dt;
        b.idleTimer += dt;

        // Anti-orbit safeguard if ball goes 4.5s without hitting anything
        if (b.idleTimer > 4.5f) {
            float r = sqrtf(b.x * b.x + b.y * b.y);
            if (r > 5.0f) {
                b.vx += (-b.x / r) * 35.0f * dt;
                b.vy += (-b.y / r) * 35.0f * dt;
                float sp = sqrtf(b.vx * b.vx + b.vy * b.vy);
                if (sp > 1.0f) { b.vx = b.vx / sp * b.speed; b.vy = b.vy / sp * b.speed; }
            }
            b.idleTimer = 2.5f;
        }

        for (int s = 0; s < SUBSTEPS && b.active; ++s) {
            b.x += b.vx * subDt;
            b.y += b.vy * subDt;

            float r = sqrtf(b.x * b.x + b.y * b.y);
            float ba = atan2f(b.y, b.x);
            float radialVel = (r > 0.01f) ? ((b.x * b.vx + b.y * b.vy) / r) : 0.0f;

            // A. Curved 360° Paddle collision!
            if (b.paddleIgnore <= 0.0f && radialVel > 0.0f &&
                r >= (curPaddleR - BALL_RADIUS - 1.5f) && r <= (PADDLE_BASE_R + 4.5f)) {
                float da = angleDiff(ba, _paddleAngle);
                if (fabsf(da) <= (halfSpan + 0.08f)) {
                    float u = da / halfSpan;
                    if (u < -1.0f) u = -1.0f;
                    if (u > 1.0f) u = 1.0f;

                    // Aimed reflection + subtle wheel spin English!
                    float spinBias = fmaxf(-0.22f, fminf(0.22f, _paddleAngVel * 0.035f));
                    float reflAng = wrapPi(ba + PI_F - u * 0.85f + spinBias);

                    bool isSlam = (_slamTimer > 0.0f);
                    float targetSpd = isSlam ? fminf(128.0f, b.speed * 1.28f) : b.speed;
                    b.vx = cosf(reflAng) * targetSpd;
                    b.vy = sinf(reflAng) * targetSpd;

                    float nr = curPaddleR - BALL_RADIUS - 1.5f;
                    b.x = cosf(ba) * nr;
                    b.y = sinf(ba) * nr;
                    b.paddleIgnore = 0.12f;
                    b.idleTimer = 0.0f;
                    b.bounceCombo = 0;

                    if (isSlam) {
                        b.fireTimer = 3.2f;
                        _score += 25;
                        _screenShake = 2.5f;
                        addShockRing(b.x, b.y, 18.0f, rgb565BE(255, 215, 85));
                        addParticles(b.x, b.y, 10, rgb565BE(255, 130, 55), 70.0f, 2);
                        addFloatText(b.x, b.y - 6.0f, "SLAM!", rgb565BE(255, 225, 95));
                        if (_input) _input->playSfx(SfxId::POWER_SLAM);
                    } else {
                        addParticles(b.x, b.y, 5, rgb565BE(255, 230, 150), 45.0f, 1);
                        if (_input) _input->playSfx(SfxId::PADDLE);
                    }
                    continue;
                }
            }

            // B. Drain gutter check (ball escaped circular rim!)
            if (r > DRAIN_RADIUS) {
                b.active = false;
                break;
            }

            // C. Target / Pinball Bumper / Boss collisions!
            for (int ti = 0; ti < MAX_TARGETS; ++ti) {
                Target& t = _targets[ti];
                if (!t.active || t.dying) continue;

                float dx = b.x - t.x;
                float dy = b.y - t.y;
                float minD = t.hitRadius + BALL_RADIUS;
                float d2 = dx * dx + dy * dy;
                if (d2 >= minD * minD || d2 < 0.0001f) continue;

                float d = sqrtf(d2);
                float nx = dx / d, ny = dy / d;
                b.idleTimer = 0.0f;
                b.bounceCombo++;

                bool isFire = (b.fireTimer > 0.0f);
                bool isBumper = (t.kind == TargetKind::MUSHROOM);
                bool isBoss = (t.kind == TargetKind::BOSS_TOLL || t.kind == TargetKind::BOSS_WIDOW || t.kind == TargetKind::BOSS_WOLF);
                bool pierce = (isFire && t.maxHp <= 1.0f && !isBumper);

                if (!pierce) {
                    b.x = t.x + nx * (minD + 0.6f);
                    b.y = t.y + ny * (minD + 0.6f);
                    float dot = b.vx * nx + b.vy * ny;
                    if (dot < 0.0f) {
                        b.vx -= 2.0f * dot * nx;
                        b.vy -= 2.0f * dot * ny;
                    }
                    // Mushroom pinball bumpers give a juicy speed kick!
                    float curSp = sqrtf(b.vx * b.vx + b.vy * b.vy);
                    float wantSp = isBumper ? fminf(124.0f, b.speed * 1.24f) :
                                   isFire   ? fminf(124.0f, b.speed * 1.18f) : b.speed;
                    if (curSp > 1.0f) {
                        b.vx = b.vx / curSp * wantSp;
                        b.vy = b.vy / curSp * wantSp;
                    }
                }

                if (isBumper) {
                    t.bumperPop = 0.24f;
                    t.animTimer = 0.0f;
                    int pts = 15 * b.bounceCombo;
                    _score += pts;
                    _screenShake = 1.6f;
                    addShockRing(t.x, t.y, 20.0f, rgb565BE(255, 195, 75));
                    addParticles(t.x, t.y, 7, rgb565BE(255, 220, 120), 65.0f, 1);
                    if (b.bounceCombo >= 2) {
                        char cbuf[12];
                        snprintf(cbuf, sizeof(cbuf), "X%d +%d", b.bounceCombo, pts);
                        addFloatText(t.x, t.y - 8.0f, cbuf, rgb565BE(255, 225, 110));
                    }
                    if (_input) _input->playSfx(SfxId::BUMPER, b.bounceCombo - 1);
                } else {
                    float dmg = isFire ? 2.0f : 1.0f;
                    t.hp -= dmg;
                    t.hitFlash = 0.16f;
                    t.bumperPop = 0.16f;

                    if (t.hp <= 0.0f) {
                        t.dying = true;
                        t.animTimer = 0.0f;
                        int basePts = isBoss ? 500 :
                                      (t.kind == TargetKind::WISP) ? 75 :
                                      (t.kind == TargetKind::TREE || t.kind == TargetKind::BOAR) ? 50 : 25;
                        int pts = basePts * ((b.bounceCombo >= 3) ? 2 : 1);
                        _score += pts;
                        _screenShake = isBoss ? 5.0f : 2.2f;

                        uint16_t pcol = (t.kind == TargetKind::WISP) ? rgb565BE(95, 240, 245) :
                                        isBoss ? rgb565BE(255, 215, 85) : rgb565BE(245, 120, 85);
                        addShockRing(t.x, t.y, isBoss ? 38.0f : 18.0f, pcol);
                        addParticles(t.x, t.y, isBoss ? 26 : 10, pcol, isBoss ? 95.0f : 65.0f, 2);

                        char pbuf[12];
                        snprintf(pbuf, sizeof(pbuf), "+%d", pts);
                        addFloatText(t.x, t.y - 8.0f, pbuf, isBoss ? rgb565BE(255, 230, 95) : rgb565BE(255, 245, 210));

                        if (!isBoss) {
                            spawnPowerDrop(t.x, t.y, t.kind == TargetKind::WISP);
                        }
                        if (_input) _input->playSfx(isBoss ? SfxId::BOSS_HIT : SfxId::BRICK_BREAK, b.bounceCombo - 1);
                    } else {
                        _score += isBoss ? 30 : 10;
                        _screenShake = isBoss ? 2.8f : 1.4f;
                        addShockRing(t.x, t.y, isBoss ? 26.0f : 15.0f, rgb565BE(255, 235, 180));
                        addParticles(b.x, b.y, 7, rgb565BE(255, 185, 95), 55.0f, 1);
                        if (_input) _input->playSfx(isBoss ? SfxId::BOSS_HIT : SfxId::BUMPER, b.bounceCombo - 1);
                    }
                }
                break; // One target collision per substep
            }
        }

        // Update comet trail once per 60Hz frame
        if (b.active) {
            for (int k = 5; k > 0; --k) { b.trailX[k] = b.trailX[k - 1]; b.trailY[k] = b.trailY[k - 1]; }
            b.trailX[0] = b.x; b.trailY[0] = b.y;
        }
    }

    // Check if all required targets are cleared!
    int remaining = 0;
    for (int i = 0; i < MAX_TARGETS; ++i) {
        if (isTargetRequired(_targets[i])) remaining++;
    }
    if (remaining == 0) {
        _score += 200 * _stage;
        saveBestScore();
        _state = State::STAGE_CLEAR;
        _stageClearTimer = 1.65f;
        addShockRing(0.0f, 0.0f, 82.0f, rgb565BE(255, 225, 95));
        addParticles(0.0f, 0.0f, 26, rgb565BE(255, 220, 100), 95.0f, 2);
        if (_input) _input->playSfx(SfxId::STAGE_CLEAR);
        return;
    }

    // Check if all balls drained
    int activeBalls = 0;
    for (int i = 0; i < MAX_BALLS; ++i) if (_balls[i].active) activeBalls++;
    if (activeBalls == 0) {
        _lives--;
        _hurtFlash = 0.45f;
        _screenShake = 4.5f;
        if (_lives <= 0) {
            _lives = 0;
            _state = State::GAME_OVER;
            saveBestScore();
            if (_input) _input->playSfx(SfxId::GAME_OVER);
        } else {
            _state = State::SERVING;
            spawnServeBall();
            if (_input) _input->playSfx(SfxId::BALL_LOST);
        }
    }
}

void RedPinballGame::render(GfxCanvas& gfx) {
    int shakeX = 0, shakeY = 0;
    if (_screenShake > 0.35f) {
        int mag = (int)(_screenShake + 0.5f);
        shakeX = (int)random(-mag, mag + 1);
        shakeY = (int)random(-mag, mag + 1);
    }

    gfx.restoreBackground(shakeX, shakeY);

    // Subtle red flash ring around rim if a ball was just lost
    if (_hurtFlash > 0.0f) {
        gfx.drawCircleRing(CANVAS_CX, CANVAS_CY, 90, 3, rgb565BE(240, 48, 56));
    }

    // 1. Expanding bumper / slam shockwave rings
    for (int i = 0; i < MAX_RINGS; ++i) {
        const ShockRing& sr = _rings[i];
        if (!sr.active) continue;
        gfx.drawCircleRing(CANVAS_CX + (int)sr.x + shakeX, CANVAS_CY + (int)sr.y + shakeY,
                           (int)sr.r, 1, sr.colBE);
    }

    // 2. Rim danger chevrons wherever an outbound ball approaches the gutter!
    if (_state == State::PLAYING) {
        for (int i = 0; i < MAX_BALLS; ++i) {
            const Ball& b = _balls[i];
            if (!b.active) continue;
            float r = sqrtf(b.x * b.x + b.y * b.y);
            float radVel = (r > 1.0f) ? ((b.x * b.vx + b.y * b.vy) / r) : 0.0f;
            if (r > 52.0f && radVel > 10.0f) {
                float ba = atan2f(b.y, b.x);
                uint16_t warnC = (r > 68.0f) ? rgb565BE(255, 65, 65) : rgb565BE(255, 195, 75);
                gfx.drawArcThick(91.5f, 95.5f, ba - 0.14f, ba + 0.14f, warnC);
            }
        }
    }

    // 3. Red's Curved 360° Rim Paddle!
    {
        float halfSpan = currentPaddleHalfSpan();
        float pr = PADDLE_BASE_R - ((_slamTimer > 0.0f) ? PADDLE_SLAM_DR : 0.0f);
        bool slamming = (_slamTimer > 0.0f);

        // Outer gold trim + plush crimson velvet body + glowing inner bounce edge
        uint16_t outerC = slamming ? rgb565BE(255, 245, 165) :
                          (_wideTimer > 0.0f) ? rgb565BE(255, 215, 75) : rgb565BE(215, 165, 68);
        uint16_t bodyC  = slamming ? rgb565BE(255, 95, 70) : rgb565BE(205, 34, 46);
        uint16_t innerC = slamming ? rgb565BE(255, 255, 245) : rgb565BE(255, 228, 160);

        gfx.drawArcThick(pr - 1.5f, pr + 3.5f, _paddleAngle - halfSpan, _paddleAngle + halfSpan, bodyC);
        gfx.drawArcThick(pr + 2.5f, pr + 4.0f, _paddleAngle - halfSpan, _paddleAngle + halfSpan, outerC);
        gfx.drawArcThick(pr - 2.0f, pr - 0.8f, _paddleAngle - halfSpan + 0.03f, _paddleAngle + halfSpan - 0.03f, innerC);

        // Glowing brass end-cap rivets on the curved paddle
        for (int side = -1; side <= 1; side += 2) {
            float ea = _paddleAngle + side * halfSpan;
            int ex = CANVAS_CX + (int)(cosf(ea) * (pr + 1.0f));
            int ey = CANVAS_CY + (int)(sinf(ea) * (pr + 1.0f));
            gfx.fillCircle(ex, ey, 2, outerC);
        }

        // Little Red Riding Hood riding on her curved rim paddle!
        AnimId ra = ANIM_IDLE;
        if (slamming) ra = ANIM_ATTACK;
        else if (fabsf(_paddleAngVel) > 0.35f) ra = ANIM_RUN;
        uint8_t rf = evalAnimFrame(SPR_RED, ra, _redAnimTime, !slamming);
        int rx = CANVAS_CX + (int)(cosf(_paddleAngle) * (pr + 4.5f)) + shakeX;
        int ry = CANVAS_CY + (int)(sinf(_paddleAngle) * (pr + 4.5f)) + shakeY;
        gfx.drawSprite(SPR_RED, rf, rx, ry, 1, _redFacingLeft, false, false);
    }

    // 4. Aim sightline while Serving!
    if (_state == State::SERVING && _balls[0].active) {
        int bx = CANVAS_CX + (int)_balls[0].x;
        int by = CANVAS_CY + (int)_balls[0].y;
        float aimAng = wrapPi(_paddleAngle + PI_F + 0.06f);
        int ax = bx + (int)(cosf(aimAng) * 34.0f);
        int ay = by + (int)(sinf(aimAng) * 34.0f);
        gfx.drawLine(bx, by, ax, ay, rgb565BE(255, 225, 130), true);
    }

    // 5. Power-Up Drops drifting outward
    for (int i = 0; i < MAX_DROPS; ++i) {
        const PowerDrop& d = _drops[i];
        if (!d.active) continue;
        int dx = CANVAS_CX + (int)(cosf(d.angle) * d.radius) + shakeX;
        int dy = CANVAS_CY + (int)(sinf(d.angle) * d.radius) + shakeY;
        uint16_t gc = (d.kind == PowerKind::MULTI_ORB) ? rgb565BE(85, 240, 248) :
                      (d.kind == PowerKind::WIDE_CAPE) ? rgb565BE(255, 215, 75) :
                      (d.kind == PowerKind::FIREBALL)  ? rgb565BE(255, 80, 60) :
                                                         rgb565BE(105, 245, 125);
        gfx.drawCircleRing(dx, dy, 6, 1, rgb565BE(255, 250, 220));
        gfx.fillCircle(dx, dy, 4, gc);
        const char* lbl = (d.kind == PowerKind::MULTI_ORB) ? "M" :
                          (d.kind == PowerKind::WIDE_CAPE) ? "W" :
                          (d.kind == PowerKind::FIREBALL)  ? "F" : "+";
        gfx.drawText(dx - 2, dy - 3, lbl, rgb565BE(16, 12, 22), 1, false);
    }

    // 6. Targets, Pinball Mushroom Bumpers, and Center Bosses (Y-sorted!)
    int order[MAX_TARGETS];
    int nVis = 0;
    float activeBossHpFrac = -1.0f;

    for (int i = 0; i < MAX_TARGETS; ++i) {
        if (_targets[i].active) order[nVis++] = i;
    }
    for (int i = 1; i < nVis; ++i) {
        int key = order[i], j = i - 1;
        while (j >= 0 && _targets[order[j]].y > _targets[key].y) { order[j + 1] = order[j]; j--; }
        order[j + 1] = key;
    }

    for (int k = 0; k < nVis; ++k) {
        const Target& t = _targets[order[k]];
        bool isBoss = (t.kind == TargetKind::BOSS_TOLL || t.kind == TargetKind::BOSS_WIDOW || t.kind == TargetKind::BOSS_WOLF);
        if (isBoss && !t.dying) activeBossHpFrac = t.hp / t.maxHp;

        int tx = CANVAS_CX + (int)t.x + shakeX;
        int ty = CANVAS_CY + (int)t.y + shakeY;

        // Glowing pinball bumper base ring under Mushrooms & Bosses
        if (t.kind == TargetKind::MUSHROOM) {
            uint16_t rc = (t.bumperPop > 0.0f) ? rgb565BE(255, 245, 160) : rgb565BE(215, 125, 65);
            gfx.drawCircleRing(tx, ty + 2, (t.bumperPop > 0.0f) ? 12 : 10, 1, rc);
        } else if (isBoss && !t.dying) {
            uint16_t bc = t.telegraphing ? rgb565BE(255, 65, 65) : rgb565BE(165, 55, 75);
            gfx.drawCircleRing(tx, ty + 2, 21, 1, bc);
        }

        int shadowRx = isBoss ? 15 : 8;
        gfx.fillEllipseShadow(tx, ty + (isBoss ? 18 : 10), shadowRx, shadowRx / 3 + 1);

        AnimId ta = ANIM_IDLE;
        bool loop = true;
        if (t.dying) { ta = ANIM_DEATH; loop = false; }
        else if (t.hitFlash > 0.0f) { ta = ANIM_HIT; loop = false; }
        else if (t.bumperPop > 0.0f || t.telegraphing) { ta = ANIM_ATTACK; loop = true; }
        else if (t.orbitSpeed != 0.0f && (t.kind == TargetKind::WOLF || t.kind == TargetKind::CROW || t.kind == TargetKind::BOAR)) {
            ta = ANIM_RUN;
        }

        uint8_t tf = evalAnimFrame(t.sprite, ta, t.animTimer, loop);
        bool flipX = (t.x > 0.0f);
        gfx.drawSprite(t.sprite, tf, tx, ty - (t.bumperPop > 0.0f ? 2 : 0),
                       1, flipX, (t.hitFlash > 0.08f), t.telegraphing);

        // Mini HP pips for multi-HP non-boss creatures (Wolves, Trees, Boars)
        if (!isBoss && !t.dying && t.kind != TargetKind::MUSHROOM && t.maxHp > 1.0f) {
            int maxP = (int)t.maxHp;
            int curP = (int)ceilf(t.hp);
            for (int p = 0; p < maxP; ++p) {
                int px = tx + (p - (maxP - 1) * 0.5f) * 4;
                uint16_t pc = (p < curP) ? rgb565BE(245, 75, 75) : rgb565BE(55, 35, 45);
                gfx.fillRect(px - 1, ty - 14, 3, 2, pc);
            }
        }
    }

    // 7. Boss Projectiles
    for (int i = 0; i < MAX_SHOTS; ++i) {
        const BossShot& s = _shots[i];
        if (!s.active) continue;
        int sx = CANVAS_CX + (int)s.x + shakeX;
        int sy = CANVAS_CY + (int)s.y + shakeY;
        gfx.fillCircle(sx, sy, 3, s.colBE);
        gfx.fillCircle(sx, sy, 1, rgb565BE(255, 255, 240));
    }

    // 8. Glowing Lantern Orbs + Comet Trails!
    for (int i = 0; i < MAX_BALLS; ++i) {
        const Ball& b = _balls[i];
        if (!b.active) continue;
        bool isFire = (b.fireTimer > 0.0f);

        // Draw tapering comet trail
        for (int k = 5; k >= 1; --k) {
            int tx = CANVAS_CX + (int)b.trailX[k] + shakeX;
            int ty = CANVAS_CY + (int)b.trailY[k] + shakeY;
            int tr = (k <= 2) ? 2 : 1;
            uint16_t tc = isFire ? ((k <= 2) ? rgb565BE(255, 95, 45) : rgb565BE(185, 42, 35))
                                 : ((k <= 2) ? rgb565BE(245, 185, 65) : rgb565BE(135, 95, 45));
            gfx.fillCircle(tx, ty, tr, tc);
        }

        int bx = CANVAS_CX + (int)b.x + shakeX;
        int by = CANVAS_CY + (int)b.y + shakeY;
        uint16_t outerC = isFire ? rgb565BE(255, 70, 45) : rgb565BE(255, 200, 70);
        uint16_t coreC  = isFire ? rgb565BE(255, 240, 145) : rgb565BE(255, 252, 235);
        gfx.fillCircle(bx, by, 4, outerC);
        gfx.fillCircle(bx, by, 2, coreC);
    }

    // 9. Particles & Float Texts
    for (int i = 0; i < MAX_PARTICLES; ++i) {
        const Particle& p = _particles[i];
        if (!p.active) continue;
        int px = CANVAS_CX + (int)p.x;
        int py = CANVAS_CY + (int)p.y;
        if (p.size <= 1) gfx.putPixel(px, py, p.colBE);
        else gfx.fillRect(px, py, p.size, p.size, p.colBE);
    }

    for (int i = 0; i < MAX_FLOATS; ++i) {
        const FloatText& f = _floats[i];
        if (!f.active) continue;
        gfx.drawTextCentered(CANVAS_CX + (int)f.x, CANVAS_CY + (int)f.y, f.text, f.colBE, 1, true);
    }

    // 10. CIRCULAR RIM HUD
    if (_state == State::PLAYING || _state == State::SERVING || _state == State::STAGE_CLEAR) {
        if (activeBossHpFrac >= 0.0f) {
            float aStart = -PI_F * 0.72f, aEnd = -PI_F * 0.28f;
            gfx.drawArcThick(90.5f, 94.5f, aStart, aEnd, rgb565BE(52, 18, 26));
            gfx.drawArcThick(91.0f, 94.0f, aStart, aStart + (aEnd - aStart) * activeBossHpFrac,
                             rgb565BE(245, 52, 62));
        }

        char hbuf[28];
        snprintf(hbuf, sizeof(hbuf), "S%d  %d", _stage, _score);
        gfx.drawTextCentered(CANVAS_CX, 10, hbuf, rgb565BE(255, 242, 210), 1, true);

        // Hearts at bottom safe edge
        for (int h = 0; h < _lives; ++h) {
            int hx = CANVAS_CX + (int)((h - (_lives - 1) * 0.5f) * 9.0f);
            gfx.drawHeart(hx, 181, rgb565BE(240, 52, 66));
        }

        if (_state == State::SERVING) {
            if (((int)(_clock * 4.0f) & 1) == 0) {
                gfx.drawTextCentered(CANVAS_CX, 165, "TAP TO LAUNCH!", rgb565BE(255, 225, 95), 1, true);
            }
        }

        if (_stageBannerTimer > 0.0f) {
            char sbuf[20];
            snprintf(sbuf, sizeof(sbuf), "STAGE %d", _stage);
            gfx.drawTextCentered(CANVAS_CX, 56, sbuf, rgb565BE(255, 205, 85), 1, true);
            gfx.drawTextCentered(CANVAS_CX, 68, _stageTitle, rgb565BE(255, 245, 225), 2, true);
        }

        if (_state == State::STAGE_CLEAR) {
            gfx.drawTextCentered(CANVAS_CX, 88, "STAGE CLEAR!", rgb565BE(255, 230, 95), 2, true);
        }
    }

    // 11. TITLE OVERLAY
    if (_state == State::TITLE) {
        gfx.drawTextCentered(CANVAS_CX, 24, "BRIAR", rgb565BE(245, 58, 66), 2, true);
        gfx.drawTextCentered(CANVAS_CX, 42, "PINBALL", rgb565BE(255, 222, 115), 2, true);

        gfx.drawTextCentered(CANVAS_CX, 134, "SPIN: 360 PADDLE", rgb565BE(220, 232, 245), 1, true);
        gfx.drawTextCentered(CANVAS_CX, 145, "TAP: POWER SLAM!", rgb565BE(255, 195, 115), 1, true);

        if (((int)(_clock * 3.0f) & 1) == 0) {
            gfx.drawTextCentered(CANVAS_CX, 162, "TAP / CLICK PLAY", rgb565BE(255, 230, 95), 1, true);
        }
        if (_bestScore > 0) {
            char bbuf[24];
            snprintf(bbuf, sizeof(bbuf), "BEST %d", _bestScore);
            gfx.drawTextCentered(CANVAS_CX, 177, bbuf, rgb565BE(185, 175, 205), 1, true);
        }
    }

    // 12. GAME OVER OVERLAY
    if (_state == State::GAME_OVER) {
        gfx.fillCircle(CANVAS_CX, CANVAS_CY, 66, rgb565BE(16, 10, 22));
        gfx.drawCircleRing(CANVAS_CX, CANVAS_CY, 66, 2, rgb565BE(225, 55, 65));
        gfx.drawCircleRing(CANVAS_CX, CANVAS_CY, 62, 1, rgb565BE(245, 195, 85));

        gfx.drawTextCentered(CANVAS_CX, 54, "DRAINED!", rgb565BE(245, 68, 72), 2, true);

        char buf[32];
        snprintf(buf, sizeof(buf), "SCORE %d", _score);
        gfx.drawTextCentered(CANVAS_CX, 80, buf, rgb565BE(255, 240, 200), 1, true);
        snprintf(buf, sizeof(buf), "STAGE %d", _stage);
        gfx.drawTextCentered(CANVAS_CX, 93, buf, rgb565BE(210, 220, 235), 1, true);
        snprintf(buf, sizeof(buf), "BEST %d", _bestScore);
        gfx.drawTextCentered(CANVAS_CX, 107, buf, rgb565BE(255, 205, 85), 1, true);

        if (((int)(_clock * 3.0f) & 1) == 0) {
            gfx.drawTextCentered(CANVAS_CX, 128, "TAP / CLICK RETRY", rgb565BE(255, 245, 215), 1, true);
        }
    }
}

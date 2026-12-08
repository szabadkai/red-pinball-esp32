#pragma once
#include <stdint.h>
#include "gfx_canvas.h"
#include "input_hw.h"

class RedPinballGame {
public:
    void begin(InputHardware* input);
    void update(float dt, const InputState& in);
    void render(GfxCanvas& gfx);

private:
    enum class State : uint8_t {
        TITLE = 0,
        SERVING,
        PLAYING,
        STAGE_CLEAR,
        GAME_OVER
    };

    enum class TargetKind : uint8_t {
        BRAMBLE = 0, // Destructible 1 HP briar brick
        MUSHROOM,    // Bouncy pinball bumper! (indestructible until stage clears)
        WISP,        // Bonus spirit -> always drops a power-up gem!
        WOLF,        // Orbiting 2 HP wolf
        CROW,        // Fast orbiting 1 HP crow
        TREE,        // Sturdy 3 HP oak bumper-brick
        BOAR,        // Orbiting 3 HP wild boar
        BOSS_TOLL,   // Center Boss: The Tollkeeper (48x48)
        BOSS_WIDOW,  // Center Boss: The Bell Widow (48x48)
        BOSS_WOLF    // Center Boss: Alpha Wolf (48x48)
    };

    enum class PowerKind : uint8_t {
        MULTI_ORB = 0,
        WIDE_CAPE,
        FIREBALL,
        EXTRA_HEART
    };

    struct Ball {
        bool active;
        float x, y;          // Relative to CANVAS_CX, CANVAS_CY
        float vx, vy;
        float speed;
        float fireTimer;     // >0 = Crimson Fireball (2x dmg, pierces 1-HP brambles!)
        float idleTimer;     // Anti-stuck safeguard
        float paddleIgnore;  // Brief cooldown after paddle bounce
        int   bounceCombo;   // Escalating pinball bumper combo since last paddle hit
        float trailX[6];
        float trailY[6];
    };

    struct Target {
        bool active;
        bool dying;
        TargetKind kind;
        SpriteId sprite;
        float orbitR;
        float angle;
        float orbitSpeed;
        float x, y;          // Relative to center
        float hitRadius;
        float hp;
        float maxHp;
        float animTimer;
        float hitFlash;
        float bumperPop;     // Visual squash/ring flash on pinball bounce
        float attackTimer;   // Boss attack cadence
        bool  telegraphing;
    };

    struct BossShot {
        bool active;
        bool reflected;      // Paddle bounces boss shots right back at the boss!
        float x, y;
        float vx, vy;
        uint16_t colBE;
        float life;
    };

    struct PowerDrop {
        bool active;
        PowerKind kind;
        float angle;
        float radius;
        float speed;
    };

    struct ShockRing {
        bool active;
        float x, y;
        float r, maxR;
        uint16_t colBE;
    };

    struct Particle {
        bool active;
        float x, y, vx, vy;
        float life, maxLife;
        uint16_t colBE;
        uint8_t size;
    };

    struct FloatText {
        bool active;
        float x, y, vy, life;
        uint16_t colBE;
        char text[14];
    };

    void startNewGame();
    void loadStage(int stage);
    void setupTitleDemo();
    void spawnServeBall();
    void launchServeBall();
    void spawnExtraBalls(int count, float originX, float originY);
    void triggerPowerSlam();
    void addTarget(TargetKind kind, float orbitR, float angle, float orbitSpeed);
    void spawnPowerDrop(float x, float y, bool guaranteed);
    void addShockRing(float x, float y, float maxR, uint16_t colBE);
    void addParticles(float x, float y, int count, uint16_t colBE, float speed = 60.0f, uint8_t sz = 2);
    void addFloatText(float x, float y, const char* txt, uint16_t colBE);
    void saveBestScore();
    bool isTargetRequired(const Target& t) const;
    float currentPaddleHalfSpan() const;

    InputHardware* _input = nullptr;
    State _state = State::TITLE;

    // Curved 360° paddle + Red Riding Hood
    float _paddleAngle = 1.570796f;       // Bottom (6 o'clock)
    float _paddleTargetAngle = 1.570796f;
    float _paddleAngVel = 0.0f;
    bool  _redFacingLeft = false;
    float _redAnimTime = 0.0f;
    float _slamTimer = 0.0f;              // >0 while paddle thrusts inward & flashes!
    float _slamCooldown = 0.0f;
    float _wideTimer = 0.0f;              // >0 while Wide Cape powerup active
    float _hurtFlash = 0.0f;

    // Progress
    int _lives = 4;
    static constexpr int MAX_LIVES = 5;
    int _score = 0;
    int _bestScore = 0;
    int _stage = 1;
    float _stageBannerTimer = 0.0f;
    float _stageClearTimer = 0.0f;
    float _screenShake = 0.0f;
    float _clock = 0.0f;
    char _stageTitle[18] = {};

    static constexpr int MAX_BALLS = 4;
    static constexpr int MAX_TARGETS = 22;
    static constexpr int MAX_SHOTS = 10;
    static constexpr int MAX_DROPS = 6;
    static constexpr int MAX_RINGS = 10;
    static constexpr int MAX_PARTICLES = 64;
    static constexpr int MAX_FLOATS = 8;

    Ball _balls[MAX_BALLS];
    Target _targets[MAX_TARGETS];
    BossShot _shots[MAX_SHOTS];
    PowerDrop _drops[MAX_DROPS];
    ShockRing _rings[MAX_RINGS];
    Particle _particles[MAX_PARTICLES];
    FloatText _floats[MAX_FLOATS];
};

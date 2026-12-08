#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

enum class PanelDriver : uint8_t {
    CO5300 = 0, // TFD12MASBCTB4_V0_07 (CST816D touch)
    SH8601 = 1  // DXQ120MYB2416A      (CHSC5816 touch)
};

class DisplayQSPI {
public:
    bool begin(PanelDriver driver);
    void setBrightness(uint8_t level);

    // Synchronous 2x flush (195x195 -> 390x390)
    void flushFrame2x(const uint16_t* fb195BE);

    // Dual-core asynchronous double-buffered flush on Core 0
    bool startAsyncTask();
    void waitFlushDone();
    void submitFrame2x(const uint16_t* fb195BE);
    uint32_t lastFlushUs() const { return _lastFlushUs; }
    PanelDriver driver() const { return _driver; }

private:
    static void displayTaskEntry(void* arg);
    void displayTaskLoop();

    void csLow();
    void csHigh();
    void writeCmd(uint8_t c);
    void writeC8D8(uint8_t c, uint8_t d);
    void writeC8D16D16(uint8_t c, uint16_t d1, uint16_t d2);

    PanelDriver _driver = PanelDriver::CO5300;
    void* _spiHandle = nullptr;
    uint8_t* _dmaBuf[2] = {nullptr, nullptr};
    bool _initialized = false;

    // Async Core 0 flush task state
    SemaphoreHandle_t _frameReadySem = nullptr;
    SemaphoreHandle_t _flushDoneSem = nullptr;
    const uint16_t* volatile _pendingFb = nullptr;
    volatile uint32_t _lastFlushUs = 0;
    volatile bool _pendingBrightness = false;
    volatile uint8_t _targetBrightness = 240;
};

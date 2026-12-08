#include "display_qspi.h"
#include "pin_config.h"
#include <Arduino.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include <string.h>

// 195 source rows = 39 strips * 5 source rows = 39 strips * 10 physical rows (390 rows exact!)
static constexpr int SRC_STRIP_ROWS = 5;
static constexpr int DST_STRIP_ROWS = SRC_STRIP_ROWS * 2;          // 10 physical rows
static constexpr int STRIP_BYTES    = SCREEN_WIDTH * DST_STRIP_ROWS * 2; // 7,800 bytes
static constexpr int NUM_STRIPS     = CANVAS_H / SRC_STRIP_ROWS;   // 39 strips

inline void DisplayQSPI::csLow() {
    digitalWrite(SCREEN_CS, LOW);
}

inline void DisplayQSPI::csHigh() {
    digitalWrite(SCREEN_CS, HIGH);
}

void DisplayQSPI::writeCmd(uint8_t c) {
    spi_transaction_ext_t t;
    memset(&t, 0, sizeof(t));
    t.base.flags = 0;
    t.base.cmd = 0x02;
    t.base.addr = ((uint32_t)c) << 8;
    t.base.length = 0;

    csLow();
    spi_device_polling_transmit((spi_device_handle_t)_spiHandle, (spi_transaction_t*)&t);
    csHigh();
}

void DisplayQSPI::writeC8D8(uint8_t c, uint8_t d) {
    spi_transaction_ext_t t;
    memset(&t, 0, sizeof(t));
    t.base.flags = SPI_TRANS_USE_TXDATA;
    t.base.cmd = 0x02;
    t.base.addr = ((uint32_t)c) << 8;
    t.base.tx_data[0] = d;
    t.base.length = 8;

    csLow();
    spi_device_polling_transmit((spi_device_handle_t)_spiHandle, (spi_transaction_t*)&t);
    csHigh();
}

void DisplayQSPI::writeC8D16D16(uint8_t c, uint16_t d1, uint16_t d2) {
    spi_transaction_ext_t t;
    memset(&t, 0, sizeof(t));
    t.base.flags = SPI_TRANS_USE_TXDATA;
    t.base.cmd = 0x02;
    t.base.addr = ((uint32_t)c) << 8;
    t.base.tx_data[0] = d1 >> 8;
    t.base.tx_data[1] = d1 & 0xFF;
    t.base.tx_data[2] = d2 >> 8;
    t.base.tx_data[3] = d2 & 0xFF;
    t.base.length = 32;

    csLow();
    spi_device_polling_transmit((spi_device_handle_t)_spiHandle, (spi_transaction_t*)&t);
    csHigh();
}

bool DisplayQSPI::begin(PanelDriver driver) {
    _driver = driver;

    pinMode(SCREEN_EN, OUTPUT);
    digitalWrite(SCREEN_EN, HIGH);
    delay(30);

    pinMode(SCREEN_CS, OUTPUT);
    digitalWrite(SCREEN_CS, HIGH);

    spi_bus_config_t buscfg = {};
    buscfg.mosi_io_num = SCREEN_SDIO0;
    buscfg.miso_io_num = SCREEN_SDIO1;
    buscfg.sclk_io_num = SCREEN_SCLK;
    buscfg.quadwp_io_num = SCREEN_SDIO2;
    buscfg.quadhd_io_num = SCREEN_SDIO3;
    buscfg.data4_io_num = -1;
    buscfg.data5_io_num = -1;
    buscfg.data6_io_num = -1;
    buscfg.data7_io_num = -1;
    buscfg.max_transfer_sz = STRIP_BYTES + 16;
    buscfg.flags = SPICOMMON_BUSFLAG_MASTER | SPICOMMON_BUSFLAG_GPIO_PINS;
    buscfg.intr_flags = 0;

    esp_err_t ret = spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO);
    if (ret != ESP_OK) {
        Serial.printf("[DISP] spi_bus_initialize failed: %d\n", (int)ret);
        return false;
    }

    spi_device_interface_config_t devcfg = {};
    devcfg.command_bits = 8;
    devcfg.address_bits = 24;
    devcfg.dummy_bits = 0;
    devcfg.mode = 0;
    devcfg.clock_speed_hz = 80000000;
    devcfg.spics_io_num = -1;
    devcfg.flags = SPI_DEVICE_HALFDUPLEX;
    devcfg.queue_size = 2;

    spi_device_handle_t handle = nullptr;
    ret = spi_bus_add_device(SPI2_HOST, &devcfg, &handle);
    if (ret != ESP_OK) {
        Serial.printf("[DISP] spi_bus_add_device failed: %d\n", (int)ret);
        return false;
    }
    _spiHandle = handle;
    spi_device_acquire_bus(handle, portMAX_DELAY);

    _dmaBuf[0] = (uint8_t*)heap_caps_aligned_alloc(16, STRIP_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    _dmaBuf[1] = (uint8_t*)heap_caps_aligned_alloc(16, STRIP_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!_dmaBuf[0] || !_dmaBuf[1]) {
        Serial.println("[DISP] DMA buffer allocation failed!");
        return false;
    }

    // Hardware reset panel
    pinMode(SCREEN_RST, OUTPUT);
    digitalWrite(SCREEN_RST, HIGH);
    delay(10);
    digitalWrite(SCREEN_RST, LOW);
    delay(200);
    digitalWrite(SCREEN_RST, HIGH);
    delay(200);

    if (_driver == PanelDriver::CO5300) {
        writeCmd(0x11); // Sleep Out
        delay(120);
        writeC8D8(0xFE, 0x00);
        writeC8D8(0xC4, 0x80);
        writeC8D8(0x36, 0x00);
        writeC8D8(0x3A, 0x55); // 16-bit RGB565
        writeC8D8(0x53, 0x20);
        writeC8D8(0x63, 0xFF);
        writeCmd(0x29);        // Display ON
        writeC8D8(0x51, 0xE8);
        writeC8D8(0x58, 0x00);
        writeCmd(0x20);
        delay(10);
    } else {
        writeCmd(0x11);
        delay(120);
        writeCmd(0x13);
        writeCmd(0x20);
        writeC8D8(0x36, 0x00);
        writeC8D8(0x3A, 0x05);
        writeCmd(0x29);
        writeC8D8(0x53, 0x28);
        writeC8D8(0x51, 0xE8);
        writeC8D8(0x58, 0x00);
        delay(10);
    }

    _initialized = true;
    return true;
}

void DisplayQSPI::setBrightness(uint8_t level) {
    if (!_initialized) return;
    if (_frameReadySem) {
        _targetBrightness = level;
        _pendingBrightness = true;
    } else {
        writeC8D8(0x51, level);
    }
}

// Crisp nearest-neighbor 2x horizontal + 2x vertical expander: 5x195 -> 10x390 pixels
static inline void IRAM_ATTR expandStrip2x(const uint16_t* __restrict__ srcBase, uint8_t* __restrict__ dstBytes) {
    uint32_t* dst32 = (uint32_t*)dstBytes;
    for (int r = 0; r < SRC_STRIP_ROWS; ++r) {
        const uint16_t* s = srcBase + r * CANVAS_W;
        uint32_t* out0 = dst32 + (r * 2) * CANVAS_W;
        uint32_t* out1 = dst32 + (r * 2 + 1) * CANVAS_W;
        for (int x = 0; x < CANVAS_W; ++x) {
            uint32_t p = s[x];
            uint32_t pair = (p << 16) | p;
            out0[x] = pair;
            out1[x] = pair;
        }
    }
}

void DisplayQSPI::flushFrame2x(const uint16_t* fb195BE) {
    if (!_initialized || !fb195BE) return;
    uint32_t t0 = micros();

    writeC8D16D16(0x2A, 0, SCREEN_WIDTH - 1);
    writeC8D16D16(0x2B, 0, SCREEN_HEIGHT - 1);
    writeCmd(0x2C);

    spi_device_handle_t handle = (spi_device_handle_t)_spiHandle;
    spi_transaction_ext_t trans[2];

    // Pre-expand strip 0 into DMA buffer 0
    expandStrip2x(fb195BE, _dmaBuf[0]);

    csLow();

    int cur = 0;
    for (int i = 0; i < NUM_STRIPS; ++i) {
        spi_transaction_ext_t& t = trans[cur];
        memset(&t, 0, sizeof(t));
        if (i == 0) {
            t.base.flags = SPI_TRANS_MODE_QIO;
            t.base.cmd = 0x32;
            t.base.addr = 0x003C00;
        } else {
            t.base.flags = SPI_TRANS_MODE_QIO | SPI_TRANS_VARIABLE_CMD |
                           SPI_TRANS_VARIABLE_ADDR | SPI_TRANS_VARIABLE_DUMMY;
            t.command_bits = 0;
            t.address_bits = 0;
            t.dummy_bits = 0;
        }
        t.base.tx_buffer = _dmaBuf[cur];
        t.base.length = STRIP_BYTES * 8;

        spi_device_polling_start(handle, (spi_transaction_t*)&t, portMAX_DELAY);

        // Expand next strip into the other DMA ping-pong buffer while QSPI DMA runs!
        if (i + 1 < NUM_STRIPS) {
            expandStrip2x(fb195BE + (i + 1) * SRC_STRIP_ROWS * CANVAS_W, _dmaBuf[1 - cur]);
        }

        spi_device_polling_end(handle, portMAX_DELAY);
        cur = 1 - cur;
    }

    csHigh();
    _lastFlushUs = micros() - t0;
}

bool DisplayQSPI::startAsyncTask() {
    _frameReadySem = xSemaphoreCreateBinary();
    _flushDoneSem = xSemaphoreCreateBinary();
    if (!_frameReadySem || !_flushDoneSem) return false;
    xSemaphoreGive(_flushDoneSem); // Initially idle and ready
    BaseType_t ok = xTaskCreatePinnedToCore(
        displayTaskEntry, "qspi_disp", 4096, this, 2, nullptr, 0);
    return ok == pdPASS;
}

void DisplayQSPI::displayTaskEntry(void* arg) {
    ((DisplayQSPI*)arg)->displayTaskLoop();
}

void DisplayQSPI::displayTaskLoop() {
    while (true) {
        xSemaphoreTake(_frameReadySem, portMAX_DELAY);
        if (_pendingBrightness) {
            _pendingBrightness = false;
            writeC8D8(0x51, _targetBrightness);
        }
        const uint16_t* fb = _pendingFb;
        if (fb) {
            flushFrame2x(fb);
        }
        xSemaphoreGive(_flushDoneSem);
    }
}

void DisplayQSPI::waitFlushDone() {
    if (_flushDoneSem) {
        xSemaphoreTake(_flushDoneSem, portMAX_DELAY);
    }
}

void DisplayQSPI::submitFrame2x(const uint16_t* fb195BE) {
    _pendingFb = fb195BE;
    xSemaphoreGive(_frameReadySem);
}

#include "rc522.h"

#include <stdbool.h>

#include "board_pins.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define RC522_SPI_HZ 4000000 /* the chip takes up to 10 MHz; breadboard wires: stay lower */

/* Registers (MFRC522 datasheet section 9) */
#define REG_COMMAND     0x01
#define REG_COMIRQ      0x04
#define REG_ERROR       0x06
#define REG_STATUS2     0x08
#define REG_FIFODATA    0x09
#define REG_FIFOLEVEL   0x0A
#define REG_CONTROL     0x0C
#define REG_BITFRAMING  0x0D
#define REG_COLL        0x0E
#define REG_MODE        0x11
#define REG_TXMODE      0x12
#define REG_RXMODE      0x13
#define REG_TXCONTROL   0x14
#define REG_TXASK       0x15
#define REG_MODWIDTH    0x24
#define REG_TMODE       0x2A
#define REG_TPRESCALER  0x2B
#define REG_TRELOADH    0x2C
#define REG_TRELOADL    0x2D
#define REG_VERSION     0x37

#define CMD_IDLE        0x00
#define CMD_TRANSCEIVE  0x0C
#define CMD_MFAUTHENT   0x0E
#define CMD_SOFTRESET   0x0F

#define IRQ_TIMER       0x01
#define IRQ_ERR         0x02
#define IRQ_IDLE        0x10
#define IRQ_RX          0x20
#define ERR_FATAL       0x1B /* BufferOvfl | CollErr | ParityErr | ProtocolErr */
#define STATUS2_CRYPTO1 0x08

#define WAIT_MS 40 /* software limit on top of the chip's 25 ms timer */

static spi_device_handle_t s_dev;
static uint8_t s_version;

static uint8_t rd(uint8_t reg) {
    spi_transaction_t t = {.flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_USE_RXDATA, .length = 16};
    t.tx_data[0] = (uint8_t)(0x80 | (reg << 1));
    spi_device_polling_transmit(s_dev, &t);
    return t.rx_data[1];
}

static void wr(uint8_t reg, uint8_t val) {
    spi_transaction_t t = {.flags = SPI_TRANS_USE_TXDATA, .length = 16};
    t.tx_data[0] = (uint8_t)((reg << 1) & 0x7E);
    t.tx_data[1] = val;
    spi_device_polling_transmit(s_dev, &t);
}

static void set_bits(uint8_t reg, uint8_t mask) {
    wr(reg, (uint8_t)(rd(reg) | mask));
}

static void clear_bits(uint8_t reg, uint8_t mask) {
    wr(reg, (uint8_t)(rd(reg) & ~mask));
}

/* Run a chip command with the FIFO loaded; wait until one of done_irq or the timer fires.
 * Returns the ComIrqReg bits seen, 0 on the software timeout. */
static uint8_t run(uint8_t cmd, const uint8_t *fifo, size_t n, uint8_t tx_bits, uint8_t done_irq) {
    wr(REG_COMMAND, CMD_IDLE);
    wr(REG_COMIRQ, 0x7F);   /* clear every interrupt flag */
    wr(REG_FIFOLEVEL, 0x80); /* flush */
    for (size_t i = 0; i < n; i++) {
        wr(REG_FIFODATA, fifo[i]);
    }
    wr(REG_BITFRAMING, tx_bits);
    wr(REG_COMMAND, cmd);
    if (cmd == CMD_TRANSCEIVE) {
        set_bits(REG_BITFRAMING, 0x80); /* StartSend */
    }
    int64_t end = esp_timer_get_time() + WAIT_MS * 1000;
    uint8_t irq = 0;
    while (esp_timer_get_time() < end) {
        irq = rd(REG_COMIRQ);
        if (irq & (done_irq | IRQ_TIMER)) {
            break;
        }
        irq = 0;
    }
    clear_bits(REG_BITFRAMING, 0x80);
    if (cmd != CMD_TRANSCEIVE) {
        wr(REG_COMMAND, CMD_IDLE);
    }
    return irq;
}

static int link_transceive(void *ctx, const uint8_t *tx, size_t tx_len, uint8_t tx_last_bits,
                           uint8_t *rx, size_t rx_max, uint8_t *rx_last_bits) {
    (void)ctx;
    *rx_last_bits = 0;
    uint8_t irq = run(CMD_TRANSCEIVE, tx, tx_len, (uint8_t)(tx_last_bits & 7u), IRQ_RX | IRQ_IDLE);
    wr(REG_COMMAND, CMD_IDLE);
    if (!(irq & (IRQ_RX | IRQ_IDLE))) {
        return -1; /* timer (no card) or the software timeout */
    }
    if (rd(REG_ERROR) & ERR_FATAL) {
        return -1;
    }
    int n = rd(REG_FIFOLEVEL) & 0x7F;
    if (n > (int)rx_max) {
        n = (int)rx_max;
    }
    for (int i = 0; i < n; i++) {
        rx[i] = rd(REG_FIFODATA);
    }
    *rx_last_bits = (uint8_t)(rd(REG_CONTROL) & 0x07);
    return n;
}

static bool link_authenticate(void *ctx, uint8_t cmd, uint8_t block,
                              const uint8_t key[MIFARE_KEY_LEN], const uint8_t uid4[4]) {
    (void)ctx;
    uint8_t f[12] = {cmd, block};
    for (int i = 0; i < MIFARE_KEY_LEN; i++) {
        f[2 + i] = key[i];
    }
    for (int i = 0; i < 4; i++) {
        f[8 + i] = uid4[i];
    }
    uint8_t irq = run(CMD_MFAUTHENT, f, sizeof(f), 0, IRQ_IDLE);
    return (irq & IRQ_IDLE) && !(rd(REG_ERROR) & ERR_FATAL) &&
           (rd(REG_STATUS2) & STATUS2_CRYPTO1);
}

static void link_stop_crypto(void *ctx) {
    (void)ctx;
    clear_bits(REG_STATUS2, STATUS2_CRYPTO1);
}

static const mifare_link_t s_link = {link_transceive, link_authenticate, link_stop_crypto, NULL};

const mifare_link_t *rc522_link(void) {
    return &s_link;
}

uint8_t rc522_version(void) {
    return s_version;
}

esp_err_t rc522_start(void) {
    if (s_dev == NULL) {
        gpio_config_t rst = {.pin_bit_mask = 1ull << PIN_RC522_RST, .mode = GPIO_MODE_OUTPUT};
        gpio_config(&rst);
        spi_bus_config_t bus = {.mosi_io_num = PIN_RC522_MOSI,
                                .miso_io_num = PIN_RC522_MISO,
                                .sclk_io_num = PIN_RC522_SCK,
                                .quadwp_io_num = -1,
                                .quadhd_io_num = -1};
        spi_device_interface_config_t dev = {.clock_speed_hz = RC522_SPI_HZ,
                                             .mode = 0,
                                             .spics_io_num = PIN_RC522_CS,
                                             .queue_size = 1};
        esp_err_t err = spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_DISABLED);
        if (err == ESP_OK) {
            err = spi_bus_add_device(SPI3_HOST, &dev, &s_dev);
        }
        if (err != ESP_OK) {
            return err;
        }
        gpio_pullup_en(PIN_RC522_MISO); /* an open MISO reads 0xFF, not noise */
    }
    gpio_set_level(PIN_RC522_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PIN_RC522_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(50)); /* oscillator start-up */
    s_version = rd(REG_VERSION);
    if (s_version == 0x00 || s_version == 0xFF) {
        return ESP_ERR_NOT_FOUND;
    }
    wr(REG_COMMAND, CMD_SOFTRESET);
    vTaskDelay(pdMS_TO_TICKS(50));
    wr(REG_TXMODE, 0x00);       /* 106 kbit/s, no hardware CRC (mifare.c adds CRC_A) */
    wr(REG_RXMODE, 0x00);
    wr(REG_MODWIDTH, 0x26);
    wr(REG_TMODE, 0x80);        /* timer starts at the end of every transmission */
    wr(REG_TPRESCALER, 0xA9);   /* 13.56 MHz / (2 x 169 + 1) = 40 kHz, 25 us per tick */
    wr(REG_TRELOADH, 0x03);     /* 1000 ticks = 25 ms answer timeout */
    wr(REG_TRELOADL, 0xE8);
    wr(REG_TXASK, 0x40);        /* 100 % ASK */
    wr(REG_MODE, 0x3D);         /* CRC preset 0x6363 (ISO 14443A) */
    clear_bits(REG_COLL, 0x80); /* ValuesAfterColl = 0, for anticollision */
    set_bits(REG_TXCONTROL, 0x03); /* antenna on: TX1 and TX2 */
    return ESP_OK;
}

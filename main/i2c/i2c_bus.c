// ESP-IDF i2c_master adapter — see i2c_bus.h.

#include "i2c_bus.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "sdkconfig.h"

static const char *TAG = "i2c_bus";

#define I2C_7BIT_ADDR_COUNT 128

#define CLK_MIN_HZ 10000
#define CLK_MAX_HZ 400000

typedef struct {
    i2c_master_dev_handle_t handle;
    uint32_t speed_hz; // speed the handle was created with
} dev_cache_entry_t;

static i2c_master_bus_handle_t s_bus;
static dev_cache_entry_t s_devs[I2C_7BIT_ADDR_COUNT];
static uint32_t s_speed_hz = CONFIG_BRIDGE_I2C_CLK_HZ;

static esp_err_t s_last_err = ESP_OK;
static i2c_bus_op_t s_last_op = I2C_BUS_OP_NONE;

// Boot-time pin continuity result (see probe_pin).
static uint8_t s_sda_selftest;
static uint8_t s_scl_selftest;

// Kconfig bools are absent from sdkconfig.h when disabled — usable in #ifdef
// only, not as a C rvalue.
#ifdef CONFIG_BRIDGE_I2C_INTERNAL_PULLUP
#define BRIDGE_INTERNAL_PULLUP true
#else
#define BRIDGE_INTERNAL_PULLUP false
#endif

// Boot-time pin continuity test — runs BEFORE the I2C driver claims the pads,
// so it can use plain GPIO without fighting the peripheral.
//
// This is the only way to tell "the slave is silent" apart from "we are not
// actually driving the bus" without a scope. Both look identical from the host:
// a clean NAK with the lines reading high. For each pin we record four bits:
//
//   bit0  idle level, no internal pulls      1 => reads high (see bit3 — NOT
//                                                 proof that anything pulls up)
//   bit1  level while we drive it LOW        0 => we really own this wire
//   bit2  level after we release it          1 => something restored it
//   bit3  level with an internal PULL-DOWN   1 => a real external pull-up exists
//
// bit3 is the load-bearing one. A pad with NO pull-up at all does not read 0: it
// floats, and a floating ESP32-S3 input reads 1 off leakage and residual charge.
// So bits 0 and 2 high prove nothing — which is exactly how a bus with no
// pull-ups passed this selftest, reported SDA/SCL HIGH from the debug command,
// and still failed every transfer. Fighting the pad with the internal ~45k
// pull-down settles it: an I2C-spec external pull-up (2.2k..10k) wins the divider
// and holds the pin at 1, while a floating pad is dragged to 0.
//
// Healthy externally-pulled-up bus = 0b1101. 0b0xxx (bit3 clear) means the only
// pull-up in the system is the internal one — which works on short wires, but
// ONLY if CONFIG_BRIDGE_I2C_INTERNAL_PULLUP is on (i2c_bus_internal_pullup()).
// bit1 set means the pad will not go low: the pin is not on the wire we think.
static uint8_t probe_pin(gpio_num_t pin)
{
    uint8_t bits = 0;

    gpio_config_t in_cfg = {
        .pin_bit_mask = 1ULL << pin,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&in_cfg);
    esp_rom_delay_us(50);
    bits |= (gpio_get_level(pin) ? 1u : 0u) << 0;

    // Open-drain: an I2C master may only ever pull down, never drive high — do
    // not hand a push-pull high into a bus another device might be holding low.
    gpio_config_t od_cfg = in_cfg;
    od_cfg.mode = GPIO_MODE_INPUT_OUTPUT_OD;
    gpio_config(&od_cfg);
    gpio_set_level(pin, 0);
    esp_rom_delay_us(50);
    bits |= (gpio_get_level(pin) ? 1u : 0u) << 1;

    gpio_set_level(pin, 1); // release; an external pull-up should take over
    esp_rom_delay_us(50);
    bits |= (gpio_get_level(pin) ? 1u : 0u) << 2;

    // The discriminating test: pull against the wire, not with it.
    gpio_config_t pd_cfg = in_cfg;
    pd_cfg.pull_down_en = GPIO_PULLDOWN_ENABLE;
    gpio_config(&pd_cfg);
    esp_rom_delay_us(200); // RC of a pulled-up bus + pad capacitance
    bits |= (gpio_get_level(pin) ? 1u : 0u) << 3;

    gpio_config(&in_cfg); // hand a clean pad to the I2C driver
    return bits;
}

bool i2c_bus_internal_pullup(void)
{
    return BRIDGE_INTERNAL_PULLUP;
}

esp_err_t i2c_bus_init(void)
{
    s_sda_selftest = probe_pin((gpio_num_t)CONFIG_BRIDGE_I2C_SDA_GPIO);
    s_scl_selftest = probe_pin((gpio_num_t)CONFIG_BRIDGE_I2C_SCL_GPIO);
    ESP_LOGI(TAG, "pin selftest: sda=0x%x scl=0x%x "
                  "(bit0 idle, bit1 driven-low, bit2 released, bit3 external pull-up)",
             s_sda_selftest, s_scl_selftest);

    if (!((s_sda_selftest & 8) && (s_scl_selftest & 8))) {
        // No external pull-up on at least one line. Survivable — the internal
        // ~45k carries a short bus — but fatal if that is off too, and the
        // symptom then is a bus that reads HIGH and NAKs everything (probe_pin).
        ESP_LOGW(TAG, "no external pull-up detected (sda=%d scl=%d); internal pull-up is %s",
                 (s_sda_selftest & 8) ? 1 : 0, (s_scl_selftest & 8) ? 1 : 0,
                 BRIDGE_INTERNAL_PULLUP ? "ON (bus runs on it)"
                                        : "OFF -- THE BUS HAS NO PULL-UP AT ALL");
    }

    const i2c_master_bus_config_t bus_cfg = {
        // Port 0 explicitly, NOT -1/auto-select: this mirrors the known-good
        // configuration on this board. Auto-select is documented to work (the
        // GPIO matrix routes either port to any pad) but was never verified
        // here, and it is not a variable worth carrying.
        .i2c_port = 0,
        .sda_io_num = CONFIG_BRIDGE_I2C_SDA_GPIO,
        .scl_io_num = CONFIG_BRIDGE_I2C_SCL_GPIO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = BRIDGE_INTERNAL_PULLUP,
    };
    return i2c_new_master_bus(&bus_cfg, &s_bus);
}

void i2c_bus_selftest(uint8_t *sda, uint8_t *scl)
{
    if (sda != NULL) {
        *sda = s_sda_selftest;
    }
    if (scl != NULL) {
        *scl = s_scl_selftest;
    }
}

void i2c_bus_set_clock(uint32_t hz)
{
    if (hz < CLK_MIN_HZ) {
        hz = CLK_MIN_HZ;
    } else if (hz > CLK_MAX_HZ) {
        hz = CLK_MAX_HZ;
    }
    if (hz != s_speed_hz) {
        ESP_LOGI(TAG, "scl clock -> %luHz", (unsigned long)hz);
        s_speed_hz = hz; // handles re-created lazily in dev_get()
    }
}

// Lazy per-address device handle cache. An entry is re-created when the clock
// changed since it was made; otherwise it lives for the life of the process.
static i2c_master_dev_handle_t dev_get(uint8_t addr)
{
    dev_cache_entry_t *entry = &s_devs[addr];

    if (entry->handle != NULL && entry->speed_hz != s_speed_hz) {
        if (i2c_master_bus_rm_device(entry->handle) != ESP_OK) {
            // Serialized caller, no transaction in flight — should not happen.
            ESP_LOGW(TAG, "rm_device 0x%02x failed, keeping stale speed", addr);
            return entry->handle;
        }
        entry->handle = NULL;
    }

    if (entry->handle == NULL) {
        const i2c_device_config_t dev_cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = addr,
            .scl_speed_hz = s_speed_hz,
        };
        esp_err_t err = i2c_master_bus_add_device(s_bus, &dev_cfg, &entry->handle);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "add_device 0x%02x: %s", addr, esp_err_to_name(err));
            entry->handle = NULL;
        } else {
            entry->speed_hz = s_speed_hz;
        }
    }
    return entry->handle;
}

// Record the verdict and, on failure, put the peripheral back in a defined state.
//
// A NAK is NOT a benign outcome for esp_driver_i2c: it leaves the hardware FSM
// poisoned. The next transfer then either returns ESP_ERR_INVALID_STATE without
// touching the wire, or clocks out a residual byte from the previous transaction
// in place of the address it was given — which makes a scan "find" devices that
// answered nothing (esp-idf#14343, #14030, #13547). i2c_master_probe() compounds
// it: it skips the FSM-busy guard that the device path applies, and returns
// ESP_OK for any status that is not ACK_ERROR/TIMEOUT, so a bogus MST_COMPLETE
// out of a stuck FSM is reported as "device found".
//
// A bridge NAKs constantly — one i2cdetect pass fires ~110 of them — so
// recovering only on ESP_ERR_TIMEOUT meant the first empty address wrecked the
// bus for every transfer after it. Reset unconditionally: it costs a few hundred
// microseconds on a path we already lost, and it is the only way the next
// transaction starts from a defined state.
static esp_err_t finish(i2c_bus_op_t op, esp_err_t err)
{
    s_last_op = op;
    s_last_err = err;

    if (err != ESP_OK) {
        if (err == ESP_ERR_TIMEOUT) {
            ESP_LOGW(TAG, "bus timeout (check wiring/pull-ups)");
        }
        i2c_master_bus_reset(s_bus);
    }
    return err;
}

// dev_get() failure is a driver-level rejection, not a wire event — report it
// as such rather than inventing a NAK.
#define DEV_OR_FAIL(addr, op)                                  \
    i2c_master_dev_handle_t dev = dev_get(addr);               \
    if (dev == NULL) {                                         \
        return finish((op), ESP_ERR_INVALID_STATE);            \
    }

esp_err_t i2c_bus_probe(uint8_t addr)
{
    // The only IDF call that can put a zero-length transaction on the wire
    // (START + addr + ACK check + STOP) — i2cdetect's default scan.
    return finish(I2C_BUS_OP_PROBE,
                  i2c_master_probe(s_bus, addr, CONFIG_BRIDGE_I2C_TIMEOUT_MS));
}

esp_err_t i2c_bus_write(uint8_t addr, const uint8_t *data, uint16_t len)
{
    DEV_OR_FAIL(addr, I2C_BUS_OP_WRITE);
    return finish(I2C_BUS_OP_WRITE,
                  i2c_master_transmit(dev, data, len,
                                      CONFIG_BRIDGE_I2C_TIMEOUT_MS));
}

esp_err_t i2c_bus_read(uint8_t addr, uint8_t *data, uint16_t len)
{
    DEV_OR_FAIL(addr, I2C_BUS_OP_READ);
    return finish(I2C_BUS_OP_READ,
                  i2c_master_receive(dev, data, len,
                                     CONFIG_BRIDGE_I2C_TIMEOUT_MS));
}

esp_err_t i2c_bus_write_read(uint8_t addr,
                             const uint8_t *wdata, uint16_t wlen,
                             uint8_t *rdata, uint16_t rlen)
{
    DEV_OR_FAIL(addr, I2C_BUS_OP_WRITE_READ);
    // Inserts a repeated START between the two halves, no STOP — this is what
    // makes register reads work.
    return finish(I2C_BUS_OP_WRITE_READ,
                  i2c_master_transmit_receive(dev, wdata, wlen, rdata, rlen,
                                              CONFIG_BRIDGE_I2C_TIMEOUT_MS));
}

esp_err_t i2c_bus_last_error(i2c_bus_op_t *op)
{
    if (op != NULL) {
        *op = s_last_op;
    }
    return s_last_err;
}

void i2c_bus_line_levels(uint8_t *sda, uint8_t *scl)
{
    if (sda != NULL) {
        *sda = (uint8_t)gpio_get_level((gpio_num_t)CONFIG_BRIDGE_I2C_SDA_GPIO);
    }
    if (scl != NULL) {
        *scl = (uint8_t)gpio_get_level((gpio_num_t)CONFIG_BRIDGE_I2C_SCL_GPIO);
    }
}

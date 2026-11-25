#include "axp313a.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_check.h"

static const char *TAG = "axp313a";

#define REG_COMM_CFG    0x00
#define REG_OUTPUT_CTRL 0x10
#define REG_ALDO_VOLT   0x16
#define REG_DLDO_VOLT   0x17

static uint8_t volts_to_code(float v)
{
    if (v < 0.5f) {
        return 0;
    }
    if (v > 3.5f) {
        return 31;
    }
    return (uint8_t)((v - 0.5f) * 10.0f + 0.5f); /* 100 mV steps from 0.5 V */
}

static esp_err_t write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = {reg, val};
    esp_err_t err = i2c_master_transmit(dev, buf, sizeof(buf), 100);
    vTaskDelay(pdMS_TO_TICKS(20));
    return err;
}

esp_err_t axp313a_enable_camera_power(i2c_master_bus_handle_t bus, float dvdd_v, float avdd_v)
{
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = AXP313A_I2C_ADDR,
        .scl_speed_hz = 100000,
    };
    i2c_master_dev_handle_t dev;
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &cfg, &dev), TAG, "add device");

    esp_err_t ret = ESP_OK;
    ESP_GOTO_ON_ERROR(write_reg(dev, REG_COMM_CFG, 0x04), out, TAG, "PMIC not responding at 0x%02x", AXP313A_I2C_ADDR);
    ESP_GOTO_ON_ERROR(write_reg(dev, REG_OUTPUT_CTRL, 0x19), out, TAG, "enable LDOs");
    ESP_GOTO_ON_ERROR(write_reg(dev, REG_ALDO_VOLT, volts_to_code(dvdd_v)), out, TAG, "set ALDO");
    ESP_GOTO_ON_ERROR(write_reg(dev, REG_DLDO_VOLT, volts_to_code(avdd_v)), out, TAG, "set DLDO");
    ESP_LOGI(TAG, "camera power on (%.1f V / %.1f V)", dvdd_v, avdd_v);
    vTaskDelay(pdMS_TO_TICKS(100)); /* let the rails settle before the sensor is probed */

out:
    i2c_master_bus_rm_device(dev);
    return ret;
}

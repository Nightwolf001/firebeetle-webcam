#pragma once

#include "esp_err.h"
#include "driver/i2c_master.h"

/*
 * Minimal driver for the X-Powers AXP313A PMIC on the DFRobot FireBeetle 2 ESP32-S3.
 * The camera connector gets no power until the PMIC's LDOs are switched on.
 * Register values match DFRobot's own driver (github.com/cdjq/DFRobot_AXP313A).
 */

#define AXP313A_I2C_ADDR 0x36

/** Switch on the camera rails. dvdd_v = core rail, avdd_v = analog/IO rail, in volts. */
esp_err_t axp313a_enable_camera_power(i2c_master_bus_handle_t bus, float dvdd_v, float avdd_v);

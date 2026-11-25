/*
 * FireBeetle Webcam — turns a DFRobot FireBeetle 2 ESP32-S3 + OV2640 into a
 * plain USB (UVC) webcam. macOS, Zoom, Meet and Teams see it as a normal
 * camera with no driver, so it works with the MacBook lid closed.
 *
 * Based on Espressif's esp-iot-solution usb_webcam example (Apache-2.0).
 */

#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_check.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_camera.h"
#include "usb_device_uvc.h"
#include "axp313a.h"

static const char *TAG = "fb_webcam";

/* FireBeetle 2 ESP32-S3 camera connector (same map as arduino-esp32's camera_pins.h) */
#define PIN_XCLK  45
#define PIN_SIOD  1
#define PIN_SIOC  2
#define PIN_D7    48
#define PIN_D6    46
#define PIN_D5    8
#define PIN_D4    7
#define PIN_D3    4
#define PIN_D2    41
#define PIN_D1    40
#define PIN_D0    39
#define PIN_VSYNC 6
#define PIN_HREF  42
#define PIN_PCLK  5

#define PIN_LED   21 /* on-board LED, lit while a meeting app is streaming */

#define SCCB_I2C_PORT  1
#define UVC_MAX_FRAME  (75 * 1024) /* USB full-speed budget; larger JPEGs are dropped */

#ifdef CONFIG_FB_VFLIP
#define FB_VFLIP 1
#else
#define FB_VFLIP 0
#endif
#ifdef CONFIG_FB_HMIRROR
#define FB_HMIRROR 1
#else
#define FB_HMIRROR 0
#endif

#if CONFIG_FB_SENSOR_POWER_OV7725
#define SENSOR_DVDD 1.8f
#define SENSOR_AVDD 3.3f
#else
#define SENSOR_DVDD 1.2f
#define SENSOR_AVDD 2.8f
#endif

typedef struct {
    camera_fb_t *cam;
    uvc_fb_t uvc;
} frame_t;

static frame_t s_frame;
static bool s_cam_ready;
static framesize_t s_cam_size;

static esp_err_t board_power_init(void)
{
    /* The PMIC and the camera share one I2C bus. Create it here, power the
     * sensor, then hand the same bus to the camera driver. */
    i2c_master_bus_config_t bus_cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = SCCB_I2C_PORT,
        .sda_io_num = PIN_SIOD,
        .scl_io_num = PIN_SIOC,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus;
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_cfg, &bus), TAG, "i2c bus");
    return axp313a_enable_camera_power(bus, SENSOR_DVDD, SENSOR_AVDD);
}

static void tune_sensor(void)
{
    sensor_t *s = esp_camera_sensor_get();
    s->set_vflip(s, FB_VFLIP);
    s->set_hmirror(s, FB_HMIRROR);
    s->set_whitebal(s, 1);
    s->set_awb_gain(s, 1);
    s->set_exposure_ctrl(s, 1);
    s->set_aec2(s, 1);       /* DSP-assisted auto exposure: better on faces under room light */
    s->set_gain_ctrl(s, 1);
    s->set_gainceiling(s, GAINCEILING_8X);
    s->set_lenc(s, 1);       /* lens shading correction */
    if (s->id.PID == OV3660_PID) {
        s->set_brightness(s, 1);
        s->set_saturation(s, -2);
    }
}

static esp_err_t camera_start(framesize_t size, int quality)
{
    if (s_cam_ready && s_cam_size == size) {
        return ESP_OK;
    }
    if (s_cam_ready) {
        esp_camera_return_all();
        esp_camera_deinit();
        s_cam_ready = false;
    }

    camera_config_t cfg = {
        .pin_pwdn = -1,
        .pin_reset = -1,
        .pin_xclk = PIN_XCLK,
        .pin_sccb_sda = -1, /* reuse the bus created in board_power_init() */
        .pin_sccb_scl = -1,
        .sccb_i2c_port = SCCB_I2C_PORT,
        .pin_d7 = PIN_D7, .pin_d6 = PIN_D6, .pin_d5 = PIN_D5, .pin_d4 = PIN_D4,
        .pin_d3 = PIN_D3, .pin_d2 = PIN_D2, .pin_d1 = PIN_D1, .pin_d0 = PIN_D0,
        .pin_vsync = PIN_VSYNC,
        .pin_href = PIN_HREF,
        .pin_pclk = PIN_PCLK,
        .xclk_freq_hz = CONFIG_FB_XCLK_FREQ,
        .ledc_timer = LEDC_TIMER_0,
        .ledc_channel = LEDC_CHANNEL_0,
        .pixel_format = PIXFORMAT_JPEG,
        .frame_size = size,
        .jpeg_quality = quality,
        .fb_count = 2,
        .fb_location = CAMERA_FB_IN_PSRAM,
        .grab_mode = CAMERA_GRAB_LATEST, /* lowest latency: always send the newest frame */
    };
    ESP_RETURN_ON_ERROR(esp_camera_init(&cfg), TAG, "camera init (is the ribbon cable seated?)");
    tune_sensor();
    s_cam_ready = true;
    s_cam_size = size;
    return ESP_OK;
}

static esp_err_t uvc_start_cb(uvc_format_t format, int width, int height, int rate, void *ctx)
{
    ESP_LOGI(TAG, "host requested %dx%d @ %d fps", width, height, rate);
    if (format != UVC_FORMAT_JPEG) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    framesize_t size;
    int quality; /* lower = better; tuned so frames fit the USB full-speed budget */
    if (width == 1280 && height == 720) {
        size = FRAMESIZE_HD;   quality = 16;
    } else if (width == 800 && height == 600) {
        size = FRAMESIZE_SVGA; quality = 14;
    } else if (width == 640 && height == 480) {
        size = FRAMESIZE_VGA;  quality = 12;
    } else if (width == 480 && height == 320) {
        size = FRAMESIZE_HVGA; quality = 10;
    } else if (width == 320 && height == 240) {
        size = FRAMESIZE_QVGA; quality = 10;
    } else {
        ESP_LOGE(TAG, "unsupported size %dx%d", width, height);
        return ESP_ERR_NOT_SUPPORTED;
    }

    esp_err_t err = camera_start(size, quality);
    if (err == ESP_OK) {
        gpio_set_level(PIN_LED, 1);
    }
    return err;
}

static void uvc_stop_cb(void *ctx)
{
    gpio_set_level(PIN_LED, 0);
    ESP_LOGI(TAG, "stream stopped");
}

static uvc_fb_t *uvc_fb_get_cb(void *ctx)
{
    s_frame.cam = esp_camera_fb_get();
    if (!s_frame.cam) {
        return NULL;
    }
    if (s_frame.cam->len > UVC_MAX_FRAME) {
        ESP_LOGW(TAG, "dropping %u-byte frame (limit %u)", (unsigned)s_frame.cam->len, UVC_MAX_FRAME);
        esp_camera_fb_return(s_frame.cam);
        return NULL;
    }
    s_frame.uvc = (uvc_fb_t){
        .buf = s_frame.cam->buf,
        .len = s_frame.cam->len,
        .width = s_frame.cam->width,
        .height = s_frame.cam->height,
        .format = UVC_FORMAT_JPEG,
        .timestamp = s_frame.cam->timestamp,
    };
    return &s_frame.uvc;
}

static void uvc_fb_return_cb(uvc_fb_t *fb, void *ctx)
{
    esp_camera_fb_return(s_frame.cam);
}

void app_main(void)
{
    gpio_reset_pin(PIN_LED);
    gpio_set_direction(PIN_LED, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_LED, 0);

    ESP_ERROR_CHECK(board_power_init());

    /* Probe the sensor once at boot so wiring problems show up in the log
     * immediately rather than when a meeting starts. */
    if (camera_start(FRAMESIZE_HD, 16) == ESP_OK) {
        sensor_t *s = esp_camera_sensor_get();
        ESP_LOGI(TAG, "sensor PID 0x%02x detected", s->id.PID);
    }

    uint8_t *uvc_buf = malloc(UVC_MAX_FRAME);
    assert(uvc_buf);
    uvc_device_config_t uvc_cfg = {
        .uvc_buffer = uvc_buf,
        .uvc_buffer_size = UVC_MAX_FRAME,
        .start_cb = uvc_start_cb,
        .fb_get_cb = uvc_fb_get_cb,
        .fb_return_cb = uvc_fb_return_cb,
        .stop_cb = uvc_stop_cb,
    };
    ESP_ERROR_CHECK(uvc_device_config(0, &uvc_cfg));
    ESP_ERROR_CHECK(uvc_device_init());
    ESP_LOGI(TAG, "USB webcam ready: \"%s\"", CONFIG_TUSB_PRODUCT);

    while (true) {
        vTaskDelay(portMAX_DELAY);
    }
}

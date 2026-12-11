#include "wifi_board.h"
#include "codecs/es8311_audio_codec.h"
#include "display/lcd_display.h"
#include "application.h"
#include "button.h"
#include "knob.h"
#include "config.h"
#include "led/single_led.h"
#include "settings.h"
#include "lvgl_theme.h"
#include "weather_client.h"
#include <ssid_manager.h>

#include <memory>
#include <cstdio>
#include <cstdlib>
#include <esp_log.h>
#include <esp_timer.h>
#include <driver/i2c_master.h>
#include <esp_lcd_panel_vendor.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <driver/spi_common.h>

#define TAG "es8311-lcd-s3"
#define SETTINGS_NS "es8311s3"

class Es8311LcdS3Board : public WifiBoard {
private:
    i2c_master_bus_handle_t i2c_bus_;
    Button boot_button_;
    LcdDisplay* display_;
    esp_lcd_panel_handle_t panel_handle_ = nullptr;
    esp_timer_handle_t level_timer_ = nullptr;

    enum KnobMode { KNOB_IDLE, KNOB_ADJUST_VOLUME, KNOB_ADJUST_BRIGHTNESS, KNOB_SETTINGS };
    enum SettingItem { SETTING_ORIENTATION, SETTING_THEME, SETTING_COUNT };
    std::unique_ptr<Knob> knob_;
    std::unique_ptr<Button> knob_button_;
    KnobMode knob_mode_ = KNOB_IDLE;
    SettingItem setting_item_ = SETTING_ORIENTATION;

    int LoadInt(const char* key, int def) {
        Settings s(SETTINGS_NS, false);
        return s.GetInt(key, def);
    }

    void SaveInt(const char* key, int v) {
        Settings s(SETTINGS_NS, true);
        s.SetInt(key, v);
    }

    void InitializeI2c() {
        i2c_master_bus_config_t i2c_bus_cfg = {
            .i2c_port = I2C_NUM_0,
            .sda_io_num = AUDIO_CODEC_I2C_SDA_PIN,
            .scl_io_num = AUDIO_CODEC_I2C_SCL_PIN,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .intr_priority = 0,
            .trans_queue_depth = 0,
            .flags = {
                .enable_internal_pullup = 1,
            },
        };
        ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_bus_cfg, &i2c_bus_));
    }

    void ScanI2cBus() {
        ESP_LOGI(TAG, "I2C scan start: SDA=%d SCL=%d", (int)AUDIO_CODEC_I2C_SDA_PIN, (int)AUDIO_CODEC_I2C_SCL_PIN);
        int found = 0;
        for (uint16_t addr = 0x08; addr < 0x78; addr++) {
            esp_err_t r = i2c_master_probe(i2c_bus_, addr, 20);
            if (r == ESP_OK) {
                ESP_LOGI(TAG, "I2C ACK at 0x%02X", addr);
                found++;
            } else if (r == ESP_ERR_TIMEOUT) {
                ESP_LOGW(TAG, "I2C TIMEOUT at 0x%02X (check pull-up / bus stuck)", addr);
            }
        }
        if (found == 0) {
            ESP_LOGW(TAG, "I2C scan: NO device ACK on this bus");
        } else {
            ESP_LOGI(TAG, "I2C scan done, %d device(s) found", found);
        }
    }

    void InitializeSpi() {
        spi_bus_config_t buscfg = {};
        buscfg.mosi_io_num = DISPLAY_MOSI_PIN;
        buscfg.miso_io_num = GPIO_NUM_NC;
        buscfg.sclk_io_num = DISPLAY_CLK_PIN;
        buscfg.quadwp_io_num = GPIO_NUM_NC;
        buscfg.quadhd_io_num = GPIO_NUM_NC;
        buscfg.max_transfer_sz = DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t);
        ESP_ERROR_CHECK(spi_bus_initialize(SPI3_HOST, &buscfg, SPI_DMA_CH_AUTO));
    }

    void InitializeLcdDisplay() {
        esp_lcd_panel_io_handle_t panel_io = nullptr;
        esp_lcd_panel_handle_t panel = nullptr;

        esp_lcd_panel_io_spi_config_t io_config = {};
        io_config.cs_gpio_num = DISPLAY_CS_PIN;
        io_config.dc_gpio_num = DISPLAY_DC_PIN;
        io_config.spi_mode = DISPLAY_SPI_MODE;
        io_config.pclk_hz = 40 * 1000 * 1000;
        io_config.trans_queue_depth = 10;
        io_config.lcd_cmd_bits = 8;
        io_config.lcd_param_bits = 8;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI3_HOST, &io_config, &panel_io));

        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = DISPLAY_RST_PIN;
        panel_config.rgb_ele_order = DISPLAY_RGB_ORDER;
        panel_config.bits_per_pixel = 16;
        ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(panel_io, &panel_config, &panel));

        esp_lcd_panel_reset(panel);
        esp_lcd_panel_init(panel);
        esp_lcd_panel_invert_color(panel, DISPLAY_INVERT_COLOR);

        // 方向由 NVS 记忆：0=默认，1=180°（水平+垂直镜像）
        int orientation = LoadInt("orientation", 0);
        bool mirror_x = (orientation == 1);
        bool mirror_y = (orientation == 1);
        bool swap_xy = false;
        panel_handle_ = panel;
        esp_lcd_panel_swap_xy(panel, swap_xy);
        esp_lcd_panel_mirror(panel, mirror_x, mirror_y);

        display_ = new SpiLcdDisplay(panel_io, panel,
            DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y,
            mirror_x, mirror_y, swap_xy);
    }

    void InitializeButtons() {
        boot_button_.OnClick([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
                return;
            }
            app.ToggleChatState();
        });
        // 长按 BOOT 约 2 秒进入配网模式：开出 Xiaozhi-xxxx 热点，手机连后浏览器开 192.168.4.1
        boot_button_.OnLongPress([this]() {
            EnterWifiConfigMode();
        });
    }

    static int ClampInt(int v, int lo, int hi) {
        return v < lo ? lo : (v > hi ? hi : v);
    }

    void ShowKnobText(const char* text) {
        if (GetDisplay() != nullptr) {
            GetDisplay()->ShowNotification(text, 1500);
        }
    }

    void ApplyOrientation(int o) {
        bool mirror_x = (o == 1);
        bool mirror_y = (o == 1);
        if (panel_handle_ != nullptr) {
            esp_lcd_panel_swap_xy(panel_handle_, false);
            esp_lcd_panel_mirror(panel_handle_, mirror_x, mirror_y);
        }
    }

    void ToggleTheme() {
        Settings cur("display", false);
        std::string now = cur.GetString("theme", "light");
        std::string next = (now == "dark") ? "light" : "dark";
        auto* theme = LvglThemeManager::GetInstance().GetTheme(next);
        if (theme != nullptr && GetDisplay() != nullptr) {
            GetDisplay()->SetTheme(theme);
        }
        Settings w("display", true);
        w.SetString("theme", next);
        ShowKnobText(next == "dark" ? "深色模式" : "浅色模式");
    }

    void ActivateSetting() {
        if (setting_item_ == SETTING_ORIENTATION) {
            int o = (LoadInt("orientation", 0) == 1) ? 0 : 1;
            SaveInt("orientation", o);
            ApplyOrientation(o);
            ShowKnobText(o == 1 ? "方向 180°" : "方向 0°");
        } else {
            ToggleTheme();
        }
    }

    void OnKnobRotate(bool clockwise) {
        int step = clockwise ? 1 : -1;

        if (knob_mode_ == KNOB_SETTINGS) {
            setting_item_ = (SettingItem)((setting_item_ + step + SETTING_COUNT) % SETTING_COUNT);
            ShowKnobText(setting_item_ == SETTING_ORIENTATION ? "设置: 方向" : "设置: 主题");
            return;
        }

        if (knob_mode_ == KNOB_IDLE || knob_mode_ == KNOB_ADJUST_VOLUME) {
            auto codec = GetAudioCodec();
            if (codec != nullptr) {
                int cur = codec->output_volume();
                int delta = (cur <= VOLUME_FINE_BELOW) ? VOLUME_STEP_FINE : VOLUME_STEP_NORMAL;
                int v = ClampInt(cur + step * delta, VOLUME_MIN, VOLUME_MAX);
                codec->SetOutputVolume(v);
                SaveInt("volume_v2", v);
                char buf[24];
                snprintf(buf, sizeof(buf), "音量 %d", v);
                ShowKnobText(buf);
            }
            return;
        }

        // KNOB_ADJUST_BRIGHTNESS
        auto bl = GetBacklight();
        if (bl != nullptr) {
            int b = ClampInt((int)bl->brightness() + step * 2, 0, 100);
            bl->SetBrightness((uint8_t)b, true);
            char buf[24];
            snprintf(buf, sizeof(buf), "亮度 %d", b);
            ShowKnobText(buf);
        }
    }

    void OnKnobClick() {
        switch (knob_mode_) {
            case KNOB_IDLE:
                knob_mode_ = KNOB_ADJUST_VOLUME;
                ShowKnobText("音量");
                break;
            case KNOB_ADJUST_VOLUME:
                knob_mode_ = KNOB_ADJUST_BRIGHTNESS;
                ShowKnobText("亮度");
                break;
            case KNOB_ADJUST_BRIGHTNESS:
                knob_mode_ = KNOB_ADJUST_VOLUME;
                ShowKnobText("音量");
                break;
            case KNOB_SETTINGS:
                ActivateSetting();
                break;
        }
    }

    void OnKnobLongPress() {
        if (knob_mode_ == KNOB_SETTINGS) {
            knob_mode_ = KNOB_IDLE;
            ShowKnobText("退出");
        } else {
            knob_mode_ = KNOB_SETTINGS;
            setting_item_ = SETTING_ORIENTATION;
            ShowKnobText("设置");
        }
    }

    void InitializeTimeSync() {
        // 北京时间 UTC+8，无夏令时；墙钟由后端 OTA 下发对时，本地仅设定时区
        setenv("TZ", "CST-8", 1);
        tzset();
        ESP_LOGI(TAG, "Timezone set CST-8");
    }

    void InitializeDefaultWifi() {
        auto& mgr = SsidManager::GetInstance();
        if (mgr.GetSsidList().empty()) {
            // 备用热点先入列垫底，主热点置顶；主热点连不上时自动回退备用
            mgr.AddSsid("LJDC", "ljdc1688");
            mgr.AddSsid("过周末", "88888888");
            ESP_LOGI(TAG, "Default WiFi preset: 过周末 (backup LJDC)");
        } else {
            // 已存过配置的老设备补上备用热点
            mgr.AddSsid("LJDC", "ljdc1688");
        }
    }

    void InitializeKnob() {
        knob_ = std::make_unique<Knob>(KNOB_A_PIN, KNOB_B_PIN);
        knob_->OnRotate([this](bool clockwise) { OnKnobRotate(clockwise); });

        knob_button_ = std::make_unique<Button>(KNOB_SW_PIN, false, 2000, 0);
        knob_button_->OnClick([this]() { OnKnobClick(); });
        knob_button_->OnLongPress([this]() { OnKnobLongPress(); });

        ESP_LOGI(TAG, "Knob initialized A:%d B:%d SW:%d", (int)KNOB_A_PIN, (int)KNOB_B_PIN, (int)KNOB_SW_PIN);
    }

    void RestoreVolume() {
        auto codec = GetAudioCodec();
        if (codec != nullptr) {
            int v = ClampInt(LoadInt("volume_v2", VOLUME_DEFAULT), VOLUME_MIN, VOLUME_MAX);
            codec->SetOutputVolume(v);
        }
    }

    // 诊断用：聆听/自测状态下，板载 LED 红色亮度随麦克风录音电平变化；
    // 同时把录音峰值(peak)与已编码帧数上屏，用于判断上行电平是否足够
    void OnLevelTimer() {
        auto& app = Application::GetInstance();
        auto state = app.GetDeviceState();
        if (state != kDeviceStateListening && state != kDeviceStateAudioTesting) {
            return;
        }
        auto& svc = app.GetAudioService();
        uint32_t peak = svc.GetInputPeak();
        uint32_t enc = svc.GetEncodeCount();
        uint32_t level = peak * 255 / 32768;
        if (level > 255) level = 255;
        auto led = static_cast<SingleLed*>(GetLed());
        led->ShowLevel(255, 0, 0, (uint8_t)level);
        char buf[40];
        snprintf(buf, sizeof(buf), "电平%u 帧%u", (unsigned)peak, (unsigned)enc);
        if (GetDisplay() != nullptr) {
            GetDisplay()->SetStatus(buf);
        }
        svc.ResetPeak();
    }

public:
    Es8311LcdS3Board() : boot_button_(BOOT_BUTTON_GPIO) {
        InitializeI2c();
        ScanI2cBus();
        InitializeSpi();
        InitializeLcdDisplay();
        InitializeButtons();
        InitializeKnob();
        InitializeDefaultWifi();
        InitializeTimeSync();
        if (DISPLAY_BACKLIGHT_PIN != GPIO_NUM_NC) {
            GetBacklight()->RestoreBrightness();
        }
        RestoreVolume();

        // 启动即显示固件版本，便于确认刷机是否成功
        if (GetDisplay() != nullptr) {
            GetDisplay()->ShowNotification("v2.6.0 增益37.5·峰值保持", 2500);
        }

        // 诊断电平定时器：300ms 刷新一次麦电平指示
        esp_timer_create_args_t level_timer_args = {};
        level_timer_args.callback = [](void* arg) { static_cast<Es8311LcdS3Board*>(arg)->OnLevelTimer(); };
        level_timer_args.arg = this;
        level_timer_args.name = "level_timer";
        esp_timer_create(&level_timer_args, &level_timer_);
        esp_timer_start_periodic(level_timer_, 300 * 1000);

        // 常驻天气任务会导致启动循环重启；天气改为按需查询（问到才联网），主页顶栏不显示天气
        // WeatherClient::Instance().Start();
    }

    virtual Led* GetLed() override {
        static SingleLed led(BUILTIN_LED_GPIO);
        return &led;
    }

    virtual AudioCodec* GetAudioCodec() override {
        static Es8311AudioCodec audio_codec(
            i2c_bus_, I2C_NUM_0, AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_GPIO_MCLK, AUDIO_I2S_GPIO_BCLK, AUDIO_I2S_GPIO_WS,
            AUDIO_I2S_GPIO_DOUT, AUDIO_I2S_GPIO_DIN,
            AUDIO_CODEC_PA_PIN, AUDIO_CODEC_ES8311_ADDR);
        return &audio_codec;
    }

    virtual Display* GetDisplay() override { return display_; }

    virtual std::string GetWeatherText() override {
        return WeatherClient::Instance().GetText();
    }

    virtual Backlight* GetBacklight() override {
        if (DISPLAY_BACKLIGHT_PIN != GPIO_NUM_NC) {
            static PwmBacklight backlight(DISPLAY_BACKLIGHT_PIN, DISPLAY_BACKLIGHT_OUTPUT_INVERT);
            return &backlight;
        }
        return nullptr;
    }
};

DECLARE_BOARD(Es8311LcdS3Board);

// es8311-lcd-s3.cc v2.6.0 2026-12-11

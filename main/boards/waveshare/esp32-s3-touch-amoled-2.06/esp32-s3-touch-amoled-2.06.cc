#include "boards/waveshare/amoled_2_06_touch.h"

#include "wifi_board.h"
#include "display/lcd_display.h"
#include "esp_lcd_sh8601.h"

#include "codecs/box_audio_codec.h"
#include "application.h"
#include "button.h"
#include "led/single_led.h"
#include "mcp_server.h"
#include "config.h"
#include "power_save_timer.h"
#include "axp2101.h"
#include "i2c_device.h"

#include <esp_log.h>
#include <esp_lcd_panel_vendor.h>
#include <driver/i2c_master.h>
#include <driver/spi_master.h>
#include "settings.h"

#include <esp_lvgl_port.h>
#include <esp_heap_caps.h>
#include <esp_psram.h>
#include <lvgl.h>
#include <src/misc/cache/lv_cache.h>

#include <cstring>
#include <vector>

#if CLAUDE_BUDDY_FACE
#include "buddy_config.h"
#include "face_widget.h"
#include "lvgl_theme.h"

#include <cJSON.h>
#include <esp_system.h>
#include <esp_timer.h>
#endif

#define TAG "WaveshareEsp32s3TouchAMOLED2inch06"

class Pmic : public Axp2101 {
public:
    Pmic(i2c_master_bus_handle_t i2c_bus, uint8_t addr) : Axp2101(i2c_bus, addr) {
        WriteReg(0x22, 0b110); // PWRON > OFFLEVEL as POWEROFF Source enable
        WriteReg(0x27, 0x10);  // hold 4s to power off

        // Disable All DCs but DC1
        WriteReg(0x80, 0x01);
        // Disable All LDOs
        WriteReg(0x90, 0x00);
        WriteReg(0x91, 0x00);

        // Set DC1 to 3.3V
        WriteReg(0x82, (3300 - 1500) / 100);

        // Set ALDO1 to 3.3V
        WriteReg(0x92, (3300 - 500) / 100);
        WriteReg(0x93, (3300 - 500) / 100);

        // Enable ALDO1(MIC)
        WriteReg(0x90, 0x03);

        WriteReg(0x64, 0x02); // CV charger voltage setting to 4.1V

        WriteReg(0x61, 0x02); // set Main battery precharge current to 50mA
        WriteReg(0x62, 0x0A); // set Main battery charger current to 400mA ( 0x08-200mA, 0x09-300mA, 0x0A-400mA )
        WriteReg(0x63, 0x01); // set Main battery term charge current to 25mA
    }
};

#define LCD_OPCODE_WRITE_CMD (0x02ULL)
#define LCD_OPCODE_READ_CMD (0x03ULL)
#define LCD_OPCODE_WRITE_COLOR (0x32ULL)

static const sh8601_lcd_init_cmd_t vendor_specific_init[] = {
    // set display to qspi mode
    {0x11, (uint8_t []){0x00}, 0, 120},
    {0xC4, (uint8_t []){0x80}, 1, 0},
    {0x44, (uint8_t []){0x01, 0xD1}, 2, 0},
    {0x35, (uint8_t []){0x00}, 1, 0},
    {0x53, (uint8_t []){0x20}, 1, 10},
    {0x63, (uint8_t []){0xFF}, 1, 10},
    {0x51, (uint8_t []){0x00}, 1, 10},
    {0x2A, (uint8_t []){0x00,0x16,0x01,0xAF}, 4, 0},
    {0x2B, (uint8_t []){0x00,0x00,0x01,0xF5}, 4, 0},
    {0x29, (uint8_t []){0x00}, 0, 10},
    {0x51, (uint8_t []){0xFF}, 1, 0},
};

// 在waveshare_amoled_2_06类之前添加新的显示类
// Same as SpiLcdDisplay, but the LVGL port rotates the picture in software
// (this panel driver cannot swap X/Y), so the UI can run in landscape.
class CustomLcdDisplay : public LcdDisplay {
public:
    static void rounder_event_cb(lv_event_t* e) {
        lv_area_t* area = (lv_area_t* )lv_event_get_param(e);
        uint16_t x1 = area->x1;
        uint16_t x2 = area->x2;

        uint16_t y1 = area->y1;
        uint16_t y2 = area->y2;

        // round the start of coordinate down to the nearest 2M number
        area->x1 = (x1 >> 1) << 1;
        area->y1 = (y1 >> 1) << 1;
        // round the end of coordinate up to the nearest 2N+1 number
        area->x2 = ((x2 >> 1) << 1) + 1;
        area->y2 = ((y2 >> 1) << 1) + 1;
    }

    CustomLcdDisplay(esp_lcd_panel_io_handle_t io_handle,
                     esp_lcd_panel_handle_t panel_handle,
                     int width,
                     int height,
                     int offset_x,
                     int offset_y,
                     bool mirror_x,
                     bool mirror_y,
                     bool swap_xy
#if CLAUDE_BUDDY_FACE
                     , const BuddyLook& look
#endif
                     )
        : LcdDisplay(io_handle, panel_handle, width, height)
#if CLAUDE_BUDDY_FACE
        , look_(look)
#endif
    {
        // --- copied from SpiLcdDisplay, with sw_rotate enabled ---
        std::vector<uint16_t> buffer(width_, 0x0000);
        for (int y = 0; y < height_; y++) {
            esp_lcd_panel_draw_bitmap(panel_, 0, y, width_, y + 1, buffer.data());
        }
        {
            esp_err_t err = esp_lcd_panel_disp_on_off(panel_, true);
            if (err != ESP_OK && err != ESP_ERR_NOT_SUPPORTED) {
                ESP_ERROR_CHECK(err);
            }
        }

        lv_init();
#if CONFIG_SPIRAM
        size_t psram_size_mb = esp_psram_get_size() / 1024 / 1024;
        if (psram_size_mb >= 8) {
#if CONFIG_LV_USE_BUILTIN_MALLOC
            // Grow the LVGL heap in PSRAM so the 2MB image cache fits (as SpiLcdDisplay).
            const size_t extra_total = 2560 * 1024;
            const size_t chunk_size = LV_MEM_SIZE;
            size_t added = 0;
            while (added < extra_total) {
                size_t this_chunk = extra_total - added;
                if (this_chunk > chunk_size) {
                    this_chunk = chunk_size;
                }
                void* pool = heap_caps_malloc(this_chunk, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                if (pool == nullptr || lv_mem_add_pool(pool, this_chunk) == nullptr) {
                    if (pool != nullptr) {
                        heap_caps_free(pool);
                    }
                    ESP_LOGE(TAG, "Failed to add LVGL PSRAM pool");
                    break;
                }
                added += this_chunk;
            }
#endif
            lv_image_cache_resize(2 * 1024 * 1024, true);
        } else if (psram_size_mb >= 2) {
            lv_image_cache_resize(512 * 1024, true);
        }
#endif
        lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
        port_cfg.task_priority = 1;
#if CONFIG_SOC_CPU_CORES_NUM > 1
        port_cfg.task_affinity = 1;
#endif
        lvgl_port_init(&port_cfg);

        const lvgl_port_display_cfg_t display_cfg = {
            .io_handle = panel_io_,
            .panel_handle = panel_,
            .control_handle = nullptr,
            .buffer_size = static_cast<uint32_t>(width_ * 20),
            .double_buffer = false,
            .trans_size = 0,
            .hres = static_cast<uint32_t>(width_),
            .vres = static_cast<uint32_t>(height_),
            .monochrome = false,
            .rotation =
                {
                    .swap_xy = swap_xy,
                    .mirror_x = mirror_x,
                    .mirror_y = mirror_y,
                },
            .color_format = LV_COLOR_FORMAT_RGB565,
            .flags =
                {
                    .buff_dma = 1,
                    .buff_spiram = 0,
                    .sw_rotate = 1,
                    .swap_bytes = 1,
                    .full_refresh = 0,
                    .direct_mode = 0,
                },
        };
        display_ = lvgl_port_add_disp(&display_cfg);
        if (display_ == nullptr) {
            ESP_LOGE(TAG, "Failed to add display");
            return;
        }
        if (offset_x != 0 || offset_y != 0) {
            lv_display_set_offset(display_, offset_x, offset_y);
        }

#if CLAUDE_BUDDY_FACE
        // Claude colours by default: flat terracotta background, black face.
        ApplyPalette();
        auto dark = LvglThemeManager::GetInstance().GetTheme("dark");
        if (dark != nullptr) {
            current_theme_ = dark;
        }
#endif
    }

    virtual void SetupUI() override {
#if CLAUDE_BUDDY_FACE
        if (look_.rotation != 0) {
            // Rotate before the UI is built so every layout uses the rotated size.
            DisplayLockGuard lock(this);
            lv_display_set_rotation(display_, look_.rotation == 90    ? LV_DISPLAY_ROTATION_90
                                              : look_.rotation == 180 ? LV_DISPLAY_ROTATION_180
                                                                      : LV_DISPLAY_ROTATION_270);
        }
#endif
        // Call parent SetupUI() first to create all lvgl objects
        LcdDisplay::SetupUI();

        DisplayLockGuard lock(this);
        lv_obj_set_style_pad_left(status_bar_, LV_HOR_RES*  0.1, 0);
        lv_obj_set_style_pad_right(status_bar_, LV_HOR_RES*  0.1, 0);
        lv_display_add_event_cb(display_, rounder_event_cb, LV_EVENT_INVALIDATE_AREA, NULL);

#if CLAUDE_BUDDY_FACE
        lv_obj_add_flag(emoji_box_, LV_OBJ_FLAG_HIDDEN);
        face_ = new FaceWidget(lv_screen_active(), look_.face_w, look_.face_h);
        // Keep the face behind the status bar and subtitles.
        lv_obj_move_to_index(face_->obj(), 1);
        LoadShapes();
        ApplyLookLocked();
        face_->SetActivityProvider([this]() {
            // Something (e.g. a preview image) may have re-shown the stock emoji.
            if (emoji_box_ != nullptr && !lv_obj_has_flag(emoji_box_, LV_OBJ_FLAG_HIDDEN)) {
                lv_obj_add_flag(emoji_box_, LV_OBJ_FLAG_HIDDEN);
            }
            switch (Application::GetInstance().GetDeviceState()) {
                case kDeviceStateListening:
                    return FaceWidget::Activity::kListening;
                case kDeviceStateSpeaking:
                case kDeviceStateNotifying:
                    return FaceWidget::Activity::kSpeaking;
                case kDeviceStateConnecting:
                    return FaceWidget::Activity::kConnecting;
                default:
                    return FaceWidget::Activity::kIdle;
            }
        });
#endif
    }

#if CLAUDE_BUDDY_FACE
    virtual bool SetEmotion(const char* emotion) override {
        DisplayLockGuard lock(this);
        if (face_ == nullptr) {
            return false;
        }
        face_->SetEmotion(emotion);
        return true;
    }

    virtual void SetPowerSaveMode(bool on) override {
        LcdDisplay::SetPowerSaveMode(on);
        DisplayLockGuard lock(this);
        if (face_ != nullptr) {
            face_->SetPowerSave(on);
        }
    }

    virtual void SetTheme(Theme* theme) override {
        // Assets or settings may change the theme colours: put ours back.
        ApplyPalette();
        auto dark = LvglThemeManager::GetInstance().GetTheme("dark");
        LcdDisplay::SetTheme(dark != nullptr ? dark : theme);
    }

    // No clock: when idle the firmware shows "HH:MM" as the status text.
    virtual void SetStatus(const char* status) override {
        LcdDisplay::SetStatus(IsClockText(status) ? "" : status);
    }

    // --- face editor (called from the MCP tools on the main task) ---

    // Colours, text, face size/position and style. Rotation needs a restart.
    void ApplyLook(const BuddyLook& look) {
        DisplayLockGuard lock(this);
        look_ = look;
        ApplyLookLocked();
    }

    // Custom shape for one emotion; |json| empty = back to the built-in shape.
    bool SetShape(int index, const char* json) {
        DisplayLockGuard lock(this);
        if (face_ == nullptr || FaceWidget::EmotionName(index) == nullptr) {
            return false;
        }
        Settings settings("buddy", true);
        std::string key = "s" + std::to_string(index);
        if (json == nullptr || json[0] == '\0') {
            face_->ClearShape(index);
            settings.EraseKey(key);
            return true;
        }
        FaceWidget::Params p{};
        FaceWidget::DefaultShape(index, p);
        if (!ShapeFromJson(json, p)) {
            return false;
        }
        face_->SetShape(index, p);
        std::string stored = ShapeToJson(p);
        if (settings.GetString(key) != stored) {
            settings.SetString(key, stored);
        }
        return true;
    }

    void Preview(const char* emotion, FaceWidget::Activity activity, uint32_t ms) {
        DisplayLockGuard lock(this);
        if (face_ != nullptr) {
            face_->Preview(emotion, activity, ms);
        }
    }

    // {"happy":{...}, ...} for every emotion that has a custom shape.
    cJSON* ShapesJson() {
        DisplayLockGuard lock(this);
        cJSON* obj = cJSON_CreateObject();
        if (face_ == nullptr) {
            return obj;
        }
        for (int i = 0; i < FaceWidget::kEmotionCount; i++) {
            FaceWidget::Params p{};
            if (face_->HasShape(i) && face_->GetShape(i, p)) {
                cJSON* shape = cJSON_Parse(ShapeToJson(p).c_str());
                if (shape != nullptr) {
                    cJSON_AddItemToObject(obj, FaceWidget::EmotionName(i), shape);
                }
            }
        }
        return obj;
    }

private:
    BuddyLook look_;
    FaceWidget* face_ = nullptr;

    void LoadShapes() {
        Settings settings("buddy", false);
        for (int i = 0; i < FaceWidget::kEmotionCount; i++) {
            std::string json = settings.GetString("s" + std::to_string(i));
            if (json.empty()) {
                continue;
            }
            FaceWidget::Params p{};
            FaceWidget::DefaultShape(i, p);
            if (ShapeFromJson(json.c_str(), p)) {
                face_->SetShape(i, p);
            }
        }
    }

    // Lock must be held.
    void ApplyLookLocked() {
        if (face_ == nullptr) {
            return;
        }
        ApplyPalette();
        auto dark = LvglThemeManager::GetInstance().GetTheme("dark");
        if (dark != nullptr) {
            LcdDisplay::SetTheme(dark);
        }
        // Text off: fully transparent objects are skipped by LVGL even when the
        // firmware un-hides them later, so this holds in every state.
        const lv_opa_t opa = look_.show_text ? LV_OPA_COVER : LV_OPA_TRANSP;
        for (lv_obj_t* o : {top_bar_, status_bar_, bottom_bar_, low_battery_popup_}) {
            if (o != nullptr) {
                lv_obj_set_style_opa(o, opa, 0);
            }
        }
        face_->SetPalette(lv_color_hex(look_.bg), lv_color_hex(look_.ink));
        face_->Resize(look_.face_w, look_.face_h);
        lv_obj_align(face_->obj(), LV_ALIGN_CENTER, look_.face_x, look_.face_y);
        face_->SetStyle(look_.style);
    }

    static bool IsClockText(const char* s) {
        // "H:MM" or "HH:MM"
        if (s == nullptr) {
            return false;
        }
        size_t n = std::strlen(s);
        if (n != 4 && n != 5) {
            return false;
        }
        size_t colon = n - 3;
        for (size_t i = 0; i < n; i++) {
            char c = s[i];
            if (i == colon ? c != ':' : (c < '0' || c > '9')) {
                return false;
            }
        }
        return true;
    }

    void ApplyPalette() {
        auto t = LvglThemeManager::GetInstance().GetTheme("dark");
        if (t == nullptr) {
            return;
        }
        const lv_color_t bg = lv_color_hex(look_.bg);
        const lv_color_t ink = lv_color_hex(look_.ink);
        t->set_background_color(bg);
        t->set_chat_background_color(bg);
        t->set_text_color(ink);
        t->set_system_text_color(ink);
        t->set_border_color(ink);
        t->set_assistant_bubble_color(bg);
        t->set_system_bubble_color(bg);
        t->set_low_battery_color(lv_color_hex(0x7A1F12));
        t->set_background_image(nullptr);
    }
#endif
};

class CustomBacklight : public Backlight {
public:
    CustomBacklight(esp_lcd_panel_io_handle_t panel_io) : Backlight(), panel_io_(panel_io) {}

protected:
    esp_lcd_panel_io_handle_t panel_io_;

    virtual void SetBrightnessImpl(uint8_t brightness) override {
        auto display = Board::GetInstance().GetDisplay();
        DisplayLockGuard lock(display);
        uint8_t data[1] = {((uint8_t)((255*  brightness) / 100))};
        int lcd_cmd = 0x51;
        lcd_cmd &= 0xff;
        lcd_cmd <<= 8;
        lcd_cmd |= LCD_OPCODE_WRITE_CMD << 24;
        esp_lcd_panel_io_tx_param(panel_io_, lcd_cmd, &data, sizeof(data));
    }
};

class WaveshareEsp32s3TouchAMOLED2inch06 : public WifiBoard {
private:
    i2c_master_bus_handle_t i2c_bus_;
    Pmic* pmic_ = nullptr;
#if CLAUDE_BUDDY_FACE
    // Declared before boot_button_: the button timing comes from these settings.
    BuddyLook look_;
    BuddyButtons buttons_;
    bool hold_talking_ = false;
    bool screen_off_ = false;
    esp_timer_handle_t restart_timer_ = nullptr;
#endif
    Button boot_button_;
    CustomLcdDisplay* display_;
    CustomBacklight* backlight_;
    PowerSaveTimer* power_save_timer_;

    void InitializePowerSaveTimer() {
        power_save_timer_ = new PowerSaveTimer(-1, 60, 300);
        power_save_timer_->OnEnterSleepMode([this]() {
            GetDisplay()->SetPowerSaveMode(true);
            GetBacklight()->SetBrightness(20); });
        power_save_timer_->OnExitSleepMode([this]() {
            GetDisplay()->SetPowerSaveMode(false);
            GetBacklight()->RestoreBrightness(); });
        power_save_timer_->OnShutdownRequest([this](){ 
            pmic_->PowerOff(); });
        power_save_timer_->SetEnabled(true);
    }

    void InitializeCodecI2c() {
        // Initialize I2C peripheral
        i2c_master_bus_config_t i2c_bus_cfg = {
            .i2c_port = I2C_NUM_0,
            .sda_io_num = AUDIO_CODEC_I2C_SDA_PIN,
            .scl_io_num = AUDIO_CODEC_I2C_SCL_PIN,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .flags = {
                .enable_internal_pullup = 1,
            },
        };
        ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_bus_cfg, &i2c_bus_));
    }

    void InitializeAxp2101() {
        ESP_LOGI(TAG, "Init AXP2101");
        pmic_ = new Pmic(i2c_bus_, 0x34);
    }

    void InitializeSpi() {
        spi_bus_config_t buscfg = {};
        buscfg.sclk_io_num = EXAMPLE_PIN_NUM_LCD_PCLK;
        buscfg.data0_io_num = EXAMPLE_PIN_NUM_LCD_DATA0;
        buscfg.data1_io_num = EXAMPLE_PIN_NUM_LCD_DATA1;
        buscfg.data2_io_num = EXAMPLE_PIN_NUM_LCD_DATA2;
        buscfg.data3_io_num = EXAMPLE_PIN_NUM_LCD_DATA3;
        buscfg.max_transfer_sz = DISPLAY_WIDTH*  DISPLAY_HEIGHT*  sizeof(uint16_t);
        buscfg.flags = SPICOMMON_BUSFLAG_QUAD;
        ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO));
    }

#if CLAUDE_BUDDY_FACE
    // --- settings stored on the watch (namespace "buddy") ---
    static BuddyLook LoadLook() {
        BuddyLook look;
        look.rotation = CLAUDE_BUDDY_ROTATION;
        look.show_text = !CLAUDE_BUDDY_HIDE_TEXT;
        Settings settings("buddy", false);
        std::string json = settings.GetString("look");
        if (!json.empty()) {
            LookFromJson(json.c_str(), look);
        }
        return look;
    }

    static BuddyButtons LoadButtons() {
        BuddyButtons buttons;
#if !CONFIG_USE_DEVICE_AEC
        // Without device-side echo cancellation there is nothing to toggle.
#else
        buttons.double_click = ButtonAction::kEchoToggle;
#endif
        Settings settings("buddy", false);
        std::string json = settings.GetString("btn");
        if (!json.empty()) {
            ButtonsFromJson(json.c_str(), buttons);
        }
        return buttons;
    }

    static void SaveString(const char* key, const std::string& value) {
        Settings settings("buddy", true);
        if (settings.GetString(key) != value) {
            settings.SetString(key, value);
        }
    }

    void RestartSoon() {
        if (restart_timer_ == nullptr) {
            esp_timer_create_args_t args = {};
            args.callback = [](void*) { esp_restart(); };
            args.name = "buddy_restart";
            if (esp_timer_create(&args, &restart_timer_) != ESP_OK) {
                return;
            }
        }
        // Give the reply time to reach the PC first.
        esp_timer_start_once(restart_timer_, 1500 * 1000);
    }

    void DoButtonAction(ButtonAction action) {
        auto& app = Application::GetInstance();
        switch (action) {
            case ButtonAction::kNone:
                break;
            case ButtonAction::kChat:
            case ButtonAction::kHoldToTalk:
                app.ToggleChatState();
                break;
            case ButtonAction::kStopTalking:
                if (app.GetDeviceState() == kDeviceStateSpeaking) {
                    app.AbortSpeaking(kAbortReasonNone);
                }
                break;
            case ButtonAction::kVolumeUp:
            case ButtonAction::kVolumeDown: {
                auto codec = GetAudioCodec();
                int v = codec->output_volume() + (action == ButtonAction::kVolumeUp ? 10 : -10);
                codec->SetOutputVolume(v < 0 ? 0 : (v > 100 ? 100 : v));
                break;
            }
            case ButtonAction::kBrightness: {
                static const int kLevels[] = {100, 60, 30};
                int next = kLevels[0];
                for (size_t i = 0; i < 3; i++) {
                    if (look_.brightness >= kLevels[i]) {
                        next = kLevels[(i + 1) % 3];
                        break;
                    }
                }
                look_.brightness = next;
                screen_off_ = false;
                backlight_->SetBrightness(static_cast<uint8_t>(next), true);
                SaveString("look", LookToJson(look_));
                break;
            }
            case ButtonAction::kScreenToggle:
                screen_off_ = !screen_off_;
                if (screen_off_) {
                    backlight_->SetBrightness(0);
                } else {
                    backlight_->RestoreBrightness();
                }
                break;
            case ButtonAction::kEchoToggle:
#if CONFIG_USE_DEVICE_AEC
                if (app.GetDeviceState() == kDeviceStateIdle) {
                    app.SetAecMode(app.GetAecMode() == kAecOff ? kAecOnDeviceSide : kAecOff);
                }
#endif
                break;
            case ButtonAction::kWifiSetup:
                EnterWifiConfigMode();
                break;
            case ButtonAction::kRestart:
                app.Reboot();
                break;
            case ButtonAction::kCount:
                break;
        }
    }

    void InitializeButtons() {
        boot_button_.OnClick([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
                return;
            }
            if (screen_off_ && buttons_.click != ButtonAction::kScreenToggle) {
                // Any press wakes a screen that was switched off.
                DoButtonAction(ButtonAction::kScreenToggle);
            }
            DoButtonAction(buttons_.click);
        });
        boot_button_.OnDoubleClick([this]() { DoButtonAction(buttons_.double_click); });
        boot_button_.OnMultipleClick([this]() { DoButtonAction(buttons_.triple_click); }, 3);
        boot_button_.OnLongPress([this]() {
            if (buttons_.long_press == ButtonAction::kHoldToTalk) {
                auto& app = Application::GetInstance();
                if (app.GetDeviceState() == kDeviceStateSpeaking) {
                    app.AbortSpeaking(kAbortReasonNone);
                }
                hold_talking_ = true;
                app.StartListening();
                return;
            }
            DoButtonAction(buttons_.long_press);
        });
        boot_button_.OnPressUp([this]() {
            if (hold_talking_) {
                hold_talking_ = false;
                Application::GetInstance().StopListening();
            }
        });
    }
#else
    void InitializeButtons() {
        boot_button_.OnClick([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
                return;
            }
            app.ToggleChatState();
        });

#if CONFIG_USE_DEVICE_AEC
        boot_button_.OnDoubleClick([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateIdle) {
                app.SetAecMode(app.GetAecMode() == kAecOff ? kAecOnDeviceSide : kAecOff);
            }
        });
#endif
    }
#endif

    void InitializeSH8601Display() {
        esp_lcd_panel_io_handle_t panel_io = nullptr;
        esp_lcd_panel_handle_t panel = nullptr;

        // 液晶屏控制IO初始化
        ESP_LOGD(TAG, "Install panel IO");
        esp_lcd_panel_io_spi_config_t io_config = {};
        io_config.cs_gpio_num = EXAMPLE_PIN_NUM_LCD_CS;
        io_config.dc_gpio_num = GPIO_NUM_NC;
        io_config.spi_mode = 0;
        io_config.pclk_hz = 40 * 1000 * 1000;
        io_config.trans_queue_depth = 10;
        io_config.lcd_cmd_bits = 32;
        io_config.lcd_param_bits = 8;
        io_config.flags.quad_mode = true;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI2_HOST, &io_config, &panel_io));

        // 初始化液晶屏驱动芯片
        ESP_LOGD(TAG, "Install LCD driver");
        const sh8601_vendor_config_t vendor_config = {
            .init_cmds = &vendor_specific_init[0],
            .init_cmds_size = sizeof(vendor_specific_init) / sizeof(sh8601_lcd_init_cmd_t),
            .flags = {
                .use_qspi_interface = 1,
            }};

        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = EXAMPLE_PIN_NUM_LCD_RST;
        panel_config.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
        panel_config.bits_per_pixel = 16;
        panel_config.vendor_config = (void* )&vendor_config;
        ESP_ERROR_CHECK(esp_lcd_new_panel_sh8601(panel_io, &panel_config, &panel));
        esp_lcd_panel_set_gap(panel, 0x16, 0);
        esp_lcd_panel_reset(panel);
        esp_lcd_panel_init(panel);
        esp_lcd_panel_invert_color(panel, false);
        esp_lcd_panel_mirror(panel, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y);
        esp_lcd_panel_disp_on_off(panel, true);
        display_ = new CustomLcdDisplay(panel_io, panel,
                                        DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY
#if CLAUDE_BUDDY_FACE
                                        , look_
#endif
                                        );
        backlight_ = new CustomBacklight(panel_io);
        backlight_->RestoreBrightness();
    }

    // 初始化工具
    void InitializeTools() {
        auto &mcp_server = McpServer::GetInstance();
        mcp_server.AddTool("self.system.reconfigure_wifi",
            "End this conversation and enter WiFi configuration mode.\n"
            "**CAUTION** You must ask the user to confirm this action.",
            PropertyList(), [this](const PropertyList& properties) {
                EnterWifiConfigMode();
                return true;
            });
#if CLAUDE_BUDDY_FACE
        InitializeBuddyTools();
#endif
    }

#if CLAUDE_BUDDY_FACE
    // Tools for the Claude Buddy face editor on the PC. "User only": they are
    // not offered to the language model.
    void InitializeBuddyTools() {
        auto& mcp = McpServer::GetInstance();

        mcp.AddUserOnlyTool("self.buddy.get_config", "Claude Buddy: read face/button settings.",
            PropertyList(), [this](const PropertyList&) -> ToolResult {
                cJSON* root = cJSON_CreateObject();
                cJSON_AddNumberToObject(root, "version", 1);
                cJSON_AddItemToObject(root, "look", cJSON_Parse(LookToJson(look_).c_str()));
                cJSON_AddItemToObject(root, "buttons", cJSON_Parse(ButtonsToJson(buttons_).c_str()));
                cJSON_AddItemToObject(root, "shapes", display_->ShapesJson());
#if CONFIG_USE_DEVICE_AEC
                cJSON_AddBoolToObject(root, "echo_toggle", true);
#else
                cJSON_AddBoolToObject(root, "echo_toggle", false);
#endif
                char* text = cJSON_PrintUnformatted(root);
                std::string out = text != nullptr ? text : "{}";
                if (text != nullptr) {
                    cJSON_free(text);
                }
                cJSON_Delete(root);
                return out;
            });

        mcp.AddUserOnlyTool("self.buddy.set_look",
            "Claude Buddy: change screen look (JSON). Returns \"ok\" or \"restart\".",
            PropertyList({Property("config", kPropertyTypeString)}),
            [this](const PropertyList& props) -> ToolResult {
                BuddyLook look = look_;
                if (!LookFromJson(props["config"].value<std::string>().c_str(), look)) {
                    return std::unexpected<std::string>("config is not a JSON object");
                }
                bool restart = look.rotation != look_.rotation;
                bool bright_changed = look.brightness != look_.brightness;
                look_ = look;
                SaveString("look", LookToJson(look_));
                display_->ApplyLook(look_);
                if (bright_changed && !screen_off_) {
                    backlight_->SetBrightness(static_cast<uint8_t>(look_.brightness), true);
                }
                if (restart) {
                    RestartSoon();
                    return std::string("restart");
                }
                return std::string("ok");
            });

        mcp.AddUserOnlyTool("self.buddy.set_buttons",
            "Claude Buddy: change BOOT button actions (JSON). Returns \"ok\" or \"restart\".",
            PropertyList({Property("config", kPropertyTypeString)}),
            [this](const PropertyList& props) -> ToolResult {
                BuddyButtons buttons = buttons_;
                if (!ButtonsFromJson(props["config"].value<std::string>().c_str(), buttons)) {
                    return std::unexpected<std::string>("config is not a JSON object");
                }
                // Press timing is fixed when the button driver starts.
                bool restart = buttons.long_press_ms != buttons_.long_press_ms ||
                               buttons.gap_ms != buttons_.gap_ms;
                buttons_ = buttons;
                SaveString("btn", ButtonsToJson(buttons_));
                if (restart) {
                    RestartSoon();
                    return std::string("restart");
                }
                return std::string("ok");
            });

        mcp.AddUserOnlyTool("self.buddy.set_shape",
            "Claude Buddy: custom shape of one emotion (JSON, empty = default).",
            PropertyList({Property("emotion", kPropertyTypeString),
                          Property("shape", kPropertyTypeString)}),
            [this](const PropertyList& props) -> ToolResult {
                std::string emotion = props["emotion"].value<std::string>();
                int index = FaceWidget::EmotionIndex(emotion.c_str());
                if (index < 0) {
                    return std::unexpected<std::string>("unknown emotion: " + emotion);
                }
                if (!display_->SetShape(index, props["shape"].value<std::string>().c_str())) {
                    return std::unexpected<std::string>("shape is not a JSON object");
                }
                return std::string("ok");
            });

        mcp.AddUserOnlyTool("self.buddy.preview",
            "Claude Buddy: show an emotion for a few seconds.",
            PropertyList({Property("emotion", kPropertyTypeString),
                          Property("activity", kPropertyTypeString, std::string("idle")),
                          Property("seconds", kPropertyTypeInteger, 4, 1, 30)}),
            [this](const PropertyList& props) -> ToolResult {
                std::string activity = props["activity"].value<std::string>();
                FaceWidget::Activity a = FaceWidget::Activity::kIdle;
                if (activity == "speaking") {
                    a = FaceWidget::Activity::kSpeaking;
                } else if (activity == "listening") {
                    a = FaceWidget::Activity::kListening;
                }
                display_->Preview(props["emotion"].value<std::string>().c_str(), a,
                                  static_cast<uint32_t>(props["seconds"].value<int>()) * 1000);
                return std::string("ok");
            });
    }
#endif

public:
    WaveshareEsp32s3TouchAMOLED2inch06()
#if CLAUDE_BUDDY_FACE
        : look_(LoadLook()),
          buttons_(LoadButtons()),
          boot_button_(BOOT_BUTTON_GPIO, false, static_cast<uint16_t>(buttons_.long_press_ms),
                       static_cast<uint16_t>(buttons_.gap_ms)) {
#else
        : boot_button_(BOOT_BUTTON_GPIO) {
#endif
        InitializePowerSaveTimer();
        InitializeCodecI2c();
        InitializeAxp2101();
        InitializeSpi();
        InitializeSH8601Display();
        ESP_ERROR_CHECK_WITHOUT_ABORT(AddAmoled206Touch(i2c_bus_, GPIO_NUM_9, GPIO_NUM_38));
        InitializeButtons();
        InitializeTools();
#if CLAUDE_BUDDY_FACE
        {
            // Same value the backlight restored at boot.
            Settings display_settings("display", false);
            int b = display_settings.GetInt("brightness", 75);
            look_.brightness = b < 5 ? 5 : (b > 100 ? 100 : b);
        }
#endif
    }

    virtual AudioCodec* GetAudioCodec() override {
        static BoxAudioCodec audio_codec(
            i2c_bus_, 
            AUDIO_INPUT_SAMPLE_RATE, 
            AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_GPIO_MCLK, 
            AUDIO_I2S_GPIO_BCLK, 
            AUDIO_I2S_GPIO_WS, 
            AUDIO_I2S_GPIO_DOUT, 
            AUDIO_I2S_GPIO_DIN,
            AUDIO_CODEC_PA_PIN, 
            AUDIO_CODEC_ES8311_ADDR, 
            AUDIO_CODEC_ES7210_ADDR, 
            AUDIO_INPUT_REFERENCE);
        return &audio_codec;
    }

    virtual Display* GetDisplay() override {
        return display_;
    }

    virtual Backlight* GetBacklight() override {
        return backlight_;
    }

    virtual bool GetBatteryLevel(int &level, bool &charging, bool &discharging) override {
        static bool last_discharging = false;
        charging = pmic_->IsCharging();
        discharging = pmic_->IsDischarging();
        if (discharging != last_discharging)
        {
            power_save_timer_->SetEnabled(discharging);
            last_discharging = discharging;
        }

        level = pmic_->GetBatteryLevel();
        return true;
    }

    virtual void SetPowerSaveLevel(PowerSaveLevel level) override {
        if (level != PowerSaveLevel::LOW_POWER) {
            power_save_timer_->WakeUp();
        }
        WifiBoard::SetPowerSaveLevel(level);
    }
};

DECLARE_BOARD(WaveshareEsp32s3TouchAMOLED2inch06);

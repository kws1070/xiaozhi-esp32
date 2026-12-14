// Claude Buddy - animated face for round/rect AMOLED screens (pure LVGL 9).
// Eyes blink and look around, the mouth moves while speaking, and the
// expression follows the emotion names sent by the server ("happy", "sad"...).
#pragma once

#include <lvgl.h>

#include <cstdint>
#include <functional>

class FaceWidget {
public:
    enum class Activity { kIdle, kConnecting, kListening, kSpeaking };

    // Creates the face inside |parent|, sized w x h, centred.
    FaceWidget(lv_obj_t* parent, int32_t w, int32_t h);
    ~FaceWidget();

    FaceWidget(const FaceWidget&) = delete;
    FaceWidget& operator=(const FaceWidget&) = delete;

    lv_obj_t* obj() const { return obj_; }

    // Must be called with the LVGL lock held. Returns false for unknown names
    // (the face then falls back to "neutral").
    bool SetEmotion(const char* name);
    void SetActivity(Activity activity);
    void SetPowerSave(bool on);

    // Flat two-colour look: every feature drawn in |ink| on a |background|
    // (lids and cheeks are cut out with the background colour). Without this
    // call the face uses per-emotion colours on black.
    void SetPalette(lv_color_t background, lv_color_t ink);

    // Optional: polled every frame to learn the device activity.
    void SetActivityProvider(std::function<Activity()> provider) { provider_ = std::move(provider); }

    struct Params {
        float eye_w, eye_h, radius;
        float lid_top_l, lid_top_r;  // 0..1 of eye height covered from above
        float lid_tilt;              // +: inner corners lower (angry), -: inner higher (sad)
        float lid_bot;               // 0..1 cheek raise from below (happy squint)
        float scale_l, scale_r;      // per-eye size
        float wink_l, wink_r;        // 1 = closed "^" eye
        float mouth_w, mouth_smile, mouth_open;
        float blush;
        float look_x, look_y;        // gaze bias of the emotion
        float r, g, b;
        float tear;
    };

private:
    static void DrawEventCb(lv_event_t* e);
    static void TimerCb(lv_timer_t* t);

    void Tick(uint32_t dt_ms);
    void Draw(lv_layer_t* layer, const lv_area_t& a);
    void DrawEye(lv_layer_t* layer, int32_t cx, int32_t cy, float scale, float lid_top,
                 bool inner_is_right, float wink, lv_color_t color);
    void DrawMouth(lv_layer_t* layer, int32_t mx, int32_t my, lv_color_t color);
    uint32_t Rand();
    float RandF(float lo, float hi);

    lv_obj_t* obj_ = nullptr;
    lv_timer_t* timer_ = nullptr;
    int32_t w_, h_;

    Params cur_{};
    Params target_{};
    Activity activity_ = Activity::kIdle;
    std::function<Activity()> provider_;
    bool power_save_ = false;
    bool mono_ = false;
    lv_color_t bg_color_ = lv_color_black();
    lv_color_t ink_color_ = lv_color_white();

    // animation state
    uint32_t last_tick_ = 0;
    uint32_t last_sig_ = 0;
    uint32_t time_ms_ = 0;
    uint32_t idle_ms_ = 0;
    float look_x_ = 0, look_y_ = 0, look_tx_ = 0, look_ty_ = 0;
    uint32_t next_look_ms_ = 1000;
    int32_t blink_t_ = -1;  // ms since blink start, -1 = not blinking
    uint32_t next_blink_ms_ = 2500;
    bool double_blink_ = false;
    float talk_ = 0, talk_target_ = 0;
    uint32_t next_syllable_ms_ = 0;
    float breathe_ = 0;
    uint32_t rng_ = 0x2545F491u;
};

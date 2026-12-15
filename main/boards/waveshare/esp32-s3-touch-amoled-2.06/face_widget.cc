#include "face_widget.h"

#include <cmath>
#include <cstring>

namespace {

constexpr uint32_t kFramePeriodMs = 40;       // ~25 fps
constexpr uint32_t kPowerSavePeriodMs = 150;  // slow down when the screen is dimmed
constexpr uint32_t kSleepyAfterMs = 45000;    // idle this long -> sleepy eyes
constexpr float kPi = 3.14159265f;

float Clamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
float Lerp(float a, float b, float k) { return a + (b - a) * k; }

FaceWidget::Params Neutral() {
    FaceWidget::Params p{};
    p.eye_w = 96;
    p.eye_h = 118;
    p.radius = 36;
    p.scale_l = p.scale_r = 1.0f;
    p.mouth_w = 46;
    p.mouth_smile = 0.3f;
    p.r = 70;
    p.g = 215;
    p.b = 255;
    return p;
}

// Canonical emotion names, index = FaceWidget emotion index.
constexpr const char* kEmotionNames[FaceWidget::kEmotionCount] = {
    "neutral", "happy",       "laughing", "sad",    "crying",  "angry",
    "surprised", "thinking",  "loving",   "kissy",  "embarrassed", "sleepy",
    "winking",   "confused",  "cool",     "relaxed", "silly",  "delicious",
};

struct Alias {
    const char* from;
    const char* to;
};
constexpr Alias kAliases[] = {{"funny", "laughing"}, {"shocked", "surprised"}, {"confident", "cool"}};

bool Preset(const char* name, FaceWidget::Params& p) {
    p = Neutral();
    if (name == nullptr || strcmp(name, "neutral") == 0) {
        return name != nullptr;
    }
    if (strcmp(name, "happy") == 0) {
        p.lid_bot = 0.38f;
        p.mouth_w = 62;
        p.mouth_smile = 0.85f;
    } else if (strcmp(name, "laughing") == 0 || strcmp(name, "funny") == 0) {
        p.lid_bot = 0.58f;
        p.mouth_w = 70;
        p.mouth_smile = 1.0f;
        p.mouth_open = 0.45f;
    } else if (strcmp(name, "sad") == 0) {
        p.lid_top_l = p.lid_top_r = 0.22f;
        p.lid_tilt = -0.9f;
        p.mouth_w = 44;
        p.mouth_smile = -0.6f;
        p.look_y = 10;
        p.r = 90; p.g = 150; p.b = 255;
    } else if (strcmp(name, "crying") == 0) {
        p.lid_top_l = p.lid_top_r = 0.3f;
        p.lid_tilt = -1.0f;
        p.mouth_w = 48;
        p.mouth_smile = -0.85f;
        p.look_y = 12;
        p.tear = 1;
        p.r = 90; p.g = 150; p.b = 255;
    } else if (strcmp(name, "angry") == 0) {
        p.lid_top_l = p.lid_top_r = 0.3f;
        p.lid_tilt = 1.0f;
        p.mouth_w = 50;
        p.mouth_smile = -0.5f;
        p.r = 255; p.g = 85; p.b = 60;
    } else if (strcmp(name, "surprised") == 0 || strcmp(name, "shocked") == 0) {
        p.eye_w = 106;
        p.eye_h = 140;
        p.radius = 48;
        p.mouth_w = 30;
        p.mouth_smile = 0;
        p.mouth_open = 0.6f;
    } else if (strcmp(name, "thinking") == 0) {
        p.lid_top_l = 0.28f;
        p.lid_top_r = 0.12f;
        p.lid_tilt = -0.2f;
        p.mouth_w = 30;
        p.mouth_smile = -0.1f;
        p.look_x = -22;
        p.look_y = -16;
    } else if (strcmp(name, "loving") == 0) {
        p.lid_bot = 0.35f;
        p.mouth_w = 58;
        p.mouth_smile = 0.75f;
        p.blush = 1;
        p.r = 255; p.g = 110; p.b = 190;
    } else if (strcmp(name, "kissy") == 0) {
        p.lid_bot = 0.45f;
        p.mouth_w = 18;
        p.mouth_smile = 0;
        p.blush = 1;
        p.r = 255; p.g = 110; p.b = 190;
    } else if (strcmp(name, "embarrassed") == 0) {
        p.lid_bot = 0.22f;
        p.mouth_w = 36;
        p.mouth_smile = 0.3f;
        p.blush = 1;
        p.look_x = 16;
        p.look_y = 12;
    } else if (strcmp(name, "sleepy") == 0) {
        p.lid_top_l = p.lid_top_r = 0.58f;
        p.mouth_w = 28;
        p.mouth_smile = 0;
        p.look_y = 8;
        p.r = 50; p.g = 160; p.b = 200;
    } else if (strcmp(name, "winking") == 0) {
        p.wink_r = 1;
        p.lid_bot = 0.25f;
        p.mouth_w = 58;
        p.mouth_smile = 0.8f;
    } else if (strcmp(name, "confused") == 0) {
        p.scale_l = 0.86f;
        p.scale_r = 1.08f;
        p.lid_top_l = 0.3f;
        p.lid_top_r = 0.0f;
        p.mouth_w = 40;
        p.mouth_smile = -0.25f;
        p.look_x = 10;
    } else if (strcmp(name, "cool") == 0 || strcmp(name, "confident") == 0) {
        p.lid_top_l = p.lid_top_r = 0.42f;
        p.mouth_w = 52;
        p.mouth_smile = 0.5f;
    } else if (strcmp(name, "relaxed") == 0) {
        p.lid_top_l = p.lid_top_r = 0.18f;
        p.lid_bot = 0.25f;
        p.mouth_w = 52;
        p.mouth_smile = 0.55f;
    } else if (strcmp(name, "silly") == 0) {
        p.scale_l = 1.1f;
        p.scale_r = 0.82f;
        p.mouth_w = 60;
        p.mouth_smile = 0.9f;
        p.mouth_open = 0.35f;
    } else if (strcmp(name, "delicious") == 0) {
        p.lid_bot = 0.45f;
        p.mouth_w = 60;
        p.mouth_smile = 0.95f;
        p.mouth_open = 0.25f;
    } else {
        return false;
    }
    return true;
}

}  // namespace

FaceWidget::FaceWidget(lv_obj_t* parent, int32_t w, int32_t h) : w_(w), h_(h) {
    obj_ = lv_obj_create(parent);
    lv_obj_remove_style_all(obj_);
    lv_obj_set_size(obj_, w, h);
    lv_obj_center(obj_);
    lv_obj_remove_flag(obj_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(obj_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(obj_, DrawEventCb, LV_EVENT_DRAW_MAIN, this);

    LoadShape(0, target_);
    cur_ = target_;
    last_tick_ = lv_tick_get();
    timer_ = lv_timer_create(TimerCb, kFramePeriodMs, this);
}

FaceWidget::~FaceWidget() {
    if (timer_ != nullptr) {
        lv_timer_delete(timer_);
    }
    if (obj_ != nullptr) {
        lv_obj_delete(obj_);
    }
}

bool FaceWidget::SetEmotion(const char* name) {
    int index = EmotionIndex(name);
    bool known = index >= 0;
    if (!known) {
        index = 0;
    }
    emotion_index_ = index;
    if (!previewing_) {
        shown_index_ = index;
        LoadShape(index, target_);
    }
    // A new expression usually comes with a glance and a blink: feels alive.
    if (style_.blink && blink_t_ < 0 && (Rand() % 3) == 0) {
        next_blink_ms_ = time_ms_ + 120;
    }
    return known;
}

const char* FaceWidget::EmotionName(int index) {
    return (index >= 0 && index < kEmotionCount) ? kEmotionNames[index] : nullptr;
}

int FaceWidget::EmotionIndex(const char* name) {
    if (name == nullptr) {
        return -1;
    }
    for (const auto& a : kAliases) {
        if (strcmp(name, a.from) == 0) {
            name = a.to;
            break;
        }
    }
    for (int i = 0; i < kEmotionCount; i++) {
        if (strcmp(name, kEmotionNames[i]) == 0) {
            return i;
        }
    }
    return -1;
}

bool FaceWidget::DefaultShape(int index, Params& out) {
    const char* name = EmotionName(index);
    if (name == nullptr) {
        return false;
    }
    return Preset(name, out);
}

bool FaceWidget::LoadShape(int index, Params& out) const {
    if (index < 0 || index >= kEmotionCount) {
        return Preset("neutral", out);
    }
    if (has_custom_[index]) {
        out = custom_[index];
        return true;
    }
    return DefaultShape(index, out);
}

bool FaceWidget::SetShape(int index, const Params& p) {
    if (index < 0 || index >= kEmotionCount) {
        return false;
    }
    custom_[index] = p;
    has_custom_[index] = true;
    if (index == shown_index_) {
        LoadShape(index, target_);
    }
    return true;
}

bool FaceWidget::ClearShape(int index) {
    if (index < 0 || index >= kEmotionCount) {
        return false;
    }
    has_custom_[index] = false;
    if (index == shown_index_) {
        LoadShape(index, target_);
    }
    return true;
}

bool FaceWidget::HasShape(int index) const {
    return index >= 0 && index < kEmotionCount && has_custom_[index];
}

bool FaceWidget::GetShape(int index, Params& out) const {
    if (index < 0 || index >= kEmotionCount) {
        return false;
    }
    return LoadShape(index, out);
}

void FaceWidget::Preview(const char* emotion, Activity activity, uint32_t ms) {
    int index = EmotionIndex(emotion);
    if (index < 0) {
        index = 0;
    }
    previewing_ = true;
    shown_index_ = index;
    preview_activity_ = activity;
    preview_until_ms_ = time_ms_ + ms;
    LoadShape(index, target_);
}

void FaceWidget::SetStyle(const Style& style) {
    style_ = style;
    if (!style_.wander) {
        look_tx_ = 0;
        look_ty_ = 0;
    }
    if (obj_ != nullptr) {
        lv_obj_invalidate(obj_);
    }
}

void FaceWidget::Resize(int32_t w, int32_t h) {
    w_ = w;
    h_ = h;
    if (obj_ != nullptr) {
        lv_obj_set_size(obj_, w, h);
        lv_obj_invalidate(obj_);
    }
}

void FaceWidget::SetActivity(Activity activity) { activity_ = activity; }

void FaceWidget::SetPalette(lv_color_t background, lv_color_t ink) {
    mono_ = true;
    bg_color_ = background;
    ink_color_ = ink;
    if (obj_ != nullptr) {
        lv_obj_invalidate(obj_);
    }
}

void FaceWidget::SetPowerSave(bool on) {
    if (power_save_ == on) {
        return;
    }
    power_save_ = on;
    if (timer_ != nullptr) {
        lv_timer_set_period(timer_, on ? kPowerSavePeriodMs : kFramePeriodMs);
    }
}

uint32_t FaceWidget::Rand() {
    // xorshift32
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return rng_;
}

float FaceWidget::RandF(float lo, float hi) {
    return lo + (hi - lo) * (static_cast<float>(Rand() % 10000) / 10000.0f);
}

void FaceWidget::TimerCb(lv_timer_t* t) {
    auto* self = static_cast<FaceWidget*>(lv_timer_get_user_data(t));
    uint32_t dt = lv_tick_elaps(self->last_tick_);
    self->last_tick_ = lv_tick_get();
    self->Tick(dt);
}

void FaceWidget::Tick(uint32_t dt) {
    if (dt > 200) {
        dt = 200;
    }
    time_ms_ += dt;
    if (provider_) {
        activity_ = provider_();
    }
    if (previewing_) {
        if (static_cast<int32_t>(time_ms_ - preview_until_ms_) >= 0) {
            previewing_ = false;
            shown_index_ = emotion_index_;
            LoadShape(shown_index_, target_);
        } else {
            activity_ = preview_activity_;
        }
    }
    idle_ms_ = (activity_ == Activity::kIdle) ? idle_ms_ + dt : 0;
    const bool engaged = activity_ == Activity::kListening || activity_ == Activity::kSpeaking;
    const bool sleepy = idle_ms_ > kSleepyAfterMs;

    // Gaze: wander when idle, mostly look at the user when talking.
    if (!style_.wander) {
        look_tx_ = 0;
        look_ty_ = 0;
    } else if (time_ms_ >= next_look_ms_) {
        if (engaged) {
            look_tx_ = RandF(-9, 9);
            look_ty_ = RandF(-5, 5);
            next_look_ms_ = time_ms_ + static_cast<uint32_t>(RandF(1500, 3500));
        } else if (sleepy) {
            look_tx_ = RandF(-6, 6);
            look_ty_ = RandF(4, 10);
            next_look_ms_ = time_ms_ + static_cast<uint32_t>(RandF(4000, 8000));
        } else {
            look_tx_ = (Rand() % 4 == 0) ? 0 : RandF(-30, 30);
            look_ty_ = RandF(-16, 14);
            next_look_ms_ = time_ms_ + static_cast<uint32_t>(RandF(1200, 4200));
        }
    }
    float kl = Clamp(dt / 55.0f, 0, 1);  // saccades are quick
    look_x_ = Lerp(look_x_, look_tx_ + cur_.look_x, kl);
    look_y_ = Lerp(look_y_, look_ty_ + cur_.look_y, kl);

    // Blinking.
    if (style_.blink && blink_t_ < 0 && time_ms_ >= next_blink_ms_) {
        blink_t_ = 0;
        double_blink_ = (Rand() % 6) == 0;
        next_blink_ms_ = time_ms_ + static_cast<uint32_t>(sleepy ? RandF(3000, 7000)
                                                                  : RandF(2200, 6000));
    }
    if (blink_t_ >= 0) {
        blink_t_ += static_cast<int32_t>(dt);
        int32_t blink_len = sleepy ? 420 : 180;
        if (blink_t_ > blink_len) {
            if (double_blink_) {
                double_blink_ = false;
                blink_t_ = 0;
            } else {
                blink_t_ = -1;
            }
        }
    }

    // Mouth while speaking: random "syllables".
    if (activity_ == Activity::kSpeaking) {
        if (time_ms_ >= next_syllable_ms_) {
            talk_target_ = (Rand() % 7 == 0) ? 0.05f : RandF(0.3f, 1.0f);
            next_syllable_ms_ = time_ms_ + static_cast<uint32_t>(RandF(70, 170));
        }
    } else {
        talk_target_ = 0;
    }
    talk_ = Lerp(talk_, talk_target_, Clamp(dt / 45.0f, 0, 1));

    breathe_ = style_.breathe ? sinf(static_cast<float>(time_ms_ % 4000) / 4000.0f * 2 * kPi)
                              : 0.0f;

    // Ease the expression towards the target.
    float k = Clamp(dt / 110.0f, 0, 1);
    float kc = Clamp(dt / 250.0f, 0, 1);
    Params& c = cur_;
    const Params& t = target_;
    c.eye_w = Lerp(c.eye_w, t.eye_w, k);
    c.eye_h = Lerp(c.eye_h, t.eye_h, k);
    c.radius = Lerp(c.radius, t.radius, k);
    c.lid_top_l = Lerp(c.lid_top_l, t.lid_top_l, k);
    c.lid_top_r = Lerp(c.lid_top_r, t.lid_top_r, k);
    c.lid_tilt = Lerp(c.lid_tilt, t.lid_tilt, k);
    c.lid_bot = Lerp(c.lid_bot, t.lid_bot, k);
    c.scale_l = Lerp(c.scale_l, t.scale_l, k);
    c.scale_r = Lerp(c.scale_r, t.scale_r, k);
    c.wink_l = Lerp(c.wink_l, t.wink_l, k);
    c.wink_r = Lerp(c.wink_r, t.wink_r, k);
    c.mouth_w = Lerp(c.mouth_w, t.mouth_w, k);
    c.mouth_smile = Lerp(c.mouth_smile, t.mouth_smile, k);
    c.mouth_open = Lerp(c.mouth_open, t.mouth_open, k);
    c.blush = Lerp(c.blush, t.blush, kc);
    c.look_x = Lerp(c.look_x, t.look_x, k);
    c.look_y = Lerp(c.look_y, t.look_y, k);
    c.r = Lerp(c.r, t.r, kc);
    c.g = Lerp(c.g, t.g, kc);
    c.b = Lerp(c.b, t.b, kc);
    c.tear = t.tear;

    // Redraw only when something visible changed (saves CPU for audio).
    const float vals[] = {look_x_, look_y_, breathe_ * 3, talk_ * 40, c.eye_w, c.eye_h,
                          c.radius, c.lid_top_l * 100, c.lid_top_r * 100, c.lid_tilt * 100,
                          c.lid_bot * 100, c.scale_l * 100, c.scale_r * 100, c.wink_l * 10,
                          c.wink_r * 10, c.mouth_w, c.mouth_smile * 50, c.mouth_open * 40,
                          c.blush * 20, c.r, c.g, c.b, c.tear,
                          static_cast<float>(blink_t_ >= 0 ? blink_t_ / 15 : -1),
                          static_cast<float>(activity_), static_cast<float>(sleepy),
                          static_cast<float>(c.tear > 0.5f ? (time_ms_ / 40) : 0)};
    uint32_t sig = 2166136261u;
    for (float v : vals) {
        sig = (sig ^ static_cast<uint32_t>(static_cast<int32_t>(lroundf(v)))) * 16777619u;
    }
    if (sig != last_sig_) {
        last_sig_ = sig;
        lv_obj_invalidate(obj_);
    }
}

void FaceWidget::DrawEventCb(lv_event_t* e) {
    auto* self = static_cast<FaceWidget*>(lv_event_get_user_data(e));
    lv_layer_t* layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(self->obj_, &a);
    self->Draw(layer, a);
}

static void FillRect(lv_layer_t* layer, int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                     int32_t radius, lv_color_t color, lv_opa_t opa) {
    if (x1 < x0 || y1 < y0 || opa <= LV_OPA_MIN) {
        return;
    }
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = color;
    d.bg_opa = opa;
    d.radius = radius;
    d.border_width = 0;
    lv_area_t area = {x0, y0, x1, y1};
    lv_draw_rect(layer, &d, &area);
}

static void FillTriangle(lv_layer_t* layer, int32_t ax, int32_t ay, int32_t bx, int32_t by,
                         int32_t cx, int32_t cy, lv_color_t color) {
    lv_draw_triangle_dsc_t d;
    lv_draw_triangle_dsc_init(&d);
    d.p[0].x = ax;
    d.p[0].y = ay;
    d.p[1].x = bx;
    d.p[1].y = by;
    d.p[2].x = cx;
    d.p[2].y = cy;
    d.color = color;
    d.opa = LV_OPA_COVER;
    lv_draw_triangle(layer, &d);
}

static void StrokeArc(lv_layer_t* layer, int32_t cx, int32_t cy, int32_t radius, int32_t start,
                      int32_t end, int32_t width, lv_color_t color, lv_opa_t opa) {
    if (radius <= 0) {
        return;
    }
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.center.x = cx;
    d.center.y = cy;
    d.radius = static_cast<uint16_t>(radius);
    d.start_angle = start;
    d.end_angle = end;
    d.width = width;
    d.color = color;
    d.opa = opa;
    d.rounded = 1;
    lv_draw_arc(layer, &d);
}

void FaceWidget::DrawEye(lv_layer_t* layer, int32_t cx, int32_t cy, float scale, float lid_top,
                         bool inner_is_right, float wink, lv_color_t color) {
    const lv_color_t black = bg_color_;  // lids are cut out with the background colour
    float blink = 1.0f;
    if (blink_t_ >= 0) {
        bool sleepy = idle_ms_ > kSleepyAfterMs;
        float close_ms = sleepy ? 160.0f : 70.0f;
        float open_ms = sleepy ? 260.0f : 110.0f;
        float b = blink_t_ < close_ms ? blink_t_ / close_ms
                                      : 1.0f - (blink_t_ - close_ms) / open_ms;
        blink = 1.0f - 0.95f * Clamp(b, 0, 1);
    }
    scale *= style_.size;
    const float ew = cur_.eye_w * scale;
    const float eh0 = cur_.eye_h * scale;

    if (wink > 0.5f) {  // closed happy eye: "^"
        StrokeArc(layer, cx, static_cast<int32_t>(cy + eh0 * 0.2f),
                  static_cast<int32_t>(ew * 0.42f), 205, 335,
                  static_cast<int32_t>(style_.line * 1.3f), color, LV_OPA_COVER);
        return;
    }

    const float eh = eh0 * blink < 7 ? 7 : eh0 * blink;
    const int32_t x0 = static_cast<int32_t>(cx - ew / 2);
    const int32_t x1 = static_cast<int32_t>(cx + ew / 2);
    const int32_t y0 = static_cast<int32_t>(cy - eh / 2);
    const int32_t y1 = static_cast<int32_t>(cy + eh / 2);
    float rmax = (eh < ew ? eh : ew) / 2;
    const int32_t radius = static_cast<int32_t>(cur_.radius * scale < rmax ? cur_.radius * scale : rmax);

    // soft glow (only on the dark, coloured look) + eye
    if (!mono_) {
        FillRect(layer, x0 - 7, y0 - 7, x1 + 7, y1 + 7, radius + 7, color, 40);
    }
    FillRect(layer, x0, y0, x1, y1, radius, color, LV_OPA_COVER);

    // upper lid (slanted for angry / sad)
    float cover_in = Clamp(lid_top + cur_.lid_tilt * 0.3f, 0, 1) * eh;
    float cover_out = Clamp(lid_top - cur_.lid_tilt * 0.3f, 0, 1) * eh;
    if (cover_in > 0.5f || cover_out > 0.5f) {
        float cl = inner_is_right ? cover_out : cover_in;
        float cr = inner_is_right ? cover_in : cover_out;
        int32_t ax = x0 - 12, bx = x1 + 12, top = y0 - 12;
        int32_t ly = static_cast<int32_t>(y0 + cl);
        int32_t ry = static_cast<int32_t>(y0 + cr);
        int32_t ymin = ly < ry ? ly : ry;
        // Flat part as a rectangle, slanted part as one triangle that overlaps the
        // rectangle by a few pixels so no anti-aliased seam shows through.
        FillRect(layer, ax, top, bx, ymin + 2, 0, black, LV_OPA_COVER);
        if (ly > ry + 1) {
            FillTriangle(layer, ax, ymin - 3, bx + 4, ymin - 3, ax, ly, black);
        } else if (ry > ly + 1) {
            FillTriangle(layer, ax - 4, ymin - 3, bx, ymin - 3, bx, ry, black);
        }
    }

    // cheeks pushing up from below (smiling eyes)
    if (cur_.lid_bot > 0.01f) {
        float cut = cur_.lid_bot * eh;
        int32_t top = static_cast<int32_t>(y1 - cut);
        int32_t half_w = static_cast<int32_t>(ew * 0.85f);
        FillRect(layer, cx - half_w, top, cx + half_w, top + static_cast<int32_t>(eh0 * 1.4f),
                 LV_RADIUS_CIRCLE, black, LV_OPA_COVER);
    }
}

void FaceWidget::DrawMouth(lv_layer_t* layer, int32_t mx, int32_t my, lv_color_t color) {
    const bool speaking = activity_ == Activity::kSpeaking;
    float open = Clamp(cur_.mouth_open + (speaking ? talk_ * 0.8f : 0), 0, 1);
    const float mw = cur_.mouth_w * style_.size;
    const float open_px = open * 42 * style_.size;
    const int32_t line = static_cast<int32_t>(style_.line < 2 ? 2 : style_.line);

    if (open_px > 5) {
        if (cur_.mouth_smile > 0.45f) {
            // Smiling open mouth: "D" shape = filled lower half circle.
            float r = Clamp(open_px * 1.1f + 8, 10, mw / 2 + 4);
            int32_t ytop = static_cast<int32_t>(my - r / 2);
            lv_draw_arc_dsc_t d;
            lv_draw_arc_dsc_init(&d);
            d.center.x = mx;
            d.center.y = ytop;
            d.radius = static_cast<uint16_t>(r);
            d.width = static_cast<int32_t>(r);
            d.start_angle = 0;
            d.end_angle = 180;
            d.color = color;
            d.opa = LV_OPA_COVER;
            lv_draw_arc(layer, &d);
            return;
        }
        float w = mw * (0.9f - open * 0.25f) + 12;
        float h = open_px;
        int32_t x0 = static_cast<int32_t>(mx - w / 2);
        int32_t y0 = static_cast<int32_t>(my - h / 2);
        FillRect(layer, x0, y0, static_cast<int32_t>(x0 + w), static_cast<int32_t>(y0 + h),
                 LV_RADIUS_CIRCLE, color, LV_OPA_COVER);
        return;
    }
    if (cur_.mouth_w < 24) {  // kissy "o"
        StrokeArc(layer, mx, my, static_cast<int32_t>(10 * style_.size), 0, 360,
                  static_cast<int32_t>(line * 0.6f), color, LV_OPA_COVER);
        return;
    }
    const float s = cur_.mouth_smile;
    if (fabsf(s) < 0.08f) {
        FillRect(layer, static_cast<int32_t>(mx - mw / 2), my - line / 2,
                 static_cast<int32_t>(mx + mw / 2), my + line / 2, line / 2, color, LV_OPA_COVER);
        return;
    }
    // Curved mouth: an arc whose chord is the mouth width.
    float span_deg = 40 + 100 * Clamp(fabsf(s), 0, 1);
    float half = span_deg / 2 * kPi / 180;
    float radius = (mw / 2) / sinf(half);
    float sag = radius * (1 - cosf(half));
    int32_t cx = mx;
    int32_t cy;
    int32_t start, end;
    if (s > 0) {  // smile: arc around 90 deg (bottom)
        cy = static_cast<int32_t>((my - sag / 2) - radius * cosf(half));
        start = static_cast<int32_t>(90 - span_deg / 2);
        end = static_cast<int32_t>(90 + span_deg / 2);
    } else {  // frown: arc around 270 deg (top)
        cy = static_cast<int32_t>((my + sag / 2) + radius * cosf(half));
        start = static_cast<int32_t>(270 - span_deg / 2);
        end = static_cast<int32_t>(270 + span_deg / 2);
    }
    StrokeArc(layer, cx, cy, static_cast<int32_t>(radius + line / 2), start, end, line, color,
              LV_OPA_COVER);
}

void FaceWidget::Draw(lv_layer_t* layer, const lv_area_t& a) {
    const bool listening = activity_ == Activity::kListening;
    const bool sleepy = idle_ms_ > kSleepyAfterMs;
    lv_color_t color = mono_ ? ink_color_
                             : lv_color_make(static_cast<uint8_t>(cur_.r),
                                             static_cast<uint8_t>(cur_.g),
                                             static_cast<uint8_t>(cur_.b));

    float bob = breathe_ * 3.0f;
    int32_t cx = a.x1 + w_ / 2;
    int32_t eye_cy = static_cast<int32_t>(a.y1 + h_ * style_.eye_y + bob + look_y_);
    int32_t eye_dx = static_cast<int32_t>(w_ * style_.eye_gap);  // 78 px on a 400 px face
    int32_t look = static_cast<int32_t>(look_x_);

    float lid_l = cur_.lid_top_l, lid_r = cur_.lid_top_r;
    float scale_boost = 1.0f;
    if (listening) {  // attentive: a little bigger and more open
        lid_l *= 0.5f;
        lid_r *= 0.5f;
        scale_boost = 1.05f + 0.015f * breathe_;
    }
    if (sleepy) {
        lid_l = lid_l > 0.5f ? lid_l : 0.5f;
        lid_r = lid_r > 0.5f ? lid_r : 0.5f;
    }

    DrawEye(layer, cx - eye_dx + look, eye_cy, cur_.scale_l * scale_boost, lid_l, true,
            cur_.wink_l, color);
    DrawEye(layer, cx + eye_dx + look, eye_cy, cur_.scale_r * scale_boost, lid_r, false,
            cur_.wink_r, color);

    if (cur_.blush > 0.02f) {
        lv_color_t pink = mono_ ? lv_color_make(170, 50, 40) : lv_color_make(255, 80, 140);
        auto opa = static_cast<lv_opa_t>(Clamp(cur_.blush, 0, 1) * (mono_ ? 120 : 170));
        int32_t by = static_cast<int32_t>(eye_cy + cur_.eye_h * style_.size * 0.5f + 20);
        for (int side = -1; side <= 1; side += 2) {
            int32_t bx = cx + side * (eye_dx + 14) + look;
            FillRect(layer, bx - 30, by - 12, bx + 30, by + 12, LV_RADIUS_CIRCLE, pink, opa);
        }
    }

    if (cur_.tear > 0.5f) {
        float phase = static_cast<float>(time_ms_ % 1400) / 1400.0f;
        int32_t tx = cx - eye_dx + look - 26;
        int32_t ty = static_cast<int32_t>(eye_cy + cur_.eye_h * style_.size * 0.45f + phase * 70);
        auto opa = static_cast<lv_opa_t>((1 - phase) * 255);
        FillRect(layer, tx - 7, ty - 9, tx + 7, ty + 9, LV_RADIUS_CIRCLE,
                 mono_ ? ink_color_ : lv_color_make(120, 190, 255), opa);
    }

    int32_t mouth_y =
        static_cast<int32_t>(a.y1 + h_ * style_.mouth_y + bob * 0.6f + look_y_ * 0.3f);
    DrawMouth(layer, cx + look / 2, mouth_y, color);
}

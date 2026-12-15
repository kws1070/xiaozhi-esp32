#include "buddy_config.h"

#include <cJSON.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

constexpr const char* kActionNames[] = {
    "none",     "chat",        "stop",       "hold_to_talk", "volume_up", "volume_down",
    "brightness", "screen_toggle", "echo_toggle", "wifi_setup",   "restart",
};
static_assert(sizeof(kActionNames) / sizeof(kActionNames[0]) ==
                  static_cast<size_t>(ButtonAction::kCount),
              "action names must match ButtonAction");

float ClampF(double v, float lo, float hi) {
    if (!std::isfinite(v)) {
        return lo;
    }
    return v < lo ? lo : (v > hi ? hi : static_cast<float>(v));
}

int ClampI(double v, int lo, int hi) {
    if (!std::isfinite(v)) {
        return lo;
    }
    long r = std::lround(v);
    return r < lo ? lo : (r > hi ? hi : static_cast<int>(r));
}

// Reads a number field into |dst| if present.
void ReadF(const cJSON* obj, const char* key, float& dst, float lo, float hi) {
    const cJSON* it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsNumber(it)) {
        dst = ClampF(it->valuedouble, lo, hi);
    }
}

void ReadI(const cJSON* obj, const char* key, int& dst, int lo, int hi) {
    const cJSON* it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsNumber(it)) {
        dst = ClampI(it->valuedouble, lo, hi);
    }
}

void ReadB(const cJSON* obj, const char* key, bool& dst) {
    const cJSON* it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsBool(it)) {
        dst = cJSON_IsTrue(it);
    }
}

// Colour as "#RRGGBB", "RRGGBB" or a number.
void ReadColor(const cJSON* obj, const char* key, uint32_t& dst) {
    const cJSON* it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsNumber(it)) {
        dst = static_cast<uint32_t>(ClampI(it->valuedouble, 0, 0xFFFFFF));
    } else if (cJSON_IsString(it) && it->valuestring != nullptr) {
        const char* s = it->valuestring;
        if (*s == '#') {
            s++;
        }
        if (std::strlen(s) != 6) {
            return;
        }
        char* end = nullptr;
        unsigned long v = std::strtoul(s, &end, 16);
        if (end != nullptr && *end == '\0') {
            dst = static_cast<uint32_t>(v & 0xFFFFFF);
        }
    }
}

void ReadAction(const cJSON* obj, const char* key, ButtonAction& dst) {
    const cJSON* it = cJSON_GetObjectItemCaseSensitive(obj, key);
    ButtonAction a;
    if (cJSON_IsString(it) && ButtonActionFromName(it->valuestring, a)) {
        dst = a;
    }
}

std::string Print(cJSON* root) {
    std::string out;
    char* s = cJSON_PrintUnformatted(root);
    if (s != nullptr) {
        out = s;
        cJSON_free(s);
    }
    cJSON_Delete(root);
    return out;
}

// Rounded to 3 decimals so the JSON stays short and stable.
void AddF(cJSON* obj, const char* key, float v) {
    cJSON_AddNumberToObject(obj, key, std::round(static_cast<double>(v) * 1000.0) / 1000.0);
}

void ColorString(uint32_t c, char (&buf)[8]) {
    std::snprintf(buf, sizeof(buf), "#%06X", static_cast<unsigned>(c & 0xFFFFFF));
}

cJSON* ParseObject(const char* json) {
    if (json == nullptr) {
        return nullptr;
    }
    cJSON* root = cJSON_Parse(json);
    if (root != nullptr && !cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return nullptr;
    }
    return root;
}

}  // namespace

const char* ButtonActionName(ButtonAction a) {
    auto i = static_cast<size_t>(a);
    return i < static_cast<size_t>(ButtonAction::kCount) ? kActionNames[i] : "none";
}

bool ButtonActionFromName(const char* name, ButtonAction& out) {
    if (name == nullptr) {
        return false;
    }
    for (size_t i = 0; i < static_cast<size_t>(ButtonAction::kCount); i++) {
        if (std::strcmp(name, kActionNames[i]) == 0) {
            out = static_cast<ButtonAction>(i);
            return true;
        }
    }
    return false;
}

bool LookFromJson(const char* json, BuddyLook& look) {
    cJSON* root = ParseObject(json);
    if (root == nullptr) {
        return false;
    }
    int rot = look.rotation;
    ReadI(root, "rot", rot, 0, 270);
    if (rot == 0 || rot == 90 || rot == 180 || rot == 270) {
        look.rotation = rot;
    }
    ReadColor(root, "bg", look.bg);
    ReadColor(root, "ink", look.ink);
    ReadB(root, "text", look.show_text);
    ReadI(root, "fw", look.face_w, 100, 502);
    ReadI(root, "fh", look.face_h, 100, 502);
    ReadI(root, "fx", look.face_x, -250, 250);
    ReadI(root, "fy", look.face_y, -250, 250);
    ReadI(root, "bright", look.brightness, 5, 100);
    FaceWidget::Style& s = look.style;
    ReadF(root, "gap", s.eye_gap, 0.05f, 0.45f);
    ReadF(root, "eye_y", s.eye_y, 0.1f, 0.9f);
    ReadF(root, "mouth_y", s.mouth_y, 0.1f, 0.98f);
    ReadF(root, "size", s.size, 0.4f, 2.0f);
    ReadF(root, "line", s.line, 2.0f, 30.0f);
    ReadB(root, "blink", s.blink);
    ReadB(root, "wander", s.wander);
    ReadB(root, "breathe", s.breathe);
    cJSON_Delete(root);
    return true;
}

std::string LookToJson(const BuddyLook& look) {
    cJSON* root = cJSON_CreateObject();
    char bg[8], ink[8];
    ColorString(look.bg, bg);
    ColorString(look.ink, ink);
    cJSON_AddNumberToObject(root, "rot", look.rotation);
    cJSON_AddStringToObject(root, "bg", bg);
    cJSON_AddStringToObject(root, "ink", ink);
    cJSON_AddBoolToObject(root, "text", look.show_text);
    cJSON_AddNumberToObject(root, "fw", look.face_w);
    cJSON_AddNumberToObject(root, "fh", look.face_h);
    cJSON_AddNumberToObject(root, "fx", look.face_x);
    cJSON_AddNumberToObject(root, "fy", look.face_y);
    cJSON_AddNumberToObject(root, "bright", look.brightness);
    const FaceWidget::Style& s = look.style;
    AddF(root, "gap", s.eye_gap);
    AddF(root, "eye_y", s.eye_y);
    AddF(root, "mouth_y", s.mouth_y);
    AddF(root, "size", s.size);
    AddF(root, "line", s.line);
    cJSON_AddBoolToObject(root, "blink", s.blink);
    cJSON_AddBoolToObject(root, "wander", s.wander);
    cJSON_AddBoolToObject(root, "breathe", s.breathe);
    return Print(root);
}

bool ButtonsFromJson(const char* json, BuddyButtons& b) {
    cJSON* root = ParseObject(json);
    if (root == nullptr) {
        return false;
    }
    ReadAction(root, "click", b.click);
    ReadAction(root, "double", b.double_click);
    ReadAction(root, "triple", b.triple_click);
    ReadAction(root, "long", b.long_press);
    ReadI(root, "long_ms", b.long_press_ms, 500, 5000);
    ReadI(root, "gap_ms", b.gap_ms, 120, 800);
    // "Hold to talk" only makes sense for the long press.
    for (ButtonAction* a : {&b.click, &b.double_click, &b.triple_click}) {
        if (*a == ButtonAction::kHoldToTalk) {
            *a = ButtonAction::kChat;
        }
    }
    cJSON_Delete(root);
    return true;
}

std::string ButtonsToJson(const BuddyButtons& b) {
    cJSON* root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "click", ButtonActionName(b.click));
    cJSON_AddStringToObject(root, "double", ButtonActionName(b.double_click));
    cJSON_AddStringToObject(root, "triple", ButtonActionName(b.triple_click));
    cJSON_AddStringToObject(root, "long", ButtonActionName(b.long_press));
    cJSON_AddNumberToObject(root, "long_ms", b.long_press_ms);
    cJSON_AddNumberToObject(root, "gap_ms", b.gap_ms);
    return Print(root);
}

bool ShapeFromJson(const char* json, FaceWidget::Params& p) {
    cJSON* root = ParseObject(json);
    if (root == nullptr) {
        return false;
    }
    ReadF(root, "eye_w", p.eye_w, 10, 220);
    ReadF(root, "eye_h", p.eye_h, 10, 240);
    ReadF(root, "radius", p.radius, 0, 120);
    ReadF(root, "lid_top_l", p.lid_top_l, 0, 1);
    ReadF(root, "lid_top_r", p.lid_top_r, 0, 1);
    ReadF(root, "lid_tilt", p.lid_tilt, -1.5f, 1.5f);
    ReadF(root, "lid_bot", p.lid_bot, 0, 1);
    ReadF(root, "scale_l", p.scale_l, 0.3f, 2.0f);
    ReadF(root, "scale_r", p.scale_r, 0.3f, 2.0f);
    ReadF(root, "wink_l", p.wink_l, 0, 1);
    ReadF(root, "wink_r", p.wink_r, 0, 1);
    ReadF(root, "mouth_w", p.mouth_w, 4, 200);
    ReadF(root, "mouth_smile", p.mouth_smile, -1, 1);
    ReadF(root, "mouth_open", p.mouth_open, 0, 1);
    ReadF(root, "blush", p.blush, 0, 1);
    ReadF(root, "look_x", p.look_x, -80, 80);
    ReadF(root, "look_y", p.look_y, -80, 80);
    ReadF(root, "tear", p.tear, 0, 1);
    cJSON_Delete(root);
    return true;
}

std::string ShapeToJson(const FaceWidget::Params& p) {
    cJSON* root = cJSON_CreateObject();
    AddF(root, "eye_w", p.eye_w);
    AddF(root, "eye_h", p.eye_h);
    AddF(root, "radius", p.radius);
    AddF(root, "lid_top_l", p.lid_top_l);
    AddF(root, "lid_top_r", p.lid_top_r);
    AddF(root, "lid_tilt", p.lid_tilt);
    AddF(root, "lid_bot", p.lid_bot);
    AddF(root, "scale_l", p.scale_l);
    AddF(root, "scale_r", p.scale_r);
    AddF(root, "wink_l", p.wink_l);
    AddF(root, "wink_r", p.wink_r);
    AddF(root, "mouth_w", p.mouth_w);
    AddF(root, "mouth_smile", p.mouth_smile);
    AddF(root, "mouth_open", p.mouth_open);
    AddF(root, "blush", p.blush);
    AddF(root, "look_x", p.look_x);
    AddF(root, "look_y", p.look_y);
    AddF(root, "tear", p.tear);
    return Print(root);
}

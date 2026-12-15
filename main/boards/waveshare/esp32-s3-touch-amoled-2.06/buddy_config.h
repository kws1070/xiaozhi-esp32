// Claude Buddy - settings that the PC face editor can change without a rebuild.
// Plain data + JSON conversion only (no LVGL objects, no NVS), so it can be
// tested on a PC. The board file stores the JSON in NVS and applies it.
#pragma once

#include <cstdint>
#include <string>

#include "face_widget.h"

// What the screen looks like.
struct BuddyLook {
    int rotation = 0;               // 0 / 90 / 180 / 270 (picture turned clockwise)
    uint32_t bg = 0xD97757;         // background colour (RGB)
    uint32_t ink = 0x000000;        // face colour (RGB)
    bool show_text = false;         // status bar, subtitles, pop-ups
    int face_w = 470, face_h = 370; // face box size in px
    int face_x = 0, face_y = 0;     // face box offset from the centre in px
    int brightness = 80;            // 5..100 %
    FaceWidget::Style style{};
};

// What the BOOT button does.
enum class ButtonAction : uint8_t {
    kNone,
    kChat,           // start / end a conversation
    kStopTalking,    // stop the current answer
    kHoldToTalk,     // long press only: listen while held
    kVolumeUp,
    kVolumeDown,
    kBrightness,     // cycle 100 -> 60 -> 30 %
    kScreenToggle,   // screen off / on
    kEchoToggle,     // device-side echo cancellation on / off (when built in)
    kWifiSetup,      // reboot into Wi-Fi setup
    kRestart,
    kCount
};

struct BuddyButtons {
    ButtonAction click = ButtonAction::kChat;
    ButtonAction double_click = ButtonAction::kStopTalking;
    ButtonAction triple_click = ButtonAction::kNone;
    ButtonAction long_press = ButtonAction::kNone;
    int long_press_ms = 1500;  // 500..5000
    int gap_ms = 250;          // max time between presses of a double press, 120..800
};

const char* ButtonActionName(ButtonAction a);
bool ButtonActionFromName(const char* name, ButtonAction& out);

// JSON <-> settings. *FromJson only changes the fields present in |json| and
// clamps every value to a safe range. They return false if |json| is not an
// object.
bool LookFromJson(const char* json, BuddyLook& look);
std::string LookToJson(const BuddyLook& look);
bool ButtonsFromJson(const char* json, BuddyButtons& buttons);
std::string ButtonsToJson(const BuddyButtons& buttons);
bool ShapeFromJson(const char* json, FaceWidget::Params& shape);
std::string ShapeToJson(const FaceWidget::Params& shape);

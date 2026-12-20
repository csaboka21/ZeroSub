#pragma once

#include "lvgl.h"

#include <cstddef>
#include <cstdint>

namespace platform {

constexpr size_t kNavKeyCount = 5;
constexpr uint32_t kSpecialKeyBase = 0x200000U;
constexpr uint32_t kKeyPrintScreen = kSpecialKeyBase | 18U;
constexpr uint32_t kKeyHelp = kSpecialKeyBase | 19U;

using KeyReleaseListener = void (*)(uint32_t key, const char* key_name, void* user_data);
using GlobalKeyListener = bool (*)(uint32_t key,
                                   const char* key_name,
                                   bool long_pressed,
                                   void* user_data);
/* Receives key presses the global listener declined. Returns true if it handled the key. */
using PageKeyListener = bool (*)(uint32_t key, void* user_data);
/*
 * While set, every key press goes here and nowhere else: a typed character
 * (Shift and Caps Lock applied, US layout), LV_KEY_ENTER, LV_KEY_BACKSPACE
 * or LV_KEY_ESC. For text fields such as a password.
 */
using TextInputListener = void (*)(uint32_t key, void* user_data);

void init_key_input(lv_display_t* display);
void attach_key_router(lv_indev_t* indev);
void set_nav_shortcut_mode(bool enabled);
void register_nav_button(size_t index, lv_obj_t* button);
void unregister_nav_button(size_t index, lv_obj_t* button);
void set_key_release_listener(KeyReleaseListener listener, void* user_data);
void clear_key_release_listener(KeyReleaseListener listener, void* user_data);
void set_global_key_listener(GlobalKeyListener listener, void* user_data);
void clear_global_key_listener(GlobalKeyListener listener, void* user_data);
void set_page_key_listener(PageKeyListener listener, void* user_data);
void clear_page_key_listener(PageKeyListener listener, void* user_data);
void set_text_input_listener(TextInputListener listener, void* user_data);
void clear_text_input_listener(TextInputListener listener, void* user_data);
const char* describe_key(uint32_t key);

} // namespace platform

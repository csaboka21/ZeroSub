/*
 * SPDX-License-Identifier: MIT
 */

#include "units_screen.h"

#include "asset_manager.h"
#include "page_keys.h"
#include "theme.h"
#include "units/m5_units.h"

#include <cstdio>
#include <string>

namespace screen {
namespace {

using Worker = platform::GroveWorker;

constexpr int32_t kSideMargin = 8;
constexpr int32_t kTextWidth = view::kScreenWidth - 2 * kSideMargin;
constexpr int32_t kStatusY = 76;
constexpr int32_t kMessageY = 94;

/* ENV: three rows of caption + large value. */
constexpr int32_t kEnvRowY = 2;
constexpr int32_t kEnvRowStep = 24;
constexpr int32_t kEnvValueX = 112;

/* UART: small lines from the top. */
constexpr int32_t kLineY = 2;
constexpr int32_t kLineStep = 14;

/* GPIO: two pin rows. */
constexpr int32_t kPinRowY = 6;
constexpr int32_t kPinRowStep = 32;
constexpr int32_t kPinRowHeight = 28;
constexpr int32_t kLevelWidth = 54;

constexpr const char* kEnvCaptions[3] = {"Temperature", "Humidity", "Pressure"};
constexpr const char* kPinNames[2] = {"Yellow", "White"};

std::string format(const char* pattern, double value) {
    char text[32];
    std::snprintf(text, sizeof(text), pattern, value);
    return text;
}

const char* pin_mode_text(Worker::PinMode mode) {
    switch (mode) {
        case Worker::PinMode::OutputLow:
            return "Output low";
        case Worker::PinMode::OutputHigh:
            return "Output high";
        default:
            return "Input";
    }
}

const char* bias_text(Worker::Bias bias) {
    switch (bias) {
        case Worker::Bias::PullUp:
            return "pull-up";
        case Worker::Bias::PullDown:
            return "pull-down";
        case Worker::Bias::Off:
            return "no pull";
        default:
            return "as is";
    }
}

} // namespace

UnitsScreen::UnitsScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets, model::AppPage page)
    : BaseScreen(view_model, assets), page_(page) {
    init();
}

std::vector<view::widgets::NavHint> UnitsScreen::nav_hints() const {
    switch (page_) {
        case model::AppPage::UnitScan:
            return {{"Z/ESC", "Back"}, {"F/X", "Scroll"}};
        case model::AppPage::UnitUart:
            return {{"Z/ESC", "Back"}, {"F/X", "Baud"}, {"ENTER", "Hex"}, {"0", "Clear"}};
        case model::AppPage::UnitGpio:
            return {{"Z/ESC", "Back"}, {"F/X", "Pin"}, {"ENTER", "Mode"}, {"P", "Pull"}};
        default:
            return {{"Z/ESC", "Back"}};
    }
}

bool UnitsScreen::on_key(uint32_t key) {
    if (is_up_key(key) || is_down_key(key)) {
        view_model().units_move(is_down_key(key));
        return true;
    }
    if (is_ok_key(key)) {
        view_model().units_activate();
        return true;
    }
    if (key == 'p' || key == 'P') {
        view_model().units_cycle_pull();
        return true;
    }
    if (key == '0') {
        view_model().units_clear();
        return true;
    }
    if (is_left_key(key)) {
        view_model().go_back();
        return true;
    }
    return false;
}

lv_obj_t* UnitsScreen::make_label(lv_obj_t* parent, const lv_font_t* font, int32_t x, int32_t y, int32_t width,
                                  lv_text_align_t align) {
    auto* label = lv_label_create(parent);
    lv_label_set_text(label, "");
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_width(label, width);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_align(label, align, 0);
    lv_obj_set_pos(label, x, y);
    return label;
}

void UnitsScreen::build_content(lv_obj_t* content) {
    bold_font_ = assets().load_standard_font(12);
    if (!bold_font_) {
        bold_font_ = &lv_font_montserrat_12;
    }
    small_font_ = assets().load_standard_font(11, app::StandardFontWeight::Regular);
    if (!small_font_) {
        small_font_ = &lv_font_montserrat_12;
    }
    large_font_ = assets().load_standard_font(20);
    if (!large_font_) {
        large_font_ = &lv_font_montserrat_20;
    }

    switch (page_) {
        case model::AppPage::UnitScan:
            rows_.build(content, 2, small_font_);
            empty_label_ = make_label(content, small_font_, kSideMargin, 8, kTextWidth, LV_TEXT_ALIGN_LEFT);
            break;
        case model::AppPage::UnitEnv:
            for (std::size_t row = 0; row < 3; ++row) {
                const int32_t y = kEnvRowY + static_cast<int32_t>(row) * kEnvRowStep;
                captions_[row] = make_label(content, bold_font_, kSideMargin, y + 5, kEnvValueX - kSideMargin,
                                            LV_TEXT_ALIGN_LEFT);
                lv_label_set_text(captions_[row], kEnvCaptions[row]);
                values_[row] = make_label(content, large_font_, kEnvValueX, y,
                                          view::kScreenWidth - kEnvValueX - kSideMargin, LV_TEXT_ALIGN_LEFT);
            }
            break;
        case model::AppPage::UnitUart:
            for (std::size_t line = 0; line < kUartLines; ++line) {
                lines_[line] = make_label(content, small_font_, kSideMargin,
                                          kLineY + static_cast<int32_t>(line) * kLineStep, kTextWidth,
                                          LV_TEXT_ALIGN_LEFT);
                lv_label_set_long_mode(lines_[line], LV_LABEL_LONG_CLIP);
            }
            break;
        default:
            for (std::size_t pin = 0; pin < 2; ++pin) {
                auto* row = lv_obj_create(content);
                lv_obj_remove_style_all(row);
                lv_obj_set_size(row, kTextWidth, kPinRowHeight);
                lv_obj_set_pos(row, kSideMargin, kPinRowY + static_cast<int32_t>(pin) * kPinRowStep);
                lv_obj_set_style_radius(row, 3, 0);
                lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
                pin_rows_[pin] = row;
                pin_labels_[pin] = make_label(row, small_font_, 6, 0, kTextWidth - kLevelWidth - 12,
                                              LV_TEXT_ALIGN_LEFT);
                lv_obj_set_height(pin_labels_[pin], kPinRowHeight);
                lv_label_set_long_mode(pin_labels_[pin], LV_LABEL_LONG_WRAP);
                pin_levels_[pin] = make_label(row, large_font_, kTextWidth - kLevelWidth - 6, 2, kLevelWidth,
                                              LV_TEXT_ALIGN_RIGHT);
            }
            break;
    }

    status_label_ = make_label(content, bold_font_, kSideMargin, kStatusY, kTextWidth, LV_TEXT_ALIGN_LEFT);
    message_label_ = make_label(content, small_font_, kSideMargin, kMessageY, kTextWidth, LV_TEXT_ALIGN_LEFT);

    /* All observers are bound to the message label and fire once on registration. */
    for (auto* subject : {view_model().units_revision_subject(),
                          view_model().units_message_subject(),
                          view_model().dark_mode_subject()}) {
        lv_subject_add_observer_obj(subject, refresh_observer_cb, message_label_, this);
    }
}

void UnitsScreen::refresh() {
    if (!message_label_) {
        return;
    }
    const auto colors = view::palette(view_model().is_dark_mode());
    const auto& status = view_model().units_status();

    switch (page_) {
        case model::AppPage::UnitScan:
            refresh_scan();
            break;
        case model::AppPage::UnitEnv:
            refresh_env();
            break;
        case model::AppPage::UnitUart:
            refresh_uart();
            break;
        default:
            refresh_gpio();
            break;
    }

    lv_label_set_text(status_label_, status.text.c_str());
    lv_obj_set_style_text_color(status_label_, status.failed ? colors.warning : colors.primary, 0);

    /* The power hint matters most while nothing answers. */
    std::string message = lv_subject_get_string(view_model().units_message_subject());
    if (page_ == model::AppPage::UnitUart && status.gps.seen) {
        const auto& gps = status.gps;
        message = "GPS " + std::to_string(gps.satellites) + " sats";
        if (gps.position_valid) {
            message += format("  %.5f", gps.latitude) + format(" %.5f", gps.longitude) +
                       format("  %.0f m", static_cast<double>(gps.altitude_m));
        }
        else {
            message += "  no fix yet";
        }
        if (gps.utc.size() == 6) {
            message += "  " + gps.utc.substr(0, 2) + ":" + gps.utc.substr(2, 2) + ":" + gps.utc.substr(4, 2) + "Z";
        }
    }
    else if (!status.running && !status.power.empty()) {
        message = status.power;
    }
    lv_label_set_text(message_label_, message.c_str());
    lv_obj_set_style_text_color(message_label_, colors.text_disabled, 0);
}

void UnitsScreen::refresh_scan() {
    const auto colors = view::palette(view_model().is_dark_mode());
    const auto& found = view_model().units_status().found;
    rows_.render(
        found.size(),
        view_model().units_selection(),
        [&found](std::size_t index) {
            const auto& entry = found[index];
            char address[8];
            std::snprintf(address, sizeof(address), "0x%02X", entry.address);
            const char* name = model::units::i2c_unit_name(entry.address);
            std::string text = std::string(address) + "   " + (name ? name : "unknown device");
            if (entry.busy) {
                text += "  [driver]";
            }
            return text;
        },
        colors);
    const bool empty = found.empty();
    lv_label_set_text(empty_label_,
                      view_model().units_status().scans == 0 ? "Scanning..." : "Nothing answers on the bus");
    lv_obj_set_style_text_color(empty_label_, colors.text_disabled, 0);
    if (empty) {
        lv_obj_remove_flag(empty_label_, LV_OBJ_FLAG_HIDDEN);
    }
    else {
        lv_obj_add_flag(empty_label_, LV_OBJ_FLAG_HIDDEN);
    }
}

void UnitsScreen::refresh_env() {
    const auto colors = view::palette(view_model().is_dark_mode());
    const auto& status = view_model().units_status();

    std::array<std::string, 3> texts = {"--", "--", "--"};
    if (status.temperature_valid) {
        texts[0] = format("%.1f \xC2\xB0" "C", static_cast<double>(status.temperature_c));
    }
    else if (status.baro_temperature_valid) {
        texts[0] = format("%.1f \xC2\xB0" "C", static_cast<double>(status.baro_temperature_c));
    }
    if (status.humidity_valid) {
        texts[1] = format("%.1f %%RH", static_cast<double>(status.humidity));
    }
    if (status.pressure_valid) {
        texts[2] = format("%.1f hPa", static_cast<double>(status.pressure_hpa));
    }
    for (std::size_t row = 0; row < 3; ++row) {
        lv_obj_set_style_text_color(captions_[row], colors.text_disabled, 0);
        lv_label_set_text(values_[row], texts[row].c_str());
        lv_obj_set_style_text_color(values_[row], texts[row] == "--" ? colors.text_disabled : colors.text, 0);
    }
}

void UnitsScreen::refresh_uart() {
    const auto colors = view::palette(view_model().is_dark_mode());
    const auto& lines = view_model().units_status().lines;
    /* The newest lines at the bottom. */
    const std::size_t first = lines.size() > kUartLines ? lines.size() - kUartLines : 0;
    for (std::size_t row = 0; row < kUartLines; ++row) {
        const std::size_t index = first + row;
        lv_label_set_text(lines_[row], index < lines.size() ? lines[index].c_str() : "");
        lv_obj_set_style_text_color(lines_[row], colors.text, 0);
    }
    if (lines.empty() && view_model().units_status().running) {
        lv_label_set_text(lines_[0], "Waiting for data...");
        lv_obj_set_style_text_color(lines_[0], colors.text_disabled, 0);
    }
}

void UnitsScreen::refresh_gpio() {
    const auto colors = view::palette(view_model().is_dark_mode());
    const auto& pins = view_model().units_status().pins;
    const std::size_t selected = view_model().units_selection();
    for (std::size_t index = 0; index < 2; ++index) {
        const auto& pin = pins[index];
        lv_obj_set_style_bg_color(pin_rows_[index], colors.primary, 0);
        lv_obj_set_style_bg_opa(pin_rows_[index], index == selected ? LV_OPA_30 : LV_OPA_TRANSP, 0);

        std::string text = std::string(kPinNames[index]) + "  G" + std::to_string(pin.gpio) + "\n";
        if (!pin.ok) {
            text += pin.error.empty() ? "Not set up" : pin.error;
        }
        else if (pin.mode == Worker::PinMode::Input) {
            text += std::string("Input, ") + bias_text(pin.bias) + ", " + std::to_string(pin.edges) + " edges";
        }
        else {
            text += pin_mode_text(pin.mode);
        }
        lv_label_set_text(pin_labels_[index], text.c_str());
        lv_obj_set_style_text_color(pin_labels_[index], pin.ok ? colors.text : colors.warning, 0);

        lv_label_set_text(pin_levels_[index], pin.ok ? (pin.level ? "HIGH" : "LOW") : "--");
        lv_obj_set_style_text_color(pin_levels_[index],
                                    !pin.ok ? colors.text_disabled : (pin.level ? colors.success : colors.text),
                                    0);
    }
}

void UnitsScreen::refresh_observer_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* screen = static_cast<UnitsScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->refresh();
    }
}

} // namespace screen

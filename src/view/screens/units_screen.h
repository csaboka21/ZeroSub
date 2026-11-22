/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_screen.h"
#include "list_rows.h"

#include <array>

namespace screen {

/*
 * The four pages of the Units tool, for M5Stack units on the Grove port.
 * `page` says which: I2C Scan (addresses that answer, with the unit usually
 * found there), ENV (temperature, humidity, pressure), UART (what a unit
 * sends, with a GPS summary) or GPIO (the two signal pins). Each ends with a
 * status line and a message line.
 */
class UnitsScreen : public BaseScreen {
public:
    UnitsScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets, model::AppPage page);

private:
    void build_content(lv_obj_t* content) override;
    std::vector<view::widgets::NavHint> nav_hints() const override;
    bool on_key(uint32_t key) override;

    void refresh();
    void refresh_scan();
    void refresh_env();
    void refresh_uart();
    void refresh_gpio();
    static void refresh_observer_cb(lv_observer_t* observer, lv_subject_t* subject);

    lv_obj_t* make_label(lv_obj_t* parent, const lv_font_t* font, int32_t x, int32_t y, int32_t width,
                         lv_text_align_t align);

    const model::AppPage page_;
    const lv_font_t* small_font_{nullptr};
    const lv_font_t* bold_font_{nullptr};
    const lv_font_t* large_font_{nullptr};

    /* I2C Scan */
    ListRows rows_;
    lv_obj_t* empty_label_{nullptr};

    /* ENV: caption and value per reading. */
    std::array<lv_obj_t*, 3> captions_{};
    std::array<lv_obj_t*, 3> values_{};

    /* UART: the latest lines. */
    static constexpr std::size_t kUartLines = 5;
    std::array<lv_obj_t*, kUartLines> lines_{};

    /* GPIO: one highlighted row per pin. */
    std::array<lv_obj_t*, 2> pin_rows_{};
    std::array<lv_obj_t*, 2> pin_labels_{};
    std::array<lv_obj_t*, 2> pin_levels_{};

    lv_obj_t* status_label_{nullptr};
    lv_obj_t* message_label_{nullptr};
};

} // namespace screen

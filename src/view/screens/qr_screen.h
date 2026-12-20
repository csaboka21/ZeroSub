/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_screen.h"

#include <array>

namespace screen {

/*
 * QR Scanner: the camera preview on the left, with a box around a code in
 * view, and the scan shown on the right: its format and kind, its fields or
 * text, the camera status and a message line.
 */
class QrScreen : public BaseScreen {
public:
    QrScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);

private:
    void build_content(lv_obj_t* content) override;
    std::vector<view::widgets::NavHint> nav_hints() const override;
    bool on_key(uint32_t key) override;

    void refresh();
    static void refresh_observer_cb(lv_observer_t* observer, lv_subject_t* subject);

    lv_obj_t* frame_{nullptr};
    lv_obj_t* preview_{nullptr};
    lv_obj_t* placeholder_{nullptr};
    lv_obj_t* box_{nullptr};
    std::array<lv_point_precise_t, 5> box_points_{};
    lv_obj_t* title_label_{nullptr};
    lv_obj_t* body_label_{nullptr};
    lv_obj_t* status_label_{nullptr};
    lv_obj_t* message_label_{nullptr};
    /* Shown in the nav bar: ENTER freezes or scans again. */
    bool hints_paused_{false};
};

} // namespace screen

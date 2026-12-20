/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_screen.h"
#include "list_rows.h"

namespace screen {

/*
 * The three pages of the NFC tool, which share one layout: a few rows, a
 * status line, and a message line. `page` says which: Read (the tag just
 * read), Saved Tags (folders and .nfc files, with a selected row) or Tag
 * (one saved tag, to emulate or to write to another tag).
 */
class NfcScreen : public BaseScreen {
public:
    NfcScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets, model::AppPage page);
    ~NfcScreen() override;

private:
    void build_content(lv_obj_t* content) override;
    std::vector<view::widgets::NavHint> nav_hints() const override;
    bool on_key(uint32_t key) override;

    void refresh();
    static void refresh_observer_cb(lv_observer_t* observer, lv_subject_t* subject);

    /* The sudo password dialog, shown while the view model wants a password. */
    void build_password_dialog(lv_obj_t* content, const lv_font_t* bold_font, const lv_font_t* small_font);
    void show_password_dialog(bool show);
    void render_password();
    void wipe_password();
    void on_text_key(uint32_t key);
    static void text_input_cb(uint32_t key, void* user_data);

    const model::AppPage page_;
    /* Tag page: the open file is an amiibo, so R / O (new / original UID) apply. */
    const bool amiibo_;
    ListRows rows_;
    lv_obj_t* empty_label_{nullptr};
    lv_obj_t* summary_label_{nullptr};
    lv_obj_t* info_label_{nullptr};

    lv_obj_t* password_panel_{nullptr};
    lv_obj_t* password_status_{nullptr};
    lv_obj_t* password_field_{nullptr};
    lv_obj_t* password_text_{nullptr};
    bool password_shown_{false};
    std::string password_;
};

} // namespace screen

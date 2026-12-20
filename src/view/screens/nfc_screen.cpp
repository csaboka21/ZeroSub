/*
 * SPDX-License-Identifier: MIT
 */

#include "nfc_screen.h"

#include "asset_manager.h"
#include "linux_input.h"
#include "page_keys.h"

#include <algorithm>

namespace screen {
namespace {

constexpr int32_t kSideMargin = 8;
constexpr int32_t kListY = 4;
constexpr int32_t kTextWidth = view::kScreenWidth - 2 * kSideMargin;
constexpr std::size_t kMaxPasswordLength = 128;
/* The field shows this many dots at most; a longer password scrolls. */
constexpr std::size_t kShownDots = 28;

const char* empty_text(model::AppPage page) {
    switch (page) {
        case model::AppPage::NfcSaved:
            return "This folder is empty.";
        case model::AppPage::NfcCard:
            return "";
        default:
            return "No tag yet.\nHold one flat against the Cap.";
    }
}

} // namespace

NfcScreen::NfcScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets, model::AppPage page)
    : BaseScreen(view_model, assets),
      page_(page),
      amiibo_(page == model::AppPage::NfcCard && view_model.nfc_card_is_amiibo()) {
    init();
}

NfcScreen::~NfcScreen() {
    platform::clear_text_input_listener(text_input_cb, this);
    wipe_password();
}

std::vector<view::widgets::NavHint> NfcScreen::nav_hints() const {
    if (password_shown_) {
        return {{"ENTER", "OK"}, {"DEL", "Erase"}, {"ESC", "Cancel"}};
    }
    switch (page_) {
        case model::AppPage::NfcSaved:
            return {{"ESC", "Back"},
                    {"F/X", "Move"},
                    {"Z", "Up"},
                    {"C/ENTER", "Open"},
                    {"8", "Delete"}};
        case model::AppPage::NfcCard:
            if (amiibo_) {
                return {{"Z/ESC", "Back"},
                        {"F/X", "Scroll"},
                        {"ENTER", "Emulate"},
                        {"6", "Write"},
                        {"R", "New UID"},
                        {"O", "Orig UID"},
                        {"8", "Delete"}};
            }
            return {{"Z/ESC", "Back"},
                    {"F/X", "Scroll"},
                    {"ENTER", "Emulate"},
                    {"6", "Write"},
                    {"8", "Delete"}};
        default:
            return {{"ESC", "Back"}, {"F/X", "Scroll"}, {"ENTER", "Save"}, {"5", "Again"}};
    }
}

bool NfcScreen::on_key(uint32_t key) {
    /* Up / down select a file on Saved Tags and scroll the tag's lines elsewhere. */
    if (is_up_key(key)) {
        view_model().nfc_previous();
        return true;
    }
    if (is_down_key(key)) {
        view_model().nfc_next();
        return true;
    }
    if (page_ == model::AppPage::NfcSaved) {
        if (is_right_key(key)) {
            view_model().nfc_open();
            return true;
        }
        if (is_left_key(key)) {
            /* Left goes up a folder, as ESC does, but never leaves the tool. */
            view_model().nfc_up();
            return true;
        }
    }
    if (is_ok_key(key)) {
        view_model().nfc_activate();
        return true;
    }
    if (page_ == model::AppPage::NfcCard) {
        if (is_left_key(key)) {
            view_model().go_back();
            return true;
        }
        if (key == '6') {
            view_model().nfc_write();
            return true;
        }
        if (key == 'r' || key == 'R') {
            view_model().nfc_new_uid();
            return true;
        }
        if (key == 'o' || key == 'O') {
            view_model().nfc_original_uid();
            return true;
        }
    }
    if (key == '8' && page_ != model::AppPage::NfcRead) {
        view_model().nfc_delete();
        return true;
    }
    if (key == '5' && page_ == model::AppPage::NfcRead) {
        view_model().nfc_read_again();
        return true;
    }
    return false;
}

void NfcScreen::build_content(lv_obj_t* content) {
    const lv_font_t* bold_font = assets().load_standard_font(12);
    if (!bold_font) {
        bold_font = &lv_font_montserrat_12;
    }
    const lv_font_t* small_font = assets().load_standard_font(11, app::StandardFontWeight::Regular);
    if (!small_font) {
        small_font = &lv_font_montserrat_12;
    }

    rows_.build(content, kListY, small_font);

    empty_label_ = lv_label_create(content);
    lv_label_set_text(empty_label_, empty_text(page_));
    lv_obj_set_style_text_align(empty_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(empty_label_, small_font, 0);
    lv_obj_align(empty_label_, LV_ALIGN_TOP_MID, 0, kListY + 20);

    summary_label_ = lv_label_create(content);
    lv_label_set_long_mode(summary_label_, LV_LABEL_LONG_DOT);
    lv_obj_set_width(summary_label_, kTextWidth);
    lv_obj_set_style_text_font(summary_label_, bold_font, 0);
    lv_obj_align(summary_label_, LV_ALIGN_TOP_LEFT, kSideMargin, 76);

    info_label_ = lv_label_create(content);
    lv_label_set_long_mode(info_label_, LV_LABEL_LONG_DOT);
    lv_obj_set_width(info_label_, kTextWidth);
    lv_obj_set_style_text_font(info_label_, small_font, 0);
    lv_obj_align(info_label_, LV_ALIGN_TOP_LEFT, kSideMargin, 94);

    build_password_dialog(content, bold_font, small_font);

    /* All observers are bound to the info label and fire once on registration. */
    for (auto* subject : {view_model().nfc_revision_subject(),
                          view_model().nfc_selection_subject(),
                          view_model().nfc_message_subject(),
                          view_model().dark_mode_subject()}) {
        lv_subject_add_observer_obj(subject, refresh_observer_cb, info_label_, this);
    }
}

void NfcScreen::refresh() {
    if (!info_label_) {
        return;
    }

    const auto colors = view::palette(view_model().is_dark_mode());
    const std::size_t count = view_model().nfc_list_count(page_);
    /*
     * The file list always has a selected row. The other pages show plain
     * lines, with a cursor only when there are more of them than fit.
     */
    const bool cursor = page_ == model::AppPage::NfcSaved || count > ListRows::kVisibleRows;
    const std::size_t selected = cursor ? view_model().nfc_selection(page_) : count;

    rows_.render(count,
                 selected,
                 [this](std::size_t index) { return view_model().nfc_list_text(page_, index); },
                 colors);

    lv_obj_set_style_text_color(empty_label_, colors.text_disabled, 0);
    if (count == 0) {
        lv_obj_remove_flag(empty_label_, LV_OBJ_FLAG_HIDDEN);
    }
    else {
        lv_obj_add_flag(empty_label_, LV_OBJ_FLAG_HIDDEN);
    }

    lv_label_set_text(summary_label_, view_model().nfc_list_summary(page_).c_str());
    lv_obj_set_style_text_color(summary_label_, colors.primary, 0);

    lv_label_set_text(info_label_, lv_subject_get_string(view_model().nfc_message_subject()));
    lv_obj_set_style_text_color(info_label_, colors.text_disabled, 0);

    lv_obj_set_style_bg_color(password_panel_, colors.surface, 0);
    lv_obj_set_style_text_color(password_panel_, colors.text, 0);
    lv_obj_set_style_border_color(password_field_, colors.primary, 0);
    lv_obj_set_style_bg_color(password_field_, colors.background, 0);
    lv_label_set_text(password_status_, view_model().nfc_list_summary(page_).c_str());
    lv_obj_set_style_text_color(password_status_, colors.warning, 0);
    show_password_dialog(view_model().nfc_password_wanted() && page_ != model::AppPage::NfcSaved);
}

void NfcScreen::build_password_dialog(lv_obj_t* content, const lv_font_t* bold_font, const lv_font_t* small_font) {
    password_panel_ = lv_obj_create(content);
    lv_obj_remove_style_all(password_panel_);
    lv_obj_set_size(password_panel_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(password_panel_, LV_OPA_COVER, 0);
    lv_obj_clear_flag(password_panel_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(password_panel_, LV_OBJ_FLAG_HIDDEN);

    auto* title = lv_label_create(password_panel_);
    lv_label_set_text(title, "sudo password");
    lv_obj_set_style_text_font(title, bold_font, 0);
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, kSideMargin, 4);

    auto* text = lv_label_create(password_panel_);
    lv_label_set_long_mode(text, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(text, kTextWidth);
    lv_obj_set_style_text_font(text, small_font, 0);
    lv_label_set_text(text,
                      "Loading the NFC SPI overlay needs root. ZeroSub also adds it "
                      "to config.txt, so this is asked only once.");
    lv_obj_align(text, LV_ALIGN_TOP_LEFT, kSideMargin, 22);

    /* Why it is asked: first time, or the password was wrong. */
    password_status_ = lv_label_create(password_panel_);
    lv_label_set_long_mode(password_status_, LV_LABEL_LONG_DOT);
    lv_obj_set_width(password_status_, kTextWidth);
    lv_obj_set_style_text_font(password_status_, small_font, 0);
    lv_obj_align(password_status_, LV_ALIGN_BOTTOM_LEFT, kSideMargin, -28);

    password_field_ = lv_obj_create(password_panel_);
    lv_obj_remove_style_all(password_field_);
    lv_obj_set_size(password_field_, kTextWidth, 20);
    lv_obj_set_style_border_width(password_field_, 1, 0);
    lv_obj_set_style_radius(password_field_, 3, 0);
    lv_obj_set_style_bg_opa(password_field_, LV_OPA_COVER, 0);
    lv_obj_clear_flag(password_field_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(password_field_, LV_ALIGN_BOTTOM_LEFT, kSideMargin, -4);

    password_text_ = lv_label_create(password_field_);
    lv_obj_set_style_text_font(password_text_, bold_font, 0);
    lv_obj_align(password_text_, LV_ALIGN_LEFT_MID, 5, 0);
}

void NfcScreen::show_password_dialog(bool show) {
    if (!password_panel_ || show == password_shown_) {
        return;
    }
    password_shown_ = show;
    wipe_password();
    if (show) {
        lv_obj_move_foreground(password_panel_);
        lv_obj_remove_flag(password_panel_, LV_OBJ_FLAG_HIDDEN);
        render_password();
        platform::set_text_input_listener(text_input_cb, this);
    }
    else {
        platform::clear_text_input_listener(text_input_cb, this);
        lv_obj_add_flag(password_panel_, LV_OBJ_FLAG_HIDDEN);
    }
    refresh_nav_hints();
}

void NfcScreen::render_password() {
    /* One dot per character, then a cursor. */
    std::string shown;
    const std::size_t dots = std::min(password_.size(), kShownDots);
    for (std::size_t index = 0; index < dots; ++index) {
        shown += "*";
    }
    shown += "_";
    lv_label_set_text(password_text_, shown.c_str());
}

void NfcScreen::wipe_password() {
    std::fill(password_.begin(), password_.end(), '\0');
    password_.clear();
}

void NfcScreen::on_text_key(uint32_t key) {
    if (!password_shown_) {
        return;
    }
    if (key == LV_KEY_ESC) {
        wipe_password();
        view_model().nfc_cancel_password();
        return;
    }
    if (key == LV_KEY_ENTER) {
        if (password_.empty()) {
            return;
        }
        /* The view model hands it on and wipes it; the dialog closes on the next refresh. */
        std::string password;
        password.swap(password_);
        view_model().nfc_submit_password(password);
        return;
    }
    if (key == LV_KEY_BACKSPACE) {
        if (!password_.empty()) {
            password_.back() = '\0';
            password_.pop_back();
        }
    }
    else if (key >= 32 && key <= 126 && password_.size() < kMaxPasswordLength) {
        password_.push_back(static_cast<char>(key));
    }
    render_password();
}

void NfcScreen::text_input_cb(uint32_t key, void* user_data) {
    auto* screen = static_cast<NfcScreen*>(user_data);
    if (screen) {
        screen->on_text_key(key);
    }
}

void NfcScreen::refresh_observer_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* screen = static_cast<NfcScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->refresh();
    }
}

} // namespace screen

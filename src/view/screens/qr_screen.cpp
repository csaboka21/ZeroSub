/*
 * SPDX-License-Identifier: MIT
 */

#include "qr_screen.h"

#include "asset_manager.h"
#include "page_keys.h"
#include "theme.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace screen {
namespace {

constexpr int32_t kSideMargin = 6;
constexpr int32_t kPreviewWidth = static_cast<int32_t>(platform::QrWorker::kPreviewWidth);
constexpr int32_t kPreviewHeight = static_cast<int32_t>(platform::QrWorker::kPreviewHeight);
constexpr int32_t kFrameBorder = 1;
constexpr int32_t kTextX = kSideMargin + kPreviewWidth + 2 * kFrameBorder + 8;
constexpr int32_t kTextWidth = view::kScreenWidth - kTextX - kSideMargin;
constexpr int32_t kBodyY = 18;
constexpr int32_t kBodyHeight = 62;
constexpr int32_t kStatusY = 82;
constexpr int32_t kMessageY = 96;
/* Text bytes put on screen at most; the rest is cut with "...". */
constexpr std::size_t kMaxBodyBytes = 400;

const lv_font_t* font_or_default(const lv_font_t* font) {
    return font ? font : &lv_font_montserrat_12;
}

/* Labels are redrawn only when their text changes; the page refreshes with every frame. */
void set_text(lv_obj_t* label, const std::string& text) {
    if (std::strcmp(lv_label_get_text(label), text.c_str()) != 0) {
        lv_label_set_text(label, text.c_str());
    }
}

lv_obj_t* make_label(lv_obj_t* parent, const lv_font_t* font, int32_t y, int32_t height) {
    lv_obj_t* label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_width(label, kTextWidth);
    /* No height given: one line, cut with dots. */
    lv_obj_set_height(label, height > 0 ? height : lv_font_get_line_height(font));
    lv_obj_align(label, LV_ALIGN_TOP_LEFT, kTextX, y);
    lv_label_set_text(label, "");
    return label;
}

/* What the body shows for one scan: the fields worth reading, else the text itself. */
std::string body_text(const viewmodel::BaseViewModel::QrScan& scan) {
    using model::qr::Kind;
    const auto& content = scan.content;
    if (content.kind == Kind::Text || content.kind == Kind::Url || content.fields.empty()) {
        return model::qr::printable(scan.text, kMaxBodyBytes);
    }
    std::string body;
    for (const auto& field : content.fields) {
        if (!body.empty()) {
            body += "\n";
        }
        body += field.first + ": " + field.second;
    }
    return model::qr::printable(body, kMaxBodyBytes);
}

} // namespace

QrScreen::QrScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

std::vector<view::widgets::NavHint> QrScreen::nav_hints() const {
    return {{"Z/ESC", "Back"},
            {"ENTER", hints_paused_ ? "Scan" : "Freeze"},
            {"5", "Save"},
            {"F/X", "History"}};
}

bool QrScreen::on_key(uint32_t key) {
    if (is_ok_key(key)) {
        view_model().qr_toggle_pause();
        return true;
    }
    if (key == '5' || key == 's' || key == 'S') {
        view_model().qr_save();
        return true;
    }
    if (key == '0') {
        view_model().qr_clear();
        return true;
    }
    if (is_up_key(key) || is_down_key(key)) {
        view_model().qr_select(is_down_key(key));
        return true;
    }
    if (is_left_key(key)) {
        view_model().go_back();
        return true;
    }
    return false;
}

void QrScreen::build_content(lv_obj_t* content) {
    const lv_font_t* bold_font = font_or_default(assets().load_standard_font(12));
    const lv_font_t* small_font =
        font_or_default(assets().load_standard_font(11, app::StandardFontWeight::Regular));

    frame_ = lv_obj_create(content);
    lv_obj_remove_style_all(frame_);
    lv_obj_set_size(frame_, kPreviewWidth + 2 * kFrameBorder, kPreviewHeight + 2 * kFrameBorder);
    lv_obj_set_style_border_width(frame_, kFrameBorder, 0);
    lv_obj_set_style_border_opa(frame_, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_opa(frame_, LV_OPA_COVER, 0);
    lv_obj_clear_flag(frame_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(frame_, LV_ALIGN_TOP_LEFT, kSideMargin, 4);

    preview_ = lv_image_create(frame_);
    lv_obj_set_pos(preview_, 0, 0);
    lv_obj_set_size(preview_, kPreviewWidth, kPreviewHeight);
    lv_obj_add_flag(preview_, LV_OBJ_FLAG_HIDDEN);

    placeholder_ = lv_label_create(frame_);
    lv_obj_set_style_text_font(placeholder_, small_font, 0);
    lv_obj_set_style_text_align(placeholder_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(placeholder_, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(placeholder_, kPreviewWidth - 8);
    lv_obj_center(placeholder_);
    lv_label_set_text(placeholder_, "");

    box_ = lv_line_create(frame_);
    lv_obj_set_pos(box_, 0, 0);
    lv_obj_set_size(box_, kPreviewWidth, kPreviewHeight);
    lv_obj_set_style_line_width(box_, 2, 0);
    lv_obj_set_style_line_rounded(box_, true, 0);
    lv_obj_add_flag(box_, LV_OBJ_FLAG_HIDDEN);

    title_label_ = make_label(content, bold_font, 2, 0);
    body_label_ = make_label(content, small_font, kBodyY, kBodyHeight);
    lv_label_set_long_mode(body_label_, LV_LABEL_LONG_DOT);
    status_label_ = make_label(content, small_font, kStatusY, 0);
    message_label_ = make_label(content, small_font, kMessageY, 0);

    /* Both observers fire once on registration. */
    lv_subject_add_observer_obj(view_model().qr_revision_subject(), refresh_observer_cb, title_label_, this);
    lv_subject_add_observer_obj(view_model().dark_mode_subject(), refresh_observer_cb, title_label_, this);
    lv_subject_add_observer_obj(view_model().qr_message_subject(), refresh_observer_cb, title_label_, this);
}

void QrScreen::refresh() {
    if (!message_label_) {
        return;
    }
    const auto colors = view::palette(view_model().is_dark_mode());
    const auto& status = view_model().qr_status();
    const auto& history = view_model().qr_history();
    const std::size_t selection = view_model().qr_selection();
    const bool paused = view_model().qr_paused();
    using Phase = platform::QrWorker::Phase;

    lv_obj_set_style_border_color(frame_, paused ? colors.warning : colors.border, 0);
    lv_obj_set_style_bg_color(frame_, colors.button, 0);

    /* Preview, or why there is none. */
    const lv_image_dsc_t* image = view_model().qr_preview_image();
    if (image && status.phase == Phase::Running) {
        /* An uncompressed in-memory image is drawn straight from its pixels: invalidating is enough. */
        if (lv_image_get_src(preview_) != image) {
            lv_image_set_src(preview_, image);
        }
        lv_obj_invalidate(preview_);
        lv_obj_remove_flag(preview_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(placeholder_, LV_OBJ_FLAG_HIDDEN);
    }
    else {
        lv_obj_add_flag(preview_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(placeholder_, LV_OBJ_FLAG_HIDDEN);
        set_text(placeholder_, status.phase == Phase::Failed ? "No camera" : "Starting...");
        lv_obj_set_style_text_color(placeholder_, colors.text_disabled, 0);
    }

    /* The box around a code in view. */
    if (status.phase == Phase::Running && status.code_in_view && image) {
        for (std::size_t corner = 0; corner < 4; ++corner) {
            box_points_[corner].x = status.preview_corners[corner][0];
            box_points_[corner].y = status.preview_corners[corner][1];
        }
        box_points_[4] = box_points_[0];
        lv_line_set_points(box_, box_points_.data(), static_cast<uint32_t>(box_points_.size()));
        lv_obj_set_style_line_color(box_, colors.primary, 0);
        lv_obj_remove_flag(box_, LV_OBJ_FLAG_HIDDEN);
    }
    else {
        lv_obj_add_flag(box_, LV_OBJ_FLAG_HIDDEN);
    }

    /* The scan shown. */
    if (selection < history.size()) {
        const auto& scan = history[selection];
        std::string title = scan.format + " - " + model::qr::kind_name(scan.content.kind);
        if (history.size() > 1) {
            title += "  " + std::to_string(selection + 1) + "/" + std::to_string(history.size());
        }
        set_text(title_label_, title);
        lv_obj_set_style_text_color(title_label_, colors.primary, 0);
        set_text(body_label_, body_text(scan));
        lv_obj_set_style_text_color(body_label_, colors.text, 0);
    }
    else {
        set_text(title_label_, "No code read yet");
        lv_obj_set_style_text_color(title_label_, colors.text_disabled, 0);
        set_text(body_label_, "QR, Data Matrix, Aztec, PDF417 and barcodes (EAN, UPC, Code 128...)");
        lv_obj_set_style_text_color(body_label_, colors.text_disabled, 0);
    }

    /* Camera status. */
    std::string line;
    bool trouble = false;
    if (status.phase == Phase::Running && status.text.empty()) {
        char rate[24];
        std::snprintf(rate, sizeof(rate), "%.0f fps", static_cast<double>(status.fps));
        line = status.camera + "  " + rate;
    }
    else {
        line = status.text;
        trouble = status.phase == Phase::Failed || !status.text.empty();
    }
    set_text(status_label_, line);
    lv_obj_set_style_text_color(status_label_, trouble && status.phase != Phase::Starting ? colors.error
                                                                                           : colors.text_disabled,
                                0);

    set_text(message_label_, lv_subject_get_string(view_model().qr_message_subject()));
    lv_obj_set_style_text_color(message_label_, colors.text, 0);

    if (paused != hints_paused_) {
        hints_paused_ = paused;
        refresh_nav_hints();
    }
}

void QrScreen::refresh_observer_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* screen = static_cast<QrScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->refresh();
    }
}

} // namespace screen

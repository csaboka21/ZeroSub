/*
 * SPDX-License-Identifier: MIT
 */

#include "base_viewmodel.h"

#include "qr_store.h"

#include <filesystem>

namespace viewmodel {
namespace {

constexpr uint32_t kQrPollPeriodMs = 40;
/* Scans kept in the history. */
constexpr std::size_t kQrHistoryLength = 10;

} // namespace

lv_subject_t* BaseViewModel::qr_revision_subject() {
    return qr_revision_subject_.native();
}

lv_subject_t* BaseViewModel::qr_message_subject() {
    return qr_message_subject_.native();
}

const platform::QrWorker::Status& BaseViewModel::qr_status() const {
    return qr_status_;
}

const std::deque<BaseViewModel::QrScan>& BaseViewModel::qr_history() const {
    return qr_history_;
}

std::size_t BaseViewModel::qr_selection() const {
    return qr_selection_;
}

bool BaseViewModel::qr_paused() const {
    return qr_paused_;
}

const lv_image_dsc_t* BaseViewModel::qr_preview_image() const {
    return qr_preview_pixels_.empty() ? nullptr : &qr_preview_dsc_;
}

void BaseViewModel::configure_qr(const platform::CameraConfig& config) {
    qr_config_ = config;
}

void BaseViewModel::qr_touch() {
    qr_revision_subject_.set(qr_revision_subject_.value() + 1);
}

void BaseViewModel::qr_set_message() {
    if (qr_paused_) {
        qr_message_subject_.set("Frozen: ENTER scans again");
    }
    else if (qr_history_.empty()) {
        qr_message_subject_.set("Point the camera at a QR code or barcode");
    }
    else {
        qr_message_subject_.set("S saves the scan shown, F / X browse");
    }
}

void BaseViewModel::qr_toggle_pause() {
    if (!qr_worker_ || qr_status_.phase != platform::QrWorker::Phase::Running) {
        return;
    }
    qr_paused_ = !qr_paused_;
    qr_worker_->set_paused(qr_paused_);
    qr_set_message();
    qr_touch();
}

void BaseViewModel::qr_save() {
    if (qr_selection_ >= qr_history_.size()) {
        qr_message_subject_.set("Nothing to save yet");
        return;
    }
    std::string path;
    std::string error;
    if (platform::save_qr_text(platform::default_qr_directory(), qr_history_[qr_selection_].text, path, error)) {
        qr_message_subject_.set(("Saved " + std::filesystem::path(path).filename().string()).c_str());
    }
    else {
        qr_message_subject_.set(error.c_str());
    }
}

void BaseViewModel::qr_clear() {
    qr_history_.clear();
    qr_selection_ = 0;
    qr_message_subject_.set("History cleared");
    qr_touch();
}

void BaseViewModel::qr_select(bool older) {
    if (qr_history_.empty()) {
        return;
    }
    if (older && qr_selection_ + 1 < qr_history_.size()) {
        ++qr_selection_;
    }
    else if (!older && qr_selection_ > 0) {
        --qr_selection_;
    }
    else {
        return;
    }
    qr_touch();
}

void BaseViewModel::sync_qr_activity() {
    if (model_.current_page() != model::AppPage::QrScanner) {
        /* Leaving the page closes the camera; the history stays for the next visit. */
        qr_worker_.reset();
        qr_status_ = platform::QrWorker::Status{};
        qr_preview_pixels_.clear();
        qr_paused_ = false;
        if (qr_timer_) {
            lv_timer_pause(qr_timer_);
        }
        return;
    }

    qr_set_message();
    if (!qr_config_.enabled) {
        qr_status_ = platform::QrWorker::Status{};
        qr_status_.phase = platform::QrWorker::Phase::Failed;
        qr_status_.text = "Set [camera] enabled=yes in zerosub.conf";
        qr_touch();
        return;
    }
    if (!qr_worker_) {
        qr_worker_ = platform::QrWorker::start(qr_config_);
        qr_seen_revision_ = qr_worker_->revision() - 1;
        qr_seen_reads_ = 0;
    }
    if (!qr_timer_) {
        qr_timer_ = lv_timer_create(qr_timer_cb, kQrPollPeriodMs, this);
    }
    else {
        lv_timer_resume(qr_timer_);
    }
    poll_qr();
    qr_touch();
}

void BaseViewModel::poll_qr() {
    if (!qr_worker_) {
        return;
    }
    const uint32_t revision = qr_worker_->revision();
    if (revision == qr_seen_revision_) {
        return;
    }
    qr_seen_revision_ = revision;
    qr_status_ = qr_worker_->status();

    /* A new read joins the history unless it is the code already on top. */
    if (qr_status_.reads != qr_seen_reads_) {
        qr_seen_reads_ = qr_status_.reads;
        const auto& code = qr_status_.code;
        if (qr_history_.empty() || qr_history_.front().text != code.text ||
            qr_history_.front().format != code.format) {
            qr_history_.push_front(QrScan{code.format, code.text, model::qr::classify(code.text)});
            if (qr_history_.size() > kQrHistoryLength) {
                qr_history_.pop_back();
            }
            qr_selection_ = 0;
            qr_set_message();
        }
    }

    const auto& preview = qr_status_.preview;
    if (!preview.empty()) {
        qr_preview_pixels_.assign(preview.begin(), preview.end());
        qr_preview_dsc_.header.magic = LV_IMAGE_HEADER_MAGIC;
        qr_preview_dsc_.header.cf = LV_COLOR_FORMAT_XRGB8888;
        qr_preview_dsc_.header.w = platform::QrWorker::kPreviewWidth;
        qr_preview_dsc_.header.h = platform::QrWorker::kPreviewHeight;
        qr_preview_dsc_.header.stride = platform::QrWorker::kPreviewWidth * 4;
        qr_preview_dsc_.data_size = static_cast<uint32_t>(qr_preview_pixels_.size() * sizeof(uint32_t));
        qr_preview_dsc_.data = reinterpret_cast<const uint8_t*>(qr_preview_pixels_.data());
    }
    qr_touch();
}

void BaseViewModel::qr_timer_cb(lv_timer_t* timer) {
    auto* view_model = static_cast<BaseViewModel*>(lv_timer_get_user_data(timer));
    if (view_model) {
        view_model->poll_qr();
    }
}

} // namespace viewmodel

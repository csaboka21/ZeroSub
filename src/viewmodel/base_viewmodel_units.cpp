/*
 * SPDX-License-Identifier: MIT
 */

#include "base_viewmodel.h"

#include <array>

namespace viewmodel {
namespace {

constexpr uint32_t kUnitsPollPeriodMs = 50;
/* UART rates offered, slowest first. 9600 suits the GPS unit and most others. */
constexpr std::array<uint32_t, 6> kBaudRates = {9600, 19200, 38400, 57600, 115200, 230400};

using Worker = platform::GroveWorker;

bool is_units_page(model::AppPage page) {
    return page == model::AppPage::UnitsMenu || page == model::AppPage::UnitScan ||
           page == model::AppPage::UnitEnv || page == model::AppPage::UnitUart ||
           page == model::AppPage::UnitGpio;
}

bool worker_mode(model::AppPage page, Worker::Mode& mode) {
    switch (page) {
        case model::AppPage::UnitScan:
            mode = Worker::Mode::Scan;
            return true;
        case model::AppPage::UnitEnv:
            mode = Worker::Mode::Env;
            return true;
        case model::AppPage::UnitUart:
            mode = Worker::Mode::Uart;
            return true;
        case model::AppPage::UnitGpio:
            mode = Worker::Mode::Gpio;
            return true;
        default:
            return false;
    }
}

} // namespace

lv_subject_t* BaseViewModel::units_revision_subject() {
    return units_revision_subject_.native();
}

lv_subject_t* BaseViewModel::units_message_subject() {
    return units_message_subject_.native();
}

const platform::GroveWorker::Status& BaseViewModel::units_status() const {
    return units_status_;
}

std::size_t BaseViewModel::units_selection() const {
    return units_selection_;
}

void BaseViewModel::configure_units(const platform::GroveConfig& config) {
    units_config_ = config;
}

void BaseViewModel::units_touch() {
    units_revision_subject_.set(units_revision_subject_.value() + 1);
}

void BaseViewModel::units_send_pins() {
    if (!units_worker_ || units_worker_->mode() != Worker::Mode::Gpio) {
        return;
    }
    for (std::size_t index = 0; index < 2; ++index) {
        units_worker_->set_pin(index, units_pin_modes_[index], units_pin_biases_[index]);
    }
}

void BaseViewModel::units_move(bool down) {
    switch (model_.current_page()) {
        case model::AppPage::UnitScan: {
            const std::size_t count = units_status_.found.size();
            if (count == 0) {
                return;
            }
            units_selection_ = (units_selection_ + (down ? 1 : count - 1)) % count;
            break;
        }
        case model::AppPage::UnitUart:
            /* Up is faster. */
            if (!down && units_baud_index_ + 1 < kBaudRates.size()) {
                ++units_baud_index_;
            }
            else if (down && units_baud_index_ > 0) {
                --units_baud_index_;
            }
            else {
                return;
            }
            if (units_worker_) {
                units_worker_->set_baud(kBaudRates[units_baud_index_]);
            }
            units_message_subject_.set(("Baud rate " + std::to_string(kBaudRates[units_baud_index_])).c_str());
            break;
        case model::AppPage::UnitGpio:
            units_selection_ = units_selection_ == 0 ? 1 : 0;
            break;
        default:
            return;
    }
    units_touch();
}

void BaseViewModel::units_activate() {
    switch (model_.current_page()) {
        case model::AppPage::UnitUart:
            units_hex_ = !units_hex_;
            if (units_worker_) {
                units_worker_->set_hex(units_hex_);
            }
            units_message_subject_.set(units_hex_ ? "Showing bytes in hex" : "Showing text");
            break;
        case model::AppPage::UnitGpio: {
            auto& mode = units_pin_modes_[units_selection_ % 2];
            switch (mode) {
                case Worker::PinMode::Input:
                    mode = Worker::PinMode::OutputLow;
                    break;
                case Worker::PinMode::OutputLow:
                    mode = Worker::PinMode::OutputHigh;
                    break;
                case Worker::PinMode::OutputHigh:
                    mode = Worker::PinMode::Input;
                    break;
            }
            units_edge_base_[units_selection_ % 2] = 0;
            units_send_pins();
            units_message_subject_.set(mode == Worker::PinMode::Input ? "Pin is an input"
                                                                      : "Pin drives the unit (3.3 V logic)");
            break;
        }
        default:
            return;
    }
    units_touch();
}

void BaseViewModel::units_cycle_pull() {
    if (model_.current_page() != model::AppPage::UnitGpio) {
        return;
    }
    auto& bias = units_pin_biases_[units_selection_ % 2];
    switch (bias) {
        case Worker::Bias::PullUp:
            bias = Worker::Bias::PullDown;
            break;
        case Worker::Bias::PullDown:
            bias = Worker::Bias::Off;
            break;
        default:
            bias = Worker::Bias::PullUp;
            break;
    }
    units_edge_base_[units_selection_ % 2] = 0;
    units_send_pins();
    units_touch();
}

void BaseViewModel::units_clear() {
    switch (model_.current_page()) {
        case model::AppPage::UnitUart:
            if (units_worker_) {
                units_worker_->clear();
            }
            units_message_subject_.set("Cleared");
            break;
        case model::AppPage::UnitGpio:
            for (std::size_t index = 0; index < 2; ++index) {
                units_edge_base_[index] = units_status_.pins[index].edges;
            }
            units_message_subject_.set("Edge counts cleared");
            break;
        default:
            return;
    }
    units_touch();
}

void BaseViewModel::units_set_message() {
    switch (model_.current_page()) {
        case model::AppPage::UnitScan:
            units_message_subject_.set("Grove switched to I2C1 (G2 SDA, G3 SCL)");
            break;
        case model::AppPage::UnitEnv:
            units_message_subject_.set("ENV I-IV: SHT3x / SHT4x with QMP6988 / BMP280");
            break;
        case model::AppPage::UnitUart:
            units_message_subject_.set("F/X baud, ENTER text/hex, 0 clear");
            break;
        case model::AppPage::UnitGpio:
            units_message_subject_.set("ENTER in / low / high, P pull, 0 clear edges");
            break;
        default:
            units_message_subject_.set("");
            break;
    }
}

void BaseViewModel::sync_units_activity() {
    Worker::Mode mode = Worker::Mode::Scan;
    const bool wanted = worker_mode(model_.current_page(), mode);
    if (!wanted || (units_worker_ && units_worker_->mode() != mode)) {
        /* Leaving a page stops its worker, which puts the Grove switch and pins back. */
        units_worker_.reset();
        units_status_ = Worker::Status{};
        units_selection_ = 0;
        if (units_timer_) {
            lv_timer_pause(units_timer_);
        }
    }
    if (!is_units_page(model_.current_page())) {
        return;
    }
    units_set_message();
    if (!wanted) {
        units_touch();
        return;
    }

    if (!units_worker_) {
        units_worker_ = Worker::start(units_config_, mode);
        units_seen_revision_ = units_worker_->revision() - 1;
        units_edge_base_.fill(0);
        units_worker_->set_baud(kBaudRates[units_baud_index_]);
        units_worker_->set_hex(units_hex_);
        units_send_pins();
    }
    if (!units_timer_) {
        units_timer_ = lv_timer_create(units_timer_cb, kUnitsPollPeriodMs, this);
    }
    else {
        lv_timer_resume(units_timer_);
    }
    poll_units();
    units_touch();
}

void BaseViewModel::poll_units() {
    if (!units_worker_) {
        return;
    }
    const uint32_t revision = units_worker_->revision();
    if (revision == units_seen_revision_) {
        return;
    }
    units_seen_revision_ = revision;
    units_status_ = units_worker_->status();
    for (std::size_t index = 0; index < 2; ++index) {
        auto& pin = units_status_.pins[index];
        if (units_edge_base_[index] > pin.edges) {
            /* The worker restarted its count (pin mode changed). */
            units_edge_base_[index] = 0;
        }
        pin.edges -= units_edge_base_[index];
    }
    if (model_.current_page() == model::AppPage::UnitScan && !units_status_.found.empty() &&
        units_selection_ >= units_status_.found.size()) {
        units_selection_ = units_status_.found.size() - 1;
    }
    units_touch();
}

void BaseViewModel::units_timer_cb(lv_timer_t* timer) {
    auto* view_model = static_cast<BaseViewModel*>(lv_timer_get_user_data(timer));
    if (view_model) {
        view_model->poll_units();
    }
}

} // namespace viewmodel

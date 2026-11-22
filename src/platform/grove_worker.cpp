/*
 * SPDX-License-Identifier: MIT
 */

#include "grove_worker.h"

#include "i2c_device.h"

#if !USE_DESKTOP && defined(__linux__)
#define ZEROSUB_HAVE_GROVE 1
#else
#define ZEROSUB_HAVE_GROVE 0
#endif

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#if ZEROSUB_HAVE_GROVE
/* termios2 allows any rate; <termios.h> must not be included next to it. */
#include <asm/termbits.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace platform {
namespace {

using Clock = std::chrono::steady_clock;

constexpr unsigned int kScanPeriodMs = 1000;
constexpr unsigned int kEnvPeriodMs = 1000;
/* While no ENV sensor answers, look again this often. */
constexpr unsigned int kEnvSearchPeriodMs = 2000;
constexpr unsigned int kGpioPollMs = 2;
constexpr unsigned int kPublishPeriodMs = 100;
/* Hex mode: bytes per line. */
constexpr std::size_t kHexLineBytes = 12;
/* Text mode: wrap lines this long. */
constexpr std::size_t kTextLineChars = 64;

/* First and last 7-bit address i2cdetect scans by default. */
constexpr uint8_t kFirstAddress = 0x08;
constexpr uint8_t kLastAddress = 0x77;

std::string hex_address(uint8_t address) {
    char text[8];
    std::snprintf(text, sizeof(text), "0x%02X", address);
    return text;
}

std::string lowercase(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return text;
}

/*
 * The Grove 5V output is switched by the M5IOE1 expander. Its register map is
 * not public, so the app only uses an LED-class control for it if the system
 * image has one; otherwise it says where the system's own switch is.
 */
std::string enable_grove_power() {
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator("/sys/class/leds", error)) {
        const auto name = lowercase(entry.path().filename().string());
        if (name.find("grove") == std::string::npos) {
            continue;
        }
        const auto brightness = entry.path() / "brightness";
        int value = -1;
        {
            std::ifstream input(brightness);
            input >> value;
        }
        if (value > 0) {
            return "Grove 5V on";
        }
        std::ofstream output(brightness);
        output << '1';
        output.flush();
        return output ? "Grove 5V switched on" : "Grove 5V: no write access to " + brightness.string();
    }
    return "Grove 5V: Settings > ExtPort";
}

/* The real name of a device node behind a symlink such as /dev/serial0. */
std::string device_name(const std::string& path) {
    std::error_code error;
    const auto resolved = std::filesystem::canonical(path, error);
    return error ? std::filesystem::path(path).filename().string() : resolved.filename().string();
}

/* True when the kernel command line puts a console on this UART. */
bool uart_has_console(const std::string& path) {
    std::ifstream input("/proc/cmdline");
    std::string cmdline;
    std::getline(input, cmdline);
    const auto name = device_name(path);
    const auto link = std::filesystem::path(path).filename().string();
    return cmdline.find("console=" + name) != std::string::npos ||
           cmdline.find("console=" + link) != std::string::npos;
}

/* Holds the I2C/UART switch for the worker's lifetime; puts it back to UART (the default) at the end. */
class GroveSwitch {
public:
    GroveSwitch(const GroveConfig& config, bool i2c) {
        if (config.switch_gpio < 0) {
            return;
        }
        line_ = gpio::OutputLine::request(
            config.gpio_chip, static_cast<unsigned int>(config.switch_gpio), i2c, error_);
        if (!line_) {
            error_ = "G" + std::to_string(config.switch_gpio) + " switch: " + error_;
        }
    }

    ~GroveSwitch() {
        if (line_) {
            std::string ignored;
            line_->set_value(false, ignored);
        }
    }

    const std::string& error() const {
        return error_;
    }

private:
    std::unique_ptr<gpio::OutputLine> line_;
    std::string error_;
};

/* What an ENV sensor at one address turned out to be. */
enum class ShtKind { None, Sht3x, Sht4x };
enum class BaroKind { None, Qmp6988, Bmp280 };

bool read_sht_words(i2c::Device& device, const uint8_t* command, std::size_t length, unsigned int wait_ms,
                    uint16_t& first, uint16_t& second) {
    if (!device.write_raw(command, length)) {
        return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(wait_ms));
    uint8_t data[6]{};
    if (!device.read_raw(data, sizeof(data))) {
        return false;
    }
    if (model::units::sensirion_crc(data, 2) != data[2] || model::units::sensirion_crc(data + 3, 2) != data[5]) {
        return false;
    }
    first = static_cast<uint16_t>((data[0] << 8) | data[1]);
    second = static_cast<uint16_t>((data[3] << 8) | data[4]);
    return true;
}

/* SHT3x single shot, high repeatability, no clock stretching. */
constexpr uint8_t kSht3xMeasure[2] = {0x24, 0x00};
/* SHT4x measurement, high precision. */
constexpr uint8_t kSht4xMeasure[1] = {0xFD};

} // namespace

std::unique_ptr<GroveWorker> GroveWorker::start(const GroveConfig& config, Mode mode) {
    std::unique_ptr<GroveWorker> worker(new GroveWorker(config, mode));
    worker->thread_ = std::thread(&GroveWorker::run, worker.get());
    return worker;
}

GroveWorker::GroveWorker(const GroveConfig& config, Mode mode) : config_(config), mode_(mode) {
    status_.text = "Starting...";
    for (std::size_t index = 0; index < 2; ++index) {
        status_.pins[index].gpio = config_.gpio_pins[index];
    }
}

GroveWorker::~GroveWorker() {
    cancel_ = true;
    if (thread_.joinable()) {
        thread_.join();
    }
}

GroveWorker::Mode GroveWorker::mode() const {
    return mode_;
}

uint32_t GroveWorker::revision() const {
    return revision_.load();
}

GroveWorker::Status GroveWorker::status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

void GroveWorker::set_baud(uint32_t baud) {
    std::lock_guard<std::mutex> lock(command_mutex_);
    wanted_baud_ = baud;
    ++command_serial_;
}

void GroveWorker::set_hex(bool hex) {
    std::lock_guard<std::mutex> lock(command_mutex_);
    wanted_hex_ = hex;
    ++command_serial_;
}

void GroveWorker::clear() {
    std::lock_guard<std::mutex> lock(command_mutex_);
    clear_requested_ = true;
    ++command_serial_;
}

void GroveWorker::set_pin(std::size_t index, PinMode mode, Bias bias) {
    if (index >= 2) {
        return;
    }
    std::lock_guard<std::mutex> lock(command_mutex_);
    wanted_pin_modes_[index] = mode;
    wanted_biases_[index] = bias;
    ++command_serial_;
}

void GroveWorker::publish(const Status& status) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_ = status;
    }
    ++revision_;
}

bool GroveWorker::cancelled() const {
    return cancel_.load();
}

bool GroveWorker::sleep_for(unsigned int duration_ms) const {
    const auto until = Clock::now() + std::chrono::milliseconds(duration_ms);
    while (!cancelled() && Clock::now() < until) {
        std::this_thread::sleep_for(std::chrono::milliseconds(std::min(duration_ms, 10U)));
    }
    return !cancelled();
}

std::string GroveWorker::i2c_bus() const {
    if (!config_.i2c_device.empty()) {
        return config_.i2c_device;
    }
    const auto buses = i2c::list_buses();
    if (std::find(buses.begin(), buses.end(), "/dev/i2c-1") != buses.end()) {
        return "/dev/i2c-1";
    }
    return buses.empty() ? std::string() : buses.front();
}

void GroveWorker::run() {
    Status status = status_;
#if !ZEROSUB_HAVE_GROVE
    status.failed = true;
    status.text = "The Grove port is only available on the device";
    publish(status);
    return;
#else
    const bool i2c = mode_ == Mode::Scan || mode_ == Mode::Env;
    GroveSwitch grove_switch(config_, i2c);
    status.power = enable_grove_power();
    if (!grove_switch.error().empty()) {
        /* Carry on: the switch may already be where it needs to be. */
        status.power = grove_switch.error();
    }
    publish(status);

    switch (mode_) {
        case Mode::Scan:
            run_scan(status);
            break;
        case Mode::Env:
            run_env(status);
            break;
        case Mode::Uart:
            run_uart(status);
            break;
        case Mode::Gpio:
            run_gpio(status);
            break;
    }
#endif
}

void GroveWorker::run_scan(Status& status) {
    const auto bus = i2c_bus();
    if (bus.empty()) {
        status.failed = true;
        status.text = "No /dev/i2c-* bus: enable I2C (dtparam=i2c_arm=on)";
        publish(status);
        return;
    }
    status.running = true;
    while (!cancelled()) {
        std::vector<ScanEntry> found;
        std::string error;
        for (uint8_t address = kFirstAddress; address <= kLastAddress && !cancelled(); ++address) {
            bool busy = false;
            auto device = i2c::Device::open(bus, address, error, &busy);
            if (!device) {
                if (busy) {
                    found.push_back({address, true});
                }
                continue;
            }
            uint8_t value = 0;
            if (device->read_raw(&value, 1)) {
                found.push_back({address, false});
            }
        }
        if (cancelled()) {
            return;
        }
        ++status.scans;
        status.found = std::move(found);
        std::size_t external = 0;
        for (const auto& entry : status.found) {
            external += model::units::i2c_onboard(entry.address) ? 0 : 1;
        }
        status.text = bus + ": " + std::to_string(external) + " unit address" + (external == 1 ? "" : "es") +
                      " + on-board";
        publish(status);
        sleep_for(kScanPeriodMs);
    }
}

void GroveWorker::run_env(Status& status) {
    const auto bus = i2c_bus();
    if (bus.empty()) {
        status.failed = true;
        status.text = "No /dev/i2c-* bus: enable I2C (dtparam=i2c_arm=on)";
        publish(status);
        return;
    }

    std::unique_ptr<i2c::Device> sht;
    ShtKind sht_kind = ShtKind::None;
    std::unique_ptr<i2c::Device> baro;
    BaroKind baro_kind = BaroKind::None;
    model::units::Bmp280Calibration bmp_calibration;
    model::units::Qmp6988Calibration qmp_calibration;
    unsigned int failures = 0;

    const auto find_sensors = [&]() {
        std::string error;
        if (sht_kind == ShtKind::None) {
            for (const uint8_t address : {0x44, 0x45}) {
                auto device = i2c::Device::open(bus, address, error);
                uint16_t first = 0;
                uint16_t second = 0;
                if (!device) {
                    continue;
                }
                if (read_sht_words(*device, kSht3xMeasure, sizeof(kSht3xMeasure), 20, first, second)) {
                    sht_kind = ShtKind::Sht3x;
                }
                else if (read_sht_words(*device, kSht4xMeasure, sizeof(kSht4xMeasure), 10, first, second)) {
                    sht_kind = ShtKind::Sht4x;
                }
                if (sht_kind != ShtKind::None) {
                    sht = std::move(device);
                    break;
                }
            }
        }
        if (baro_kind == BaroKind::None) {
            for (const uint8_t address : {0x70, 0x56}) {
                auto device = i2c::Device::open(bus, address, error);
                uint8_t id = 0;
                if (!device || !device->read_byte(0xD1, id) || id != 0x5C) {
                    continue;
                }
                uint8_t otp[25]{};
                device->write_byte(0xE0, 0xE6); /* soft reset */
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                if (!device->read(0xA0, otp, sizeof(otp))) {
                    continue;
                }
                qmp_calibration = model::units::Qmp6988Calibration::from_registers(otp);
                device->write_byte(0xF1, 0x02);             /* IIR filter 4 */
                device->write_byte(0xF4, (1 << 5) | (4 << 2) | 3); /* T x1, P x8, normal mode */
                baro_kind = BaroKind::Qmp6988;
                baro = std::move(device);
                break;
            }
        }
        if (baro_kind == BaroKind::None) {
            for (const uint8_t address : {0x76, 0x77}) {
                auto device = i2c::Device::open(bus, address, error);
                uint8_t id = 0;
                if (!device || !device->read_byte(0xD0, id) || (id != 0x58 && id != 0x60)) {
                    continue;
                }
                uint8_t trimming[24]{};
                if (!device->read(0x88, trimming, sizeof(trimming))) {
                    continue;
                }
                bmp_calibration = model::units::Bmp280Calibration::from_registers(trimming);
                device->write_byte(0xF5, 0x10);                   /* 0.5 ms standby, IIR filter 16 */
                device->write_byte(0xF4, (1 << 5) | (3 << 2) | 3); /* T x1, P x4, normal mode */
                baro_kind = BaroKind::Bmp280;
                baro = std::move(device);
                break;
            }
        }

        std::string sensors;
        if (sht) {
            sensors = std::string(sht_kind == ShtKind::Sht3x ? "SHT3x " : "SHT4x ") + hex_address(sht->address());
        }
        if (baro) {
            sensors += (sensors.empty() ? "" : ", ") +
                       std::string(baro_kind == BaroKind::Qmp6988 ? "QMP6988 " : "BMP280 ") +
                       hex_address(baro->address());
        }
        status.sensors = sensors;
    };

    status.text = "Looking for an ENV unit on " + bus + "...";
    publish(status);
    auto next_search = Clock::now();

    while (!cancelled()) {
        if ((!sht || !baro) && Clock::now() >= next_search) {
            find_sensors();
            next_search = Clock::now() + std::chrono::milliseconds(kEnvSearchPeriodMs);
        }
        if (!sht && !baro) {
            status.running = false;
            status.text = "No ENV unit on " + bus + " (SHT3x/4x 0x44, QMP6988 0x70, BMP280 0x76)";
            publish(status);
            sleep_for(kEnvSearchPeriodMs);
            continue;
        }

        bool ok = true;
        if (sht) {
            uint16_t raw_t = 0;
            uint16_t raw_h = 0;
            const bool sht3x = sht_kind == ShtKind::Sht3x;
            if (read_sht_words(*sht,
                               sht3x ? kSht3xMeasure : kSht4xMeasure,
                               sht3x ? sizeof(kSht3xMeasure) : sizeof(kSht4xMeasure),
                               sht3x ? 20 : 10,
                               raw_t,
                               raw_h)) {
                status.temperature_valid = true;
                status.temperature_c = model::units::sht_temperature_c(raw_t);
                status.humidity_valid = true;
                status.humidity = sht3x ? model::units::sht3x_humidity(raw_h) : model::units::sht4x_humidity(raw_h);
            }
            else {
                ok = false;
            }
        }
        if (baro) {
            uint8_t data[6]{};
            if (baro->read(0xF7, data, sizeof(data))) {
                float temperature = 0.0F;
                float pressure = 0.0F;
                bool valid = true;
                if (baro_kind == BaroKind::Qmp6988) {
                    const uint32_t raw_p = (static_cast<uint32_t>(data[0]) << 16) | (data[1] << 8) | data[2];
                    const uint32_t raw_t = (static_cast<uint32_t>(data[3]) << 16) | (data[4] << 8) | data[5];
                    model::units::qmp6988_compensate(qmp_calibration, raw_t, raw_p, temperature, pressure);
                }
                else {
                    const int32_t adc_p = (data[0] << 12) | (data[1] << 4) | (data[2] >> 4);
                    const int32_t adc_t = (data[3] << 12) | (data[4] << 4) | (data[5] >> 4);
                    valid = model::units::bmp280_compensate(bmp_calibration, adc_t, adc_p, temperature, pressure);
                }
                status.pressure_valid = valid;
                status.pressure_hpa = pressure / 100.0F;
                status.baro_temperature_valid = valid;
                status.baro_temperature_c = temperature;
            }
            else {
                ok = false;
            }
        }

        if (ok) {
            failures = 0;
            ++status.samples;
            status.running = true;
            status.text = status.sensors + " on " + bus;
        }
        else if (++failures >= 3) {
            /* Unplugged: forget the sensors and search again. */
            sht.reset();
            baro.reset();
            sht_kind = ShtKind::None;
            baro_kind = BaroKind::None;
            status.temperature_valid = false;
            status.humidity_valid = false;
            status.pressure_valid = false;
            status.baro_temperature_valid = false;
            failures = 0;
            next_search = Clock::now();
        }
        publish(status);
        sleep_for(kEnvPeriodMs);
    }
}

#if ZEROSUB_HAVE_GROVE

void GroveWorker::run_uart(Status& status) {
    const auto& path = config_.uart_device;
    if (path.empty()) {
        status.failed = true;
        status.text = "Set [units] uart_device in zerosub.conf";
        publish(status);
        return;
    }
    if (!std::filesystem::exists(path)) {
        status.failed = true;
        status.text = "No " + path + ": set enable_uart=1 in config.txt";
        publish(status);
        return;
    }
    if (uart_has_console(path)) {
        status.failed = true;
        status.text = "A serial console runs on " + path + ": turn it off first";
        publish(status);
        return;
    }
    const int fd = ::open(path.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        status.failed = true;
        status.text = path + ": " + std::strerror(errno);
        publish(status);
        return;
    }

    const auto apply_baud = [&](uint32_t baud) {
        struct termios2 settings;
        std::memset(&settings, 0, sizeof(settings));
        if (::ioctl(fd, TCGETS2, &settings) < 0) {
            return false;
        }
        settings.c_iflag = 0;
        settings.c_oflag = 0;
        settings.c_lflag = 0;
        settings.c_cflag &= ~(CBAUD | CSIZE | PARENB | CSTOPB | CRTSCTS);
        settings.c_cflag |= BOTHER | CS8 | CLOCAL | CREAD;
        settings.c_ispeed = baud;
        settings.c_ospeed = baud;
        if (::ioctl(fd, TCSETS2, &settings) < 0) {
            return false;
        }
        ::ioctl(fd, TCFLSH, TCIFLUSH);
        return true;
    };

    uint32_t seen_serial = ~0U;
    std::string line;
    std::string nmea;
    std::size_t hex_count = 0;
    auto last_publish = Clock::now();
    bool dirty = true;

    const auto push_line = [&](std::string text) {
        status.lines.push_back(std::move(text));
        if (status.lines.size() > kMaxLines) {
            status.lines.erase(status.lines.begin());
        }
    };

    status.running = true;
    while (!cancelled()) {
        {
            std::lock_guard<std::mutex> lock(command_mutex_);
            if (command_serial_ != seen_serial) {
                seen_serial = command_serial_;
                if (wanted_baud_ != status.baud) {
                    status.baud = wanted_baud_;
                    if (!apply_baud(status.baud)) {
                        status.text = path + ": cannot set " + std::to_string(status.baud) + " baud";
                    }
                }
                if (wanted_hex_ != status.hex || clear_requested_) {
                    status.hex = wanted_hex_;
                    status.lines.clear();
                    line.clear();
                    hex_count = 0;
                }
                if (clear_requested_) {
                    status.bytes = 0;
                    status.gps = model::units::GpsFix{};
                    clear_requested_ = false;
                }
                dirty = true;
            }
        }

        pollfd descriptor{};
        descriptor.fd = fd;
        descriptor.events = POLLIN;
        if (::poll(&descriptor, 1, 20) > 0) {
            unsigned char buffer[256];
            const ssize_t count = ::read(fd, buffer, sizeof(buffer));
            if (count > 0) {
                status.bytes += static_cast<uint64_t>(count);
                for (ssize_t index = 0; index < count; ++index) {
                    const unsigned char byte = buffer[index];
                    /* NMEA is assembled separately, so the GPS summary works in hex mode too. */
                    if (byte == '\n') {
                        model::units::nmea_parse(nmea, status.gps);
                        nmea.clear();
                    }
                    else if (byte != '\r' && nmea.size() < 120) {
                        nmea.push_back(static_cast<char>(byte));
                    }

                    if (status.hex) {
                        char text[4];
                        std::snprintf(text, sizeof(text), hex_count == 0 ? "%02X" : " %02X", byte);
                        line += text;
                        if (++hex_count == kHexLineBytes) {
                            push_line(std::move(line));
                            line.clear();
                            hex_count = 0;
                        }
                    }
                    else if (byte == '\n') {
                        push_line(std::move(line));
                        line.clear();
                    }
                    else if (byte != '\r') {
                        line.push_back(std::isprint(byte) ? static_cast<char>(byte) : '.');
                        if (line.size() >= kTextLineChars) {
                            push_line(std::move(line));
                            line.clear();
                        }
                    }
                }
                dirty = true;
            }
        }

        if (dirty && Clock::now() - last_publish >= std::chrono::milliseconds(kPublishPeriodMs)) {
            Status snapshot = status;
            if (!line.empty()) {
                snapshot.lines.push_back(line);
            }
            snapshot.text = path + "  " + std::to_string(status.baud) + " baud  " + std::to_string(status.bytes) +
                            " bytes";
            publish(snapshot);
            last_publish = Clock::now();
            dirty = false;
        }
    }
    ::close(fd);
}

#else

void GroveWorker::run_uart(Status&) {}

#endif

void GroveWorker::run_gpio(Status& status) {
    std::array<gpio::PinFunctionSnapshot, 2> snapshots;
    std::array<std::unique_ptr<gpio::InputLine>, 2> inputs;
    std::array<std::unique_ptr<gpio::OutputLine>, 2> outputs;
    for (std::size_t index = 0; index < 2; ++index) {
        std::string error;
        snapshots[index].capture(config_.gpio_pins[index], error);
    }

    uint32_t seen_serial = ~0U;
    auto last_publish = Clock::now();
    bool dirty = true;

    while (!cancelled()) {
        {
            std::lock_guard<std::mutex> lock(command_mutex_);
            if (command_serial_ != seen_serial) {
                seen_serial = command_serial_;
                for (std::size_t index = 0; index < 2; ++index) {
                    auto& pin = status.pins[index];
                    const bool changed = !pin.ok || pin.mode != wanted_pin_modes_[index] ||
                                         pin.bias != wanted_biases_[index];
                    if (!changed) {
                        continue;
                    }
                    pin.mode = wanted_pin_modes_[index];
                    pin.bias = wanted_biases_[index];
                    inputs[index].reset();
                    outputs[index].reset();
                    pin.error.clear();
                    if (pin.mode == PinMode::Input) {
                        inputs[index] =
                            gpio::InputLine::request(config_.gpio_chip, pin.gpio, pin.error, pin.bias);
                        pin.ok = inputs[index] != nullptr;
                        pin.level = pin.ok && inputs[index]->active();
                        pin.edges = 0;
                    }
                    else {
                        const bool high = pin.mode == PinMode::OutputHigh;
                        outputs[index] = gpio::OutputLine::request(config_.gpio_chip, pin.gpio, high, pin.error);
                        pin.ok = outputs[index] != nullptr;
                        pin.level = high;
                    }
                }
                dirty = true;
            }
        }

        for (std::size_t index = 0; index < 2; ++index) {
            auto& pin = status.pins[index];
            if (!inputs[index]) {
                continue;
            }
            const bool level = inputs[index]->active();
            if (level != pin.level) {
                pin.level = level;
                ++pin.edges;
                dirty = true;
            }
        }

        const bool any_ok = status.pins[0].ok || status.pins[1].ok;
        status.running = any_ok;
        status.failed = !any_ok;
        if (dirty && Clock::now() - last_publish >= std::chrono::milliseconds(20)) {
            status.text = any_ok ? "Grove yellow = G" + std::to_string(config_.gpio_pins[0]) + ", white = G" +
                                       std::to_string(config_.gpio_pins[1])
                                 : status.pins[0].error;
            publish(status);
            last_publish = Clock::now();
            dirty = false;
        }
        sleep_for(kGpioPollMs);
    }

    /* Let go of the lines first, then give the pins back their UART function. */
    for (std::size_t index = 0; index < 2; ++index) {
        inputs[index].reset();
        outputs[index].reset();
        snapshots[index].restore();
    }
}

} // namespace platform

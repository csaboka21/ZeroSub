/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "gpio_line.h"
#include "units/m5_units.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace platform {

/*
 * The CardputerZero's Grove (HY2.0-4P) port. Its yellow / white pins are
 * either I2C1 (G2 SDA / G3 SCL) or the UART (G14 TXD / G15 RXD), chosen by
 * the I2C/UART_SW line on G4: high selects I2C, low (the default) the UART.
 */
struct GroveConfig {
    std::string gpio_chip{"/dev/gpiochip0"};
    /* G4. Negative: leave the switch alone. */
    int switch_gpio{4};
    /* Empty: /dev/i2c-1, or the first bus if that is missing. */
    std::string i2c_device;
    std::string uart_device{"/dev/serial0"};
    /* The UART pins, used as plain GPIOs by the GPIO page: yellow, then white. */
    std::array<unsigned int, 2> gpio_pins{14, 15};
};

/*
 * Tests M5Stack units on the Grove port from a thread of its own, in one of
 * four modes: scan I2C, read an ENV unit, show what arrives on the UART, or
 * drive / watch the two signal pins as GPIOs. The mode is fixed at start;
 * stopping is the destructor, which puts the switch and the pins back.
 */
class GroveWorker {
public:
    enum class Mode { Scan, Env, Uart, Gpio };
    enum class PinMode { Input, OutputLow, OutputHigh };
    using Bias = gpio::InputLine::Bias;

    struct ScanEntry {
        uint8_t address{0};
        /* A kernel driver owns the address, so it was not probed. */
        bool busy{false};
    };

    struct PinStatus {
        unsigned int gpio{0};
        PinMode mode{PinMode::Input};
        Bias bias{Bias::PullUp};
        bool ok{false};
        bool level{false};
        /* Level changes seen while an input. */
        uint32_t edges{0};
        std::string error;
    };

    struct Status {
        /* False until set up, and after a failure; `text` then says why. */
        bool running{false};
        bool failed{false};
        /* One line for the page: bus, device, what was found. */
        std::string text;
        /* How the Grove 5V supply stands, if the app can tell. */
        std::string power;

        /* Scan */
        std::vector<ScanEntry> found;
        uint32_t scans{0};

        /* Env */
        std::string sensors;
        bool temperature_valid{false};
        float temperature_c{0.0F};
        bool humidity_valid{false};
        float humidity{0.0F};
        bool pressure_valid{false};
        float pressure_hpa{0.0F};
        bool baro_temperature_valid{false};
        float baro_temperature_c{0.0F};
        uint32_t samples{0};

        /* Uart */
        uint32_t baud{0};
        bool hex{false};
        uint64_t bytes{0};
        /* The most recent lines, oldest first; the last one may still be growing. */
        std::vector<std::string> lines;
        model::units::GpsFix gps;

        /* Gpio */
        std::array<PinStatus, 2> pins{};
    };

    static constexpr std::size_t kMaxLines = 32;

    static std::unique_ptr<GroveWorker> start(const GroveConfig& config, Mode mode);

    ~GroveWorker();
    GroveWorker(const GroveWorker&) = delete;
    GroveWorker& operator=(const GroveWorker&) = delete;

    Mode mode() const;
    /* Changes whenever the status does. */
    uint32_t revision() const;
    Status status() const;

    /* Uart. Take effect on the worker thread. */
    void set_baud(uint32_t baud);
    void set_hex(bool hex);
    void clear();

    /* Gpio: pin 0 is yellow, 1 is white. */
    void set_pin(std::size_t index, PinMode mode, Bias bias);

private:
    GroveWorker(const GroveConfig& config, Mode mode);

    void run();
    void run_scan(Status& status);
    void run_env(Status& status);
    void run_uart(Status& status);
    void run_gpio(Status& status);

    void publish(const Status& status);
    bool cancelled() const;
    bool sleep_for(unsigned int duration_ms) const;
    std::string i2c_bus() const;

    const GroveConfig config_;
    const Mode mode_;
    std::atomic<bool> cancel_{false};
    std::atomic<uint32_t> revision_{0};
    mutable std::mutex mutex_;
    Status status_;

    /* Requests from the UI thread, read by the worker. */
    std::mutex command_mutex_;
    uint32_t wanted_baud_{9600};
    bool wanted_hex_{false};
    bool clear_requested_{false};
    std::array<PinMode, 2> wanted_pin_modes_{PinMode::Input, PinMode::Input};
    std::array<Bias, 2> wanted_biases_{Bias::PullUp, Bias::PullUp};
    uint32_t command_serial_{0};

    std::thread thread_;
};

} // namespace platform

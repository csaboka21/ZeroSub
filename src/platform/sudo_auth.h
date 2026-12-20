/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <atomic>
#include <chrono>
#include <string>
#include <vector>

/*
 * Root access for the few actions that need it (loading the NFC SPI overlay,
 * installing .deb files from Web Files).
 *
 * The app does not install a sudoers rule. As root it runs the command
 * directly; otherwise through `sudo -n`, which works only where the user may
 * use sudo without a password and fails instead of asking. Where sudo wants a
 * password, a page may ask the user for it and hand it over with
 * offer_password(): the next run_as_root() then feeds it to `sudo -S` and
 * forgets it. It is only ever held in memory.
 *
 * In a sandbox that sets no_new_privs (bubblewrap does, e.g. Gh0st OS with an
 * app's Isolation on) sudo can never gain root, so the command is refused up
 * front with an explanation instead of a confusing sudo error.
 */
namespace platform::sudo_auth {

/* True when the process runs with no_new_privs (NoNewPrivs: 1 in /proc/self/status). */
bool sandboxed();

/*
 * Fills `prefix` with what goes in front of a command's argv to run it as
 * root: nothing when already root, otherwise `sudo -n --`. Returns false with
 * `error` when root cannot be had at all (inside a sandbox).
 */
bool root_command_prefix(std::vector<std::string>& prefix, std::string& error);

/* Keeps `password` for the next run_as_root(), which uses it once. The argument is wiped. */
void offer_password(std::string& password);
/* True while an offered password waits to be used. */
bool password_offered();
/* Wipes an offered password that was not used. */
void forget_password();

struct RootRun {
    enum class Result {
        Ok,
        /* The command ran and failed; `output` says why. */
        Failed,
        /* sudo wants a password and none was offered. */
        NeedsPassword,
        /* sudo refused the offered password. */
        WrongPassword,
        /* Root cannot be had, or the command could not be started; `output` says why. */
        Refused,
        TimedOut,
        Cancelled,
    };
    Result result{Result::Refused};
    int exit_code{-1};
    /* What the command (and sudo) printed, on one line. */
    std::string output;
};

/*
 * Runs `command` (an absolute path and its arguments) as root and waits for
 * it, at most `timeout`; `cancel`, when given, stops the wait early.
 */
RootRun run_as_root(const std::vector<std::string>& command,
                    std::chrono::milliseconds timeout,
                    const std::atomic<bool>* cancel = nullptr);

} // namespace platform::sudo_auth

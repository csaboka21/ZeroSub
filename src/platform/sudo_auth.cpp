/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "sudo_auth.h"

#include <algorithm>
#include <fstream>
#include <mutex>
#include <thread>

#if !defined(_WIN32)
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;
#endif

namespace platform::sudo_auth {
namespace {

constexpr const char* kSudo = "/usr/bin/sudo";
constexpr std::size_t kMaxOutput = 1024;

std::mutex password_mutex;
std::string offered_password;

void wipe(std::string& text) {
    std::fill(text.begin(), text.end(), '\0');
    text.clear();
}

/* Takes the offered password, if any, leaving none behind. */
bool take_password(std::string& password) {
    std::lock_guard<std::mutex> lock(password_mutex);
    if (offered_password.empty()) {
        return false;
    }
    password.swap(offered_password);
    wipe(offered_password);
    return true;
}

bool contains(const std::string& text, const char* part) {
    return text.find(part) != std::string::npos;
}

/* Several lines into one, without the trailing newline. */
std::string one_line(std::string text) {
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) {
        text.pop_back();
    }
    for (char& c : text) {
        if (c == '\n' || c == '\r') {
            c = ' ';
        }
    }
    return text;
}

} // namespace

bool sandboxed() {
#if defined(_WIN32)
    return false;
#else
    std::ifstream status("/proc/self/status");
    std::string line;
    while (std::getline(status, line)) {
        if (line.rfind("NoNewPrivs:", 0) == 0) {
            return line.find('1', 11) != std::string::npos;
        }
    }
    return false;
#endif
}

bool root_command_prefix(std::vector<std::string>& prefix, std::string& error) {
    prefix.clear();
#if defined(_WIN32)
    (void)error;
    return true;
#else
    if (::geteuid() == 0) {
        return true;
    }
    if (sandboxed()) {
        error = "ZeroSub runs in a sandbox, where sudo cannot get root "
                "(on Gh0st OS: Settings > Apps > ZeroSub, turn Isolation off)";
        return false;
    }
    prefix = {kSudo, "-n", "--"};
    return true;
#endif
}

void offer_password(std::string& password) {
    std::lock_guard<std::mutex> lock(password_mutex);
    wipe(offered_password);
    offered_password.swap(password);
    wipe(password);
}

bool password_offered() {
    std::lock_guard<std::mutex> lock(password_mutex);
    return !offered_password.empty();
}

void forget_password() {
    std::lock_guard<std::mutex> lock(password_mutex);
    wipe(offered_password);
}

RootRun run_as_root(const std::vector<std::string>& command,
                    std::chrono::milliseconds timeout,
                    const std::atomic<bool>* cancel) {
    RootRun run;
#if defined(_WIN32)
    (void)command;
    (void)timeout;
    (void)cancel;
    run.output = "not supported on this system";
    return run;
#else
    std::string password;
    std::vector<std::string> args;
    if (::geteuid() != 0) {
        if (sandboxed()) {
            forget_password();
            run.output = "ZeroSub runs in a sandbox, where sudo cannot get root "
                         "(on Gh0st OS: Settings > Apps > ZeroSub, turn Isolation off)";
            return run;
        }
        if (take_password(password)) {
            /* -k: ask even if a timestamp is cached, so the password is always read from stdin. */
            args = {kSudo, "-S", "-k", "-p", "", "--"};
        }
        else {
            args = {kSudo, "-n", "--"};
        }
    }
    args.insert(args.end(), command.begin(), command.end());
    std::vector<char*> argv;
    for (auto& arg : args) {
        argv.push_back(&arg[0]);
    }
    argv.push_back(nullptr);

    int input[2] = {-1, -1};
    int output[2] = {-1, -1};
    if (::pipe2(input, O_CLOEXEC) != 0) {
        wipe(password);
        run.output = std::string("could not create a pipe: ") + std::strerror(errno);
        return run;
    }
    if (::pipe2(output, O_CLOEXEC) != 0) {
        ::close(input[0]);
        ::close(input[1]);
        wipe(password);
        run.output = std::string("could not create a pipe: ") + std::strerror(errno);
        return run;
    }

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, input[0], STDIN_FILENO);
    posix_spawn_file_actions_adddup2(&actions, output[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, output[1], STDERR_FILENO);
    pid_t child = -1;
    const int spawned = ::posix_spawn(&child, argv[0], &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    ::close(input[0]);
    ::close(output[1]);
    if (spawned != 0) {
        ::close(input[1]);
        ::close(output[0]);
        wipe(password);
        run.output = std::string("could not run ") + argv[0] + ": " + std::strerror(spawned);
        return run;
    }

    /* The password goes in, then end of input: sudo stops asking instead of waiting. */
    if (!password.empty()) {
        password.push_back('\n');
        std::size_t written = 0;
        while (written < password.size()) {
            const ssize_t count = ::write(input[1], password.data() + written, password.size() - written);
            if (count < 0 && errno == EINTR) {
                continue;
            }
            if (count <= 0) {
                break;
            }
            written += static_cast<std::size_t>(count);
        }
        wipe(password);
    }
    ::close(input[1]);

    ::fcntl(output[0], F_SETFL, ::fcntl(output[0], F_GETFL) | O_NONBLOCK);
    std::string text;
    auto drain = [&]() {
        char buffer[256];
        ssize_t count = 0;
        while ((count = ::read(output[0], buffer, sizeof(buffer))) > 0) {
            if (text.size() < kMaxOutput) {
                text.append(buffer, static_cast<std::size_t>(count));
            }
        }
    };

    const auto deadline = std::chrono::steady_clock::now() + timeout;
    int status = 0;
    for (;;) {
        drain();
        const pid_t result = ::waitpid(child, &status, WNOHANG);
        if (result == child) {
            break;
        }
        const bool gone = result < 0 && errno != EINTR;
        const bool cancelled = cancel && cancel->load();
        if (gone || cancelled || std::chrono::steady_clock::now() >= deadline) {
            if (!gone) {
                ::kill(child, SIGKILL);
                ::waitpid(child, &status, 0);
            }
            ::close(output[0]);
            run.result = cancelled ? RootRun::Result::Cancelled : RootRun::Result::TimedOut;
            run.output = one_line(text);
            return run;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    drain();
    ::close(output[0]);

    run.output = one_line(text);
    run.exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    if (run.exit_code == 0) {
        run.result = RootRun::Result::Ok;
    }
    else if (contains(run.output, "incorrect password") || contains(run.output, "Sorry, try again") ||
             contains(run.output, "no password was provided")) {
        run.result = RootRun::Result::WrongPassword;
    }
    else if (contains(run.output, "password is required") || contains(run.output, "terminal is required") ||
             contains(run.output, "askpass")) {
        run.result = RootRun::Result::NeedsPassword;
    }
    else {
        run.result = RootRun::Result::Failed;
    }
    return run;
#endif
}

} // namespace platform::sudo_auth

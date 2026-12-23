// Log to /config/HolyLauncher/log.txt. Each line is flushed so a crash keeps it.
#pragma once

namespace ltnx::log {

// Opens the log (creating the folder). Rotates it to log.old.txt past 256 KB.
void open();
void close();
void write(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

}  // namespace ltnx::log

#define LOG(...) ::ltnx::log::write(__VA_ARGS__)

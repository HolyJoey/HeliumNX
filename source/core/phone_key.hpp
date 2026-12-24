// Typing the SteamGridDB key on a phone: a page on the home network, served by the console for as long
// as the QR code to it is on the screen. Its address has a random part, new every time, and it can do
// one thing: take a key. The key is never sent back, shown or logged.
#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace ltnx {

class PhoneKey {
public:
    ~PhoneKey() { stop(); }
    void start(std::function<void()> threadSetup);
    void stop();
    bool running() const { return worker_.joinable(); }
    // "http://192.168.1.42:8090/k3v9x2m7qa". Empty until it is ready, or when the console is offline (no ip).
    std::string url(const std::string& ip) const;
    // The key that came in, once.
    bool take(std::string& key);

private:
    void work();
    std::thread worker_;
    std::atomic<bool> stop_ {false};
    std::atomic<int> port_ {0};  // 0 = not listening
    std::string token_;
    std::mutex mutex_;
    std::string key_;
};

// How much of a request there has to be: 0 = more is coming, -1 = not one we take, else its full size.
int phoneRequestSize(std::string_view request);
// The answer to a whole request, headers and all. key: set when a right one was sent.
std::string phoneAnswer(std::string_view request, const std::string& token, std::string& key);

}  // namespace ltnx

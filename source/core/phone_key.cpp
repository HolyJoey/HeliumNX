#include "core/phone_key.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <utility>
#include <vector>

#ifdef __SWITCH__
#include <switch.h>
#else
#include <random>
#endif

#include "core/http.hpp"
#include "core/log.hpp"
#include "core/steamgrid.hpp"

namespace ltnx {
namespace {

constexpr int kFirstPort = 8090, kPorts = 5;
constexpr size_t kMaxRequest = 8192, kMaxBody = 512, kMaxClients = 6;
constexpr int kClientSeconds = 10;

constexpr const char* kPageTop =
    "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
    "<title>HolyLauncher</title><style>"
    "body{margin:0;background:#0c0e13;color:#fff;font:17px/1.5 system-ui,sans-serif}main{max-width:26rem;margin:0 auto;padding:2.5rem 1.25rem}"
    "h1{font-size:1.6rem;line-height:1.25;margin:0 0 1.25rem}ol{padding-left:1.25rem;margin:0 0 1.5rem}li{margin:.4rem 0}a{color:#9cc4ff}"
    "label{display:block;font-weight:600;margin-bottom:.4rem}"
    "input,button{box-sizing:border-box;width:100%;font:inherit;padding:.85rem 1rem;border-radius:12px;border:1px solid #4a5060}"
    "input{background:#171a22;color:#fff}button{margin-top:.75rem;background:#fff;color:#14161c;font-weight:600;border:0}"
    ".bad{color:#ffb4a8}</style></head><body><main>";
constexpr const char* kPageEnd = "</main></body></html>";

std::string page(const std::string& token, bool wrong) {
    std::string s = kPageTop;
    s += "<h1>Your SteamGridDB key</h1><ol>"
         "<li>Open <a href=\"https://www.steamgriddb.com/profile/preferences/api\" target=\"_blank\" rel=\"noopener noreferrer\">your API page on SteamGridDB</a> and sign in. It is free.</li>"
         "<li>Copy the key there.</li><li>Come back here and paste it.</li></ol>";
    if (wrong) s += "<p class=\"bad\">That is not a key. A key is 32 letters and digits.</p>";
    s += "<form method=\"post\" action=\"/" + token + "\"><label for=\"key\">Key</label>"
         "<input id=\"key\" name=\"key\" autocomplete=\"off\" autocapitalize=\"off\" autocorrect=\"off\" spellcheck=\"false\" maxlength=\"100\" required>"
         "<button>Send to the Switch</button></form>";
    return s + kPageEnd;
}

std::string reply(const char* status, const std::string& body) {
    return std::string("HTTP/1.1 ") + status + "\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " + std::to_string(body.size()) +
           "\r\nConnection: close\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nX-Content-Type-Options: nosniff\r\n"
           "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; form-action 'self'; frame-ancestors 'none'; base-uri 'none'\r\n\r\n" + body;
}

std::string message(const char* title, const char* text) {
    return std::string(kPageTop) + "<h1>" + title + "</h1><p>" + text + "</p>" + kPageEnd;
}

// The value of a header, by its name in small letters. False if it is not there.
bool header(std::string_view head, std::string_view name, std::string& value) {
    size_t at = head.find("\r\n");
    while (at != std::string_view::npos) {
        at += 2;
        const size_t end = head.find("\r\n", at);
        const std::string_view line = head.substr(at, end == std::string_view::npos ? end : end - at);
        const size_t colon = line.find(':');
        if (colon == name.size() && std::equal(name.begin(), name.end(), line.begin(), [](char a, char b) { return a == (b >= 'A' && b <= 'Z' ? char(b + 32) : b); })) {
            value = line.substr(colon + 1);
            value.erase(0, value.find_first_not_of(" \t"));
            value.erase(value.find_last_not_of(" \t") + 1);
            return true;
        }
        at = end;
    }
    return false;
}

// "key=ab+c%31" to "ab c1".
std::string formValue(std::string_view body, std::string_view name) {
    while (!body.empty()) {
        const size_t end = std::min(body.find('&'), body.size());
        const std::string_view part = body.substr(0, end);
        if (part.size() > name.size() && part.starts_with(name) && part[name.size()] == '=') {
            std::string out;
            for (size_t i = name.size() + 1; i < part.size(); ++i) {
                if (part[i] == '%' && i + 2 < part.size()) {
                    const char hex[3] {part[i + 1], part[i + 2], 0};
                    out += char(std::strtol(hex, nullptr, 16));
                    i += 2;
                } else out += part[i] == '+' ? ' ' : part[i];
            }
            return out;
        }
        body.remove_prefix(std::min(end + 1, body.size()));
    }
    return {};
}

std::string randomToken() {
    constexpr std::string_view letters = "abcdefghijkmnpqrstuvwxyz23456789";  // 32: none that look alike
    uint8_t bytes[10];
#ifdef __SWITCH__
    randomGet(bytes, sizeof bytes);
#else
    std::random_device source;
    for (uint8_t& b : bytes) b = uint8_t(source());
#endif
    std::string s;
    for (const uint8_t b : bytes) s += letters[b % letters.size()];
    return s;
}

int listenOn(int port) {
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    const int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    sockaddr_in a {};
    a.sin_family = AF_INET;
    a.sin_port = htons(uint16_t(port));
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0 && listen(fd, int(kMaxClients)) == 0 && fcntl(fd, F_SETFL, O_NONBLOCK) == 0) return fd;
    close(fd);
    return -1;
}

struct Client {
    int fd;
    std::chrono::steady_clock::time_point until;
    std::string in, out;
    size_t sent = 0;
};

}  // namespace

int phoneRequestSize(std::string_view request) {
    const size_t end = request.find("\r\n\r\n");
    if (end == std::string_view::npos) return request.size() >= kMaxRequest ? -1 : 0;
    std::string length;
    size_t body = 0;
    if (header(request.substr(0, end), "content-length", length)) {
        if (length.empty() || length.size() > 4 || length.find_first_not_of("0123456789") != std::string::npos) return -1;
        body = size_t(std::atoi(length.c_str()));
    }
    if (body > kMaxBody || end + 4 + body > kMaxRequest) return -1;
    return request.size() >= end + 4 + body ? int(end + 4 + body) : 0;
}

std::string phoneAnswer(std::string_view request, const std::string& token, std::string& key) {
    key.clear();
    const std::string_view line = request.substr(0, request.find("\r\n"));
    const size_t a = line.find(' '), b = a == std::string_view::npos ? a : line.find(' ', a + 1);
    if (b == std::string_view::npos) return reply("400 Bad Request", message("That did not work", "Scan the code on the Switch again."));
    const std::string_view method = line.substr(0, a), path = line.substr(a + 1, b - a - 1);
    if (token.empty() || path != "/" + token)
        return reply("404 Not Found", message("This page is gone", "Scan the code that is on the Switch now."));
    if (method == "GET") return reply("200 OK", page(token, false));
    if (method != "POST") return reply("405 Method Not Allowed", message("That did not work", "Scan the code on the Switch again."));
    const size_t head = request.find("\r\n\r\n");
    key = cleanSteamGridKey(formValue(head == std::string_view::npos ? std::string_view() : request.substr(head + 4), "key"));
    if (key.empty()) return reply("200 OK", page(token, true));
    return reply("200 OK", message("Sent", "Your Switch has the key now. You can close this page."));
}

void PhoneKey::start(std::function<void()> threadSetup) {
    stop();
    stop_ = false;
    token_ = randomToken();
    worker_ = std::thread([this, setup = std::move(threadSetup)] {
        if (setup) setup();
        work();
    });
}

void PhoneKey::stop() {
    stop_ = true;
    if (worker_.joinable()) worker_.join();
    port_ = 0;
    const std::lock_guard lock(mutex_);
    key_.clear();
}

std::string PhoneKey::url(const std::string& ip) const {
    const int port = port_;
    if (!port || ip.empty()) return {};
    return "http://" + ip + ":" + std::to_string(port) + "/" + token_;
}

bool PhoneKey::take(std::string& key) {
    const std::lock_guard lock(mutex_);
    if (key_.empty()) return false;
    key = std::exchange(key_, {});
    return true;
}

void PhoneKey::work() {
    using Clock = std::chrono::steady_clock;
    const http::Session network;  // the sockets are open for as long as this lives
    int server = -1;
    std::vector<Client> clients;
    auto drop = [&] {
        for (const Client& c : clients) close(c.fd);
        clients.clear();
        if (server >= 0) close(server);
        server = -1;
        port_ = 0;
    };
    while (!stop_) {
        if (server < 0) {  // the first time, and after sleep
            for (int i = 0; i < kPorts && server < 0; ++i)
                if ((server = listenOn(kFirstPort + i)) >= 0) port_ = kFirstPort + i;
            if (server < 0) {
                for (int i = 0; i < 10 && !stop_; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
                continue;
            }
            LOG("phone key: the page is open");  // never its address
        }
        std::vector<pollfd> fds {{server, POLLIN, 0}};
        for (const Client& c : clients) fds.push_back({c.fd, short(c.out.empty() ? POLLIN : POLLOUT), 0});
        if (poll(fds.data(), nfds_t(fds.size()), 200) < 0) {
            if (errno == EINTR) continue;
            drop();
            continue;
        }
        if (fds[0].revents & (POLLERR | POLLNVAL | POLLHUP)) {
            drop();
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            continue;
        }
        for (size_t i = clients.size(); i-- > 0;) {
            Client& c = clients[i];
            const int events = fds[i + 1].revents;
            bool done = Clock::now() > c.until || (events & (POLLERR | POLLNVAL));
            if (!done && c.out.empty() && (events & (POLLIN | POLLHUP))) {
                char buffer[2048];
                const auto n = recv(c.fd, buffer, sizeof buffer, 0);
                if (n > 0) {
                    c.in.append(buffer, size_t(n));
                    const int size = phoneRequestSize(c.in);
                    if (size < 0) done = true;
                    else if (size > 0) {
                        std::string key;
                        c.out = phoneAnswer(std::string_view(c.in).substr(0, size_t(size)), token_, key);
                        if (!key.empty()) {
                            const std::lock_guard lock(mutex_);
                            key_ = std::move(key);
                        }
                    }
                } else done = n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK);
            } else if (!done && !c.out.empty() && (events & (POLLOUT | POLLHUP))) {
                const auto n = send(c.fd, c.out.data() + c.sent, c.out.size() - c.sent, MSG_NOSIGNAL);
                if (n > 0) c.sent += size_t(n);
                else done = errno != EAGAIN && errno != EWOULDBLOCK;
                if (c.sent == c.out.size()) shutdown(c.fd, SHUT_WR), done = true;
            }
            if (done) {
                close(c.fd);
                clients.erase(clients.begin() + std::ptrdiff_t(i));
            }
        }
        if (fds[0].revents & POLLIN) {
            const int fd = accept(server, nullptr, nullptr);
            if (fd < 0) {
                if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR && errno != ECONNABORTED) drop();
            } else if (clients.size() >= kMaxClients || fcntl(fd, F_SETFL, O_NONBLOCK) != 0) close(fd);
            else clients.push_back({fd, Clock::now() + std::chrono::seconds(kClientSeconds), {}, {}});
        }
    }
    drop();
}

}  // namespace ltnx

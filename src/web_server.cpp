#include "meshcortex/web_server.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <functional>
#include <map>
#include <stdexcept>
#include <utility>

#include "meshcortex/log.hpp"

namespace meshcortex
{
namespace
{

constexpr std::size_t maxRequestSize = 8192;
constexpr std::size_t pageSize = 500;

std::string base64(const std::string &input)
{
    static const char *alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string output;
    unsigned int buffer = 0;
    int bits = 0;
    for (const unsigned char ch : input)
    {
        buffer = ((buffer << 8) | ch) & 0xFFFFFF;
        bits += 8;
        while (bits >= 6)
        {
            bits -= 6;
            output.push_back(alphabet[(buffer >> bits) & 0x3F]);
        }
    }
    if (bits > 0)
    {
        output.push_back(alphabet[(buffer << (6 - bits)) & 0x3F]);
    }
    while (output.size() % 4 != 0)
    {
        output.push_back('=');
    }
    return output;
}

std::string escapeHtml(const std::string &input)
{
    std::string output;
    for (const char ch : input)
    {
        switch (ch)
        {
        case '&': output += "&amp;"; break;
        case '<': output += "&lt;"; break;
        case '>': output += "&gt;"; break;
        case '"': output += "&quot;"; break;
        default: output.push_back(ch);
        }
    }
    return output;
}

void sendAll(int client, const std::string &data)
{
#ifdef MSG_NOSIGNAL
    constexpr int flags = MSG_NOSIGNAL;
#else
    constexpr int flags = 0;
#endif
    std::size_t offset = 0;
    while (offset < data.size())
    {
        const auto sent =
            ::send(client, data.data() + offset, data.size() - offset, flags);
        if (sent <= 0)
        {
            return;
        }
        offset += static_cast<std::size_t>(sent);
    }
}

void respond(int client,
             const std::string &status,
             const std::string &body,
             const std::string &extraHeader = "")
{
    sendAll(client,
            "HTTP/1.1 " + status +
                "\r\nContent-Type: text/html; charset=utf-8\r\n" + extraHeader +
                "Cache-Control: no-store\r\nConnection: close\r\n"
                "Content-Length: " +
                std::to_string(body.size()) + "\r\n\r\n" + body);
}

}

WebServer::WebServer(MessageLog &log,
                     std::string bindAddress,
                     std::uint16_t port,
                     std::string password)
    : log_(log),
      bindAddress_(std::move(bindAddress)),
      port_(port)
{
    if (!password.empty())
    {
        authorization_ = "Basic " + base64("admin:" + password);
    }
}

WebServer::~WebServer()
{
    stop();
}

void WebServer::start()
{
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port_);
    if (inet_pton(AF_INET, bindAddress_.c_str(), &address.sin_addr) != 1)
    {
        throw std::runtime_error("web_bind must be an IPv4 address");
    }

    socket_ = ::socket(AF_INET, SOCK_STREAM, 0);
    const int reuse = 1;
    if (socket_ < 0 ||
        setsockopt(socket_, SOL_SOCKET, SO_REUSEADDR, &reuse,
                   sizeof(reuse)) != 0 ||
        ::bind(socket_, reinterpret_cast<sockaddr *>(&address),
               sizeof(address)) != 0 ||
        ::listen(socket_, 8) != 0)
    {
        const std::string error = std::strerror(errno);
        stop();
        throw std::runtime_error("cannot listen on " + bindAddress_ + ":" +
                                 std::to_string(port_) + ": " + error);
    }
    stopping_ = false;
    thread_ = std::thread(&WebServer::serve, this);
    logInfo("Web interface listening on " + bindAddress_ + ":" +
            std::to_string(port_));
}

void WebServer::stop()
{
    stopping_ = true;
    if (thread_.joinable())
    {
        thread_.join();
    }
    if (socket_ >= 0)
    {
        ::close(socket_);
        socket_ = -1;
    }
}

void WebServer::serve()
{
    while (!stopping_)
    {
        pollfd descriptor{socket_, POLLIN, 0};
        if (::poll(&descriptor, 1, 250) <= 0)
        {
            continue;
        }
        const int client = ::accept(socket_, nullptr, nullptr);
        if (client < 0)
        {
            continue;
        }
        try
        {
            handleClient(client);
        }
        catch (const std::exception &error)
        {
            logWarning(std::string("Web request failed: ") + error.what());
        }
        ::close(client);
    }
}

// One client at a time is enough for a personal log viewer.
void WebServer::handleClient(int client)
{
    timeval timeout{};
    timeout.tv_sec = 2;
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
#ifdef __APPLE__
    const int noSignal = 1;
    setsockopt(client, SOL_SOCKET, SO_NOSIGPIPE, &noSignal, sizeof(noSignal));
#endif

    std::string request;
    char buffer[1024];
    while (request.find("\r\n\r\n") == std::string::npos)
    {
        const auto received = ::recv(client, buffer, sizeof(buffer), 0);
        if (received <= 0 || request.size() > maxRequestSize || stopping_)
        {
            return;
        }
        request.append(buffer, static_cast<std::size_t>(received));
    }

    if (!authorization_.empty() &&
        request.find("Authorization: " + authorization_ + "\r\n") ==
            std::string::npos)
    {
        respond(client, "401 Unauthorized", "Password required",
                "WWW-Authenticate: Basic realm=\"MeshCortex\"\r\n");
    }
    else if (request.rfind("GET / ", 0) != 0)
    {
        respond(client, "404 Not Found", "Not found");
    }
    else
    {
        respond(client, "200 OK", page());
    }
}

std::string WebServer::page()
{
    // Channels first, then one group per direct conversation. Sorted by name,
    // so the list does not jump when new messages arrive.
    std::map<std::pair<bool, std::string>, std::string> groups;
    for (const auto &entry : log_.latest(pageSize))
    {
        const std::pair<bool, std::string> key{
            !entry.isChannel,
            !entry.isChannel        ? entry.name
            : entry.channel.empty() ? "Канал не указан"
                                    : entry.channel};
        groups[key] += std::string("<div class=\"") +
                         (entry.outgoing ? "out" : "in") + "\"><small>" +
                         escapeHtml(entry.time) + " · " +
                         (entry.outgoing ? "ответ для " : "от ") +
                         escapeHtml(entry.name) + "</small><br>" +
                         escapeHtml(entry.text) + "</div>";
    }

    // Selection uses the URL fragment, which survives the automatic reload.
    std::string links;
    std::string sections;
    std::string selected;
    bool directStarted = false;
    for (const auto &group : groups)
    {
        const auto &[isDirect, name] = group.first;
        if (isDirect && !directStarted)
        {
            links += "<h4>Личные</h4>";
            directStarted = true;
        }
        // The prefix keeps a user and a channel with one name apart.
        const auto id = "c" + std::to_string(std::hash<std::string>{}(
                                  std::string(isDirect ? "u" : "c") + name));
        const auto title = escapeHtml(name);
        links += "<a href=\"#" + id + "\">" + title + "</a>";
        sections += "<section id=\"" + id + "\"><h3>" + title + "</h3>" +
                    group.second + "</section>";
        selected += "body:has(#" + id + ":target) a[href=\"#" + id + "\"],";
    }
    selected += "body:not(:has(section:target)) a:first-of-type{background:#48f4}";

    return "<!doctype html><html lang=\"ru\"><meta charset=\"utf-8\">"
           "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
           "<meta http-equiv=\"refresh\" content=\"30\"><title>MeshCortex</title>"
           "<style>:root{color-scheme:light dark}*{box-sizing:border-box}"
           "body{font:15px sans-serif;margin:0;display:flex;height:100vh}"
           "nav{width:28%;max-width:260px;overflow:auto;padding:8px;"
           "border-right:1px solid #8886}"
           "nav a{display:block;padding:10px;border-radius:8px;color:inherit;"
           "text-decoration:none;overflow-wrap:anywhere}"
           "nav h4{margin:12px 10px 4px;opacity:.6}"
           "main{flex:1;min-width:0;overflow:auto;padding:0 12px}"
           "section{display:none}section:target,"
           "main:not(:has(section:target)) section:first-child{display:block}"
           "div{border:1px solid #8884;border-radius:8px;padding:8px;"
           "margin:8px 0;overflow-wrap:anywhere}"
           ".out{margin-left:32px;background:#48f2}small{opacity:.7}" +
           selected + "</style><nav>" + links + "</nav><main>" + sections +
           "</main></html>";
}

}

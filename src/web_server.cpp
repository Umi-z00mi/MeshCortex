#include "meshcortex/web_server.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

#include "meshcortex/log.hpp"

namespace meshcortex
{
namespace
{

constexpr std::size_t maxRequestSize = 8192;
constexpr std::size_t pageSize = 500;
constexpr std::size_t statisticsSize = 100000;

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

// Local date in the format of LogEntry::time.
std::string localDate(int daysAgo)
{
    const std::time_t now = std::time(nullptr);
    std::tm date{};
    localtime_r(&now, &date);
    date.tm_mday -= daysAgo;
    date.tm_hour = 12; // keeps the date correct across clock changes
    std::mktime(&date);
    char text[11];
    std::strftime(text, sizeof(text), "%Y-%m-%d", &date);
    return text;
}

// Local time the given seconds ago, in the format of LogEntry::time.
std::string localTime(std::time_t secondsAgo)
{
    const std::time_t moment = std::time(nullptr) - secondsAgo;
    std::tm parts{};
    localtime_r(&moment, &parts);
    char text[20];
    std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &parts);
    return text;
}

using Rows = std::vector<std::pair<std::string, std::size_t>>;

std::string barChart(const std::string &title, const Rows &rows)
{
    std::size_t highest = 1;
    for (const auto &row : rows)
    {
        highest = std::max(highest, row.second);
    }
    std::string html = "<h3>" + title + "</h3><table>";
    for (const auto &[label, count] : rows)
    {
        html += "<tr><td>" + escapeHtml(label) + "</td><td><i style=\"width:" +
                std::to_string(count * 100 / highest) + "%\"></i></td><td>" +
                std::to_string(count) + "</td></tr>";
    }
    return html + "</table>";
}

// The ten largest counters, biggest first.
Rows top(const std::map<std::string, std::size_t> &counts)
{
    Rows rows(counts.begin(), counts.end());
    std::stable_sort(rows.begin(), rows.end(),
                     [](const auto &left, const auto &right)
                     { return left.second > right.second; });
    if (rows.size() > 10)
    {
        rows.resize(10);
    }
    return rows;
}

std::string decimal(double value, int digits)
{
    char text[32];
    std::snprintf(text, sizeof(text), "%.*f", digits, value);
    return text;
}

// Reception details of a message, empty if none were recorded.
std::string signalText(const LogEntry &entry)
{
    std::string text;
    if (entry.snr)
    {
        text += " · SNR " + decimal(*entry.snr, 1) + " dB";
    }
    if (entry.hops)
    {
        text += *entry.hops < 0    ? std::string(" · direct route")
                : *entry.hops == 0 ? std::string(" · heard directly")
                                   : " · hops: " + std::to_string(*entry.hops);
    }
    return text;
}

// SNR is averaged only without repeaters: otherwise it measures the last one.
std::string signalTable(const std::vector<LogEntry> &entries,
                        const std::string &since)
{
    struct Signal
    {
        std::size_t flooded{0};
        std::size_t hops{0};
        std::size_t heard{0};
        double snr{0};
    };
    std::map<std::string, Signal> senders;
    for (const auto &entry : entries)
    {
        if (entry.outgoing || !entry.hops || *entry.hops < 0 ||
            entry.time.substr(0, 10) < since)
        {
            continue;
        }
        auto &signal = senders[entry.name];
        ++signal.flooded;
        signal.hops += static_cast<std::size_t>(*entry.hops);
        if (*entry.hops == 0 && entry.snr)
        {
            ++signal.heard;
            signal.snr += *entry.snr;
        }
    }
    std::string html =
        "<h3>Signal (7 days)</h3><table class=\"grid\"><tr><th>Sender</th>"
        "<th>Messages</th><th>Avg hops</th><th>Direct SNR</th></tr>";
    for (const auto &[name, signal] : senders)
    {
        html += "<tr><td>" + escapeHtml(name) + "</td><td>" +
                std::to_string(signal.flooded) + "</td><td>" +
                decimal(static_cast<double>(signal.hops) / signal.flooded, 1) +
                "</td><td>" +
                (signal.heard == 0
                     ? std::string("–")
                     : decimal(signal.snr / signal.heard, 1) + " dB") +
                "</td></tr>";
    }
    return html + "</table>";
}

std::string mapLink(double latitude, double longitude, const std::string &text)
{
    const auto lat = decimal(latitude, 5);
    const auto lon = decimal(longitude, 5);
    return "<a href=\"https://www.openstreetmap.org/?mlat=" + lat +
           "&mlon=" + lon + "#map=14/" + lat + "/" + lon + "\">" + text +
           "</a>";
}

// Filled by placeScript with the name of the district, town or village.
std::string placeName(const std::string &latitude, const std::string &longitude)
{
    return "<span class=\"place\" data-at=\"lat=" + latitude +
           "&amp;lon=" + longitude + "\"></span>";
}

// Names come from OpenStreetMap. The browser caches them and asks for at most
// one name per second, as the Nominatim usage policy requires.
const char *placeScript = R"JS(<script>
(async () => {
  for (const item of document.querySelectorAll('.place')) {
    const key = 'place:' + item.dataset.at;
    let name = null;
    try { name = localStorage.getItem(key); } catch (error) {}
    if (!name) {
      try {
        const reply = await fetch('https://nominatim.openstreetmap.org/reverse' +
          '?format=jsonv2&zoom=14&accept-language=en&' + item.dataset.at);
        const address = (await reply.json()).address || {};
        name = [address.village || address.neighbourhood || address.quarter ||
                address.suburb || address.city_district,
                address.city || address.town || address.municipality]
          .filter(Boolean).join(', ');
        if (name) localStorage.setItem(key, name);
      } catch (error) {}
      await new Promise(done => setTimeout(done, 1100));
    }
    if (name) item.textContent = ' — ' + name;
  }
})();
</script>)JS";

// Current position and the places where messages were received.
std::string locationSection(const std::vector<LogEntry> &entries,
                            const std::optional<Position> &current,
                            const std::string &since)
{
    const auto label = [](double latitude, double longitude)
    { return decimal(latitude, 3) + ", " + decimal(longitude, 3); };
    // Three decimals group points about 100 metres apart.
    std::map<std::string, std::pair<Position, std::size_t>> places;
    for (const auto &entry : entries)
    {
        if (entry.outgoing || !entry.latitude || !entry.longitude ||
            entry.time.substr(0, 10) < since)
        {
            continue;
        }
        auto &place = places[label(*entry.latitude, *entry.longitude)];
        place.first = {*entry.latitude, *entry.longitude};
        ++place.second;
    }

    std::string html = "<h3>Location</h3><p>Current: ";
    html += current ? mapLink(current->latitude, current->longitude,
                              label(current->latitude, current->longitude)) +
                          placeName(decimal(current->latitude, 3),
                                    decimal(current->longitude, 3))
                    : std::string("no GNSS fix");
    html += "</p>";
    if (!places.empty())
    {
        html += "<table class=\"grid\"><tr><th>Collected at (7 days)</th>"
                "<th>Messages</th></tr>";
        for (const auto &[name, place] : places)
        {
            html += "<tr><td>" +
                    mapLink(place.first.latitude, place.first.longitude, name) +
                    placeName(decimal(place.first.latitude, 3),
                              decimal(place.first.longitude, 3)) +
                    "</td><td>" + std::to_string(place.second) + "</td></tr>";
        }
        html += "</table>";
    }
    return html;
}

std::string nodesPage(const std::vector<Node> &nodes,
                      const std::vector<LogEntry> &entries)
{
    static const char *types[] = {"Unknown", "Companion", "Repeater",
                                  "Room server", "Sensor"};
    std::string html =
        "<!doctype html><html lang=\"en\"><meta charset=\"utf-8\">"
        "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        "<meta http-equiv=\"refresh\" content=\"60\"><title>MeshCortex</title>"
        "<style>:root{color-scheme:light dark}body{font:15px sans-serif;"
        "max-width:820px;margin:auto;padding:12px}a{color:inherit}"
        "table{width:100%;border-collapse:collapse}td,th{padding:5px 8px 5px 0;"
        "text-align:left;border-bottom:1px solid #8884}</style>"
        "<a href=\"/\">← Messages</a><h2>Nodes (" +
        std::to_string(nodes.size()) + ")</h2>";

    // Active means an advert or a message within the last 24 hours.
    const auto since = localTime(24 * 60 * 60);
    // Allows for an advertising node whose clock runs slightly ahead.
    const auto until = localTime(-60 * 60);
    std::set<std::string> heard;
    for (const auto &entry : entries)
    {
        if (!entry.outgoing && entry.time >= since)
        {
            heard.insert(entry.name);
        }
    }

    // Index 0 holds active nodes, index 1 the others.
    std::string groups[2];
    std::size_t counts[2]{};
    std::size_t typeTotal[5]{};
    std::size_t typeActive[5]{};
    for (const auto &node : nodes)
    {
        const bool active =
            heard.count(node.name) != 0 ||
            (node.lastAdvert >= since && node.lastAdvert <= until);
        const int group = active ? 0 : 1;
        auto &rows = groups[group];
        ++counts[group];
        const int type = node.type >= 0 && node.type <= 4 ? node.type : 0;
        ++typeTotal[type];
        typeActive[type] += active ? 1 : 0;
        std::string location = "–";
        if (node.latitude != 0 || node.longitude != 0)
        {
            location = mapLink(node.latitude, node.longitude, "map");
            const auto latitude = decimal(node.latitude, 5);
            const auto longitude = decimal(node.longitude, 5);
            location = "<a href=\"https://www.openstreetmap.org/?mlat=" +
                       latitude + "&mlon=" + longitude + "#map=13/" +
                       latitude + "/" + longitude + "\">map</a>";
        }
        rows += "<tr><td>" + escapeHtml(node.name) + "</td><td>" +
                types[type] +
                "</td><td>" + node.lastAdvert + "</td><td>" + location +
                "</td></tr>";
    }

    const auto summary = [](const std::string &label, std::size_t total,
                            std::size_t active)
    {
        return "<tr><td>" + label + "</td><td>" + std::to_string(total) +
               "</td><td>" + std::to_string(active) + "</td></tr>";
    };
    html += "<table><tr><th>Type</th><th>Total</th><th>Active 24h</th></tr>";
    for (int type = 0; type < 5; ++type)
    {
        if (typeTotal[type] != 0)
        {
            html += summary(types[type], typeTotal[type], typeActive[type]);
        }
    }
    html += summary("<b>All</b>", nodes.size(), counts[0]) + "</table>";

    const char *titles[] = {"Active in the last 24 hours", "Others"};
    for (int group = 0; group < 2; ++group)
    {
        html += std::string("<h3>") + titles[group] + " (" +
                std::to_string(counts[group]) +
                ")</h3><table><tr><th>Name</th><th>Type</th>"
                "<th>Last advert</th><th>Location</th></tr>" +
                groups[group] + "</table>";
    }
    return html + "</html>";
}

std::string statisticsPage(const std::vector<LogEntry> &entries,
                           const std::optional<Position> &position)
{
    constexpr int chartDays = 14;
    const auto today = localDate(0);
    const auto weekStart = localDate(6);

    Rows days;
    for (int age = chartDays - 1; age >= 0; --age)
    {
        days.emplace_back(localDate(age), 0);
    }
    Rows hours;
    for (int hour = 0; hour < 24; ++hour)
    {
        hours.emplace_back((hour < 10 ? "0" : "") + std::to_string(hour), 0);
    }
    std::map<std::string, std::size_t> channels;
    std::map<std::string, std::size_t> senders;
    // Index 0 counts received messages, index 1 sent replies.
    std::size_t totalToday[2]{};
    std::size_t totalWeek[2]{};
    std::size_t total[2]{};

    for (const auto &entry : entries)
    {
        const auto date = entry.time.substr(0, 10);
        const int direction = entry.outgoing ? 1 : 0;
        ++total[direction];
        totalToday[direction] += date == today ? 1 : 0;
        for (auto &day : days)
        {
            day.second += day.first == date ? 1 : 0;
        }
        if (date < weekStart)
        {
            continue;
        }
        ++totalWeek[direction];
        const auto hour = std::stoul(entry.time.substr(11, 2));
        if (hour < hours.size())
        {
            ++hours[hour].second;
        }
        ++channels[!entry.isChannel        ? "Direct messages"
                   : entry.channel.empty() ? "Unknown channel"
                                           : entry.channel];
        if (!entry.outgoing)
        {
            ++senders[entry.name];
        }
    }

    const auto row = [](const std::string &label, const std::size_t *counts)
    {
        return "<tr><td>" + label + "</td><td>" + std::to_string(counts[0]) +
               "</td><td>" + std::to_string(counts[1]) + "</td></tr>";
    };
    return "<!doctype html><html lang=\"en\"><meta charset=\"utf-8\">"
           "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
           "<meta http-equiv=\"refresh\" content=\"60\"><title>MeshCortex</title>"
           "<style>:root{color-scheme:light dark}body{font:15px sans-serif;"
           "max-width:720px;margin:auto;padding:12px}a{color:inherit}"
           "table{width:100%;border-collapse:collapse}td{padding:3px 8px 3px 0;"
           "white-space:nowrap}table td:nth-child(2){width:100%}"
           ".sum td:nth-child(2),.grid td:nth-child(2){width:auto}"
           ".grid th{text-align:left}i{display:block;height:10px;"
           "background:#48f;border-radius:3px}</style>"
           "<a href=\"/\">← Messages</a><h2>Statistics</h2>"
           "<table class=\"sum\"><tr><td></td><td>Received</td>"
           "<td>Replies</td></tr>" +
           row("Today", totalToday) + row("7 days", totalWeek) +
           row("Total", total) + "</table>" +
           locationSection(entries, position, weekStart) +
           barChart("By day (14 days)", days) +
           barChart("By hour (7 days)", hours) +
           barChart("Channels (7 days)", top(channels)) +
           barChart("Top senders (7 days)", top(senders)) +
           signalTable(entries, weekStart) +
           "<p><small>Place names © OpenStreetMap contributors</small></p>" +
           placeScript + "</html>";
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
    else if (request.rfind("GET /stats ", 0) == 0)
    {
        respond(client, "200 OK", statisticsPage(log_.latest(statisticsSize),
                                                  log_.position()));
    }
    else if (request.rfind("GET /nodes ", 0) == 0)
    {
        respond(client, "200 OK", nodesPage(log_.nodes(),
                                             log_.latest(statisticsSize)));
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
            : entry.channel.empty() ? "Unknown channel"
                                    : entry.channel};
        groups[key] += std::string("<div class=\"") +
                         (entry.outgoing ? "out" : "in") + "\"><small>" +
                         escapeHtml(entry.time) + " · " +
                         (!entry.outgoing   ? "from " + escapeHtml(entry.name)
                          : entry.isChannel ? std::string("reply")
                                            : "reply to " +
                                                  escapeHtml(entry.name)) +
                         signalText(entry) + "</small><br>" +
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
            links += "<h4>Direct</h4>";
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
    // Two page links come first, so the third link is the default section.
    selected += "body:not(:has(section:target)) a:nth-of-type(3){background:#48f4}";

    return "<!doctype html><html lang=\"en\"><meta charset=\"utf-8\">"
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
           selected + "</style><nav><a href=\"/stats\">📊 Statistics</a>"
           "<a href=\"/nodes\">📡 Nodes</a>" + links +
           "</nav><main>" + sections + "</main></html>";
}

}

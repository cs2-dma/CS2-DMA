#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include "Features/WebRadar/webradar.h"
#include "Features/WebRadar/web_menu.h"
#include "app/Core/globals.h"
#include "Features/WebRadar/diagnostics_endpoint.h"
#include "Features/ESP/esp_renderer.h"
#include "Features/ESP/Diagnostics/world_timing.h"
#include "Features/WebRadar/web_remote.h"
#include "Features/WebRadar/runtime_utils.h"
#include "app/Localization/localization.h"
#include "app/Config/project_paths.h"
#include "app/Config/config.h"
#include "app/Input/input_device.h"
#include "app/Bootstrap/version_update.h"
#include "app/Platform/file_replace.h"
#include "Game/Offsets/runtime_offsets.h"
#include <json/json.hpp>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <map>
#include <format>
#include <vector>

#pragma comment(lib, "Iphlpapi.lib")

using Json = nlohmann::json;
using namespace std::chrono_literals;
namespace {
    std::mutex payloadMutex;
    Json payload;
    std::mutex producerMutex;
    esp::WebRadarSnapshot producerSnapshot;
    std::atomic<uint64_t> producerGeneration{0};
    std::atomic<bool> remoteDemand{true};
    std::atomic<uint64_t> snapshotCopies{0};
    void Check(bool condition, std::string_view label) {
        if (!condition) throw std::runtime_error(std::string(label));
    }
    template<class Predicate> void Wait(Predicate predicate, const char* label,
        std::chrono::milliseconds timeout = 3000ms) {
        const auto until = std::chrono::steady_clock::now() + timeout;
        while (!predicate()) {
            Check(std::chrono::steady_clock::now() < until, label);
            std::this_thread::sleep_for(10ms);
        }
    }
    struct Socket {
        SOCKET value = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        ~Socket() { if (value != INVALID_SOCKET) closesocket(value); }
    };
    uint16_t FreePort() {
        Socket s;
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        Check(bind(s.value, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0, "bind probe");
        int length = sizeof(address);
        Check(getsockname(s.value, reinterpret_cast<sockaddr*>(&address), &length) == 0, "port probe");
        return ntohs(address.sin_port);
    }
    bool IsBoundOn(uint16_t port, uint32_t hostAddress) {
        ULONG bytes = 0;
        if (GetTcpTable2(nullptr, &bytes, FALSE) != ERROR_INSUFFICIENT_BUFFER) return false;
        std::vector<unsigned char> storage(bytes);
        auto* table = reinterpret_cast<MIB_TCPTABLE2*>(storage.data());
        if (GetTcpTable2(table, &bytes, FALSE) != NO_ERROR) return false;
        for (DWORD i = 0; i < table->dwNumEntries; ++i) {
            const auto& row = table->table[i];
            if (row.dwOwningPid == GetCurrentProcessId() && row.dwState == MIB_TCP_STATE_LISTEN &&
                ntohs(static_cast<uint16_t>(row.dwLocalPort)) == port &&
                row.dwLocalAddr == htonl(hostAddress))
                return true;
        }
        return false;
    }
    std::string HttpGetRaw(uint16_t port, const std::string& path, const std::string& extraHeaders = "",
        const std::string& method = "GET", const std::string& host = "localhost") {
        Socket s;
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = htons(port);
        const DWORD timeout = 2000;
        setsockopt(s.value, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
        Check(connect(s.value, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0, "connect HTTP raw");
        const std::string request = method + " " + path + " HTTP/1.1\r\nHost: " + host + "\r\n" +
            extraHeaders + "Connection: close\r\n\r\n";
        Check(webradar::runtime::SendAll(s.value, request.data(), request.size()), "send HTTP raw");
        std::string response;
        char buffer[4096];
        for (;;) {
            const int bytes = recv(s.value, buffer, sizeof(buffer), 0);
            Check(bytes >= 0, "receive HTTP raw");
            if (bytes == 0) break;
            response.append(buffer, bytes);
        }
        return response;
    }
    void VerifyMenu(uint16_t port) {
        namespace menu = webradar::menu;
        const auto originalSettings = g::webRadarSettings;
        const auto originalDisplay = g::displaySettings;
        const auto host = "127.0.0.1:" + std::to_string(port);
        const auto post = [&](const std::string& action, const std::string& extra = "") {
            return HttpGetRaw(port, "/api/webmenu", "Origin: http://" + host + "\r\nX-WebMenu: " +
                action + "\r\n" + extra, "POST", host);
        };
        const auto read = [&]() {
            const auto reply = post("read");
            Check(reply.starts_with("HTTP/1.1 200") && reply.find("Access-Control-Allow-Origin") == std::string::npos,
                "menu read with no CORS");
            return Json::parse(reply.substr(reply.find("\r\n\r\n") + 4));
        };
        const auto index = HttpGetRaw(port, "/");
        Check(index.find("/webmenu.js") != std::string::npos && index.find("/webmenu.css") != std::string::npos,
            "local menu injected");
        Check(HttpGetRaw(port, "/locales/zh-cn.json").starts_with("HTTP/1.1 200"), "WebMenu language resource");
        Check(HttpGetRaw(port, "/api/webmenu").starts_with("HTTP/1.1 405"), "menu GET refused");
        Check(post("read").starts_with("HTTP/1.1 403"), "menu unavailable when server settings disabled");
        g::webRadarEnabled = true;
        menu::Sync();
        Check(post("diagnostics").starts_with("HTTP/1.1 200"), "standalone diagnostics without settings");
        menu::Sync();
        Check(post("read").starts_with("HTTP/1.1 202"), "diagnostics do not generate settings snapshots");
        Check(post("read", "Sec-Fetch-Site: cross-site\r\n").starts_with("HTTP/1.1 403"), "foreign page refused");
        Check(HttpGetRaw(port, "/api/webmenu", "Origin: http://other\r\nX-WebMenu: read\r\n",
            "POST", host).starts_with("HTTP/1.1 403"), "origin refused");
        Check(HttpGetRaw(port, "/api/webmenu", "Origin: http://other\r\nX-WebMenu: read\r\n",
            "POST", "other").starts_with("HTTP/1.1 403"), "foreign host refused");
        Check(post("read", "Content-Length: 1\r\n").starts_with("HTTP/1.1 400"), "menu body refused");
        Check(post("read").starts_with("HTTP/1.1 202"), "menu requests fresh snapshot");
        menu::Sync();
        const auto before = read();
        const auto revision = std::to_string(before.at("revision").get<uint64_t>()) + ":";
        Check(before.at("local") && before.at("motion") && !before.contains("password"), "interface view only");
        Check(post(revision + "fps:501").starts_with("HTTP/1.1 400"), "range refused");
        Check(post(revision + "fps:1x").starts_with("HTTP/1.1 400"), "not a number");
        Check(post(revision + "profile:1").starts_with("HTTP/1.1 400"), "unlisted field refused");
        Check(post(revision + "motion:0").starts_with("HTTP/1.1 202") && g::uiSettings.menuMotion, "UI thread owns setting");
        Check(post(revision + "fps:60").starts_with("HTTP/1.1 409"), "pending edit protected");
        menu::Sync();
        Check(!g::uiSettings.menuMotion && !read().at("motion"), "browser to desktop");
        Check(post(revision + "motion:1").starts_with("HTTP/1.1 409"), "stale edit refused");
        g::uiSettings.menuMotion = true;
        g::webRadarBindLan = true;
        menu::Sync();
        Check(read().at("motion"), "desktop to browser");
        using Mode = menu::AccessMode;
        const std::string browser(64, 'A');
        const std::string other(64, 'B');
        Check(menu::Access().mode == Mode::Approval && menu::Access().code.empty(), "default approval without password");
        const auto firstVisit = menu::Request(false, "", "read", browser);
        Check(firstVisit.status == 403 && Json::parse(firstVisit.body).at("error") == "approval",
            "new LAN browser asks for approval, never a password");
        Check(menu::Request(false, "", "pair", "bad").status == 403 && menu::Access().challenge.empty(), "invalid token");
        const auto ask = menu::Request(false, "", "pair", browser);
        const auto challenge = menu::Access().challenge;
        Check(ask.status == 403 && challenge.size() == 8 && Json::parse(ask.body).at("challenge") == challenge, "compare challenge");
        Check(!menu::Decide("wrong", true) && menu::Request(false, "", "pair", other).body.find("busy") != std::string::npos, "isolate requests");
        Check(menu::Decide(challenge, false) && menu::Request(false, "", "read", browser).status == 403, "deny pairing");
        menu::Request(false, "", "pair", browser);
        Check(menu::Decide(menu::Access().challenge, true) && menu::Request(false, "", "read", browser).status == 200, "approve browser");
        const bool initialPreview = g::espPreviewOpen;
        const auto previewRevision = std::to_string(read().at("revision").get<uint64_t>());
        const auto previewChange = previewRevision + (initialPreview ? ":preview:0" : ":preview:1");
        Check(menu::Request(false, "", previewChange, other).status == 403, "unapproved edit rejected");
        Check(menu::Request(false, "", previewRevision + ":preview:2", browser).status == 400, "invalid switch rejected");
        Check(menu::Request(false, "", previewChange, browser).status == 202 &&
            g::espPreviewOpen == initialPreview, "approved browser queues preview edit");
        menu::Sync();
        const auto savedPreview = Json::parse(menu::Request(false, "", "read", browser).body);
        Check(g::espPreviewOpen != initialPreview && savedPreview.at("preview") == !initialPreview,
            "preview updated in desktop and browser");
        g::espPreviewOpen = initialPreview;
        menu::Sync();
        Check(Json::parse(menu::Request(false, "", "read", browser).body).at("preview") == initialPreview,
            "desktop preview update reflected in browser");
        struct ToggleCheck { const char* key; bool* value; };
        const ToggleCheck toggles[] = {
            {"esp",&g::espEnabled}, {"bones",&g::espSkeleton}, {"team",&g::espShowTeammates},
            {"flags",&g::espFlags}, {"visibility",&g::espVisibilityColoring},
            {"weapon",&g::espWeapon}, {"bomb",&g::espBombInfo}, {"radar",&g::radarEnabled},
            {"world",&g::espWorld}, {"items",&g::espItem}, {"helper",&g::grenadeHelperEnabled},
            {"target",&g::targetEnabled}, {"aim",&g::targetAimbotEnabled}, {"trigger",&g::targetTriggerbotEnabled}
        };
        for (const auto& toggle : toggles) {
            const bool initial = *toggle.value;
            for (const bool desired : {false, true}) {
                *toggle.value = !desired;
                menu::Sync();
                const auto desktop = read();
                Check(desktop.at(toggle.key).is_boolean() && desktop.at(toggle.key) == !desired,
                    std::string(toggle.key) + " desktop to browser");
                const auto token = std::to_string(desktop.at("revision").get<uint64_t>());
                const auto action = token + ":" + toggle.key + (desired ? ":1" : ":0");
                Check(menu::Request(false, "", action, other).status == 403,
                    std::string(toggle.key) + " requires approval");
                Check(menu::Request(false, "", token + ":" + toggle.key + ":2", browser).status == 400,
                    std::string(toggle.key) + " rejects invalid boolean");
                Check(post(token + ":" + toggle.key + ":0x1").starts_with("HTTP/1.1 400"),
                    std::string(toggle.key) + " rejects invalid encoding");
                Check(menu::Request(false, "", action, browser).status == 202 && *toggle.value != desired,
                    std::string(toggle.key) + " queues change on the UI thread");
                menu::Sync();
                const auto confirmed = read();
                Check(*toggle.value == desired && confirmed.at(toggle.key) == desired &&
                    Json::parse(menu::Request(false, "", "read", browser).body).at(toggle.key) == desired,
                    std::string(toggle.key) + " approved browser to desktop and second browser");
                Check(menu::Request(false, "", action, browser).status == 409,
                    std::string(toggle.key) + " refuses stale revision");
                const auto httpAction = std::to_string(confirmed.at("revision").get<uint64_t>()) +
                    ":" + toggle.key + (desired ? ":0" : ":1");
                Check(post(httpAction).starts_with("HTTP/1.1 202"), std::string(toggle.key) + " HTTP mutation");
                menu::Sync();
                Check(*toggle.value != desired && read().at(toggle.key) == !desired,
                    std::string(toggle.key) + " HTTP round trip");
            }
            *toggle.value = initial;
            menu::Sync();
        }
        std::cout << "WebMenu: all 14 switches passed ON/OFF, LAN approval, HTTP, two-way synchronization and stale revision tests.\n";
        unsigned commandId = 0;
        const auto command = [&](const std::string& name, const Json& argument = nullptr) {
            const auto current = read();
            const auto id = std::format("{:032X}",++commandId);
            const Json data{{"id",id},{"action",name},{"argument",argument},{"revision",current.at("revision")}};
            const auto wire = data.dump(-1,' ',true);
            Check(menu::Request(false,"",wire,other).status == 403,"command requires approved browser");
            Check(menu::Request(false,"",wire,browser).status == 202,"queue command");
            menu::Sync();
            const auto result = menu::Request(false,"","result:"+id,browser);
            Check(result.status == 200,"command result acknowledged");
            const auto calls = app::input::GetDeviceStatus().moveCompletions;
            Check(menu::Request(false,"",wire,browser).body == result.body,"retry returns original result");
            menu::Sync();
            Check(app::input::GetDeviceStatus().moveCompletions == calls,"command does not execute twice");
            return Json::parse(result.body);
        };
        for (int kind = 1; kind <= 4; ++kind) {
            Check(command("deviceConfig",{{"kind",kind},{"baud",0},{"host","192.0.2.7"},{"port",5251},
                {"key","A1B2C3D4"}}).at("ok"),"device configuration");
            Check(g::inputDeviceKind == kind && read().at("input").at("kind") == kind,"selected device synchronized");
            Check(command("connect").at("ok") && app::input::GetDeviceStatus().state == app::input::ConnectionState::Connected,
                "device connect is dispatched");
            Check(command("testMovement").at("ok") && app::input::GetDeviceStatus().moveRequests > 0,"movement test dispatched");
            Check(command("disconnect").at("ok") && read().at("input").at("state") == 0,"disconnect dispatched");
        }
        Check(command("monitor",1).at("ok") && g::overlayMonitorIndex == 1,"monitor selection");
        Check(!command("monitor",63).at("ok"),"missing monitor produces an error");
        Check(command("saveProfile","Browser test").at("ok") && read().at("profile") == "Browser test","save profile");
        Check(command("loadProfile","KevqDefault").at("ok") && read().at("profile") == "KevqDefault","load profile");
        Check(!command("loadProfile","Missing profile").at("ok"),"missing profile produces an error");
        Check(command("refreshCache").at("ok") && command("checkUpdates").at("ok"),"system actions");
        Check(post("diagnostics").find("\"pipeline\"") != std::string::npos,"authenticated diagnostics");
        Check(post("dashboard").find("<canvas") != std::string::npos,"authenticated dashboard");
        std::cout << "WebMenu actions passed: four input backends, connect/disconnect/test, profiles, monitor, Debug and idempotent retries.\n";
        Check(menu::Request(false, "", "read", other).status == 403, "second browser untrusted");
        menu::Reset();
        menu::Sync();
        Check(menu::Request(false, "", "read", browser).status == 202, "remember approved browser");
        menu::Sync();
        Check(menu::Request(false, "", "read", browser).status == 200, "pairing survives restart");
        Check(menu::SetAccess(Mode::Approval) && menu::Request(false, "", "read", browser).status == 403, "forget browser");
        Check(menu::SetAccess(Mode::Code), "enable LAN session");
        const auto code = menu::Access().code;
        const auto codePrompt = menu::Request(false, "", "read", browser);
        Check(codePrompt.status == 403 && Json::parse(codePrompt.body).at("error") == "code", "opt-in code prompt");
        Check(code.size() == 12 && menu::Request(false, "bad", "read").status == 403, "code required");
        const auto lan = menu::Request(false, code, "read");
        Check(lan.status == 200 && !Json::parse(lan.body).at("local") && lan.body.find(code) == std::string::npos, "LAN view");
        const auto change = std::to_string(read().at("revision").get<uint64_t>()) + ":motion:0";
        Check(menu::Request(false, code, change).status == 202, "LAN pending");
        Check(menu::SetAccess(Mode::Off), "disable LAN");
        menu::Sync();
        Check(g::uiSettings.menuMotion && menu::Request(false, code, "read").status == 403, "revoke clears queued edit");
        Check(post(change).starts_with("HTTP/1.1 202"), "race pending");
        g::fpsLimit = 99;
        menu::Sync();
        Check(!g::uiSettings.menuMotion && read().at("fps") == 99, "independent edits survive");
        const auto rev = std::to_string(read().at("revision").get<uint64_t>());
        Check(Json::parse(menu::Request(true,"","read:" + rev).body).at("unchanged"), "compact unchanged response");
        Check(post(rev + ":fps:240").starts_with("HTTP/1.1 202"), "race on same field");
        g::fpsLimit = 144;
        menu::Sync();
        Check(read().at("fps") == 144, "same field conflict keeps desktop value");
        Check(post(rev + ":unknownToggle:1").starts_with("HTTP/1.1 400"), "unknown switch refused");
        Check(post(rev + ":boxWidth:41").starts_with("HTTP/1.1 400"), "style range");
        const auto set = [&](const std::string& key, int value) {
            const auto current = std::to_string(read().at("revision").get<uint64_t>());
            Check(post(current + ":" + key + ":" + std::to_string(value)).starts_with("HTTP/1.1 202"), "menu edit");
            menu::Sync();
            return read();
        };
        Check(!set("vsync", 0).at("vsync") && !g::vsyncEnabled, "update vsync");
        Check(set("menuKey", 77).at("menuKey") == 'M' && g::menuToggleKey == 'M', "change menu shortcut");
        Check(set("overlayKey", 115).at("overlayKey") == 115 && g::overlayToggleKey == 115, "change overlay shortcut");
        const auto keysRevision = std::to_string(read().at("revision").get<uint64_t>());
        Check(post(keysRevision + ":overlayKey:77").starts_with("HTTP/1.1 400"), "duplicate shortcut");
        Check(post(keysRevision + ":menuKey:91").starts_with("HTTP/1.1 400"), "system shortcut");
        Check(post(keysRevision + ":menuKey:81").starts_with("HTTP/1.1 202"), "queued menu shortcut");
        g::overlayToggleKey = 'Q';
        menu::Sync();
        Check(read().at("menuKey") == 'M' && read().at("overlayKey") == 'Q', "desktop shortcut wins race");
        Check(set("menuKey",80).at("menuKey") == 'P' && set("overlayKey",113).at("overlayKey") == 113, "reset shortcuts");
        Check(set("boxStyle",2).at("boxStyle") == 2 && g::espBoxStyle == 2, "style option");
        Check(set("cornerLength",31).at("cornerLength") == 31 && g::espBoxCornerPercent == 31, "corner percentage");
        Check(set("healthMode",2).at("healthMode") == 2 && g::espHealthColorMode == 2, "gradient mode");
        Check(set("armorSide",3).at("armorSide") == 3 && g::espSettings.presentation.armorSide == 3, "bar position");
        g::espSettings.presentation.healthValueMode = -1;
        g::espHealthText = true;
        menu::Sync();
        Check(read().at("healthValues") == 1 && g::espSettings.presentation.healthValueMode == -1,
            "legacy value mode is displayed without rewriting it");
        Check(set("healthValues",0).at("healthValues") == 0 && g::espSettings.presentation.healthValueMode == 0,
            "explicit value mode replaces legacy state");
        Check(set("flagsStyle",1).at("flagsStyle") == 1 && g::espSettings.presentation.flagsStyle == 1, "icon mode");
        Check(set("flagsLimit",4).at("flagsLimit") == 4 && g::espSettings.presentation.flagsLimit == 4, "display limit");
        Check(set("fps", 120).at("fps") == 120 && g::fpsLimit == 120, "update fps");
        Check(set("language", 1).at("language") == 1 && set("language", 0).at("language") == 0, "update language");
        Check(set("automatic", 1).at("automatic") && set("scaling", 2).at("scaling") == 2, "screen layout");
        Check(set("width", 1280).at("width") == 1280 && set("height", 960).at("height") == 960, "screen dimensions");
        Check(set("left", 250).at("areaWidth") == 750 && set("top", 150).at("areaHeight") == 850, "constrain area");
        Check(set("areaWidth", 700).at("areaWidth") == 700 && set("areaHeight", 800).at("areaHeight") == 800, "custom area");
        Check(!read().at("defaultMapping"), "mapping changed");
        Check(set("reset", 1).at("width") == 1920 && read().at("defaultMapping") &&
            g::displaySettings.mapping == app::display::MappingSettings{},
            "restore screen defaults");
        const auto alpha = g::espBoxColor[3];
        Check(set("boxColor", 0x206080).at("boxColor") == 0x206080 && g::espBoxColor[3] == alpha, "color preserves alpha");
        Check(set("boxWidth", 15).at("boxWidth") == 15 && g::espBoxThickness == 1.5f, "style edit");
        Check(menu::SetAccess(Mode::Code) && code != menu::Access().code, "new session invalidates code");
        g::webRadarBindLan = false;
        menu::Sync();
        Check(menu::Access().code.empty() && !menu::SetAccess(Mode::Code), "LAN binding off invalidates session");
        const auto policy = app::paths::GetWebMenuAccessPath();
        g::webRadarBindLan = true;
        for (const auto& invalid : {std::string("{broken"), std::string(4097, ' '),
                std::string(R"({"mode":"approval","trusted":["bad"]})")}) {
            std::error_code ec;
            Check(app::platform::WriteFileAtomically(policy,invalid,ec), "write invalid access policy fixture");
            menu::Reset();
            menu::Sync();
            Check(menu::Access().mode == Mode::Off && menu::Request(false,"","pair",browser).status == 403,
                "corrupt policy must not grant LAN access");
            Check(menu::Request(true,"","read").status == 202, "corrupt policy does not disable local UI");
        }
        Check(menu::SetAccess(Mode::Approval), "restore approval mode after corrupt policy");
        g::webRadarSettings = originalSettings;
        g::displaySettings = originalDisplay;
        menu::Reset();
        std::filesystem::remove(app::paths::GetWebMenuAccessPath());
        std::cout << "WebMenu passed: local HTML, access control, validation, revocation and two-way synchronization.\n";
    }
    Json Live(uint16_t port) {
        Socket s;
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = htons(port);
        const DWORD timeout = 2000;
        setsockopt(s.value, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
        Check(connect(s.value, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0, "connect HTTP");
        const std::string request = "GET /api/live?v=2 HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
        Check(webradar::runtime::SendAll(s.value, request.data(), request.size()), "send HTTP");
        std::string response;
        char buffer[4096];
        for (;;) {
            const int bytes = recv(s.value, buffer, sizeof(buffer), 0);
            Check(bytes >= 0, "receive HTTP");
            if (bytes == 0) break;
            response.append(buffer, bytes);
        }
        Check(response.starts_with("HTTP/1.1 200"), "HTTP status");
        const auto body = response.find("\r\n\r\n");
        Check(body != std::string::npos, "HTTP body");
        return Json::parse(response.substr(body + 4));
    }
    void ReceiveExact(SOCKET socket, char* output, int remaining) {
        while (remaining > 0) {
            const int bytes = recv(socket, output, remaining, 0);
            Check(bytes > 0, "receive WebSocket frame");
            output += bytes;
            remaining -= bytes;
        }
    }
    void VerifyWebSocketHeartbeat(webradar::WEBRadar& server, uint16_t port,
        esp::WebRadarSnapshot& snapshot) {
        std::jthread producer([&](std::stop_token stop) {
            while (!stop.stop_requested()) {
                snapshot.captureTickMs += 16;
                server.UpdateSnapshot(snapshot);
                std::this_thread::sleep_for(16ms);
            }
        });
        Socket s;
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = htons(port);
        const DWORD timeout = 3000;
        setsockopt(s.value, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
        Check(connect(s.value, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0, "connect WebSocket");
        const std::string upgrade = "GET /api/ws?pv=2 HTTP/1.1\r\nHost: localhost\r\n"
            "Upgrade: websocket\r\nConnection: Upgrade\r\n"
            "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n";
        Check(webradar::runtime::SendAll(s.value, upgrade.data(), upgrade.size()), "send WebSocket upgrade");
        std::string headers;
        while (!headers.ends_with("\r\n\r\n") && headers.size() < 4096) {
            char byte{};
            ReceiveExact(s.value, &byte, 1);
            headers.push_back(byte);
        }
        Check(headers.starts_with("HTTP/1.1 101"), "WebSocket upgrade");
        const auto deadline = std::chrono::steady_clock::now() + 28s;
        int snapshots = 0;
        bool ping = false;
        while (std::chrono::steady_clock::now() < deadline) {
            unsigned char frame[2]{};
            ReceiveExact(s.value, reinterpret_cast<char*>(frame), 2);
            Check((frame[1] & 0x80) == 0, "unmasked server frame");
            int length = frame[1] & 0x7F;
            if (length == 126) {
                unsigned char extended[2]{};
                ReceiveExact(s.value, reinterpret_cast<char*>(extended), 2);
                length = (extended[0] << 8) | extended[1];
            } else {
                Check(length != 127, "small WebSocket regression frame");
            }
            std::string body(static_cast<size_t>(length), '\0');
            ReceiveExact(s.value, body.data(), length);
            const int opcode = frame[0] & 0x0F;
            if (opcode == 9) {
                Check(body.empty() && snapshots >= 100, "heartbeat during continuous data");
                const unsigned char pong[]{0x8A, 0x80, 1, 2, 3, 4};
                Check(webradar::runtime::SendAll(s.value, reinterpret_cast<const char*>(pong), sizeof(pong)),
                    "send masked pong");
                ping = true;
            } else if (opcode == 1) {
                Check(!Json::parse(body).at("p").empty(), "snapshot on live WebSocket");
                ++snapshots;
                if (ping) return;
            } else {
                Check(false, "unexpected WebSocket opcode");
            }
        }
        Check(false, "missing heartbeat during continuous data");
    }
    bool HasEntities(bool present) {
        std::lock_guard lock(payloadMutex);
        return payload.is_object() && !payload.at("p").empty() == present;
    }
}
namespace esp {
    void RequestCacheRefresh() {}
    uint64_t GetPublishCount() { return producerGeneration.load(std::memory_order_acquire); }
    bool GetWebRadarSnapshot(WebRadarSnapshot* snapshot) {
        ++snapshotCopies;
        std::lock_guard lock(producerMutex);
        *snapshot = producerSnapshot;
        return true;
    }
    DebugStats GetDebugStats() {
        DebugStats sample{};
        sample.dataWorkerTargetHz = 90;
        sample.uptimeUs = 1150000;
        sample.stageWindow.sampledAtUs = 1000000;
        sample.cycleWindowAgeUs = 1000000;
        sample.cycleSampleCount10s = 91;
        sample.cycleObservedHz = 90.0;
        sample.overlay.visible = true;
        sample.overlay.framesRecorded = 1275;
        sample.overlay.lastFrameAgeUs = 210;
        sample.overlay.frameUs = 4180;
        sample.overlay.drawUs = 440;
        sample.overlay.menuOpen = true;
        sample.overlay.menuUs = 97;
        sample.overlay.menuFirstFrameUs = 270;
        ui::metrics::MenuHistory tabs;
        tabs.Record("Settings", 850);
        tabs.Record("Settings", 112);
        tabs.Record("Profiles", 75);
        tabs.Record("Profiles", 15);
        tabs.Record("Input Device", 100);
        tabs.Record("Input Device", 60);
        tabs.Record("World", 410);
        tabs.Close();
        tabs.Record("World", 350);
        tabs.Record("Settings", 270);
        tabs.Record("Settings", 97);
        sample.overlay.menu = tabs.Read();
        sample.overlay.lastSlowUs = 54100;
        sample.overlay.lastSlowMenuUs = 187;
        sample.overlay.lastSlowDrawUs = 780;
        sample.overlay.lastSlowPacingUs = 52400;
        sample.overlay.lastSlowMessagesUs = 142;
        sample.overlay.lastSlowPresentUs = 600;
        return sample;
    }
}
namespace runtime_offsets {
    Values Get() { return {}; }
}
namespace config {
    std::string testProfile = "KevqDefault";
    std::map<std::string,app::state::EspSettings> testProfiles{{"KevqDefault",{}}};
    std::string GetActiveProfile() { return testProfile; }
    std::vector<std::string> ListProfiles() {
        std::vector<std::string> names;
        for (const auto& entry : testProfiles) names.push_back(entry.first);
        return names;
    }
    bool SaveNamed(const std::string& name) { testProfiles[name] = g::espSettings; testProfile = name; return true; }
    bool LoadNamed(const std::string& name) {
        if (!testProfiles.contains(name)) return false;
        g::espSettings = testProfiles.at(name);
        testProfile = name;
        return true;
    }
    AsyncSaveStatus GetAsyncSaveStatus() { return {}; }
}
namespace app::input {
    DeviceStatus testDevice;
    DeviceStatus GetDeviceStatus() { return testDevice; }
    void SetSelectedDevice(DeviceKind kind) { testDevice.selected = kind; testDevice.state = ConnectionState::Disconnected; }
    void SetKmBoxNetConfig(KmBoxNetConfig) {}
    bool RequestConnectAndTest(uint32_t baud) {
        testDevice.state = ConnectionState::Connected;
        testDevice.serialBaudRate = baud;
        testDevice.port = "COM-TEST";
        ++testDevice.moveCompletions;
        return true;
    }
    bool RequestDisconnect() { testDevice.state = ConnectionState::Disconnected; return true; }
    bool RequestMovementTest() { if (testDevice.state != ConnectionState::Connected) return false; ++testDevice.moveRequests; return true; }
}
namespace overlay {
    std::vector<std::string> GetMonitorNames() { return {"Test monitor 1","Test monitor 2"}; }
}
namespace app::updates {
    bool RequestCheck() noexcept { return true; }
    Status GetStatus() { Status status; status.canCheck = true; return status; }
}
namespace app::paths {
    std::filesystem::path GetWebMenuAccessPath() {
        static const auto path = std::filesystem::temp_directory_path() /
            ("webmenu-test-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()) + ".json");
        return path;
    }
    std::filesystem::path ResolveWebRadarAssetDirectory() {
        return std::filesystem::current_path() / "src/Features/WebRadar/Assets";
    }
    std::filesystem::path ResolveWebRadarAssetPath(const std::filesystem::path& relative) {
        return ResolveWebRadarAssetDirectory() / relative;
    }
}
namespace app::localization {
    CatalogState GetCatalogState(Language) noexcept { return CatalogState::Ready; }
    std::atomic<Language> currentLanguage = Language::English;
    Language GetLanguage() noexcept { return currentLanguage.load(); }
    void SetLanguage(Language language, bool) noexcept { currentLanguage.store(language); }
    const char* LanguageCode(Language language) noexcept { return language == Language::English ? "en" : "zh-CN"; }
    const char* Get(const char* text) noexcept { return text; }
}
namespace webradar::remote {
    void Start() {}
    void Stop() {}
    void Configure(const Settings&) {}
    bool HasActiveConsumerDemand() { return remoteDemand.load(); }
    void Publish(const std::string& value) {
        std::lock_guard lock(payloadMutex);
        payload = Json::parse(value);
    }
}
int main(int argc, char** argv)
{
    if (argc == 2 && std::string_view(argv[1]) == "--diagnostics-only") {
        using esp::diagnostics::WorldPhase;
        esp::diagnostics::WorldPass pass;
        pass.sinceUs = 100;
        pass.Step(WorldPhase::Primary, 120);
        pass.Service(3000, 2800);
        pass.Service(500, 400);
        pass.Step(WorldPhase::Classification, 4000);
        pass.Step(WorldPhase::Count, 4100);
        esp::diagnostics::worldTiming.Record(pass, false, true, 4000, 600);
        pass = {};
        pass.sinceUs = 100;
        pass.Step(WorldPhase::Details, 125);
        pass.Service(4200, 3900);
        pass.Step(WorldPhase::Count, 4500);
        esp::diagnostics::worldTiming.Record(pass, true, false, 4400, 700);
        esp::render::RecordPlayerFrame(esp::render::PlayerFrame::Submitted);
        esp::render::RecordPlayerFrame(esp::render::PlayerFrame::NoView);
        esp::render::rejectedProjectionFrames.store(2);
        for (bool pretty : {false, true}) {
            const auto root = Json::parse(webradar::diagnostics::BuildDiagnosticsJson({}, pretty));
            const auto& timing = root.at("world").at("timing");
            const auto& regular = timing.at("regular");
            Check(regular.at("passes") == 1 && regular.at("committed") == 1 &&
                regular.at("primary").at("elapsed_us") == 3880 &&
                regular.at("primary").at("service_us") == 3500 &&
                regular.at("primary").at("library_us") == 3200 &&
                regular.at("primary").at("calls") == 2 &&
                regular.at("classification").at("elapsed_us") == 100,
                "world timing separates nested service calls from phase totals");
            Check(timing.at("heavy") == timing.at("over_4ms") &&
                timing.at("heavy").at("passes") == 1 && timing.at("heavy").at("committed") == 0 &&
                timing.at("over_4ms").at("thread_cycles") == 700 &&
                timing.at("over_4ms").at("details").at("service_us") == 4200 &&
                timing.at("over_4ms").at("details").at("library_us") == 3900,
                "world timing is cumulative and counts passes strictly over 4 ms");
            Check(root.at("pipeline").at("fresh") && root.at("pipeline").at("age_us") == 150000 &&
                root.at("pipeline").at("effective_hz") == 90.0 &&
                root.at("pipeline").at("budget_us") == 11111, "rate and budget from telemetry");
            const auto& overlay = root.at("overlay");
            const auto& frames = overlay.at("player_frames");
            Check(frames.size() == esp::render::kPlayerFrameNames.size() &&
                frames.at("submitted") == 1 && frames.at("no_view") == 1 &&
                frames.at("stale_snapshot") == 0 && overlay.at("rejected_projection_frames") == 2,
                "player frame diagnostics are cumulative across polls");
            const auto& slow = overlay.at("last_slow");
            Check(overlay.at("frame_us") == 4180 && overlay.at("draw_us") == 440, "frame times unchanged");
            Check(overlay.at("visible") == true && overlay.at("frame_id") == 1275 &&
                overlay.at("frame_age_us") == 210, "overlay frame freshness");
            Check(overlay.at("menu_open") == true && overlay.at("menu_build_us") == 97 &&
                overlay.at("menu_first_build_us") == 270, "menu timing");
            const auto& tabs = overlay.at("menu_tabs_since_start");
            const auto& settings = tabs.at("Settings");
            Check(overlay.at("menu_tab") == "Settings" && tabs.size() == 4 &&
                tabs.at("Profiles").at("max_us") == 15 && tabs.at("Input Device").at("max_us") == 60 &&
                settings.at("visits") == 2 && settings.at("last_open_us") == 270 &&
                settings.at("max_open_us") == 850 && settings.at("steady_samples") == 2 &&
                settings.at("max_us") == 112 && settings.at("p95_us") == 112 &&
                tabs.at("World").at("visits") == 2 && tabs.at("World").at("steady_samples") == 0,
                "separate tab opening and steady frames");
            Check(slow.at("frame_us") == 54100 && slow.at("draw_us") == 780 &&
                slow.at("menu_build_us") == 187 && slow.at("pacing_us") == 52400 &&
                slow.at("messages_us") == 142 && slow.at("present_us") == 600, "slow frame breakdown");
        }
        std::cout << "Diagnostics JSON checks passed.\n";
        return 0;
    }
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return 1;
    int result = 0;
    try {
        Check(!webradar::runtime::IsSnapshotReceiptFresh(0, 0), "missing receipt");
        Check(!webradar::runtime::IsSnapshotReceiptFresh(1000, 999), "future receipt");
        Check(webradar::runtime::IsSnapshotReceiptFresh(1000, 1500), "receipt boundary");
        Check(!webradar::runtime::IsSnapshotReceiptFresh(1000, 1501), "expired receipt");
        webradar::WEBRadar server;
        const auto port = FreePort();
        server.Configure(true, 17, port, "", false, {});
        server.Start();
        Wait([&] { return server.GetStats().serverListening; }, "HTTP startup");
        Check(!server.HasActiveConsumers(), "no capture demand before a client requests data");
        if (argc == 2 && std::string_view(argv[1]) == "--menu-preview") {
            g::webRadarEnabled = true;
            std::cout << "http://127.0.0.1:" << port << "/" << std::endl;
            const auto end = std::chrono::steady_clock::now() + 6min;
            while (std::chrono::steady_clock::now() < end) {
                webradar::menu::Sync();
                std::this_thread::sleep_for(16ms);
            }
            server.Stop();
            WSACleanup();
            return 0;
        }
        VerifyMenu(port);
        auto snapshot = std::make_unique<esp::WebRadarSnapshot>();
        snapshot->localPos = {NAN, NAN, NAN};
        strcpy_s(snapshot->mapKey, "de_inferno");
        snapshot->captureTickMs = 1000;
        snapshot->sceneSerial = 7;
        snapshot->sceneState = esp::WebRadarSceneState::Active;
        auto& player = snapshot->players[0];
        player.valid = true;
        player.pawn = 0x10000;
        player.pawnHandle = 0x12340001;
        player.health = 100;
        player.team = 3;
        player.position = {100, 200, 30};
        player.grenadeCount = 2;
        player.grenadeIds[0] = player.grenadeIds[1] = 43;
        strcpy_s(player.name, "Regression");
        snapshot->bomb.dropped = true;
        snapshot->bomb.position = {50, 60, 70};
        snapshot->worldMarkerCount = 1;
        snapshot->worldMarkers[0] = {2, {60, 70, 80}, 46, 5.0f};
        server.UpdateSnapshot(*snapshot);
        Wait([] { return HasEntities(true); }, "first snapshot");
        const auto first = Live(port);
        Check(server.HasActiveConsumers(), "HTTP polling must activate the capture producer");
        Check(first.at("p").size() == 1 && first.at("w").size() == 1, "live entities");
        Check(first.at("p")[0][12] == Json::array({43, 43}), "both flashbangs reach the viewer");
        Check(first.at("scene") == 7 && first.at("scene_state") == "active" &&
            first.at("ids")[1] == player.pawnHandle, "scene and player identity on wire");
        Wait([] { return HasEntities(false); }, "producer stall clears snapshot", 1500ms);
        const auto expired = Live(port);
        Check(expired.at("p").empty() && expired.at("w").empty() && expired.at("b")[0] == 0,
            "expired HTTP data");
        Check(first.at("sid") == expired.at("sid") && expired.at("seq") > first.at("seq") &&
            expired.at("ts") >= first.at("ts"), "ordered clear frame");
        Check(expired.at("scene") == 7 && expired.at("scene_state") == "stale",
            "producer stall is not a new scene or menu");
        const auto sent = server.GetStats().sentPackets;
        std::this_thread::sleep_for(200ms);
        Check(server.GetStats().sentPackets == sent, "expiry publishes once");
        snapshot->captureTickMs = 3000;
        server.UpdateSnapshot(*snapshot);
        Wait([] { return HasEntities(true); }, "producer recovery");
        const auto recovered = Live(port);
        Check(recovered.at("seq") > expired.at("seq") && recovered.at("ts") > expired.at("ts"),
            "ordered recovery");
        snapshot->sceneSerial = 8;
        snapshot->captureTickMs = 3100;
        strcpy_s(snapshot->mapKey, "de_mirage");
        player.pawnHandle += 0x10000;
        server.UpdateSnapshot(*snapshot);
        Wait([&] { return Live(port).value("scene", 0) == 8; }, "second scene");
        const auto secondScene = Live(port);
        Check(secondScene.at("map") == "de_mirage" && secondScene.at("scene_state") == "active" &&
            secondScene.at("ids")[1] == player.pawnHandle, "no first-map identity on second map");
        player.health = 0;
        player.position = {NAN, NAN, NAN};
        snapshot->captureTickMs = 3200;
        server.UpdateSnapshot(*snapshot);
        Wait([&] {
            const auto frame = Live(port);
            return frame.at("p").size() == 1 && frame.at("p")[0][5].is_null();
        }, "positionless death preserves roster without fake coordinates");
        const auto dead = Live(port).at("p")[0];
        Check(dead[1] == "Regression" && dead[2] == 3 && dead[6] == 0 &&
            (dead[3].get<uint32_t>() & 1u) != 0, "positionless dead card metadata");
        player.health = 100;
        snapshot->captureTickMs = 3300;
        server.UpdateSnapshot(*snapshot);
        Wait([] { return HasEntities(false); }, "positionless alive row is not a map marker");
        player.position = {110, 210, 30};
        snapshot->captureTickMs = 3400;
        server.UpdateSnapshot(*snapshot);
        Wait([] { return HasEntities(true); }, "respawn restores coordinates");
        VerifyWebSocketHeartbeat(server, port, *snapshot);
        Wait([&] { return !server.HasActiveConsumers(); }, "demand expires after clients disconnect", 3500ms);
        server.Configure(true, 2000, port, "", false, {});
        Wait([] { return HasEntities(false); }, "expiry independent of slow publish rate", 1500ms);
        server.Stop();
        server.Start();
        Wait([&] { return server.GetStats().serverListening; }, "server restart");
        Check(Live(port).at("p").empty(), "no old entities after restart");
        server.Stop();
        for (int attempt = 0; attempt < 8; ++attempt) {
            server.Configure(true, 2000, port, "", false, {});
            server.Start();
            server.Configure(true, 2000, port, "", true, {});
            Wait([&] { return server.GetStats().serverListening && IsBoundOn(port, INADDR_ANY); },
                "LAN mode follows latest settings immediately after start");
            Check(Live(port).at("p").empty(), "HTTP while LAN is enabled");
            server.Configure(true, 2000, port, "", false, {});
            Wait([&] { return server.GetStats().serverListening && IsBoundOn(port, INADDR_LOOPBACK); },
                "turning off LAN rebinds to loopback");
            Check(!IsBoundOn(port, INADDR_ANY), "old wildcard listener closed");
            server.Configure(false, 2000, port, "", false, {});
            Wait([&] { return !IsBoundOn(port, INADDR_LOOPBACK); }, "disable releases port");
            server.Stop();
        }
        server.Configure(true, 17, port, "", false, {});
        server.Start();
        Wait([&] { return server.GetStats().serverListening; }, "standalone worker startup");
        {
            webradar::diagnostics::SetTargetStatusProvider([] {
                target::RuntimeStatus status{};
                status.phase = target::RuntimePhase::Ready;
                status.workUs = 320;
                return status;
            });
            const std::string diagResp = HttpGetRaw(port, "/api/diagnostics");
            Check(diagResp.starts_with("HTTP/1.1 200"), "/api/diagnostics 200");
            const auto bodyPos = diagResp.find("\r\n\r\n");
            Check(bodyPos != std::string::npos, "/api/diagnostics body");
            const auto diagJson = Json::parse(diagResp.substr(bodyPos + 4));
            Check(diagJson.contains("pipeline") && diagJson.at("pipeline").contains("p999_us"), "pipeline p999_us");
            Check(diagJson.contains("stage_stats") && diagJson.at("stage_stats").at("lanes").contains("commit"), "stage_stats lanes");
            Check(diagJson.at("stages_us").contains("commit"), "stages_us commit");
            Check(diagJson.at("dma").contains("p95_us") && diagJson.at("dma").contains("read_quality_1s"), "dma HDR + 1s quality");
            Check(diagJson.at("camera").contains("p95_us"), "camera HDR quantiles");
            Check(diagJson.at("overlay").contains("p95_frame_us"), "overlay HDR quantiles");
            Check(diagJson.contains("subsystems") && diagJson.contains("webradar"), "subsystems and webradar sections");
            Check(diagJson.at("target").at("phase") == "ready" && diagJson.at("target").at("work_us") == 320, "target diagnostics provider");
            const std::string blockedDiag = HttpGetRaw(port, "/api/diagnostics", "Origin: http://evil.example\r\n");
            Check(blockedDiag.starts_with("HTTP/1.1 403"), "/api/diagnostics blocks cross-origin");
            const std::string dashResp = HttpGetRaw(port, "/diagnostics");
            Check(dashResp.starts_with("HTTP/1.1 200") && dashResp.find("KevqDMA Live Diagnostics") != std::string::npos, "/diagnostics dashboard HTML");
            const std::string blockedDash = HttpGetRaw(port, "/diagnostics", "Origin: http://evil.example\r\n");
            Check(blockedDash.starts_with("HTTP/1.1 403"), "/diagnostics blocks cross-origin");
            const std::string blockedSse = HttpGetRaw(port, "/api/diagnostics/stream", "Origin: http://evil.example\r\n");
            Check(blockedSse.starts_with("HTTP/1.1 403"), "/api/diagnostics/stream blocks cross-origin");

            // Non-blocking slowloris resilience test: 3 stalled partial HTTP sockets must NOT block healthy clients.
            {
                Socket slow1, slow2, slow3;
                sockaddr_in addr{};
                addr.sin_family = AF_INET;
                addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                addr.sin_port = htons(port);
                const char partial[] = "GET /api/pi";
                for (SOCKET s : { slow1.value, slow2.value, slow3.value }) {
                    Check(connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0, "slowloris connect");
                    Check(send(s, partial, static_cast<int>(sizeof(partial) - 1), 0) > 0, "slowloris partial send");
                }
                const auto t0 = std::chrono::steady_clock::now();
                for (int i = 0; i < 20; ++i) {
                    const std::string ping = HttpGetRaw(port, "/api/ping");
                    Check(ping.starts_with("HTTP/1.1 200") && ping.ends_with("\r\n\r\nok"), "ping during slowloris");
                }
                const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - t0).count();
                Check(elapsedMs < 350, "non-blocking server must serve 20 requests despite 3 stalled slowloris clients");
                std::cout << "[LIVE] Slowloris test: 20 healthy requests served in " << elapsedMs
                          << " ms while 3 stalled clients held open\n";
            }

            // Live HTTP/1.1 Keep-Alive vs Connection: close benchmark on /api/diagnostics.
            {
                constexpr int kBenchCount = 200;
                const auto tCloseStart = std::chrono::steady_clock::now();
                for (int i = 0; i < kBenchCount; ++i) {
                    const std::string r = HttpGetRaw(port, "/api/diagnostics");
                    Check(r.starts_with("HTTP/1.1 200"), "close bench status");
                }
                const auto closeUs = std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - tCloseStart).count();

                const uint64_t reusesBefore = server.GetStats().keepAliveReuses;
                auto openKeepAlive = [port]() {
                    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
                    Check(s != INVALID_SOCKET, "ka socket");
                    const BOOL nodelay = TRUE;
                    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));
                    const DWORD timeout = 2000;
                    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
                    sockaddr_in addr{};
                    addr.sin_family = AF_INET;
                    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                    addr.sin_port = htons(port);
                    Check(connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0, "ka connect");
                    return s;
                };
                SOCKET kaSock = openKeepAlive();
                std::string rxBuf;
                const std::string kaReq = "GET /api/diagnostics HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: keep-alive\r\n\r\n";
                const auto tKaStart = std::chrono::steady_clock::now();
                for (int i = 0; i < kBenchCount; ++i) {
                    Check(webradar::runtime::SendAll(kaSock, kaReq.data(), kaReq.size()), "ka send");
                    size_t hdrEnd = std::string::npos;
                    while ((hdrEnd = rxBuf.find("\r\n\r\n")) == std::string::npos) {
                        char tmp[4096];
                        const int n = recv(kaSock, tmp, sizeof(tmp), 0);
                        Check(n > 0, "ka recv header");
                        rxBuf.append(tmp, static_cast<size_t>(n));
                    }
                    const std::string hdrs = rxBuf.substr(0, hdrEnd);
                    Check(hdrs.starts_with("HTTP/1.1 200"), "ka status 200");
                    const auto clPos = hdrs.find("Content-Length: ");
                    Check(clPos != std::string::npos, "ka content-length");
                    const size_t bodyLen = static_cast<size_t>(std::stoull(hdrs.substr(clPos + 16)));
                    const size_t totalLen = hdrEnd + 4 + bodyLen;
                    while (rxBuf.size() < totalLen) {
                        char tmp[4096];
                        const int n = recv(kaSock, tmp, sizeof(tmp), 0);
                        Check(n > 0, "ka recv body");
                        rxBuf.append(tmp, static_cast<size_t>(n));
                    }
                    const bool serverClosed = hdrs.find("Connection: close") != std::string::npos;
                    if (i == kBenchCount - 1) {
                        const auto parsed = Json::parse(rxBuf.substr(hdrEnd + 4, bodyLen));
                        Check(parsed.at("webradar").at("keep_alive_reuses").get<uint64_t>() > reusesBefore,
                            "keep_alive_reuses reported in diagnostics JSON");
                    }
                    rxBuf.erase(0, totalLen);
                    if (serverClosed && i + 1 < kBenchCount) {
                        closesocket(kaSock);
                        kaSock = openKeepAlive();
                        rxBuf.clear();
                    }
                }
                const auto kaUs = std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - tKaStart).count();
                closesocket(kaSock);
                const uint64_t reusesDelta = server.GetStats().keepAliveReuses - reusesBefore;
                Check(reusesDelta >= 190, "HTTP/1.1 keep-alive connection reuse count");
                std::cout << "[BENCH] HTTP " << kBenchCount << "x /api/diagnostics: close=" << closeUs
                          << " us vs keep-alive=" << kaUs << " us (reuses=" << reusesDelta << ")\n";

                // Pure HTTP transport overhead benchmark on /api/ping (close vs keep-alive).
                const auto tPingCloseStart = std::chrono::steady_clock::now();
                for (int i = 0; i < kBenchCount; ++i) {
                    const std::string r = HttpGetRaw(port, "/api/ping");
                    Check(r.starts_with("HTTP/1.1 200"), "ping close status");
                }
                const auto pingCloseUs = std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - tPingCloseStart).count();

                SOCKET pingKa = openKeepAlive();
                rxBuf.clear();
                const std::string pingKaReq = "GET /api/ping HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: keep-alive\r\n\r\n";
                const auto tPingKaStart = std::chrono::steady_clock::now();
                for (int i = 0; i < kBenchCount; ++i) {
                    Check(webradar::runtime::SendAll(pingKa, pingKaReq.data(), pingKaReq.size()), "ping ka send");
                    size_t hdrEnd = std::string::npos;
                    while ((hdrEnd = rxBuf.find("\r\n\r\n")) == std::string::npos) {
                        char tmp[1024];
                        const int n = recv(pingKa, tmp, sizeof(tmp), 0);
                        Check(n > 0, "ping ka recv");
                        rxBuf.append(tmp, static_cast<size_t>(n));
                    }
                    const std::string hdrs = rxBuf.substr(0, hdrEnd);
                    Check(hdrs.starts_with("HTTP/1.1 200"), "ping ka 200");
                    const size_t totalLen = hdrEnd + 4 + 2; // "ok"
                    while (rxBuf.size() < totalLen) {
                        char tmp[1024];
                        const int n = recv(pingKa, tmp, sizeof(tmp), 0);
                        Check(n > 0, "ping ka body recv");
                        rxBuf.append(tmp, static_cast<size_t>(n));
                    }
                    const bool serverClosed = hdrs.find("Connection: close") != std::string::npos;
                    rxBuf.erase(0, totalLen);
                    if (serverClosed && i + 1 < kBenchCount) {
                        closesocket(pingKa);
                        pingKa = openKeepAlive();
                        rxBuf.clear();
                    }
                }
                const auto pingKaUs = std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - tPingKaStart).count();
                closesocket(pingKa);
                std::cout << "[BENCH] HTTP " << kBenchCount << "x /api/ping: close=" << pingCloseUs
                          << " us vs keep-alive=" << pingKaUs << " us\n";
            }

            // Live /api/diagnostics/stream SSE push verification.
            {
                Socket sseSock;
                sockaddr_in addr{};
                addr.sin_family = AF_INET;
                addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                addr.sin_port = htons(port);
                const DWORD timeout = 2000;
                setsockopt(sseSock.value, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
                Check(connect(sseSock.value, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0, "diag SSE connect");
                const std::string req = "GET /api/diagnostics/stream?interval=100 HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
                Check(webradar::runtime::SendAll(sseSock.value, req.data(), req.size()), "diag SSE send");

                std::string streamBuf;
                bool parsedHeaders = false;
                int eventsReceived = 0;
                bool sawActiveStreamCount = false;
                const auto deadline = std::chrono::steady_clock::now() + 1500ms;
                while (eventsReceived < 3 && std::chrono::steady_clock::now() < deadline) {
                    char tmp[4096];
                    const int n = recv(sseSock.value, tmp, sizeof(tmp), 0);
                    Check(n > 0, "diag SSE recv");
                    streamBuf.append(tmp, static_cast<size_t>(n));

                    if (!parsedHeaders) {
                        const auto hdrEnd = streamBuf.find("\r\n\r\n");
                        if (hdrEnd == std::string::npos)
                            continue;
                        const std::string hdrs = streamBuf.substr(0, hdrEnd);
                        Check(hdrs.starts_with("HTTP/1.1 200") &&
                            hdrs.find("Content-Type: text/event-stream") != std::string::npos,
                            "diag SSE headers");
                        streamBuf.erase(0, hdrEnd + 4);
                        parsedHeaders = true;
                    }

                    size_t sep = std::string::npos;
                    while ((sep = streamBuf.find("\n\n")) != std::string::npos) {
                        const std::string frame = streamBuf.substr(0, sep);
                        streamBuf.erase(0, sep + 2);
                        const auto dataPos = frame.find("data: ");
                        Check(frame.find("event: diagnostics") != std::string::npos && dataPos != std::string::npos,
                            "diag SSE frame format");
                        const auto j = Json::parse(frame.substr(dataPos + 6));
                        Check(j.contains("pipeline") && j.contains("webradar"), "diag SSE json schema");
                        if (j.at("webradar").value("active_diag_streams", 0u) >= 1u)
                            sawActiveStreamCount = true;
                        ++eventsReceived;
                    }
                }
                Check(eventsReceived >= 3, "diag SSE pushed >= 3 live events");
                Check(sawActiveStreamCount, "diag SSE reports active_diag_streams >= 1");
                std::cout << "[LIVE] /api/diagnostics/stream pushed " << eventsReceived << " valid SSE JSON frames\n";
            }

            webradar::diagnostics::SetTargetStatusProvider({});
        }
        {
            std::lock_guard lock(producerMutex);
            producerSnapshot = *snapshot;
            producerSnapshot.captureTickMs += 100;
            producerSnapshot.sceneSerial = 9;
            producerGeneration.store(1, std::memory_order_release);
        }
        Wait([&] {
            const auto frame = Live(port);
            return frame.value("scene", 0) == 9 && frame.at("p").size() == 1;
        }, "worker captures producer without overlay ticks");
        server.Stop();
        remoteDemand = false;
        server.Start();
        Wait([&] { return server.GetStats().serverListening; }, "idle restart");
        const auto copies = snapshotCopies.load();
        const auto beforeIdle = server.GetStats().sentPackets;
        for (unsigned i = 0; i < 12; ++i) {
            ++producerGeneration;
            Check(HttpGetRaw(port,"/api/diagnostics").starts_with("HTTP/1.1 200"), "idle diagnostics");
            std::this_thread::sleep_for(25ms);
        }
        Check(snapshotCopies == copies && server.GetStats().sentPackets == beforeIdle &&
            server.GetStats().sendHz == 0.0, "no capture or serialization for diagnostics-only clients");
        Check(Live(port).at("p").empty(), "wake must not replay a previous session");
        Wait([&] { return server.GetStats().sentPackets > beforeIdle; }, "first client wakes idle publisher", 500ms);
        Check(Live(port).value("scene",0) == 9, "resumed server has current producer state");
        Wait([&] { return !server.HasActiveConsumers() && server.GetStats().sendHz == 0.0; },
            "idle after polling stops", 3600ms);
        const auto afterIdle = server.GetStats().sentPackets;
        ++producerGeneration;
        std::this_thread::sleep_for(300ms);
        Check(server.GetStats().sentPackets == afterIdle, "no publication without a subscriber");
        remoteDemand = true;
        Wait([&] { return server.GetStats().sentPackets > afterIdle; }, "remote-only demand resumes publication", 800ms);
        server.Stop();
        std::cout << "Diagnostics-only idle, first viewer, timeout and remote-only wake passed.\n";
        std::cout << "Native WebRadar passed: HTTP, producer stall/expiry, recovery, ordered frames, slow cadence, restart, 8 LAN/loopback rebind cycles.\n";
    } catch (const std::exception& error) {
        std::cerr << "Native WebRadar failure: " << error.what() << '\n';
        result = 1;
    }
    WSACleanup();
    return result;
}

    const SOCKET socketHandle = static_cast<SOCKET>(socketHandleValue);

    auto makeReply = [](int status, const char* contentType, std::string_view body,
                        const char* cacheControl, bool keepAlive,
                        const std::string& corsOrigin = std::string("*")) -> HttpDispatchResult {
        HttpDispatchResult result;
        result.action = keepAlive ? HttpAction::SendAndKeepAlive : HttpAction::SendAndClose;
        result.wireResponse = BuildHttpResponseWire(
            status, contentType, body, cacheControl, keepAlive, corsOrigin);
        return result;
    };

    const HttpRequest request = ParseHttpRequest(rawRequest);
    if (request.method.empty()) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++stats_.failedPackets;
        }
        return makeReply(400, "text/plain; charset=utf-8", "Bad request", "no-store", false);
    }

    const bool isHttp11 = (_stricmp(request.version.c_str(), "HTTP/1.1") == 0);
    const bool connClose = HeaderContainsValue(request.headers, "connection", "close");
    const bool connKeepAlive = HeaderContainsValue(request.headers, "connection", "keep-alive");
    const bool wantKeepAlive = !connClose && requestsServedOnConn < 127u && (isHttp11 || connKeepAlive);

    if (request.path == "/api/webmenu") {
        auto result = HandleWebMenu(socketHandle, request);
        if (result.status == 200) {
            const auto action = request.headers.find("x-webmenu");
            if (action != request.headers.end() && action->second == "diagnostics")
                result.body = webradar::diagnostics::BuildDiagnosticsJson(GetStats(),false);
            if (action != request.headers.end() && action->second == "dashboard") {
                result.body = webradar::diagnostics::DashboardHtml();
                return makeReply(200,"text/html; charset=utf-8",result.body,"no-store",wantKeepAlive,std::string());
            }
        }
        const bool reuse = wantKeepAlive && (result.status == 200 || result.status == 202);
        return makeReply(result.status, "application/json; charset=utf-8", result.body,
            "no-store", reuse, std::string());
    }

    if (_stricmp(request.method.c_str(), "GET") != 0)
        return makeReply(405, "text/plain; charset=utf-8", "Method not allowed", "no-store", false);

    if (request.path == "/favicon.ico")
        return makeReply(200, "image/x-icon", "", "public, max-age=86400", wantKeepAlive);

    if (request.path == "/api/diagnostics" ||
        request.path == "/diagnostics" ||
        request.path == "/api/diagnostics/stream") {
        sockaddr_in peer = {};
        int peerLength = sizeof(peer);
        if (getpeername(socketHandle, reinterpret_cast<sockaddr*>(&peer), &peerLength) != 0 ||
            peer.sin_family != AF_INET ||
            (ntohl(peer.sin_addr.s_addr) >> 24) != 127u ||
            request.headers.contains("origin")) {
            return makeReply(403, "text/plain; charset=utf-8",
                "Local diagnostics only", "no-store", false, std::string());
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++stats_.servedRequests;
            stats_.lastRequestUnixMs = UnixNowMs();
        }

        if (request.path == "/diagnostics") {
            return makeReply(200, "text/html; charset=utf-8",
                webradar::diagnostics::DashboardHtml(), "no-store", wantKeepAlive, std::string());
        }

        if (request.path == "/api/diagnostics/stream") {
            uint64_t intervalMs = 300;
            const auto it = request.query.find("interval");
            if (it != request.query.end() && !it->second.empty()) {
                uint64_t parsed = 0;
                bool valid = true;
                for (char c : it->second) {
                    if (c < '0' || c > '9') {
                        valid = false;
                        break;
                    }
                    parsed = parsed * 10u + static_cast<uint64_t>(c - '0');
                    if (parsed > 10000u)
                        break;
                }
                if (valid)
                    intervalMs = std::clamp<uint64_t>(parsed, 100u, 2000u);
            }

            const std::string jsonBody = webradar::diagnostics::BuildDiagnosticsJson(GetStats(), false);
            HttpDispatchResult result;
            result.action = HttpAction::StartDiagStream;
            result.diagIntervalMs = intervalMs;
            result.wireResponse = BuildSseHeadersWire(std::string());
            result.wireResponse += BuildSseEventWire("diagnostics", jsonBody);
            return result;
        }

        const auto prettyIt = request.query.find("pretty");
        const bool pretty = prettyIt != request.query.end() &&
            (prettyIt->second == "1" || prettyIt->second == "true");
        const std::string jsonBody = webradar::diagnostics::BuildDiagnosticsJson(GetStats(), pretty);
        return makeReply(200, "application/json; charset=utf-8",
            jsonBody, "no-store", wantKeepAlive, std::string());
    }

    std::vector<std::string> allowlistCopy;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        allowlistCopy = settings_.originAllowlist;
    }
    const bool isApiPath =
        request.path == "/api/ws" ||
        request.path == "/api/live" ||
        request.path == "/api/stream" ||
        request.path == "/api/status" ||
        request.path == "/api/ping";
    std::string corsOrigin = isApiPath
        ? ResolveAllowedOrigin(allowlistCopy, request.headers)
        : std::string("*");
    if (isApiPath && corsOrigin.empty()) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++stats_.failedPackets;
        }
        return makeReply(403, "text/plain; charset=utf-8", "Origin not allowed", "no-store", false, std::string());
    }

    if (request.path == "/api/ws") {
        const bool isUpgrade = HeaderContainsValue(request.headers, "connection", "upgrade") &&
            HeaderContainsValue(request.headers, "upgrade", "websocket");
        const auto keyIt = request.headers.find("sec-websocket-key");
        const auto versionIt = request.headers.find("sec-websocket-version");
        const bool versionOk =
            versionIt != request.headers.end() &&
            app::text::Trim(versionIt->second) == "13";

        if (!isUpgrade || keyIt == request.headers.end() || !versionOk)
            return makeReply(400, "text/plain; charset=utf-8", "Invalid WebSocket upgrade", "no-store", false);

        const std::string acceptKey = BuildWebSocketAcceptKey(app::text::Trim(keyIt->second));
        if (!SendWebSocketHandshakeResponse(socketHandle, acceptKey, corsOrigin)) {
            std::lock_guard<std::mutex> lock(mutex_);
            ++stats_.failedPackets;
            return HttpDispatchResult{ HttpAction::SendAndClose, {}, 0 };
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++stats_.servedRequests;
            stats_.lastRequestUnixMs = UnixNowMs();
        }

        if (!RegisterWebSocketClient(socketHandleValue, RequestedProtocolVersion(request.query))) {
            std::lock_guard<std::mutex> lock(mutex_);
            ++stats_.failedPackets;
            return HttpDispatchResult{ HttpAction::SendAndClose, {}, 0 };
        }

        return HttpDispatchResult{ HttpAction::HandedOff, {}, 0 };
    }

    if (request.path == "/api/live") {
        std::shared_ptr<const std::string> body;
        const int protocolVersion = RequestedProtocolVersion(request.query);
        bool wake = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (settings_.enabled && running_.load(std::memory_order_relaxed)) {
                const auto now = MonotonicNowMs();
                wake = livePollDemandUntilMs_ <= now;
                if (wake) publisherWake_ = true;
                livePollDemandUntilMs_ = now + 3000;
            }
            if (protocolVersion < 2)
                legacyPayloadDemandUntilMs_ = MonotonicNowMs() + 5000;
            body = protocolVersion >= 2 ? latestPayloadJsonV2_ : latestPayloadJson_;
            ++stats_.servedRequests;
            ++stats_.livePollRequests;
            stats_.lastRequestUnixMs = UnixNowMs();
        }
        if (wake || protocolVersion < 2)
            cv_.notify_one();
        static const std::string kEmptyPayload;
        const std::string& bodyRef = body ? *body : kEmptyPayload;
        RecordBytesOut(bodyRef.size());
        return makeReply(200, "application/json; charset=utf-8", bodyRef, "no-store", wantKeepAlive, corsOrigin);
    }

    if (request.path == "/api/stream") {
        std::shared_ptr<const std::string> body;
        const int protocolVersion = RequestedProtocolVersion(request.query);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (protocolVersion < 2)
                legacyPayloadDemandUntilMs_ = MonotonicNowMs() + 30000;
            body = protocolVersion >= 2 ? latestPayloadJsonV2_ : latestPayloadJson_;
            ++stats_.servedRequests;
            stats_.lastRequestUnixMs = UnixNowMs();
        }
        const DWORD streamSendTimeoutMs = 600;
        setsockopt(socketHandle, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&streamSendTimeoutMs), sizeof(streamSendTimeoutMs));

        const BOOL noDelay = TRUE;
        setsockopt(socketHandle, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&noDelay), sizeof(noDelay));
        const int sseSndbuf = 8192;
        setsockopt(socketHandle, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&sseSndbuf), sizeof(sseSndbuf));

        static const std::string kEmptyPayload;
        const std::string& bodyRef = body ? *body : kEmptyPayload;
        std::string initWire = BuildSseHeadersWire(corsOrigin);
        initWire += BuildSseEventWire("snapshot", bodyRef);
        if (!SendAll(socketHandle, initWire.data(), initWire.size())) {
            std::lock_guard<std::mutex> lock(mutex_);
            ++stats_.failedPackets;
            return HttpDispatchResult{ HttpAction::SendAndClose, {}, 0 };
        }
        u_long nonBlocking = 1;
        if (ioctlsocket(socketHandle, FIONBIO, &nonBlocking) == SOCKET_ERROR) {
            std::lock_guard<std::mutex> lock(mutex_);
            ++stats_.failedPackets;
            return HttpDispatchResult{ HttpAction::SendAndClose, {}, 0 };
        }
        RecordBytesOut(bodyRef.size());

        {
            std::lock_guard<std::mutex> lock(streamMutex_);
            streamClients_.push_back(StreamClient{ socketHandleValue, protocolVersion >= 2 ? 2 : 1 });
        }
        WakePublisher();

        return HttpDispatchResult{ HttpAction::HandedOff, {}, 0 };
    }

    if (request.path == "/api/status") {
        const std::string body = BuildStatusJson();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++stats_.servedRequests;
            stats_.lastRequestUnixMs = UnixNowMs();
        }
        return makeReply(200, "application/json; charset=utf-8", body, "no-store", wantKeepAlive, corsOrigin);
    }

    if (request.path == "/api/ping") {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++stats_.servedRequests;
            stats_.lastRequestUnixMs = UnixNowMs();
        }
        return makeReply(200, "text/plain; charset=utf-8", "ok", "no-store", wantKeepAlive, corsOrigin);
    }

    if (request.path == "/maps.json") {
        const std::string body = BuildFallbackMapsJson();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++stats_.servedRequests;
            stats_.lastRequestUnixMs = UnixNowMs();
        }
        return makeReply(200, "application/json; charset=utf-8", body, "no-store", wantKeepAlive);
    }

    std::string servePath = request.path;
    if (servePath.empty() || servePath == "/")
        servePath = "/index.html";

    webradar::EmbeddedAsset embeddedAsset{};
    if (webradar::FindEmbeddedAsset(servePath, &embeddedAsset)) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++stats_.servedRequests;
            stats_.lastRequestUnixMs = UnixNowMs();
        }

        const std::string contentType = GuessContentTypeFromUrl(servePath);
        if (servePath == "/index.html")
            return makeReply(200, contentType.c_str(),
                LocalViewer({static_cast<const char*>(embeddedAsset.data), embeddedAsset.size}),
                "no-store", wantKeepAlive, std::string());
        const std::string lowerServePath = app::text::ToLowerAscii(servePath);
        const bool localeAsset = lowerServePath.starts_with("/locales/");
        const bool volatileAsset =
            servePath == "/index.html" ||
            lowerServePath.ends_with(".js") ||
            lowerServePath.ends_with(".css") ||
            localeAsset;
        const char* cacheControl = volatileAsset
            ? "no-store"
            : "public, max-age=86400, stale-while-revalidate=43200";
        return makeReply(
            200,
            contentType.c_str(),
            std::string_view(static_cast<const char*>(embeddedAsset.data), embeddedAsset.size),
            cacheControl,
            wantKeepAlive);
    }

    const auto assetPath = ResolveStaticAssetPath(request.path);
    if (assetPath.empty())
        return makeReply(404, "text/plain; charset=utf-8", "Not found", "no-store", wantKeepAlive);

    std::error_code ec;
    if (!std::filesystem::exists(assetPath, ec) || !std::filesystem::is_regular_file(assetPath, ec))
        return makeReply(404, "text/plain; charset=utf-8", "Not found", "no-store", wantKeepAlive);

    std::string body;
    if (!ReadEntireFile(assetPath, &body)) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++stats_.failedPackets;
        }
        return makeReply(500, "text/plain; charset=utf-8", "Failed to read asset", "no-store", false);
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        ++stats_.servedRequests;
        stats_.lastRequestUnixMs = UnixNowMs();
    }

    const std::string contentType = GuessContentType(assetPath);
    if (servePath == "/index.html")
        return makeReply(200, contentType.c_str(), LocalViewer(body), "no-store", wantKeepAlive, std::string());
    return makeReply(
        200,
        contentType.c_str(),
        body,
        CacheControlForRequestPath(request.path, assetPath),
        wantKeepAlive);

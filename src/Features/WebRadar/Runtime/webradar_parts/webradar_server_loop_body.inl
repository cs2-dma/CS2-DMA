    WSADATA wsaData = {};
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        std::lock_guard<std::mutex> lock(mutex_);
        stats_.serverListening = false;
        stats_.statusText = "WEBRadar socket init failed";
        ++stats_.failedPackets;
        return;
    }

    constexpr size_t kMaxHttpClients = 64;
    constexpr size_t kMaxDiagSseClients = 8;
    constexpr uint64_t kHeaderTimeoutMs = 1000;
    constexpr uint64_t kKeepAliveIdleTimeoutMs = 15000;
    constexpr uint64_t kWriteStallTimeoutMs = 1500;
    constexpr uint64_t kDiagWriteStallTimeoutMs = 3000;

    struct HttpConn {
        SOCKET socket = INVALID_SOCKET;
        std::string readBuf;
        std::string writeBuf;
        size_t writeOffset = 0;
        uint32_t requestsServed = 0;
        uint64_t lastActivityMs = 0;
        uint64_t headerStartMs = 0;
        uint64_t lastWriteProgressMs = 0;
        bool closeAfterWrite = false;
    };

    struct DiagSseConn {
        SOCKET socket = INVALID_SOCKET;
        std::string writeBuf;
        size_t writeOffset = 0;
        uint64_t intervalMs = 300;
        uint64_t nextPushMs = 0;
        uint64_t lastWriteProgressMs = 0;
    };

    auto closeSocket = [](SOCKET& sock) {
        if (sock != INVALID_SOCKET) {
            shutdown(sock, SD_BOTH);
            closesocket(sock);
            sock = INVALID_SOCKET;
        }
    };

    auto flushNonBlockingWrite = [](SOCKET sock, std::string& buf, size_t& offset,
                                    uint64_t nowMs, uint64_t& lastProgressMs) -> bool {
        while (offset < buf.size()) {
            const size_t remaining = buf.size() - offset;
            const int chunk = static_cast<int>((std::min)(remaining, size_t{65536}));
            const int sent = send(sock, buf.data() + offset, chunk, 0);
            if (sent > 0) {
                offset += static_cast<size_t>(sent);
                lastProgressMs = nowMs;
                continue;
            }
            if (sent == 0)
                return false;
            const int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK)
                return true;
            return false;
        }
        buf.clear();
        offset = 0;
        if (buf.capacity() > size_t{65536})
            std::string().swap(buf);
        return true;
    };

    while (running_.load(std::memory_order_relaxed)) {
        uint16_t targetPort = 0;
        uint64_t revision = 0;
        bool bindLan = false;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            targetPort = settings_.listenPort;
            revision = listenerRevision_.load(std::memory_order_relaxed);
            stats_.enabled = settings_.enabled;
            stats_.listenPort = targetPort;
            bindLan = settings_.bindLan;
            if (!settings_.enabled) {
                stats_.serverListening = false;
                stats_.activeHttpConnections = 0;
                stats_.activeDiagStreams = 0;
                stats_.statusText = "Local WebRadar disabled";
                listenerCv_.wait_for(lock, std::chrono::milliseconds(250), [this] {
                    return !running_.load(std::memory_order_relaxed) ||
                        settings_.enabled;
                });
                continue;
            }
        }

        SOCKET listenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listenSocket == INVALID_SOCKET) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                stats_.serverListening = false;
                stats_.listenPort = targetPort;
                stats_.statusText = "WEBRadar socket create failed";
                ++stats_.failedPackets;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(800));
            continue;
        }

        const BOOL reuseAddr = TRUE;
        setsockopt(listenSocket, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuseAddr), sizeof(reuseAddr));

        sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(targetPort);
        addr.sin_addr.s_addr = bindLan ? htonl(INADDR_ANY) : htonl(INADDR_LOOPBACK);

        if (bind(listenSocket, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR ||
            listen(listenSocket, SOMAXCONN) == SOCKET_ERROR) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                stats_.serverListening = false;
                stats_.listenPort = targetPort;
                stats_.statusText = "WEBRadar port bind failed";
                ++stats_.failedPackets;
            }
            closesocket(listenSocket);
            std::this_thread::sleep_for(std::chrono::milliseconds(800));
            continue;
        }

        u_long listenNonBlocking = 1;
        if (ioctlsocket(listenSocket, FIONBIO, &listenNonBlocking) == SOCKET_ERROR) {
            closesocket(listenSocket);
            std::this_thread::sleep_for(std::chrono::milliseconds(800));
            continue;
        }

        const uintptr_t socketValue = static_cast<uintptr_t>(listenSocket);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!running_.load(std::memory_order_relaxed) ||
                listenerRevision_.load(std::memory_order_relaxed) != revision) {
                closesocket(listenSocket);
                continue;
            }
            listenSocket_.store(socketValue, std::memory_order_relaxed);
            stats_.serverListening = true;
            stats_.listenPort = targetPort;
            if (!stats_.enabled)
                stats_.statusText = "Server listening, WEBRadar disabled";
            else if (stats_.lastUpdateUnixMs == 0)
                stats_.statusText = "Server listening, waiting for snapshot";
        }

        std::vector<HttpConn> httpClients;
        httpClients.reserve(16);
        std::vector<DiagSseConn> diagSseClients;
        diagSseClients.reserve(4);
        std::vector<DiagSseConn> pendingDiagClients;
        std::vector<WSAPOLLFD> pollFds;
        pollFds.reserve(32);

        uint32_t reportedHttp = 0;
        uint32_t reportedDiag = 0;
        auto publishConnCounts = [this, &reportedHttp, &reportedDiag](uint32_t httpCount, uint32_t diagCount) {
            if (httpCount == reportedHttp && diagCount == reportedDiag)
                return;
            reportedHttp = httpCount;
            reportedDiag = diagCount;
            std::lock_guard<std::mutex> lock(mutex_);
            stats_.activeHttpConnections = httpCount;
            stats_.activeDiagStreams = diagCount;
        };

        auto tryProcessHttpRequests = [&](HttpConn& conn, uint64_t nowMs) -> bool {
            for (int pipelined = 0; pipelined < 8 && conn.writeOffset >= conn.writeBuf.size(); ++pipelined) {
                const size_t headerEnd = conn.readBuf.find("\r\n\r\n");
                if (headerEnd == std::string::npos) {
                    if (conn.readBuf.size() >= kMaxHttpRequestSize) {
                        std::lock_guard<std::mutex> lock(mutex_);
                        ++stats_.failedPackets;
                        return false;
                    }
                    break;
                }

                std::string rawRequest = conn.readBuf.substr(0, headerEnd + 4);
                conn.readBuf.erase(0, headerEnd + 4);
                conn.headerStartMs = conn.readBuf.empty() ? 0 : nowMs;
                conn.lastActivityMs = nowMs;

                const uint32_t priorServed = conn.requestsServed;
                HttpDispatchResult dispatched = DispatchHttpRequest(
                    static_cast<uintptr_t>(conn.socket), rawRequest, priorServed);
                if (priorServed > 0) {
                    std::lock_guard<std::mutex> lock(mutex_);
                    ++stats_.keepAliveReuses;
                }
                ++conn.requestsServed;

                if (dispatched.action == HttpAction::HandedOff) {
                    conn.socket = INVALID_SOCKET;
                    return true;
                }

                if (dispatched.action == HttpAction::StartDiagStream) {
                    DiagSseConn sse{};
                    sse.socket = conn.socket;
                    sse.writeBuf = std::move(dispatched.wireResponse);
                    sse.writeOffset = 0;
                    sse.intervalMs = dispatched.diagIntervalMs;
                    sse.nextPushMs = nowMs + sse.intervalMs;
                    sse.lastWriteProgressMs = nowMs;
                    conn.socket = INVALID_SOCKET;
                    if (flushNonBlockingWrite(sse.socket, sse.writeBuf, sse.writeOffset, nowMs, sse.lastWriteProgressMs))
                        pendingDiagClients.push_back(std::move(sse));
                    else
                        closeSocket(sse.socket);
                    return true;
                }

                conn.writeBuf = std::move(dispatched.wireResponse);
                conn.writeOffset = 0;
                conn.closeAfterWrite = (dispatched.action == HttpAction::SendAndClose);
                conn.lastWriteProgressMs = nowMs;

                if (!flushNonBlockingWrite(conn.socket, conn.writeBuf, conn.writeOffset, nowMs, conn.lastWriteProgressMs))
                    return false;
                if (conn.writeOffset < conn.writeBuf.size())
                    break;
                if (conn.closeAfterWrite)
                    return false;
            }
            return true;
        };

        bool restartRequested = false;
        while (running_.load(std::memory_order_relaxed)) {
            if (listenerRevision_.load(std::memory_order_acquire) != revision ||
                listenSocket_.load(std::memory_order_relaxed) != socketValue) {
                restartRequested = true;
                break;
            }

            const uint64_t pollStartMs = MonotonicNowMs();
            const size_t httpCount = httpClients.size();
            const size_t diagCount = diagSseClients.size();
            publishConnCounts(static_cast<uint32_t>(httpCount), static_cast<uint32_t>(diagCount));

            pollFds.clear();
            pollFds.push_back(WSAPOLLFD{ listenSocket, POLLRDNORM, 0 });
            for (size_t i = 0; i < httpCount; ++i) {
                const HttpConn& c = httpClients[i];
                const SHORT ev = (c.writeOffset < c.writeBuf.size()) ? POLLWRNORM : POLLRDNORM;
                pollFds.push_back(WSAPOLLFD{ c.socket, ev, 0 });
            }
            for (size_t i = 0; i < diagCount; ++i) {
                const DiagSseConn& d = diagSseClients[i];
                SHORT ev = POLLRDNORM;
                if (d.writeOffset < d.writeBuf.size())
                    ev |= POLLWRNORM;
                pollFds.push_back(WSAPOLLFD{ d.socket, ev, 0 });
            }

            int pollTimeoutMs = 50;
            for (size_t i = 0; i < diagCount; ++i) {
                const DiagSseConn& d = diagSseClients[i];
                if (d.writeOffset >= d.writeBuf.size()) {
                    if (d.nextPushMs <= pollStartMs) {
                        pollTimeoutMs = 0;
                        break;
                    }
                    const uint64_t waitMs = d.nextPushMs - pollStartMs;
                    pollTimeoutMs = (std::min)(pollTimeoutMs, static_cast<int>(waitMs));
                }
            }

            const int pollResult = WSAPoll(pollFds.data(), static_cast<ULONG>(pollFds.size()), pollTimeoutMs);
            if (!running_.load(std::memory_order_relaxed))
                break;
            if (listenerRevision_.load(std::memory_order_acquire) != revision) {
                restartRequested = true;
                break;
            }
            if (pollResult == SOCKET_ERROR) {
                restartRequested = true;
                break;
            }
            if (pollFds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) {
                restartRequested = true;
                break;
            }

            const uint64_t nowMs = MonotonicNowMs();
            pendingDiagClients.clear();

            // 1. Handle active HTTP client sockets.
            for (size_t i = 0; i < httpCount; ++i) {
                HttpConn& conn = httpClients[i];
                const SHORT rev = pollFds[1 + i].revents;
                if (rev & (POLLERR | POLLNVAL)) {
                    closeSocket(conn.socket);
                    continue;
                }

                if (conn.writeOffset < conn.writeBuf.size()) {
                    if (rev & POLLHUP) {
                        closeSocket(conn.socket);
                        continue;
                    }
                    if (rev & POLLWRNORM) {
                        if (!flushNonBlockingWrite(conn.socket, conn.writeBuf, conn.writeOffset, nowMs, conn.lastWriteProgressMs)) {
                            closeSocket(conn.socket);
                            continue;
                        }
                        if (conn.writeOffset >= conn.writeBuf.size()) {
                            if (conn.closeAfterWrite) {
                                closeSocket(conn.socket);
                                continue;
                            }
                            conn.lastActivityMs = nowMs;
                            if (!conn.readBuf.empty() && !tryProcessHttpRequests(conn, nowMs)) {
                                closeSocket(conn.socket);
                                continue;
                            }
                        }
                    } else if (nowMs - conn.lastWriteProgressMs > kWriteStallTimeoutMs) {
                        closeSocket(conn.socket);
                        continue;
                    }
                } else {
                    if (rev & (POLLRDNORM | POLLHUP)) {
                        char rxBuf[4096];
                        bool closed = false;
                        for (int readIter = 0; readIter < 4 && conn.readBuf.size() < kMaxHttpRequestSize; ++readIter) {
                            const size_t cap = (std::min)(sizeof(rxBuf), kMaxHttpRequestSize - conn.readBuf.size());
                            const int n = recv(conn.socket, rxBuf, static_cast<int>(cap), 0);
                            if (n > 0) {
                                if (conn.readBuf.empty())
                                    conn.headerStartMs = nowMs;
                                conn.readBuf.append(rxBuf, static_cast<size_t>(n));
                                conn.lastActivityMs = nowMs;
                                if (conn.readBuf.find("\r\n\r\n") != std::string::npos)
                                    break;
                            } else if (n == 0) {
                                closed = true;
                                break;
                            } else {
                                const int err = WSAGetLastError();
                                if (err != WSAEWOULDBLOCK)
                                    closed = true;
                                break;
                            }
                        }
                        if (closed && conn.readBuf.find("\r\n\r\n") == std::string::npos) {
                            closeSocket(conn.socket);
                            continue;
                        }
                        if (!tryProcessHttpRequests(conn, nowMs)) {
                            closeSocket(conn.socket);
                            continue;
                        }
                        if (closed && conn.socket != INVALID_SOCKET && conn.writeOffset >= conn.writeBuf.size()) {
                            closeSocket(conn.socket);
                            continue;
                        }
                    } else {
                        const uint64_t timeout = conn.readBuf.empty()
                            ? (conn.requestsServed > 0 ? kKeepAliveIdleTimeoutMs : kHeaderTimeoutMs)
                            : kHeaderTimeoutMs;
                        const uint64_t refMs = conn.readBuf.empty() ? conn.lastActivityMs : conn.headerStartMs;
                        if (nowMs >= refMs && (nowMs - refMs) > timeout) {
                            if (!conn.readBuf.empty() || conn.requestsServed == 0) {
                                std::lock_guard<std::mutex> lock(mutex_);
                                ++stats_.failedPackets;
                            }
                            closeSocket(conn.socket);
                            continue;
                        }
                    }
                }
            }

            // 2. Handle active diagnostics SSE streams (disconnects & pending writes).
            for (size_t i = 0; i < diagCount; ++i) {
                DiagSseConn& sse = diagSseClients[i];
                const SHORT rev = pollFds[1 + httpCount + i].revents;
                if (rev & (POLLERR | POLLHUP | POLLNVAL)) {
                    closeSocket(sse.socket);
                    continue;
                }
                if (rev & POLLRDNORM) {
                    char drain[64];
                    const int n = recv(sse.socket, drain, sizeof(drain), 0);
                    if (n == 0 || (n < 0 && WSAGetLastError() != WSAEWOULDBLOCK)) {
                        closeSocket(sse.socket);
                        continue;
                    }
                }
                if (sse.writeOffset < sse.writeBuf.size()) {
                    if (rev & POLLWRNORM) {
                        if (!flushNonBlockingWrite(sse.socket, sse.writeBuf, sse.writeOffset, nowMs, sse.lastWriteProgressMs)) {
                            closeSocket(sse.socket);
                            continue;
                        }
                    } else if (nowMs - sse.lastWriteProgressMs > kDiagWriteStallTimeoutMs) {
                        closeSocket(sse.socket);
                        continue;
                    }
                }
            }

            // 3. Append newly promoted diagnostics SSE clients (evicting oldest if capped).
            for (auto& promoted : pendingDiagClients) {
                if (diagSseClients.size() >= kMaxDiagSseClients) {
                    closeSocket(diagSseClients.front().socket);
                    diagSseClients.erase(diagSseClients.begin());
                }
                diagSseClients.push_back(std::move(promoted));
            }
            pendingDiagClients.clear();

            // 4. Push periodic diagnostics SSE frames (serialize once per tick if >=1 client due).
            std::string sharedDiagFrame;
            for (auto& sse : diagSseClients) {
                if (sse.socket == INVALID_SOCKET)
                    continue;
                if (sse.writeOffset < sse.writeBuf.size())
                    continue; // Natural backpressure coalescing until previous frame drains.
                if (nowMs < sse.nextPushMs)
                    continue;
                if (sharedDiagFrame.empty()) {
                    const std::string jsonBody = webradar::diagnostics::BuildDiagnosticsJson(GetStats(), false);
                    sharedDiagFrame = BuildSseEventWire("diagnostics", jsonBody);
                }
                sse.writeBuf = sharedDiagFrame;
                sse.writeOffset = 0;
                sse.lastWriteProgressMs = nowMs;
                sse.nextPushMs = nowMs + sse.intervalMs;
                if (!flushNonBlockingWrite(sse.socket, sse.writeBuf, sse.writeOffset, nowMs, sse.lastWriteProgressMs))
                    closeSocket(sse.socket);
            }

            // 5. Compact closed connections.
            std::erase_if(httpClients, [](const HttpConn& c) { return c.socket == INVALID_SOCKET; });
            std::erase_if(diagSseClients, [](const DiagSseConn& d) { return d.socket == INVALID_SOCKET; });

            // 6. Accept newly arrived TCP connections (non-blocking drain).
            if (pollFds[0].revents & POLLRDNORM) {
                for (int accepted = 0; accepted < 16; ++accepted) {
                    SOCKET clientSocket = accept(listenSocket, nullptr, nullptr);
                    if (clientSocket == INVALID_SOCKET) {
                        const int err = WSAGetLastError();
                        if (err != WSAEWOULDBLOCK)
                            restartRequested = running_.load(std::memory_order_relaxed);
                        break;
                    }

                    const BOOL noDelay = TRUE;
                    setsockopt(clientSocket, IPPROTO_TCP, TCP_NODELAY,
                        reinterpret_cast<const char*>(&noDelay), sizeof(noDelay));
                    u_long clientNonBlocking = 1;
                    if (ioctlsocket(clientSocket, FIONBIO, &clientNonBlocking) == SOCKET_ERROR) {
                        closeSocket(clientSocket);
                        continue;
                    }

                    if (httpClients.size() >= kMaxHttpClients) {
                        auto evictIt = httpClients.end();
                        for (auto it = httpClients.begin(); it != httpClients.end(); ++it) {
                            if (it->writeOffset >= it->writeBuf.size() && it->readBuf.empty()) {
                                if (evictIt == httpClients.end() || it->lastActivityMs < evictIt->lastActivityMs)
                                    evictIt = it;
                            }
                        }
                        if (evictIt != httpClients.end()) {
                            closeSocket(evictIt->socket);
                            httpClients.erase(evictIt);
                        } else {
                            closeSocket(clientSocket);
                            continue;
                        }
                    }

                    HttpConn conn{};
                    conn.socket = clientSocket;
                    conn.lastActivityMs = nowMs;
                    conn.headerStartMs = nowMs;
                    conn.lastWriteProgressMs = nowMs;
                    httpClients.push_back(std::move(conn));
                }
                if (restartRequested)
                    break;
            }
        }

        for (auto& conn : httpClients)
            closeSocket(conn.socket);
        httpClients.clear();
        for (auto& sse : diagSseClients)
            closeSocket(sse.socket);
        diagSseClients.clear();
        publishConnCounts(0, 0);

        const uintptr_t currentHandle = listenSocket_.exchange(0);
        if (currentHandle == socketValue) {
            shutdown(listenSocket, SD_BOTH);
            closesocket(listenSocket);
        }
        CloseStreamClients();
        CloseWebSocketClients();

        {
            std::lock_guard<std::mutex> lock(mutex_);
            stats_.serverListening = false;
            stats_.activeHttpConnections = 0;
            stats_.activeDiagStreams = 0;
            if (!running_.load(std::memory_order_relaxed))
                stats_.statusText = "WEBRadar listener stopped";
            else if (restartRequested)
                stats_.statusText = "WEBRadar listener restarting";
        }

        if (!running_.load(std::memory_order_relaxed))
            break;
        if (listenerRevision_.load(std::memory_order_acquire) == revision)
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }

    WSACleanup();

// http.h - minimal synchronous HTTP client built on WinHTTP (no deps).
#pragma once

#include <functional>
#include <string>

struct HttpResponse {
    bool networkOk = false;  // got a complete response (or a clear connect error)
    int status = 0;
    std::string body;
    std::string error;
};

using ChunkSink = std::function<void(const char*, size_t)>;

// method: "GET" or "POST". url: http://host:port/path
// timeoutMs applies to connect/send/receive phases.
// sink (optional) receives each raw body chunk as it arrives, for streaming.
HttpResponse httpDo(const std::string& method, const std::string& url,
                    const std::string& body = {}, const std::string& contentType =
                                                     "application/json",
                    int timeoutMs = 30000, const std::string& authHeader = {},
                    const ChunkSink& sink = nullptr);

std::string httpErrorMessage(unsigned long code);

#include "http.h"

#include <windows.h>
#include <winhttp.h>

#include <string>

namespace {

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0,
                                nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), n, nullptr,
                        nullptr);
    return s;
}

struct Handle {
    HINTERNET h = nullptr;
    ~Handle() {
        if (h) WinHttpCloseHandle(h);
    }
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

}  // namespace

std::string httpErrorMessage(unsigned long code) {
    wchar_t* buf = nullptr;
    DWORD n = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), reinterpret_cast<wchar_t*>(&buf),
        0, nullptr);
    std::string msg = n && buf ? narrow(std::wstring(buf, n)) : ("error " + std::to_string(code));
    if (buf) LocalFree(buf);
    while (!msg.empty() && (msg.back() == '\n' || msg.back() == '\r' || msg.back() == ' '))
        msg.pop_back();
    return msg;
}

HttpResponse httpDo(const std::string& method, const std::string& url,
                    const std::string& body, const std::string& contentType, int timeoutMs,
                    const std::string& authHeader, const ChunkSink& sink) {
    HttpResponse res;
    std::wstring wurl = widen(url);

    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[512]{};
    wchar_t path[4096]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 512;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 4096;

    if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) {
        res.error = "bad url: " + url;
        return res;
    }
    std::wstring wpath = path;
    if (wpath.empty()) wpath = L"/";
    bool https = (uc.nScheme == INTERNET_SCHEME_HTTPS);

    Handle session;
    session.h = WinHttpOpen(L"YandereGF/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session.h) {
        res.error = "WinHttpOpen: " + httpErrorMessage(GetLastError());
        return res;
    }
    WinHttpSetTimeouts(session.h, timeoutMs, timeoutMs, timeoutMs, timeoutMs);

    Handle conn;
    conn.h = WinHttpConnect(session.h, host, uc.nPort, 0);
    if (!conn.h) {
        res.error = "connect: " + httpErrorMessage(GetLastError());
        return res;
    }

    std::wstring wmethod = widen(method);
    Handle req;
    req.h = WinHttpOpenRequest(conn.h, wmethod.c_str(), wpath.c_str(), nullptr,
                               WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                               https ? WINHTTP_FLAG_SECURE : 0);
    if (!req.h) {
        res.error = "open request: " + httpErrorMessage(GetLastError());
        return res;
    }

    std::wstring headers;
    if (!body.empty()) headers += L"Content-Type: " + widen(contentType) + L"\r\n";
    headers += L"Accept: application/json\r\n";
    if (!authHeader.empty()) headers += L"Authorization: " + widen(authHeader) + L"\r\n";

    BOOL sent = WinHttpSendRequest(req.h,
                                   headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
                                   headers.empty() ? 0 : static_cast<DWORD>(-1L),
                                   body.empty() ? nullptr : const_cast<char*>(body.data()),
                                   static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()),
                                   0);
    if (!sent) {
        res.error = "send: " + httpErrorMessage(GetLastError());
        return res;
    }
    if (!WinHttpReceiveResponse(req.h, nullptr)) {
        res.error = "receive: " + httpErrorMessage(GetLastError());
        return res;
    }

    DWORD status = 0;
    DWORD len = sizeof(status);
    WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &len, WINHTTP_NO_HEADER_INDEX);
    res.status = static_cast<int>(status);

    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req.h, &avail)) break;
        if (avail == 0) break;
        std::string chunk(avail, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(req.h, chunk.data(), avail, &read)) break;
        if (read == 0) break;
        res.body.append(chunk.data(), read);
        if (sink) sink(chunk.data(), read);
    }

    res.networkOk = true;
    return res;
}

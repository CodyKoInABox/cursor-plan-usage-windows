#include "winhttp_client.hpp"

#include "strings.hpp"
#include "win_text.hpp"

#include <winhttp.h>

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif
#ifndef WINHTTP_OPTION_REDIRECT_POLICY
#define WINHTTP_OPTION_REDIRECT_POLICY 88
#endif
#ifndef WINHTTP_OPTION_REDIRECT_POLICY_NEVER
#define WINHTTP_OPTION_REDIRECT_POLICY_NEVER 2
#endif
#ifndef INTERNET_SCHEME_HTTPS
#define INTERNET_SCHEME_HTTPS 2
#endif
#ifndef WINHTTP_OPTION_DISABLE_FEATURE
#define WINHTTP_OPTION_DISABLE_FEATURE 63
#endif
#ifndef WINHTTP_DISABLE_COOKIES
#define WINHTTP_DISABLE_COOKIES 0x00000001
#endif

#include <algorithm>

namespace cpu::win {
namespace {

struct Handle {
  HINTERNET value = nullptr;
  ~Handle() {
    if (value) {
      WinHttpCloseHandle(value);
    }
  }
  Handle() = default;
  Handle(const Handle&) = delete;
  Handle& operator=(const Handle&) = delete;
};

std::wstring winhttpError() {
  const DWORD code = GetLastError();
  return L"WinHTTP error " + std::to_wstring(code);
}

}  // namespace

WinHttpClient::~WinHttpClient() {
  closeConnection();
  if (session_) {
    WinHttpCloseHandle(static_cast<HINTERNET>(session_));
    session_ = nullptr;
  }
}

void WinHttpClient::closeConnection() {
  if (connection_) {
    WinHttpCloseHandle(static_cast<HINTERNET>(connection_));
    connection_ = nullptr;
  }
  host_.clear();
  port_ = 0;
}

bool WinHttpClient::ensureSession() {
  if (session_) {
    return true;
  }
  HINTERNET session = WinHttpOpen(L"CursorPlanUsage/0.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                  WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session) {
    session = WinHttpOpen(L"CursorPlanUsage/0.1", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                          WINHTTP_NO_PROXY_BYPASS, 0);
  }
  if (!session) {
    return false;
  }
  WinHttpSetTimeouts(session, 5000, 10000, 15000, 20000);
  DWORD disable = WINHTTP_DISABLE_COOKIES;
  WinHttpSetOption(session, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof(disable));
  session_ = session;
  return true;
}

bool WinHttpClient::ensureConnection(const std::wstring& host, unsigned short port) {
  if (connection_ && host_ == host && port_ == port) {
    return true;
  }
  closeConnection();
  HINTERNET connection = WinHttpConnect(static_cast<HINTERNET>(session_), host.c_str(), port, 0);
  if (!connection) {
    return false;
  }
  connection_ = connection;
  host_ = host;
  port_ = port;
  return true;
}

cpu::HttpResponse WinHttpClient::request(const cpu::HttpRequest& req) {
  cpu::HttpResponse response;
  const std::wstring url = widen(req.url);
  URL_COMPONENTS parts{};
  parts.dwStructSize = sizeof(parts);
  wchar_t host[256] = {};
  wchar_t path[2048] = {};
  wchar_t extra[1024] = {};
  parts.lpszHostName = host;
  parts.dwHostNameLength = 255;
  parts.lpszUrlPath = path;
  parts.dwUrlPathLength = 2047;
  parts.lpszExtraInfo = extra;
  parts.dwExtraInfoLength = 1023;
  if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &parts)) {
    response.error = "Could not parse the Cursor API URL.";
    return response;
  }

  if (!ensureSession()) {
    response.error = narrow(winhttpError());
    return response;
  }
  const std::wstring hostName(host, parts.dwHostNameLength);
  if (!ensureConnection(hostName, parts.nPort)) {
    response.error = narrow(winhttpError());
    return response;
  }

  std::wstring fullPath(path, parts.dwUrlPathLength);
  if (parts.dwExtraInfoLength) {
    fullPath.append(extra, parts.dwExtraInfoLength);
  }
  const bool secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
  const std::wstring method = widen(req.method.empty() ? "POST" : req.method);
  Handle http;
  http.value = WinHttpOpenRequest(static_cast<HINTERNET>(connection_), method.c_str(), fullPath.c_str(), nullptr,
                                  WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                  secure ? WINHTTP_FLAG_SECURE : 0);
  if (!http.value) {
    response.error = narrow(winhttpError());
    return response;
  }

  DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
  WinHttpSetOption(http.value, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect));

  std::wstring headers;
  for (const auto& header : req.headers) {
    headers += widen(header.first);
    headers += L": ";
    headers += widen(header.second);
    headers += L"\r\n";
  }
  const DWORD bodyLen = static_cast<DWORD>(req.body.size());
  BOOL sent = WinHttpSendRequest(http.value, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
                                 headers.empty() ? 0 : static_cast<DWORD>(-1),
                                 req.body.empty() ? WINHTTP_NO_REQUEST_DATA
                                                  : const_cast<char*>(req.body.data()),
                                 bodyLen, bodyLen, 0);
  // Drop our copy of the header block, which holds the bearer token.
  if (!headers.empty()) {
    SecureZeroMemory(headers.data(), headers.size() * sizeof(wchar_t));
    headers.clear();
  }
  if (!sent || !WinHttpReceiveResponse(http.value, nullptr)) {
    // The keep-alive connection may be dead. Drop it so the next call reconnects.
    closeConnection();
    response.error = narrow(winhttpError());
    return response;
  }

  DWORD status = 0;
  DWORD statusLen = sizeof(status);
  WinHttpQueryHeaders(http.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                      WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusLen, WINHTTP_NO_HEADER_INDEX);
  response.status = static_cast<int>(status);

  std::string body;
  body.reserve(4096);
  for (;;) {
    DWORD available = 0;
    if (!WinHttpQueryDataAvailable(http.value, &available)) {
      response.error = narrow(winhttpError());
      response.body.clear();
      return response;
    }
    if (available == 0) {
      break;
    }
    if (body.size() >= (1u << 20)) {
      response.error = "Cursor API response was larger than 1 MB.";
      response.body.clear();
      return response;
    }
    const DWORD take = std::min<DWORD>(available, static_cast<DWORD>((1u << 20) - body.size()));
    const size_t offset = body.size();
    body.resize(offset + take);
    DWORD read = 0;
    if (!WinHttpReadData(http.value, body.data() + offset, take, &read)) {
      response.error = narrow(winhttpError());
      response.body.clear();
      return response;
    }
    body.resize(offset + read);
    if (read == 0) {
      break;
    }
  }
  response.body = std::move(body);
  return response;
}

}  // namespace cpu::win

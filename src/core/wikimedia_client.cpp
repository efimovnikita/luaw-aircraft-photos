#include "core/wikimedia_client.hpp"

#include "core/photo_library.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <regex>

namespace luaw {

using json = nlohmann::json;

namespace {

struct WinHttpHandle {
    HINTERNET handle = nullptr;
    explicit WinHttpHandle(HINTERNET h = nullptr) : handle(h) {}
    ~WinHttpHandle() {
        if (handle) WinHttpCloseHandle(handle);
    }
    WinHttpHandle(const WinHttpHandle &) = delete;
    WinHttpHandle &operator=(const WinHttpHandle &) = delete;
    WinHttpHandle(WinHttpHandle &&other) noexcept : handle(other.handle) {
        other.handle = nullptr;
    }
    WinHttpHandle &operator=(WinHttpHandle &&other) noexcept {
        if (this != &other) {
            if (handle) WinHttpCloseHandle(handle);
            handle = other.handle;
            other.handle = nullptr;
        }
        return *this;
    }
    explicit operator bool() const { return handle != nullptr; }
    operator HINTERNET() const { return handle; }
};

std::string to_lower_ascii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::wstring utf8_to_wide(const std::string &str) {
    if (str.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), nullptr, 0);
    if (len <= 0) return L"";
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), out.data(), len);
    return out;
}

std::string url_encode(const std::string &value) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(value.size() * 3);
    for (unsigned char c : value) {
        if ((c >= 'A' && c <= 'Z') ||
            (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else if (c == ' ') {
            out.push_back('+');
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0x0F]);
            out.push_back(kHex[c & 0x0F]);
        }
    }
    return out;
}

std::string strip_html_tags(const std::string &input) {
    static const std::regex kTagRe(R"(<[^>]*>)");
    std::string s = std::regex_replace(input, kTagRe, "");
    // Trim surrounding whitespace
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    if (start > 0) s.erase(0, start);
    return s;
}

bool is_allowed_mime(const std::string &mime_lower) {
    return mime_lower == "image/jpeg" || mime_lower == "image/png" || mime_lower == "image/webp";
}

bool is_excluded_title(const std::string &title_lower) {
    static constexpr const char *kBadTokens[] = {
        ".svg",
        "diagram",
        "schema",
        "logo",
        "emblem",
        "coat of arms",
        "icon",
        "silhouette",
        "map of ",
        "chart",
    };
    for (const char *tok : kBadTokens) {
        if (title_lower.find(tok) != std::string::npos) {
            return true;
        }
    }
    return false;
}

std::string extract_extmetadata_value(const json &info, const char *key) {
    if (!info.contains("extmetadata") || !info["extmetadata"].is_object()) return "";
    const auto &em = info["extmetadata"];
    if (!em.contains(key) || !em[key].is_object()) return "";
    if (!em[key].contains("value") || !em[key]["value"].is_string()) return "";
    return strip_html_tags(em[key]["value"].get<std::string>());
}

std::wstring build_user_agent() {
    return utf8_to_wide("LUAW-Aircraft-Photos/" + std::string(LUAW_VERSION) +
                        " (https://github.com/efimovnikita/luaw-aircraft-photos)");
}

struct ParsedUrl {
    bool valid = false;
    bool use_tls = false;
    std::string host;
    int port = 80;
    std::string target; // path + query
};

ParsedUrl parse_http_url(const std::string &url) {
    ParsedUrl out;
    std::string rest;
    if (url.rfind("https://", 0) == 0) {
        out.use_tls = true;
        out.port = 443;
        rest = url.substr(8);
    } else if (url.rfind("http://", 0) == 0) {
        out.use_tls = false;
        out.port = 80;
        rest = url.substr(7);
    } else {
        return out;
    }

    auto slash = rest.find('/');
    std::string authority = (slash == std::string::npos) ? rest : rest.substr(0, slash);
    out.target = (slash == std::string::npos) ? "/" : rest.substr(slash);

    if (authority.empty()) return out;
    auto colon = authority.rfind(':');
    if (colon != std::string::npos) {
        out.host = authority.substr(0, colon);
        try {
            out.port = std::stoi(authority.substr(colon + 1));
        } catch (...) {
            return out;
        }
        if (out.port <= 0 || out.port > 65535) return out;
    } else {
        out.host = authority;
    }

    if (out.host.empty()) return out;
    out.valid = true;
    return out;
}

struct RawGetResponse {
    bool ok = false;
    bool too_large = false;
    int http_status = 0;
    std::string content_type;
    std::string body;
    std::string error;
};

RawGetResponse perform_winhttp_get(bool use_tls,
                                   const std::string &host,
                                   int port,
                                   const std::string &target,
                                   size_t max_body_bytes,
                                   DWORD timeout_ms = 15000) {
    RawGetResponse res;
    const std::wstring ua = build_user_agent();

    WinHttpHandle session(WinHttpOpen(ua.c_str(),
                                      WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                      WINHTTP_NO_PROXY_NAME,
                                      WINHTTP_NO_PROXY_BYPASS,
                                      0));
    if (!session) {
        session = WinHttpHandle(WinHttpOpen(ua.c_str(),
                                            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                            WINHTTP_NO_PROXY_NAME,
                                            WINHTTP_NO_PROXY_BYPASS,
                                            0));
    }
    if (!session) {
        res.error = "WinHttpOpen failed (error " + std::to_string(GetLastError()) + ").";
        return res;
    }

    WinHttpSetTimeouts(session, timeout_ms, timeout_ms, timeout_ms, timeout_ms);

    const std::wstring whost = utf8_to_wide(host);
    WinHttpHandle conn(WinHttpConnect(session, whost.c_str(),
                                      static_cast<INTERNET_PORT>(port), 0));
    if (!conn) {
        res.error = "WinHttpConnect failed (error " + std::to_string(GetLastError()) + ").";
        return res;
    }

    const std::wstring wtarget = utf8_to_wide(target);
    const DWORD flags = use_tls ? WINHTTP_FLAG_SECURE : 0;
    WinHttpHandle req(WinHttpOpenRequest(conn, L"GET", wtarget.c_str(), nullptr,
                                         WINHTTP_NO_REFERER,
                                         WINHTTP_DEFAULT_ACCEPT_TYPES,
                                         flags));
    if (!req) {
        res.error = "WinHttpOpenRequest failed (error " + std::to_string(GetLastError()) + ").";
        return res;
    }

    if (!WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(req, nullptr)) {
        res.error = "HTTP request failed (WinHTTP error " + std::to_string(GetLastError()) + ").";
        return res;
    }

    DWORD status_code = 0;
    DWORD status_sz = sizeof(status_code);
    if (WinHttpQueryHeaders(req,
                            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX,
                            &status_code, &status_sz, WINHTTP_NO_HEADER_INDEX)) {
        res.http_status = static_cast<int>(status_code);
    }

    wchar_t ct_buf[256] = {};
    DWORD ct_sz = sizeof(ct_buf);
    if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_TYPE,
                            WINHTTP_HEADER_NAME_BY_INDEX,
                            ct_buf, &ct_sz, WINHTTP_NO_HEADER_INDEX)) {
        int needed = WideCharToMultiByte(CP_UTF8, 0, ct_buf, -1, nullptr, 0, nullptr, nullptr);
        if (needed > 1) {
            res.content_type.resize(static_cast<size_t>(needed - 1));
            WideCharToMultiByte(CP_UTF8, 0, ct_buf, -1, res.content_type.data(), needed, nullptr, nullptr);
        }
    }

    DWORD avail = 0;
    while (WinHttpQueryDataAvailable(req, &avail) && avail > 0) {
        if (res.body.size() + avail > max_body_bytes) {
            res.too_large = true;
            res.error = "Response exceeded maximum allowed size.";
            return res;
        }
        const size_t old_sz = res.body.size();
        res.body.resize(old_sz + avail);
        DWORD read = 0;
        if (!WinHttpReadData(req, res.body.data() + old_sz, avail, &read)) {
            res.error = "WinHttpReadData failed (error " + std::to_string(GetLastError()) + ").";
            return res;
        }
        res.body.resize(old_sz + read);
    }

    res.ok = true;
    return res;
}

} // namespace

WikimediaClient::WikimediaClient(WikimediaEndpoint endpoint)
    : endpoint_(std::move(endpoint)) {}

bool WikimediaClient::is_trusted_download_host(const std::string &host, bool use_tls) const {
    const std::string hl = to_lower_ascii(host);
    const std::string ep_host = to_lower_ascii(endpoint_.host);

    // Allow configured test mock endpoint host (matches endpoint TLS setting).
    if (!ep_host.empty() && hl == ep_host && use_tls == endpoint_.use_tls) {
        return true;
    }

    // Production Wikimedia Commons hosts always require HTTPS.
    if (!use_tls) return false;
    return hl == "upload.wikimedia.org" ||
           hl == "thumb.wikimedia.org" ||
           hl == "commons.wikimedia.org";
}

WikimediaSearchResult WikimediaClient::search_candidates(const std::string &query,
                                                         int offset,
                                                         int limit) const {
    WikimediaSearchResult result;
    result.query = query;
    result.offset = std::max(0, offset);
    if (limit <= 0) limit = 3;

    if (query.empty()) {
        result.http_status = 400;
        result.error = "Search query cannot be empty.";
        return result;
    }

    const std::string target =
        endpoint_.api_path +
        "?action=query&generator=search&gsrnamespace=6"
        "&gsrsearch=" + url_encode(query) +
        "&gsrlimit=12"
        "&gsroffset=" + std::to_string(result.offset) +
        "&prop=imageinfo&iiprop=url|size|mime|extmetadata&iiurlwidth=960&format=json";

    const RawGetResponse http = perform_winhttp_get(
        endpoint_.use_tls, endpoint_.host, endpoint_.port, target, 2u * 1024u * 1024u);
    if (!http.ok) {
        result.http_status = 502;
        result.error = http.error;
        return result;
    }
    if (http.http_status != 200) {
        result.http_status = 502;
        result.error = "Wikimedia API returned HTTP " + std::to_string(http.http_status) + ".";
        return result;
    }

    json doc;
    try {
        doc = json::parse(http.body);
    } catch (const std::exception &e) {
        result.http_status = 502;
        result.error = std::string("Invalid JSON from Wikimedia API: ") + e.what();
        return result;
    }

    bool api_has_continue = false;
    int api_next_offset = result.offset + 12;
    if (doc.contains("continue") && doc["continue"].is_object()) {
        const auto &c = doc["continue"];
        if (c.contains("gsroffset") && c["gsroffset"].is_number_integer()) {
            api_has_continue = true;
            api_next_offset = c["gsroffset"].get<int>();
        }
    }

    struct IndexedCandidate {
        int index = 0;
        WikimediaCandidate cand;
    };
    std::vector<IndexedCandidate> valid;

    if (doc.contains("query") && doc["query"].is_object() &&
        doc["query"].contains("pages") && doc["query"]["pages"].is_object()) {
        for (auto &[page_id, page] : doc["query"]["pages"].items()) {
            (void)page_id;
            if (!page.is_object()) continue;
            const std::string title = page.value("title", "");
            if (is_excluded_title(to_lower_ascii(title))) continue;
            if (!page.contains("imageinfo") || !page["imageinfo"].is_array() ||
                page["imageinfo"].empty()) {
                continue;
            }
            const json &ii = page["imageinfo"][0];
            if (!ii.is_object()) continue;

            const std::string mime = to_lower_ascii(ii.value("mime", ""));
            if (!is_allowed_mime(mime)) continue;

            const int w = ii.value("width", 0);
            const int h = ii.value("height", 0);
            if (w < 400 || h <= 0 || w <= h) continue;

            const std::string orig_url = ii.value("url", "");
            const std::string thumb_url = ii.value("thumburl", orig_url);
            const std::string download_url = thumb_url.empty() ? orig_url : thumb_url;
            if (download_url.empty()) continue;

            WikimediaCandidate c;
            c.title = title;
            c.thumb_url = thumb_url;
            c.download_url = download_url;
            c.width = w;
            c.height = h;
            c.mime = mime;
            c.artist = extract_extmetadata_value(ii, "Artist");
            c.license = extract_extmetadata_value(ii, "LicenseShortName");
            c.source_url = ii.value("descriptionurl", "");

            valid.push_back(IndexedCandidate{page.value("index", 999999), std::move(c)});
        }
    }

    std::sort(valid.begin(), valid.end(), [](const IndexedCandidate &a, const IndexedCandidate &b) {
        if (a.index != b.index) return a.index < b.index;
        return a.cand.title < b.cand.title;
    });

    for (size_t i = 0; i < valid.size() && static_cast<int>(result.candidates.size()) < limit; ++i) {
        result.candidates.push_back(std::move(valid[i].cand));
    }

    result.has_more = api_has_continue;
    result.next_offset = api_has_continue ? api_next_offset : (result.offset + static_cast<int>(result.candidates.size()));
    result.ok = true;
    result.http_status = 200;
    return result;
}

WikimediaDownloadResult WikimediaClient::download_image(const std::string &url) const {
    WikimediaDownloadResult out;
    const ParsedUrl parsed = parse_http_url(url);
    if (!parsed.valid) {
        out.http_status = 400;
        out.error = "Invalid image URL.";
        return out;
    }

    if (!is_trusted_download_host(parsed.host, parsed.use_tls)) {
        out.http_status = 400;
        out.error = "Untrusted image host: " + parsed.host;
        return out;
    }

    const RawGetResponse http = perform_winhttp_get(
        parsed.use_tls, parsed.host, parsed.port, parsed.target, kMaxPhotoSizeBytes);
    if (http.too_large) {
        out.http_status = 413;
        out.error = "Downloaded image exceeds maximum allowed size of 10 MB.";
        return out;
    }
    if (!http.ok) {
        out.http_status = 502;
        out.error = http.error;
        return out;
    }
    if (http.http_status != 200) {
        out.http_status = 502;
        out.error = "Image download returned HTTP " + std::to_string(http.http_status) + ".";
        return out;
    }

    if (detect_image_format_magic(http.body) == ImageFormat::Unknown) {
        out.http_status = 400;
        out.error = "Downloaded data is not a valid JPEG, PNG, or WebP image.";
        return out;
    }

    out.ok = true;
    out.http_status = 200;
    out.content_type = http.content_type;
    out.bytes = std::move(http.body);
    return out;
}

} // namespace luaw

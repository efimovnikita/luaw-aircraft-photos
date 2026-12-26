#pragma once

#include <string>
#include <vector>

namespace luaw {

struct WikimediaEndpoint {
    bool use_tls = true;
    std::string host = "commons.wikimedia.org";
    int port = 443;
    std::string api_path = "/w/api.php";
};

struct WikimediaCandidate {
    std::string title;
    std::string thumb_url;
    std::string download_url;
    int width = 0;
    int height = 0;
    std::string mime;
    std::string artist;
    std::string license;
    std::string source_url;
};

struct WikimediaSearchResult {
    bool ok = false;
    int http_status = 200;
    std::string error;
    std::string query;
    int offset = 0;
    int next_offset = 0;
    bool has_more = false;
    std::vector<WikimediaCandidate> candidates;
};

struct WikimediaDownloadResult {
    bool ok = false;
    int http_status = 400;
    std::string error;
    std::string content_type;
    std::string bytes;
};

class WikimediaClient {
public:
    explicit WikimediaClient(WikimediaEndpoint endpoint = {});

    // On-demand search for horizontal JPEG/PNG/WebP photos (width > height, width >= 400).
    WikimediaSearchResult search_candidates(const std::string &query,
                                            int offset = 0,
                                            int limit = 3) const;

    // Download an image from trusted Wikimedia hosts (or configured test mock endpoint).
    // Enforces 10 MB max body size, HTTP 200, and magic-byte validation.
    WikimediaDownloadResult download_image(const std::string &url) const;

    bool is_trusted_download_host(const std::string &host, bool use_tls) const;

private:
    WikimediaEndpoint endpoint_;
};

} // namespace luaw

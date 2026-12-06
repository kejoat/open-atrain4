// HttpsFetcher: libcurl with strict limits (owner decision D12, docs/design/mod-index.md section 5.2). TLS is a second
// layer only: the index signature and the package hashes are the security boundary.
#include <curl/curl.h>

#include <array>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <memory>
#include <mutex>

#include "oa4/core/log.hpp"
#include "oa4/mods/index_client.hpp"

namespace oa4::mods {

namespace {

void global_init() {
    static std::once_flag once;
    std::call_once(once, [] {
        if (const CURLcode rc = curl_global_init(CURL_GLOBAL_DEFAULT); rc != CURLE_OK) {
            OA4_LOG_ERROR("mods", "libcurl could not be initialised: {}", curl_easy_strerror(rc));
        }
        const curl_version_info_data* v = curl_version_info(CURLVERSION_NOW);
        OA4_LOG_DEBUG("mods", "libcurl {} ({})", v->version, v->ssl_version != nullptr ? v->ssl_version : "no TLS");
    });
}

#ifndef _WIN32
std::string env(const char* name) {
    const char* value = std::getenv(name);  // NOLINT(concurrency-mt-unsafe): read-only, no setenv in the game
    return value == nullptr ? std::string{} : std::string{value};
}

// The vcpkg OpenSSL looks for certificates in its own build prefix, which does not exist on the player's system (an
// AppImage runs on any distribution): use SSL_CERT_FILE or the bundle of the distribution / macOS.
std::string ca_bundle() {
    if (auto file = env("SSL_CERT_FILE"); !file.empty()) {
        return file;
    }
    static constexpr std::array kCandidates{
        "/etc/ssl/certs/ca-certificates.crt",                 // Debian, Ubuntu, Arch, Gentoo
        "/etc/pki/tls/certs/ca-bundle.crt",                   // Fedora, RHEL
        "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",  // Fedora, RHEL (newer layout)
        "/etc/ssl/ca-bundle.pem",                             // openSUSE
        "/etc/ssl/cert.pem",                                  // macOS, Alpine, BSD
    };
    std::error_code ec;
    for (const char* path : kCandidates) {
        if (std::filesystem::is_regular_file(path, ec)) {
            return path;
        }
    }
    return {};
}
#endif

struct Transfer {
    const Fetcher::Sink* sink = nullptr;
    std::uint64_t max_bytes = 0;
    std::uint64_t received = 0;
    bool too_large = false;
    bool aborted = false;
};

std::size_t on_write(char* data, std::size_t size, std::size_t count, void* user) {
    auto& t = *static_cast<Transfer*>(user);
    const std::size_t n = size * count;
    if (t.received + n > t.max_bytes) {
        t.too_large = true;
        return 0;  // makes curl stop with CURLE_WRITE_ERROR
    }
    if (!(*t.sink)(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(data), n))) {
        t.aborted = true;
        return 0;
    }
    t.received += n;
    return n;
}

// Progress callback: only used to stop a transfer that the game no longer wants.
int on_progress(void* user, curl_off_t /*dltotal*/, curl_off_t /*dlnow*/, curl_off_t /*ultotal*/,
                curl_off_t /*ulnow*/) {
    const auto* cancel = static_cast<const std::atomic<bool>*>(user);
    return cancel != nullptr && cancel->load() ? 1 : 0;
}

bool is_loopback_http(std::string_view url) {
    return url.starts_with("http://127.0.0.1:") || url.starts_with("http://127.0.0.1/");
}

struct CurlDeleter {
    void operator()(CURL* h) const noexcept { curl_easy_cleanup(h); }
};

}  // namespace

std::optional<std::string> HttpsFetcher::fetch(std::string_view url, std::uint64_t max_bytes, const Sink& sink) {
    if (url.starts_with("file://")) {
        FileFetcher file(options_.cancel);
        return file.fetch(url, max_bytes, sink);
    }
    const bool loopback = options_.allow_loopback_http && is_loopback_http(url);
    if (!url.starts_with("https://") && !loopback) {
        return "only https:// and file:// URLs are allowed";
    }
    global_init();
    const std::unique_ptr<CURL, CurlDeleter> handle(curl_easy_init());
    if (!handle) {
        return "libcurl could not create a transfer";
    }
    CURL* h = handle.get();
    const std::string url_text(url);
    std::array<char, CURL_ERROR_SIZE> error{};
    Transfer transfer{.sink = &sink, .max_bytes = max_bytes};
    const char* protocols = loopback ? "http" : "https";

    // Every option is required; a libcurl that refuses one would run with weaker settings, so that is an error.
    CURLcode rc = CURLE_OK;
    const auto set = [&](CURLoption option, auto value) {
        if (rc == CURLE_OK) {
            rc = curl_easy_setopt(h, option, value);
        }
    };
    set(CURLOPT_URL, url_text.c_str());
    set(CURLOPT_ERRORBUFFER, error.data());
    set(CURLOPT_PROTOCOLS_STR, protocols);
    set(CURLOPT_REDIR_PROTOCOLS_STR, protocols);
    set(CURLOPT_FOLLOWLOCATION, 1L);
    set(CURLOPT_MAXREDIRS, options_.max_redirects);
    set(CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(max_bytes));
    set(CURLOPT_WRITEFUNCTION, &on_write);
    set(CURLOPT_WRITEDATA, &transfer);
    set(CURLOPT_FAILONERROR, 1L);
    set(CURLOPT_NOSIGNAL, 1L);
    set(CURLOPT_CONNECTTIMEOUT, options_.connect_timeout_s);
    set(CURLOPT_LOW_SPEED_LIMIT, options_.low_speed_bytes);
    set(CURLOPT_LOW_SPEED_TIME, options_.low_speed_time_s);
    set(CURLOPT_TIMEOUT, options_.total_timeout_s);
    set(CURLOPT_USERAGENT, "OpenA4");
    set(CURLOPT_SSL_VERIFYPEER, 1L);
    set(CURLOPT_SSL_VERIFYHOST, 2L);
    set(CURLOPT_SSLVERSION, static_cast<long>(CURL_SSLVERSION_TLSv1_2));
    set(CURLOPT_NOPROXY, "localhost,127.0.0.1,::1");
    if (options_.cancel != nullptr) {
        set(CURLOPT_XFERINFOFUNCTION, &on_progress);
        set(CURLOPT_XFERINFODATA, static_cast<const void*>(options_.cancel));
        set(CURLOPT_NOPROGRESS, 0L);
    }
#ifdef _WIN32
    // schannel checks revocation; offline CRL/OCSP servers must not make every download fail.
    set(CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_REVOKE_BEST_EFFORT));
#else
    const std::string bundle = ca_bundle();
    if (!loopback) {
        if (bundle.empty()) {
            return "no CA certificates found (install the ca-certificates package or set SSL_CERT_FILE)";
        }
        set(CURLOPT_CAINFO, bundle.c_str());
    }
#endif
    if (rc != CURLE_OK) {
        return std::format("libcurl refused an option: {}", curl_easy_strerror(rc));
    }
    OA4_LOG_DEBUG("mods", "GET {} (at most {} bytes)", log::untrusted(url_text, 512), max_bytes);
    rc = curl_easy_perform(h);
    if (transfer.too_large || rc == CURLE_FILESIZE_EXCEEDED) {
        return std::format("the server sent more than {} bytes", max_bytes);
    }
    if (transfer.aborted || rc == CURLE_ABORTED_BY_CALLBACK) {
        return "transfer aborted";
    }
    if (rc != CURLE_OK) {
        const std::string detail = error[0] != '\0' ? std::string(error.data()) : std::string(curl_easy_strerror(rc));
        return std::format("{} ({})", log::untrusted(detail, 256), curl_easy_strerror(rc));
    }
    long status = 0;
    curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &status);
    if (status != 200) {
        return std::format("the server answered with status {}", status);
    }
    OA4_LOG_DEBUG("mods", "GET {}: {} bytes", log::untrusted(url_text, 512), transfer.received);
    return std::nullopt;
}

}  // namespace oa4::mods

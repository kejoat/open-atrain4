// OA4_LOG_SCOPE breadcrumbs: a fixed-size stack per thread, registered globally so crash reports can show the
// active scopes of every thread without allocating.
#include <algorithm>
#include <atomic>
#include <cstring>
#include <iterator>

#include "log_internal.hpp"
#include "oa4/core/log.hpp"

namespace oa4::log {

namespace {

using detail::kMaxScopeDepth;
using detail::ScopeEntry;

struct ThreadScopes {
    std::atomic<std::uint32_t> depth{0};  // may exceed kMaxScopeDepth; deeper entries are counted, not stored
    std::uint64_t thread = 0;
    std::array<ScopeEntry, kMaxScopeDepth> entries{};
};

constexpr std::size_t kMaxThreads = 256;  // threads beyond this still work, but only show up when they crash
std::array<std::atomic<ThreadScopes*>, kMaxThreads> g_threads{};

// Trivially destructible thread_locals: safe to read from signal handlers.
thread_local ThreadScopes* t_scopes = nullptr;
thread_local bool t_scopes_destroyed = false;

class ThreadScopesOwner {
public:
    ThreadScopesOwner() noexcept {
        data_.thread = internal::os_thread_id();
        for (auto& slot : g_threads) {
            ThreadScopes* expected = nullptr;  // NOLINT(misc-const-correctness): must match the atomic type
            if (slot.compare_exchange_strong(expected, &data_, std::memory_order_acq_rel)) {
                break;
            }
        }
    }
    ThreadScopesOwner(const ThreadScopesOwner&) = delete;
    ThreadScopesOwner& operator=(const ThreadScopesOwner&) = delete;
    ThreadScopesOwner(ThreadScopesOwner&&) = delete;
    ThreadScopesOwner& operator=(ThreadScopesOwner&&) = delete;
    ~ThreadScopesOwner() {
        for (auto& slot : g_threads) {
            ThreadScopes* expected = &data_;  // NOLINT(misc-const-correctness): must match the atomic type
            if (slot.compare_exchange_strong(expected, nullptr, std::memory_order_acq_rel)) {
                break;
            }
        }
        t_scopes = nullptr;
        t_scopes_destroyed = true;
    }
    ThreadScopes& data() noexcept { return data_; }

private:
    ThreadScopes data_;
};

ThreadScopes* local_scopes() noexcept {
    if (t_scopes == nullptr && !t_scopes_destroyed) {
        thread_local ThreadScopesOwner owner;
        t_scopes = &owner.data();
    }
    return t_scopes;
}

// Output iterator that writes into a fixed buffer and silently drops the rest.
class TruncatingIterator {
public:
    using difference_type = std::ptrdiff_t;
    TruncatingIterator(char* first, char* last) noexcept : cur_(first), last_(last) {}
    TruncatingIterator& operator*() noexcept { return *this; }
    TruncatingIterator& operator=(char c) noexcept {
        if (cur_ != last_) {
            *cur_++ = c;
        } else {
            truncated_ = true;
        }
        return *this;
    }
    TruncatingIterator& operator++() noexcept { return *this; }
    TruncatingIterator operator++(int) noexcept { return *this; }
    [[nodiscard]] char* position() const noexcept { return cur_; }
    [[nodiscard]] bool truncated() const noexcept { return truncated_; }

private:
    char* cur_;
    char* last_;
    bool truncated_ = false;
};

std::string_view bounded(const char* text, std::size_t max) noexcept {
    if (text == nullptr) {
        return {};
    }
    const auto* end = std::find(text, text + max, '\0');
    return {text, static_cast<std::size_t>(end - text)};
}

void write_thread(const internal::RawOut& out, const ThreadScopes& scopes, bool current) noexcept {
    internal::NumberBuffer num{};
    const std::uint32_t depth = scopes.depth.load(std::memory_order_acquire);
    out("thread t");
    out(internal::to_dec(scopes.thread, num));
    out(current ? " (crashing thread)" : "");
    out(":\n");
    if (depth == 0) {
        out("  (no active scopes)\n");
        return;
    }
    const std::uint32_t stored = std::min<std::uint32_t>(depth, kMaxScopeDepth);
    for (std::uint32_t i = 0; i < stored; ++i) {
        const ScopeEntry& e = scopes.entries[i];
        out("  #");
        out(internal::to_dec(i, num));
        out(" ");
        out(bounded(e.name, 128));
        const std::string_view values = bounded(e.values.data(), e.values.size());
        if (!values.empty()) {
            out(" [");
            out(values);
            out("]");
        }
        out("  in ");
        out(detail::short_function_name(bounded(e.function, 1024)));
        out(" (");
        out(detail::relative_source_path(bounded(e.file, 1024)));
        out(":");
        out(internal::to_dec(e.line, num));
        out(")\n");
    }
    if (depth > stored) {
        out("  ... ");
        out(internal::to_dec(depth - stored, num));
        out(" deeper scopes not recorded\n");
    }
}

}  // namespace

namespace detail {

ScopeEntry* push_scope(const char* name, const std::source_location& loc) noexcept {
    ThreadScopes* scopes = local_scopes();
    if (scopes == nullptr) {
        return nullptr;
    }
    const std::uint32_t depth = scopes->depth.load(std::memory_order_relaxed);
    ScopeEntry* entry = nullptr;
    if (depth < kMaxScopeDepth) {
        entry = &scopes->entries[depth];
        entry->name = name;
        entry->function = loc.function_name();
        entry->file = loc.file_name();
        entry->line = loc.line();
        entry->values[0] = '\0';
    }
    scopes->depth.store(depth + 1, std::memory_order_release);  // publish after the entry is complete
    return entry;
}

void pop_scope() noexcept {
    if (ThreadScopes* scopes = t_scopes; scopes != nullptr) {
        const std::uint32_t depth = scopes->depth.load(std::memory_order_relaxed);
        if (depth > 0) {
            scopes->depth.store(depth - 1, std::memory_order_release);
        }
    }
}

void set_scope_values(ScopeEntry& entry, std::string_view fmt, std::format_args args) noexcept {
    char* const first = entry.values.data();
    char* const last = first + entry.values.size() - 1;  // keep room for the terminator
    try {
        const auto it = std::vformat_to(TruncatingIterator{first, last}, fmt, args);
        char* end = it.position();
        if (it.truncated() && end - first >= 3) {
            std::ranges::fill(end - 3, end, '.');
        }
        *end = '\0';
    } catch (...) {
        constexpr std::string_view kError = "<scope format error>";
        std::ranges::copy(kError, first);
        first[kError.size()] = '\0';
    }
}

}  // namespace detail

std::vector<ScopeInfo> current_scopes() {
    std::vector<ScopeInfo> result;
    const ThreadScopes* scopes = t_scopes;
    if (scopes == nullptr) {
        return result;
    }
    const std::uint32_t stored = std::min<std::uint32_t>(scopes->depth.load(std::memory_order_acquire), kMaxScopeDepth);
    result.reserve(stored);
    for (std::uint32_t i = 0; i < stored; ++i) {
        const ScopeEntry& e = scopes->entries[i];
        result.push_back(ScopeInfo{.name = std::string{bounded(e.name, 128)},
                                   .function = std::string{detail::short_function_name(bounded(e.function, 1024))},
                                   .file = std::string{detail::relative_source_path(bounded(e.file, 1024))},
                                   .line = e.line,
                                   .values = std::string{bounded(e.values.data(), e.values.size())}});
    }
    return result;
}

namespace internal {

void write_all_scopes(const RawOut& out) noexcept {
    const ThreadScopes* self = t_scopes;
    bool any = false;
    if (self != nullptr) {
        write_thread(out, *self, true);
        any = true;
    }
    for (const auto& slot : g_threads) {
        const ThreadScopes* scopes = slot.load(std::memory_order_acquire);
        if (scopes != nullptr && scopes != self) {
            write_thread(out, *scopes, false);
            any = true;
        }
    }
    if (!any) {
        out("(no thread has used OA4_LOG_SCOPE)\n");
    }
}

}  // namespace internal

}  // namespace oa4::log

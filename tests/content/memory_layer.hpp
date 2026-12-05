#pragma once
// A VFS layer held in memory, for tests of the VFS, replacements, mod texts and mod maps (no files, no game data).
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/content/vfs.hpp"

namespace oa4::test {

class MemoryLayer final : public content::Layer {
public:
    explicit MemoryLayer(std::string id, std::map<std::string, std::vector<std::uint8_t>> files = {})
        : id_(std::move(id)), label_(std::format("'{}' (memory)", id_)), data_(std::move(files)) {
        for (const auto& [path, bytes] : data_) {
            files_.push_back(path);
        }
    }

    [[nodiscard]] const std::string& id() const noexcept override { return id_; }
    [[nodiscard]] const std::string& label() const noexcept override { return label_; }
    [[nodiscard]] const std::vector<std::string>& files() const noexcept override { return files_; }
    [[nodiscard]] std::optional<std::string> read(std::string_view path,
                                                  std::vector<std::uint8_t>& out) const override {
        const auto it = data_.find(std::string(path));
        if (it == data_.end()) {
            return std::format("no file {}", path);
        }
        out = it->second;
        return std::nullopt;
    }

private:
    std::string id_;
    std::string label_;
    std::map<std::string, std::vector<std::uint8_t>> data_;
    std::vector<std::string> files_;
};

inline std::vector<std::uint8_t> bytes_of(std::string_view text) {
    return {text.begin(), text.end()};
}

}  // namespace oa4::test

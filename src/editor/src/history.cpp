#include "oa4/editor/history.hpp"

#include <algorithm>

#include "oa4/core/log.hpp"

namespace oa4::editor {

std::string_view image_file_name(std::size_t slot) noexcept {
    if (slot < save::kMapFileCount) {
        return save::file_spec(static_cast<save::SaveFile>(slot)).name;
    }
    if (slot == kExtraBusesImageSlot) {
        return "extra buses";
    }
    return slot == kCatalogueImageSlot ? std::string_view{"catalogue extension"} : std::string_view{"piece layer"};
}

std::vector<FileDiff> diff(const FileImage& a, const FileImage& b, std::size_t merge_gap) {
    std::vector<FileDiff> out;
    for (std::size_t f = 0; f < a.size(); ++f) {
        const std::vector<std::uint8_t>& x = a[f];
        const std::vector<std::uint8_t>& y = b[f];
        FileDiff fd{.file = static_cast<save::SaveFile>(f), .runs = {}};
        if (x.size() != y.size()) {
            if (f != kCatalogueImageSlot && f != kPieceImageSlot && f != kExtraBusesImageSlot) {
                OA4_LOG_ERROR("editor", "diff: {} has {} bytes before and {} after; stored as one run",
                              image_file_name(f), x.size(), y.size());
            }
            fd.runs.push_back({.offset = 0, .before = x, .after = y});
            out.push_back(std::move(fd));
            continue;
        }
        std::size_t i = 0;
        while (i < x.size()) {
            if (x[i] == y[i]) {
                ++i;
                continue;
            }
            // A run ends after merge_gap equal bytes in a row.
            const std::size_t start = i;
            std::size_t end = i + 1;
            std::size_t equal = 0;
            for (std::size_t k = end; k < x.size() && equal < merge_gap; ++k) {
                if (x[k] == y[k]) {
                    ++equal;
                } else {
                    equal = 0;
                    end = k + 1;
                }
            }
            const auto s = static_cast<std::ptrdiff_t>(start);
            const auto e = static_cast<std::ptrdiff_t>(end);
            fd.runs.push_back({.offset = static_cast<std::uint32_t>(start),
                               .before = {x.begin() + s, x.begin() + e},
                               .after = {y.begin() + s, y.begin() + e}});
            i = end;
        }
        if (!fd.runs.empty()) {
            out.push_back(std::move(fd));
        }
    }
    return out;
}

bool apply(FileImage& image, const std::vector<FileDiff>& diffs, bool forward) {
    for (const FileDiff& fd : diffs) {
        const auto f = static_cast<std::size_t>(fd.file);
        if (f >= image.size()) {
            OA4_LOG_ERROR("editor", "undo data names file {} of {}", f, image.size());
            return false;
        }
        for (const Run& r : fd.runs) {
            const std::vector<std::uint8_t>& from = forward ? r.before : r.after;
            // A whole-file run (size change) replaces the file.
            if (r.offset == 0 && r.before.size() != r.after.size()) {
                if (image[f] != from) {
                    OA4_LOG_ERROR("editor", "undo data for {} does not match the current file", image_file_name(f));
                    return false;
                }
                continue;
            }
            if (static_cast<std::size_t>(r.offset) + r.before.size() > image[f].size()) {
                OA4_LOG_ERROR("editor", "undo run {}+{} lies outside {} ({} bytes)", r.offset, r.before.size(),
                              image_file_name(f), image[f].size());
                return false;
            }
        }
    }
    for (const FileDiff& fd : diffs) {
        auto& file = image[static_cast<std::size_t>(fd.file)];
        for (const Run& r : fd.runs) {
            const std::vector<std::uint8_t>& to = forward ? r.after : r.before;
            if (r.offset == 0 && r.before.size() != r.after.size()) {
                file = to;
            } else {
                std::ranges::copy(to, file.begin() + static_cast<std::ptrdiff_t>(r.offset));
            }
        }
    }
    return true;
}

std::size_t Step::bytes() const noexcept {
    std::size_t n = sizeof(Step) + label.size();
    for (const std::string& c : commands) {
        n += sizeof(std::string) + c.size();
    }
    for (const FileDiff& fd : diffs) {
        n += sizeof(FileDiff);
        for (const Run& r : fd.runs) {
            n += sizeof(Run) + r.before.size() + r.after.size();
        }
    }
    return n;
}

void History::push(Step step) {
    while (steps_.size() > cursor_) {
        bytes_ -= steps_.back().bytes();
        steps_.pop_back();
    }
    bytes_ += step.bytes();
    steps_.push_back(std::move(step));
    cursor_ = steps_.size();
    while (bytes_ > limits_.max_bytes && steps_.size() > limits_.min_steps) {
        bytes_ -= steps_.front().bytes();
        steps_.pop_front();
        --cursor_;
        ++dropped_;
    }
}

const Step* History::undo() {
    if (cursor_ == 0) {
        return nullptr;
    }
    --cursor_;
    return &steps_[cursor_];
}

const Step* History::redo() {
    if (cursor_ >= steps_.size()) {
        return nullptr;
    }
    return &steps_[cursor_++];
}

void History::clear() noexcept {
    steps_.clear();
    cursor_ = 0;
    bytes_ = 0;
}

}  // namespace oa4::editor

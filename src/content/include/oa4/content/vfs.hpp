#pragma once
// Virtual file system (design docs/design/mod-api.md section 7, M8.5): a stack of layers, the player's imported game
// data at the bottom and the loaded mods above it in load order. Per path the topmost layer wins. Paths use '/' and
// are compared without regard to letter case (the original ran on DOS; packages forbid case collisions anyway).
//
// Content classes (owner decision D3 (c)): game-affecting content (maps/, rules/, scripts/) is fixed per game, so a
// session mounts the mods recorded for that game with `kGameContent`; cosmetic content (pictures, sprites, palettes,
// fonts, sounds, texts) follows the player's current mod selection, mounted with `kCosmeticContent`. A lookup only
// sees layers mounted for the class of the path it asks for.
//
// Layers are read-only. Nothing here is extracted to disk: mod layers read straight from their folder or zip.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace oa4::content {

class EditionDb;

inline constexpr std::uint8_t kCosmeticContent = 1U << 0U;
inline constexpr std::uint8_t kGameContent = 1U << 1U;
inline constexpr std::uint8_t kAllContent = kCosmeticContent | kGameContent;

// kGameContent for paths below maps/, rules/ and scripts/, else kCosmeticContent.
[[nodiscard]] std::uint8_t content_class_of(std::string_view path) noexcept;

// Upper-case ASCII copy (the case-insensitive key of a path).
[[nodiscard]] std::string vfs_key(std::string_view path);

class Layer {
public:
    Layer() = default;
    Layer(const Layer&) = delete;
    Layer& operator=(const Layer&) = delete;
    Layer(Layer&&) = delete;
    Layer& operator=(Layer&&) = delete;
    virtual ~Layer() = default;

    // "base" for the game data, else the mod id.
    [[nodiscard]] virtual const std::string& id() const noexcept = 0;
    // How logs name the layer, e.g. "'cheap_buses' 1.0.0 (mods/cheap_buses.zip)" (D5).
    [[nodiscard]] virtual const std::string& label() const noexcept = 0;
    // Every file of the layer, '/' separators, sorted.
    [[nodiscard]] virtual const std::vector<std::string>& files() const noexcept = 0;
    // Reads one of files() into `out`; returns the reason on failure.
    [[nodiscard]] virtual std::optional<std::string> read(std::string_view path,
                                                          std::vector<std::uint8_t>& out) const = 0;
};

// Every regular file below a folder (symbolic links are skipped). Used for tests and development folders.
class FolderLayer final : public Layer {
public:
    // Throws ContentError when `root` is not a readable folder.
    FolderLayer(std::string id, std::string label, const std::filesystem::path& root);

    [[nodiscard]] const std::string& id() const noexcept override { return id_; }
    [[nodiscard]] const std::string& label() const noexcept override { return label_; }
    [[nodiscard]] const std::vector<std::string>& files() const noexcept override { return files_; }
    [[nodiscard]] std::optional<std::string> read(std::string_view path, std::vector<std::uint8_t>& out) const override;

private:
    std::string id_;
    std::string label_;
    std::filesystem::path root_;
    std::vector<std::string> files_;
};

// The base layer: an imported data folder (docs/installer.md: <root>/editions/<id>/files/**) or a plain game folder
// (e.g. a DOSBox install). The original's files are addressed by their upper-case file name ("OVER05.256"), the files
// of map folders MAPnn as "maps/MAPnn/<NAME>". With several imported editions the one with the best priority in `db`
// wins per name (unknown editions last, then by id).
class DataLayer final : public Layer {
public:
    // Throws ContentError when `root` is not a readable folder.
    DataLayer(const std::filesystem::path& root, const EditionDb* db = nullptr);

    [[nodiscard]] const std::string& id() const noexcept override { return id_; }
    [[nodiscard]] const std::string& label() const noexcept override { return label_; }
    [[nodiscard]] const std::vector<std::string>& files() const noexcept override { return files_; }
    [[nodiscard]] std::optional<std::string> read(std::string_view path, std::vector<std::uint8_t>& out) const override;
    // Where a VFS path lives on disk (nullopt if the layer does not have it).
    [[nodiscard]] std::optional<std::filesystem::path> disk_path(std::string_view path) const;

private:
    std::string id_ = "base";
    std::string label_;
    std::map<std::string, std::filesystem::path, std::less<>> paths_;  // VFS path -> file
    std::vector<std::string> files_;
};

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct VfsFile {
    const Layer* layer = nullptr;
    std::size_t layer_index = 0;  // 0 = bottom
    std::string path{};           // as the layer spells it
};
// NOLINTEND(readability-redundant-member-init)

class Vfs {
public:
    // Adds a layer on top. `classes`: which content classes it contributes (kCosmeticContent, kGameContent).
    void mount(std::shared_ptr<const Layer> layer, std::uint8_t classes = kAllContent);

    [[nodiscard]] std::size_t size() const noexcept { return layers_.size(); }
    [[nodiscard]] const Layer& layer(std::size_t index) const { return *layers_.at(index).layer; }

    // The topmost visible layer with `path`.
    [[nodiscard]] std::optional<VfsFile> find(std::string_view path) const;
    // Every visible layer with `path`, top to bottom (a rejected replacement falls back to the next one).
    [[nodiscard]] std::vector<VfsFile> find_all(std::string_view path) const;
    // Every visible file below `folder` ("maps/"), per path the topmost layer; sorted by key.
    [[nodiscard]] std::vector<VfsFile> list(std::string_view folder) const;

    [[nodiscard]] std::optional<std::string> read(const VfsFile& file, std::vector<std::uint8_t>& out) const;

private:
    struct Mounted {
        std::shared_ptr<const Layer> layer;
        std::uint8_t classes = kAllContent;
        std::map<std::string, std::string, std::less<>> by_key;  // vfs_key(path) -> path
    };
    std::vector<Mounted> layers_;
};

}  // namespace oa4::content

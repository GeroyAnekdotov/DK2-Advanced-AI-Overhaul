// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "textures.h"

#include "install.h"
#include "lang.h"
#include "resources.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>

namespace aaocm {
    Textures &textures() {
        static Textures instance;
        return instance;
    }

    namespace {
        // A PNG file of the launcher's resource folder (resources.h); empty when absent or unreadable.
        std::vector<unsigned char> readPng(const std::filesystem::path &path) {
            if (path.empty()) return {};
            std::ifstream file(path, std::ios::binary);
            if (!file) return {};
            return std::vector<unsigned char>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        }

        std::string joinLabels(const std::vector<std::string> &labels) {
            std::string list;
            for (const auto &label : labels)
                list += (list.empty() ? "" : ", ") + std::string(lang::text("ui.pictures.original." + label));
            return list;
        }
    }

    void Textures::init(IDirect3DDevice9 *device, const std::filesystem::path &resources,
                        const std::vector<std::filesystem::path> &localFolders) {
        release();
        device_ = device;
        std::string error;
        const auto path = resources / L"Data" / L"EngineTextures.WAD";
        if (wad_.open(path, error)) status_ = lang::text("ui.pictures.status.game");
        else status_ = lang::format("ui.pictures.status.no_game", {error});

        // The local originals (local_art.h), made once here: a few small files. The frame of the terrain and object
        // icons is that of the game's blank room tile.
        Image frame;
        decodePng(wad_.read("GUI\\Rooms\\tba.png"), frame);
        std::map<std::filesystem::path, std::vector<std::string>> used;
        for (const auto &original : localOriginalNames()) {
            Image image;
            std::filesystem::path file;
            if (!localOriginal(original.picture, localFolders, frame, image, &file)) continue;
            local_.emplace(original.picture, std::move(image));
            auto &labels = used[file];
            if (std::find(labels.begin(), labels.end(), original.label) == labels.end()) labels.push_back(original.label);
        }
        for (const auto &[file, labels] : used)
            status_ += "\n" + lang::format("ui.pictures.status.local", {joinLabels(labels), toUtf8(file.wstring())});
        // The approved originals shipped in the launcher's icons folder (resources.h), for every original no file of
        // the user was found for.
        std::vector<std::string> shipped;
        for (const auto &original : localOriginalNames()) {
            if (local_.count(original.picture)) continue;
            Image source, image;
            if (!decodePng(readPng(iconFile(original.picture)), source) ||
                !localOriginalFromSource(original.picture, source, frame, image))
                continue;
            local_.emplace(original.picture, std::move(image));
            if (std::find(shipped.begin(), shipped.end(), original.label) == shipped.end()) shipped.push_back(original.label);
        }
        if (!shipped.empty()) status_ += "\n" + lang::format("ui.pictures.status.shipped", {joinLabels(shipped)});
        if (launcherResources().empty()) status_ += "\n" + std::string(lang::text("ui.pictures.status.no_resources"));
    }

    void Textures::release() {
        for (auto &[name, picture] : cache_)
            if (picture.id) reinterpret_cast<IDirect3DTexture9 *>(static_cast<uintptr_t>(picture.id))->Release();
        cache_.clear();
        local_.clear();
    }

    Picture Textures::upload(const Image &image) {
        Picture picture;
        IDirect3DTexture9 *texture = nullptr;
        // D3DPOOL_MANAGED: the texture survives a reset of the device (window resizing, a locked screen).
        if (!image || FAILED(device_->CreateTexture(image.width, image.height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED,
                                                    &texture, nullptr)))
            return picture;
        D3DLOCKED_RECT locked{};
        if (FAILED(texture->LockRect(0, &locked, nullptr, 0))) {
            texture->Release();
            return picture;
        }
        for (unsigned y = 0; y < image.height; ++y) {
            auto *row = static_cast<unsigned char *>(locked.pBits) + size_t(y) * size_t(locked.Pitch);
            const unsigned char *source = image.rgba.data() + size_t(y) * image.width * 4;
            for (unsigned x = 0; x < image.width; ++x) {
                row[x * 4 + 0] = source[x * 4 + 2];
                row[x * 4 + 1] = source[x * 4 + 1];
                row[x * 4 + 2] = source[x * 4 + 0];
                row[x * 4 + 3] = source[x * 4 + 3];
            }
        }
        texture->UnlockRect(0);
        picture.id = ImTextureID(reinterpret_cast<uintptr_t>(texture));
        picture.width = float(image.width);
        picture.height = float(image.height);
        return picture;
    }

    Picture Textures::get(const std::string &name) {
        if (name.empty() || !device_) return {};
        const auto found = cache_.find(name);
        if (found != cache_.end()) return found->second;
        Picture picture;
        // "@NAME": an original (local_art.h: the user's file, else the shipped one), else the manager's own picture of
        // the resource folder's art (the application and profile chips, the goals and the creature the game has no
        // picture for); any other name: a picture of the game's archive. A picture that cannot be read is empty, and the
        // interface draws the item's name instead (widgets.h).
        const auto local = local_.find(name);
        const size_t join = name.find('|');
        if (local != local_.end()) {
            picture = upload(local->second);
        } else if (join != std::string::npos) {
            // "a|b": two pictures of the game's archive of one size, joined on the diagonal (a above it, b below), for
            // an item that stands for either of two rooms. Either picture missing: no picture, as for a single one.
            Image first, second;
            if (decodePng(wad_.read(name.substr(0, join)), first) && decodePng(wad_.read(name.substr(join + 1)), second) &&
                first.width == second.width && first.height == second.height) {
                for (unsigned y = 0; y < first.height; ++y)
                    for (unsigned x = 0; x < first.width; ++x)
                        if (uint64_t(x) * first.height + uint64_t(y) * first.width >= uint64_t(first.width) * first.height) {
                            const size_t at = (size_t(y) * first.width + x) * 4;
                            std::copy_n(second.rgba.begin() + std::ptrdiff_t(at), 4, first.rgba.begin() + std::ptrdiff_t(at));
                        }
                picture = upload(first);
            }
        } else {
            Image image;
            if (decodePng(name.front() == '@' ? readPng(artFile(name)) : wad_.read(name), image))
                picture = upload(image);
        }
        cache_.emplace(name, picture);
        return picture;
    }
}

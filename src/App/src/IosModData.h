#pragma once

#include "IosGameData.h"
#include <algorithm>
#include <array>
#include <bit>
#include <random>
#include <set>
#include <span>
#include <string_view>
#include <zlib.h>

// Data-only packs: no scripts, native libraries or original-data replacement.
namespace OpenLoco::Ios::Mods
{
    namespace fs = std::filesystem;
    using Bytes = std::vector<unsigned char>;
    constexpr size_t kFileLimit = 32 * 1024 * 1024;
    constexpr size_t kArchiveLimit = 256 * 1024 * 1024;
    constexpr size_t kExpandedLimit = 512 * 1024 * 1024;

    inline void require(bool value, const char* message)
    {
        if (!value)
        {
            throw std::runtime_error(message);
        }
    }

    inline uint32_t number(std::span<const unsigned char> data, size_t offset, size_t width = 4)
    {
        require(offset <= data.size() && width <= data.size() - offset, "Truncated mod file.");
        uint32_t result = 0;
        for (size_t i = 0; i < width; ++i)
        {
            result |= uint32_t(data[offset + i]) << (8 * i);
        }
        return result;
    }

    inline Bytes readFile(const fs::path& path)
    {
        const auto length = GameData::regularSize(path);
        require(length <= kArchiveLimit, "Mod package exceeds 256 MB.");
        Bytes result(static_cast<size_t>(length));
        std::ifstream stream(path, std::ios::binary);
        GameData::read(stream, result.data(), result.size());
        return result;
    }

    inline Bytes decode(std::span<const unsigned char> data, unsigned encoding)
    {
        require(encoding <= 3, "Unsupported object encoding.");
        Bytes result;
        auto append = [&](unsigned char value) {
            require(result.size() < kFileLimit, "Decoded object exceeds 32 MB.");
            result.push_back(value);
        };
        if (encoding == 1 || encoding == 2)
        {
            for (size_t i = 0; i < data.size();)
            {
                const auto code = data[i++];
                const size_t count = code & 128 ? 257 - code : code + 1;
                require(i < data.size(), "Truncated object encoding.");
                if (code & 128)
                {
                    for (size_t j = 0; j < count; ++j)
                    {
                        append(data[i]);
                    }
                    ++i;
                }
                else
                {
                    require(count <= data.size() - i, "Truncated object encoding.");
                    for (size_t j = 0; j < count; ++j)
                    {
                        append(data[i++]);
                    }
                }
            }
            if (encoding == 2)
            {
                auto intermediate = std::move(result);
                result.clear();
                for (size_t i = 0; i < intermediate.size(); ++i)
                {
                    const auto code = intermediate[i];
                    if (code == 255)
                    {
                        require(++i < intermediate.size(), "Truncated object encoding.");
                        append(intermediate[i]);
                    }
                    else
                    {
                        const size_t distance = 32 - (code >> 3);
                        const size_t count = (code & 7) + 1;
                        require(distance <= result.size() && count <= distance, "Invalid object back reference.");
                        const size_t start = result.size() - distance;
                        for (size_t j = 0; j < count; ++j)
                        {
                            append(result[start + j]);
                        }
                    }
                }
            }
        }
        else
        {
            unsigned rotation = 1;
            for (auto value : data)
            {
                append(encoding == 3 ? std::rotr(value, static_cast<int>(rotation)) : value);
                rotation = (rotation + 2) & 7;
            }
        }
        return result;
    }

    inline void validateObject(std::span<const unsigned char> data)
    {
        require(data.size() >= 21 && (number(data, 0) & 63) < 34, "Not a Locomotion object file.");
        const auto length = number(data, 17);
        require(length != 0 && length == data.size() - 21, "Truncated or extra object data.");
        const auto decoded = decode(data.subspan(21), data[16]);
        require(!decoded.empty(), "Empty object data.");
        uint32_t checksum = std::rotl(0xF369A75BU ^ data[0], 11);
        for (size_t i = 4; i < 12; ++i)
        {
            checksum = std::rotl(checksum ^ data[i], 11);
        }
        for (auto value : decoded)
        {
            checksum = std::rotl(checksum ^ value, 11);
        }
        require(checksum == number(data, 12), "Object checksum failed. Download the mod again.");
    }

    struct Entry
    {
        fs::path name;
        Bytes data;
    };

    inline void safeName(const std::string& name)
    {
        require(!name.empty() && name.size() <= 240 && name.front() != '/' && name.front() != '\\', "Invalid path in mod package.");
        std::string component;
        for (auto ch : name + "/")
        {
            require(static_cast<unsigned char>(ch) >= 32 && ch != ':' && ch != '\\', "Invalid path in mod package.");
            if (ch == '/')
            {
                require(component != ".." && component != ".", "Unsafe path in mod package.");
                component.clear();
            }
            else
            {
                component += ch;
            }
        }
    }

    inline std::vector<Entry> unpack(const fs::path& source, const std::atomic_bool& cancelled)
    {
        auto data = readFile(source);
        auto extension = GameData::lower(source.extension().string());
        if (extension == ".dat" || extension == ".sc5")
        {
            return { { source.filename(), std::move(data) } };
        }
        require(extension == ".zip" || extension == ".olmod", "Choose a .DAT object, .SC5 scenario, .zip or .olmod pack.");
        require(data.size() >= 22, "Truncated ZIP package.");
        size_t end = data.size() - 22;
        const size_t first = data.size() > 65557 ? data.size() - 65557 : 0;
        while (number(data, end) != 0x06054B50 || end + 22 + number(data, end + 20, 2) != data.size())
        {
            require(end > first, "ZIP directory was not found.");
            --end;
        }
        require(number(data, end + 4, 2) == 0 && number(data, end + 6, 2) == 0, "Multi-volume ZIP packages are unsupported.");
        const auto count = number(data, end + 10, 2);
        require(count > 0 && count < 10000 && count == number(data, end + 8, 2), "ZIP file count is unsupported.");
        size_t cursor = number(data, end + 16);
        const size_t directoryEnd = cursor + number(data, end + 12);
        require(directoryEnd == end, "ZIP64 or malformed ZIP directory.");
        std::vector<Entry> entries;
        std::set<std::string> names;
        size_t total = 0;
        for (uint32_t i = 0; i < count; ++i)
        {
            GameData::checkCancelled(cancelled);
            require(number(data, cursor) == 0x02014B50, "Invalid ZIP directory entry.");
            const auto flags = number(data, cursor + 8, 2);
            const auto method = number(data, cursor + 10, 2);
            const auto crc = number(data, cursor + 16);
            const size_t compressed = number(data, cursor + 20);
            const size_t expanded = number(data, cursor + 24);
            const size_t nameSize = number(data, cursor + 28, 2);
            const size_t next = cursor + 46 + nameSize + number(data, cursor + 30, 2) + number(data, cursor + 32, 2);
            const size_t local = number(data, cursor + 42);
            require(next <= directoryEnd && (flags & ~0x080E) == 0 && (method == 0 || method == 8), "Encrypted or unsupported ZIP entry.");
            require(number(data, cursor + 34, 2) == 0, "Multi-volume ZIP entry.");
            const auto mode = number(data, cursor + 38) >> 16;
            require((mode & 0170000) == 0 || (mode & 0170000) == 0100000 || (mode & 0170000) == 0040000, "Linked or special files are unsupported.");
            std::string name(reinterpret_cast<const char*>(data.data() + cursor + 46), nameSize);
            safeName(name);
            require(names.insert(GameData::lower(name)).second, "Duplicate file in mod package.");
            require(expanded <= kFileLimit && total + expanded <= kExpandedLimit, "Mod package exceeds expanded size limits.");
            total += expanded;
            require(local < number(data, end + 16) && number(data, local) == 0x04034B50, "Invalid ZIP entry offset.");
            require(number(data, local + 6, 2) == flags && number(data, local + 8, 2) == method && number(data, local + 26, 2) == nameSize, "ZIP headers disagree.");
            const size_t start = local + 30 + nameSize + number(data, local + 28, 2);
            require(start <= number(data, end + 16) && compressed <= number(data, end + 16) - start, "Truncated ZIP entry.");
            require(std::equal(name.begin(), name.end(), data.begin() + static_cast<ptrdiff_t>(local + 30)), "ZIP filenames disagree.");
            const auto ext = GameData::lower(fs::u8path(name).extension().string());
            if (ext == ".dat" || ext == ".sc5")
            {
                Bytes output(expanded + 1);
                if (method == 0)
                {
                    require(compressed == expanded, "Invalid stored ZIP entry.");
                    std::copy_n(data.data() + start, expanded, output.data());
                }
                else
                {
                    z_stream stream{};
                    stream.next_in = data.data() + start;
                    stream.avail_in = static_cast<uInt>(compressed);
                    stream.next_out = output.data();
                    stream.avail_out = static_cast<uInt>(output.size());
                    require(inflateInit2(&stream, -MAX_WBITS) == Z_OK, "Could not open compressed mod.");
                    const auto result = inflate(&stream, Z_FINISH);
                    inflateEnd(&stream);
                    require(result == Z_STREAM_END && stream.total_in == compressed && stream.total_out == expanded, "Invalid compressed mod data.");
                }
                output.resize(expanded);
                require(crc32(0, output.data(), static_cast<uInt>(output.size())) == crc, "ZIP checksum failed.");
                entries.push_back({ fs::u8path(name).filename(), std::move(output) });
            }
            cursor = next;
        }
        require(cursor == directoryEnd && !entries.empty(), "No Locomotion .DAT objects or .SC5 scenarios were found.");
        return entries;
    }

    // SC5 files can be completed scenarios or editor landscapes. Walk the
    // chunk boundaries before the checksum so a partial download is identifiable.
    inline bool isEditorLandscape(std::span<const unsigned char> data)
    {
        require(data.size() >= 9, "Incomplete SC5. Download the full file and try again.");
        data = data.first(data.size() - 4);
        auto chunk = [&](bool expand) -> Bytes {
            require(data.size() >= 5, "Incomplete SC5. Download the full file and try again.");
            const auto encoding = data.front();
            const auto size = number(data, 1);
            require(encoding <= 3, "Invalid SC5 chunk encoding.");
            require(size <= data.size() - 5, "Incomplete SC5. The file ends inside a data block. Download a fresh copy.");
            const auto bytes = data.subspan(5, size);
            data = data.subspan(5 + size);
            return expand ? decode(bytes, encoding) : Bytes{};
        };
        const auto header = chunk(true);
        require(header.size() == 32 && header[0] == 1 && number(header, 4) == 0x62262, "Not a supported Locomotion scenario.");
        if (header[1] & 8)
        {
            chunk(false); // Optional save details
        }
        const auto options = chunk(true);
        require(options.size() == 0x431A, "Invalid scenario options.");
        const auto packed = number(header, 2, 2);
        for (uint32_t i = 0; i < packed; ++i)
        {
            require(data.size() >= 16, "Incomplete SC5 object header.");
            data = data.subspan(16);
            chunk(false);
        }
        chunk(false); // Required objects
        const auto state = chunk(true);
        chunk(false); // Towns, industries and stations
        chunk(false); // Animations and remaining state
        if (number(state, 0x10) & 1)
        {
            chunk(false); // Saved terrain
        }
        require(data.empty(), "Unexpected data at the end of the SC5.");
        return options.front() != 0xFF;
    }

    inline std::string scenarioFilename(const fs::path& name, size_t index)
    {
        // Keep the editor list readable while keeping paths portable and unique.
        auto stem = name.stem().u8string();
        std::erase_if(stem, [](unsigned char c) {
            return !((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == ' ');
        });
        return (stem.empty() ? "Map" : stem.substr(0, 72)) + " (" + std::to_string(index + 1) + ").sc5";
    }

    struct Summary
    {
        size_t objects = 0;
        size_t scenarios = 0;
        size_t landscapes = 0; // Subset of SC5 files still in the editor.
    };

    struct InstalledPack
    {
        std::string id;
        std::string name;
        Summary files;
        uintmax_t bytes = 0;
        std::vector<std::string> contents;
    };

    inline bool isPackId(std::string_view id)
    {
        if (!id.starts_with("pack-"))
        {
            return false;
        }
        id.remove_prefix(5);
        const auto split = id.find('-');
        return split != 0 && split != std::string_view::npos && split + 1 < id.size()
            && std::all_of(id.begin(), id.begin() + split, [](char c) { return c >= '0' && c <= '9'; })
            && std::all_of(id.begin() + split + 1, id.end(), [](char c) { return c >= '0' && c <= '9'; });
    }

    inline std::vector<InstalledPack> installed(const fs::path& user)
    {
        const auto root = user / "Mods";
        std::vector<InstalledPack> packs;
        if (!fs::exists(root))
        {
            return packs;
        }
        require(!fs::is_symlink(fs::symlink_status(root)), "The imported mods folder is a link.");
        for (const auto& dir : fs::directory_iterator(root))
        {
            const auto id = dir.path().filename().string();
            if (!isPackId(id) || dir.is_symlink() || !dir.is_directory())
            {
                continue;
            }
            InstalledPack pack{ id, id };
            std::ifstream title(dir.path() / "pack-name.txt", std::ios::binary);
            std::getline(title, pack.name);
            if (pack.name.empty() || pack.name.size() > 512)
            {
                pack.name = id;
            }
            for (const auto& file : fs::directory_iterator(dir.path()))
            {
                if (file.is_symlink() || !file.is_regular_file())
                {
                    continue;
                }
                const auto ext = GameData::lower(file.path().extension().string());
                if (ext != ".dat" && ext != ".sc5")
                {
                    continue;
                }
                pack.bytes += file.file_size();
                pack.files.objects += ext == ".dat";
                pack.files.scenarios += ext == ".sc5";
                std::string label = file.path().filename().string();
                if (ext == ".dat")
                {
                    std::ifstream stream(file.path(), std::ios::binary);
                    std::array<char, 16> header{};
                    stream.read(header.data(), header.size());
                    if (stream.gcount() == static_cast<std::streamsize>(header.size()))
                    {
                        label.assign(header.data() + 4, 8);
                        std::erase_if(label, [](unsigned char c) { return c < 32 || c > 126; });
                    }
                }
                pack.contents.push_back(label);
            }
            if (pack.name == id && !pack.contents.empty())
            {
                pack.name = pack.contents.front(); // Older imports have no name metadata.
            }
            packs.push_back(std::move(pack));
        }
        std::sort(packs.begin(), packs.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
        return packs;
    }

    inline void uninstall(const fs::path& user, std::string_view id)
    {
        require(isPackId(id), "Invalid imported mod pack.");
        const auto root = user / "Mods";
        const auto path = root / std::string(id);
        require(!fs::is_symlink(fs::symlink_status(root)) && !fs::is_symlink(fs::symlink_status(path)) && fs::is_directory(path) && fs::canonical(path).parent_path() == fs::canonical(root), "The imported mod pack is unavailable or linked elsewhere.");
        for (const auto& entry : fs::recursive_directory_iterator(path))
        {
            require(!entry.is_symlink(), "The imported mod pack contains a link.");
        }
        // Only a validated direct child of this application's Mods folder can
        // be removed. Original game data, other packs and saves stay separate.
        fs::remove_all(path);
    }

    inline Summary install(const fs::path& source, const fs::path& user, const std::atomic_bool& cancelled)
    {
        auto entries = unpack(source, cancelled);
        std::random_device random;
        uLong fingerprint = crc32(0, nullptr, 0);
        size_t totalBytes = 0;
        for (const auto& entry : entries)
        {
            fingerprint = crc32(fingerprint, entry.data.data(), static_cast<uInt>(entry.data.size()));
            totalBytes += entry.data.size();
        }
        const auto id = "pack-" + std::to_string(fingerprint) + "-" + std::to_string(totalBytes);
        const auto stage = user / "ModImportStaging" / (id + "-" + std::to_string(random()));
        const auto destination = user / "Mods" / id;
        require(!fs::exists(destination), "This mod pack is already installed.");
        require(!fs::exists(stage) && !fs::exists(destination), "Please try the import again.");
        fs::create_directories(stage);
        Summary summary;
        std::set<std::string> names;
        try
        {
            for (auto& entry : entries)
            {
                GameData::checkCancelled(cancelled);
                const auto extension = GameData::lower(entry.name.extension().string());
                const bool object = extension == ".dat";
                require(entry.data.size() <= kFileLimit && names.insert(GameData::lower(entry.name.string())).second, "Oversized or duplicate mod file.");
                // Use generated portable names; object identity lives in its header.
                const size_t index = summary.objects + summary.scenarios;
                auto path = stage / (object ? std::to_string(index) + extension : scenarioFilename(entry.name, index));
                if (object)
                {
                    validateObject(entry.data);
                }
                std::ofstream stream(path, std::ios::binary);
                stream.write(reinterpret_cast<const char*>(entry.data.data()), static_cast<std::streamsize>(entry.data.size()));
                stream.close();
                require(bool(stream), "Could not store mod files. Check available storage.");
                if (object)
                {
                    ++summary.objects;
                }
                else
                {
                    summary.landscapes += isEditorLandscape(entry.data);
                    GameData::validateScenario(path, cancelled);
                    ++summary.scenarios;
                }
            }
            GameData::checkCancelled(cancelled);
            std::ofstream title(stage / "pack-name.txt", std::ios::binary);
            const auto name = source.filename().u8string();
            title.write(reinterpret_cast<const char*>(name.data()), name.size());
            title.close();
            require(bool(title), "Could not store the mod pack name.");
            fs::create_directories(destination.parent_path());
            fs::rename(stage, destination); // Publish the whole pack, never half an import.
        }
        catch (...)
        {
            std::error_code ignored;
            fs::remove_all(stage, ignored); // Only this transaction's freshly-created directory.
            throw;
        }
        return summary;
    }
}

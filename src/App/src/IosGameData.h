#pragma once

// Independent importer for original Locomotion assets. No original data is bundled.
// Keep filesystem policy portable so failure/recovery paths can run without UIKit.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace OpenLoco::Ios::GameData
{
    namespace fs = std::filesystem;
    constexpr uint64_t kMaxFileBytes = 2ULL * 1024 * 1024 * 1024;
    constexpr uint64_t kMaxImportBytes = 8ULL * 1024 * 1024 * 1024;
    constexpr size_t kMaxFiles = 30000;

    struct Cancelled : std::runtime_error
    {
        Cancelled()
            : std::runtime_error("Import cancelled. Your previous game data is unchanged.")
        {
        }
    };

    inline void checkCancelled(const std::atomic_bool& cancelled)
    {
        if (cancelled.load())
        {
            throw Cancelled();
        }
    }

    inline std::string lower(std::string value)
    {
        for (auto& ch : value)
        {
            if (ch >= 'A' && ch <= 'Z')
            {
                ch = static_cast<char>(ch - 'A' + 'a');
            }
        }
        return value;
    }

    inline bool present(const fs::path& path)
    {
        return fs::symlink_status(path).type() != fs::file_type::not_found;
    }

    inline fs::path lowercaseFilename(const fs::path& path)
    {
        auto name = path.filename().native();
        for (auto& ch : name)
        {
            if (ch >= 'A' && ch <= 'Z')
            {
                ch = static_cast<fs::path::value_type>(ch - 'A' + 'a');
            }
        }
        return fs::path(name);
    }

    inline void requireDirectory(const fs::path& path)
    {
        if (fs::symlink_status(path).type() != fs::file_type::directory)
        {
            throw std::runtime_error("Select the Locomotion folder containing Data, ObjData and Scenarios. Linked folders are not supported.");
        }
    }

    inline uint64_t regularSize(const fs::path& path)
    {
        if (fs::symlink_status(path).type() != fs::file_type::regular)
        {
            throw std::runtime_error("Game data must contain ordinary files, not links or special files.");
        }
        const auto size = fs::file_size(path);
        if (size == 0 || size > kMaxFileBytes)
        {
            throw std::runtime_error("A game file is empty or exceeds the 2 GB file limit.");
        }
        return size;
    }

    inline uint32_t read32(const unsigned char* bytes)
    {
        return uint32_t(bytes[0]) | uint32_t(bytes[1]) << 8 | uint32_t(bytes[2]) << 16 | uint32_t(bytes[3]) << 24;
    }

    inline void read(std::istream& stream, unsigned char* bytes, size_t size)
    {
        if (!stream.read(reinterpret_cast<char*>(bytes), static_cast<std::streamsize>(size)))
        {
            throw std::runtime_error("A game file is truncated or could not be read. Download the folder in Files and try again.");
        }
    }

    inline void validateG1(const fs::path& path)
    {
        const auto size = regularSize(path);
        std::ifstream stream(path, std::ios::binary);
        std::array<unsigned char, 16> bytes{};
        read(stream, bytes.data(), 8);
        const uint32_t count = read32(bytes.data());
        const uint32_t pixels = read32(bytes.data() + 4);
        // Gfx.h: disc/GOG and Steam variants, with 16-byte G1Element32 records.
        if ((count != 0x101A && count != 0x0F38) || pixels == 0 || 8ULL + 16ULL * count + pixels != size)
        {
            throw std::runtime_error("Data/g1.dat is not a supported, complete Locomotion graphics file (disc, GOG or Steam).");
        }
        for (uint32_t i = 0; i < count; ++i)
        {
            read(stream, bytes.data(), bytes.size());
            const bool nonEmpty = (bytes[4] != 0 || bytes[5] != 0) && (bytes[6] != 0 || bytes[7] != 0);
            const bool duplicate = (bytes[12] & (1U << 6)) != 0;
            if (read32(bytes.data()) > pixels || (read32(bytes.data()) == pixels && nonEmpty && !duplicate))
            {
                throw std::runtime_error("Data/g1.dat contains an invalid sprite offset.");
            }
        }
    }

    inline void validateSounds(const fs::path& path, const std::atomic_bool& cancelled)
    {
        const auto size = regularSize(path);
        std::ifstream stream(path, std::ios::binary);
        std::array<unsigned char, 4> bytes{};
        read(stream, bytes.data(), bytes.size());
        const auto count = read32(bytes.data());
        const uint64_t tableEnd = 4ULL + 4ULL * count;
        if (count == 0 || tableEnd > size)
        {
            throw std::runtime_error("Data/css1.dat has an invalid sound table.");
        }
        for (uint32_t i = 0; i < count; ++i)
        {
            checkCancelled(cancelled);
            stream.seekg(static_cast<std::streamoff>(4ULL + 4ULL * i));
            read(stream, bytes.data(), bytes.size());
            const uint64_t offset = read32(bytes.data());
            if (offset < tableEnd || offset > size || size - offset < 22)
            {
                throw std::runtime_error("Data/css1.dat contains an invalid sound offset.");
            }
            stream.seekg(static_cast<std::streamoff>(offset));
            read(stream, bytes.data(), bytes.size());
            // pcm length, then the engine's packed 18-byte WAVEFORMATEX.
            if (read32(bytes.data()) > size - offset - 22)
            {
                throw std::runtime_error("Data/css1.dat contains truncated sound data.");
            }
        }
    }

    inline void validateChunk(const fs::path& path, uint64_t offset);

    inline void validateScenario(const fs::path& path, const std::atomic_bool& cancelled)
    {
        validateChunk(path, 0);
        const auto size = regularSize(path);
        if (size < 10)
        {
            throw std::runtime_error("A scenario file is truncated.");
        }
        std::ifstream stream(path, std::ios::binary);
        std::array<unsigned char, 128 * 1024> buffer{};
        uint64_t remaining = size - 4;
        uint32_t checksum = 0;
        while (remaining != 0)
        {
            checkCancelled(cancelled);
            const auto length = static_cast<size_t>(std::min<uint64_t>(remaining, buffer.size()));
            read(stream, buffer.data(), length);
            for (size_t i = 0; i < length; ++i)
            {
                checksum += buffer[i];
            }
            remaining -= length;
        }
        read(stream, buffer.data(), 4);
        if (read32(buffer.data()) != checksum)
        {
            throw std::runtime_error("A scenario checksum is invalid. Copy the original Scenarios folder again.");
        }
    }

    inline void validateChunk(const fs::path& path, uint64_t offset)
    {
        const auto size = regularSize(path);
        if (size < offset + 5)
        {
            throw std::runtime_error("An object or scenario file is truncated.");
        }
        std::ifstream stream(path, std::ios::binary);
        stream.seekg(static_cast<std::streamoff>(offset));
        std::array<unsigned char, 5> bytes{};
        read(stream, bytes.data(), bytes.size());
        const auto length = read32(bytes.data() + 1);
        if (bytes[0] > 3 || length == 0 || length > size - offset - 5)
        {
            throw std::runtime_error("An object or scenario has an invalid Sawyer chunk header.");
        }
    }

    struct File
    {
        fs::path source;
        fs::path relative;
        uint64_t size;
    };

    struct Inventory
    {
        std::vector<File> files;
        uint64_t bytes = 0;
        size_t objects = 0;
        size_t scenarios = 0;
    };

    inline Inventory inspect(const fs::path& source, const std::atomic_bool& cancelled)
    {
        requireDirectory(source);
        std::map<std::string, fs::path> directories;
        for (const auto& entry : fs::directory_iterator(source))
        {
            checkCancelled(cancelled);
            const auto name = lower(entry.path().filename().string());
            if (name != "data" && name != "objdata" && name != "scenarios")
            {
                continue;
            }
            requireDirectory(entry.path());
            if (!directories.emplace(name, entry.path()).second)
            {
                throw std::runtime_error("Duplicate game folders differ only by letter case.");
            }
        }
        Inventory result;
        bool g1 = false;
        bool sounds = false;
        for (const auto& [name, canonical] : std::array<std::pair<const char*, const char*>, 3>{ { { "data", "Data" }, { "objdata", "ObjData" }, { "scenarios", "Scenarios" } } })
        {
            if (!directories.contains(name))
            {
                throw std::runtime_error("Select the complete Locomotion folder containing Data, ObjData and Scenarios, not a save file or the Data folder alone.");
            }
            std::map<std::string, bool> names;
            for (const auto& entry : fs::directory_iterator(directories.at(name)))
            {
                checkCancelled(cancelled);
                const auto filenamePath = lowercaseFilename(entry.path());
                const auto utf8Name = filenamePath.u8string();
                const std::string filename(utf8Name.begin(), utf8Name.end());
                const auto extension = lower(entry.path().extension().string());
                if (extension != (std::string(name) == "scenarios" ? ".sc5" : ".dat"))
                {
                    continue;
                }
                if (!names.emplace(filename, true).second)
                {
                    throw std::runtime_error("Duplicate game files differ only by letter case.");
                }
                const auto size = regularSize(entry.path());
                if (result.files.size() >= kMaxFiles || size > kMaxImportBytes - result.bytes)
                {
                    throw std::runtime_error("The selected game data exceeds the 8 GB or 30,000 file import limit.");
                }
                result.bytes += size;
                result.files.push_back({ entry.path(), fs::path(canonical) / filenamePath, size });
                if (std::string(name) == "data")
                {
                    if (filename == "g1.dat")
                    {
                        validateG1(entry.path());
                        g1 = true;
                    }
                    if (filename == "css1.dat")
                    {
                        validateSounds(entry.path(), cancelled);
                        sounds = true;
                    }
                }
                else if (std::string(name) == "objdata")
                {
                    validateChunk(entry.path(), 16); // ObjectHeader followed by a Sawyer chunk.
                    ++result.objects;
                }
                else
                {
                    validateScenario(entry.path(), cancelled);
                    ++result.scenarios;
                }
            }
        }
        if (!g1 || !sounds || result.objects == 0 || result.scenarios == 0)
        {
            throw std::runtime_error("Game data is incomplete: Data/g1.dat, Data/css1.dat, ObjData/*.dat and Scenarios/*.sc5 are required.");
        }
        return result;
    }

    inline bool valid(const fs::path& path)
    {
        try
        {
            const std::atomic_bool cancelled{ false };
            inspect(path, cancelled);
            return true;
        }
        catch (const std::exception&)
        {
            return false;
        }
    }

    // These fixed names live only in the app's private Application Support folder.
    // Recovery covers interruption before/after either rename, including first install.
    inline bool recover(const fs::path& support)
    {
        fs::create_directories(support);
        const auto active = support / "Locomotion";
        const auto previous = support / "Locomotion.previous";
        const auto staging = support / "Locomotion.importing";
        if (present(previous))
        {
            if (valid(active))
            {
                fs::remove_all(previous);
            }
            else if (valid(previous))
            {
                fs::remove_all(active);
                fs::rename(previous, active);
            }
            else
            {
                throw std::runtime_error("Stored game data could not be recovered. Its backup has been retained.");
            }
        }
        fs::remove_all(staging);
        return valid(active);
    }

    using Copy = std::function<void(const fs::path&, const fs::path&, const std::atomic_bool&)>;
    using Progress = std::function<void(size_t, size_t)>;

    inline bool containsPath(const fs::path& parent, const fs::path& child)
    {
        // Conservatively fold ASCII case even on case-sensitive volumes. Import
        // must never recover/delete staging inside the selected source directory.
        const auto stopped = std::mismatch(parent.begin(), parent.end(), child.begin(), child.end(), [](const auto& left, const auto& right) {
            return lowercaseFilename(left) == lowercaseFilename(right);
        });
        return stopped.first == parent.end();
    }

    inline void copyFile(const fs::path& source, const fs::path& destination, const std::atomic_bool& cancelled)
    {
        uint64_t remaining = regularSize(source);
        std::ifstream input(source, std::ios::binary);
        std::ofstream output(destination, std::ios::binary | std::ios::trunc);
        std::array<char, 128 * 1024> buffer{};
        if (!input || !output)
        {
            throw std::runtime_error("Could not open a game file or create its private copy. Check available storage and download the source folder in Files.");
        }
        while (remaining != 0)
        {
            checkCancelled(cancelled);
            const auto length = static_cast<std::streamsize>(std::min<uint64_t>(remaining, buffer.size()));
            if (!input.read(buffer.data(), length))
            {
                throw std::runtime_error("Could not finish reading a game file. Download the source folder in Files and try again.");
            }
            output.write(buffer.data(), length);
            if (!output)
            {
                throw std::runtime_error("Could not write the imported game data. Check available storage.");
            }
            remaining -= static_cast<uint64_t>(length);
        }
        if (input.peek() != std::char_traits<char>::eof())
        {
            throw std::runtime_error("A source file grew during the import. Try importing again.");
        }
        output.close();
        if (!output)
        {
            throw std::runtime_error("Could not finish writing the imported game data. Check available storage.");
        }
    }

    inline void verifyCopy(const File& file, const fs::path& destination, const std::atomic_bool& cancelled)
    {
        if (regularSize(file.source) != file.size || regularSize(destination) != file.size)
        {
            throw std::runtime_error("A source file changed or was not completely copied. Try importing again.");
        }
        std::ifstream source(file.source, std::ios::binary);
        std::ifstream copy(destination, std::ios::binary);
        std::array<unsigned char, 128 * 1024> left{}, right{};
        uint64_t remaining = file.size;
        while (remaining != 0)
        {
            checkCancelled(cancelled);
            const auto length = static_cast<size_t>(std::min<uint64_t>(remaining, left.size()));
            read(source, left.data(), length);
            read(copy, right.data(), length);
            if (!std::equal(left.begin(), left.begin() + length, right.begin()))
            {
                throw std::runtime_error("A copied file differs from its source. Try importing again.");
            }
            remaining -= length;
        }
    }

    inline Inventory install(const fs::path& source, const fs::path& support, const std::atomic_bool& cancelled, const Progress& progress = {}, const Copy& copy = copyFile)
    {
        const auto sourcePath = fs::weakly_canonical(source);
        const auto supportPath = fs::weakly_canonical(support);
        if (containsPath(sourcePath, supportPath) || containsPath(supportPath, sourcePath))
        {
            throw std::runtime_error("Choose the original game folder in Files, outside OpenLoco's private storage.");
        }
        recover(support);
        checkCancelled(cancelled);
        const auto inventory = inspect(source, cancelled);
        const auto available = fs::space(support).available;
        constexpr uint64_t reserve = 64ULL * 1024 * 1024;
        if (available < inventory.bytes || available - inventory.bytes < reserve)
        {
            throw std::runtime_error("Not enough free storage for a safe import. Free space on the iPad and try again.");
        }
        const auto staging = support / "Locomotion.importing";
        const auto active = support / "Locomotion";
        const auto previous = support / "Locomotion.previous";
        try
        {
            for (const auto* folder : { "Data", "ObjData", "Scenarios" })
            {
                fs::create_directories(staging / folder);
            }
            size_t done = 0;
            for (const auto& file : inventory.files)
            {
                checkCancelled(cancelled);
                const auto destination = staging / file.relative;
                copy(file.source, destination, cancelled);
                verifyCopy(file, destination, cancelled);
                if (progress)
                {
                    progress(++done, inventory.files.size());
                }
            }
            inspect(staging, cancelled);
            checkCancelled(cancelled);
            if (present(active))
            {
                fs::rename(active, previous);
            }
            try
            {
                fs::rename(staging, active);
            }
            catch (...)
            {
                if (present(previous))
                {
                    fs::rename(previous, active);
                }
                throw;
            }
        }
        catch (...)
        {
            std::error_code ignored;
            fs::remove_all(staging, ignored);
            throw;
        }
        // Commit is complete. Cleanup failure must not misreport a successful import.
        std::error_code ignored;
        fs::remove_all(previous, ignored);
        return inventory;
    }
}

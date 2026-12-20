#include "IosModData.h"
#include <gtest/gtest.h>
#include <iostream>

namespace Mods = OpenLoco::Ios::Mods;
namespace fs = std::filesystem;
using Bytes = Mods::Bytes;

static void check(bool value, const char* message)
{
    if (!value)
    {
        throw std::runtime_error(message);
    }
}

static void put(Bytes& data, size_t offset, uint32_t value, size_t width = 4)
{
    if (data.size() < offset + width)
    {
        data.resize(offset + width);
    }
    for (size_t i = 0; i < width; ++i)
    {
        data[offset + i] = static_cast<unsigned char>(value >> (i * 8));
    }
}

static void save(const fs::path& path, const Bytes& bytes)
{
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

static Bytes object()
{
    Bytes data(21 + 64, 0);
    data[0] = 0x80;
    for (size_t i = 4; i < 12; ++i)
    {
        data[i] = 'A';
    }
    put(data, 17, 64);
    uint32_t checksum = std::rotl(0xF369A75BU ^ data[0], 11);
    for (size_t i = 4; i < 12; ++i)
    {
        checksum = std::rotl(checksum ^ data[i], 11);
    }
    for (size_t i = 21; i < data.size(); ++i)
    {
        checksum = std::rotl(checksum ^ data[i], 11);
    }
    put(data, 12, checksum);
    return data;
}

static Bytes zip(std::string name, Bytes content, bool compressed = false, uint32_t mode = 0)
{
    auto packed = content;
    if (compressed)
    {
        packed.resize(compressBound(static_cast<uLong>(content.size())));
        z_stream stream{};
        check(deflateInit2(&stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) == Z_OK, "compress init");
        stream.next_in = content.data();
        stream.avail_in = static_cast<uInt>(content.size());
        stream.next_out = packed.data();
        stream.avail_out = static_cast<uInt>(packed.size());
        check(deflate(&stream, Z_FINISH) == Z_STREAM_END, "compress");
        packed.resize(stream.total_out);
        deflateEnd(&stream);
    }
    const auto crc = static_cast<uint32_t>(crc32(0, content.data(), static_cast<uInt>(content.size())));
    Bytes result(30, 0);
    put(result, 0, 0x04034B50);
    put(result, 8, compressed ? 8 : 0, 2);
    put(result, 14, crc);
    put(result, 18, static_cast<uint32_t>(packed.size()));
    put(result, 22, static_cast<uint32_t>(content.size()));
    put(result, 26, static_cast<uint32_t>(name.size()), 2);
    result.insert(result.end(), name.begin(), name.end());
    result.insert(result.end(), packed.begin(), packed.end());
    const auto central = result.size();
    result.resize(central + 46);
    put(result, central, 0x02014B50);
    put(result, central + 10, compressed ? 8 : 0, 2);
    put(result, central + 16, crc);
    put(result, central + 20, static_cast<uint32_t>(packed.size()));
    put(result, central + 24, static_cast<uint32_t>(content.size()));
    put(result, central + 28, static_cast<uint32_t>(name.size()), 2);
    put(result, central + 38, mode << 16);
    result.insert(result.end(), name.begin(), name.end());
    const auto end = result.size();
    result.resize(end + 22);
    put(result, end, 0x06054B50);
    put(result, end + 8, 1, 2);
    put(result, end + 10, 1, 2);
    put(result, end + 12, static_cast<uint32_t>(end - central));
    put(result, end + 16, static_cast<uint32_t>(central));
    return result;
}

// Enough SC5 framing to exercise the importer without bundling game data.
static Bytes scenario(bool landscape)
{
    Bytes data;
    auto appendChunk = [&](const Bytes& chunk) {
        data.push_back(0);
        put(data, data.size(), static_cast<uint32_t>(chunk.size()));
        data.insert(data.end(), chunk.begin(), chunk.end());
    };
    Bytes header(32);
    header[0] = 1;
    put(header, 4, 0x62262);
    appendChunk(header);
    Bytes options(0x431A);
    options[0] = landscape ? 1 : 0xFF;
    appendChunk(options);
    appendChunk(Bytes(13744, 0xFF));
    Bytes state(32);
    state[16] = 1;
    appendChunk(state);
    appendChunk(Bytes(8));
    appendChunk(Bytes(8));
    appendChunk(Bytes(64));
    uint32_t checksum = 0;
    for (auto byte : data)
    {
        checksum += byte;
    }
    put(data, data.size(), checksum);
    return data;
}

static int runImportChecks()
{
    const auto root = fs::temp_directory_path() / ("openloco-mod-test-" + std::to_string(std::random_device{}()));
    try
    {
        fs::create_directory(root);
        std::atomic_bool cancelled{ false };
        auto reject = [&](Bytes bytes, const char* name = "test.zip") {
            save(root / name, bytes);
            bool failed = false;
            try
            {
                (void)Mods::install(root / name, root / "rejected", cancelled);
            }
            catch (const std::exception&)
            {
                failed = true;
            }
            check(failed, "Invalid mod accepted");
            check(!fs::exists(root / "rejected" / "Mods"), "Failed import published a pack");
        };
        auto dat = object();
        save(root / "one.DAT", dat);
        auto summary = Mods::install(root / "one.DAT", root / "user", cancelled);
        check(summary.objects == 1 && summary.scenarios == 0, "Raw DAT import failed");
        auto packs = Mods::installed(root / "user");
        check(packs.size() == 1 && packs[0].name == "one.DAT" && packs[0].files.objects == 1 && packs[0].bytes == dat.size(), "Installed pack listing loses its name or contents");
        const auto originalId = packs[0].id;
        const auto otherPack = root / "user/Mods/pack-1-1";
        fs::copy(root / "user/Mods" / originalId, otherPack, fs::copy_options::recursive);
        fs::create_directories(root / "user/save");
        save(root / "user/save/keep.SV5", dat);
        for (const auto* invalidId : { "../save", "pack-1-1/../../save", "", "pack-1-", "pack--1" })
        {
            bool denied = false;
            try
            {
                Mods::uninstall(root / "user", invalidId);
            }
            catch (const std::exception&)
            {
                denied = true;
            }
            check(denied, "Uninstall accepted an arbitrary path");
        }
        Mods::uninstall(root / "user", originalId);
        check(!fs::exists(root / "user/Mods" / originalId) && fs::is_regular_file(otherPack / "0.dat"), "Uninstall removed the wrong pack");
        check(Mods::readFile(root / "user/save/keep.SV5") == dat && Mods::readFile(root / "one.DAT") == dat, "Uninstall changed a save or import source");
        check(Mods::installed(root / "user").size() == 1, "Uninstalled pack remains visible");
        fs::remove(otherPack / "pack-name.txt");
        check(Mods::installed(root / "user")[0].name == "AAAAAAAA", "Older unnamed packs cannot be identified");
        check(Mods::install(root / "one.DAT", root / "user", cancelled).objects == 1, "An uninstalled pack cannot be reimported");
        for (bool compressed : { false, true })
        {
            save(root / "pack.olmod", zip("vehicles/test.DAT", dat, compressed));
            summary = Mods::install(root / "pack.olmod", root / (compressed ? "deflated" : "stored"), cancelled);
            check(summary.objects == 1, "ZIP import failed");
        }
        reject(zip("../escape.dat", dat));
        reject(zip("/absolute.dat", dat));
        reject(zip("C:/evil.dat", dat));
        reject(zip("file.dat", dat, false, 0120777));
        auto invalid = dat;
        invalid.back() ^= 1;
        reject(invalid, "bad.dat");
        auto badCrc = zip("file.dat", dat);
        badCrc[30 + 8] ^= 1;
        reject(badCrc);
        auto bomb = zip("file.dat", dat);
        put(bomb, bomb.size() - 22 - 46 - 8 + 24, 0xFFFFFFFF);
        reject(bomb);
        auto truncated = zip("file.dat", dat);
        truncated.resize(40);
        reject(truncated);
        reject(zip("readme.txt", Bytes{ 'a' }));
        reject(Bytes(30), "invalid.sc5");
        auto map = scenario(false);
        save(root / "The Hill.SC5", map);
        summary = Mods::install(root / "The Hill.SC5", root / "maps", cancelled);
        check(summary.scenarios == 1 && summary.landscapes == 0, "Standalone playable SC5 import");
        save(root / "map.zip", zip("maps/Editor Map.sc5", scenario(true), true));
        summary = Mods::install(root / "map.zip", root / "maps", cancelled);
        check(summary.scenarios == 1 && summary.landscapes == 1, "Compressed landscape import");
        check(Mods::installed(root / "maps").size() == 2, "Installed maps missing");
        map.back() ^= 1;
        reject(map, "checksum.sc5");
        map.resize(map.size() - 25);
        reject(map, "partial.sc5");
        try
        {
            (void)Mods::isEditorLandscape(map);
            check(false, "Accepted truncated map");
        }
        catch (const std::runtime_error& error)
        {
            check(std::string_view(error.what()).starts_with("Incomplete SC5"), "Missing SC5 truncation diagnostic");
        }
        cancelled.store(true);
        reject(dat, "cancelled.dat");
        cancelled.store(false);
        check(fs::is_regular_file(root / "one.DAT"), "Source file was changed");
        fs::remove_all(root);
        std::cout << "PASS raw objects, stored/deflated ZIP, traversal, special files, checksum, limits, truncation, cancellation and atomic failure\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        std::error_code ignored;
        fs::remove_all(root, ignored);
        return 1;
    }
}

TEST(IosMods, ImportValidationAndAtomicPublication)
{
    EXPECT_EQ(runImportChecks(), 0);
}

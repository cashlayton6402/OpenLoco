#include "IosGameData.h"
#include <chrono>
#include <iostream>

namespace Data = OpenLoco::Ios::GameData;
namespace fs = std::filesystem;

static void require(bool condition, const char* message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

template<typename Function>
static void rejects(Function function, const char* message)
{
    bool rejected = false;
    try
    {
        function();
    }
    catch (const std::exception&)
    {
        rejected = true;
    }
    require(rejected, message);
}

static void put32(std::vector<unsigned char>& bytes, uint32_t value)
{
    for (int i = 0; i < 4; ++i)
    {
        bytes.push_back(static_cast<unsigned char>(value >> (i * 8)));
    }
}

static void write(const fs::path& path, const std::vector<unsigned char>& bytes)
{
    fs::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    require(bool(stream), "Write fixture");
}

static std::vector<unsigned char> contents(const fs::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(stream), {} };
}

// Synthetic format envelopes only: no original graphics, objects, scenarios or saves.
static void fixture(const fs::path& root, uint32_t variant = 0x101A, unsigned char pixel = 7)
{
    std::vector<unsigned char> g1;
    put32(g1, variant);
    put32(g1, 1);
    g1.resize(8 + variant * 16, 0);
    g1.push_back(pixel);
    write(root / "Data" / "g1.DAT", g1);
    std::vector<unsigned char> css;
    put32(css, 1); // One sample, offset 8, one PCM byte after WAVEFORMATEX.
    put32(css, 8);
    put32(css, 1);
    css.resize(30, 0);
    css.push_back(0);
    write(root / "Data" / "CSS1.DAT", css);
    std::vector<unsigned char> object(16, 0);
    object[4] = 'T';
    object.push_back(0); // Uncompressed Sawyer chunk.
    put32(object, 1);
    object.push_back(42);
    write(root / "ObjData" / "TEST.DAT", object);
    std::vector<unsigned char> scenario{ 0 };
    put32(scenario, 1);
    scenario.push_back(5);
    uint32_t sum = 0;
    for (const auto value : scenario)
    {
        sum += value;
    }
    put32(scenario, sum);
    write(root / "Scenarios" / "TEST.SC5", scenario);
}

int main()
{
    const auto root = fs::temp_directory_path() / ("openloco-import-tests-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto source = root / "source";
    const auto support = root / "support";
    std::atomic_bool cancelled{ false };
    size_t scenarios = 0;
    try
    {
        fixture(source);
        const auto inventory = Data::inspect(source, cancelled);
        require(inventory.files.size() == 4 && inventory.objects == 1 && inventory.scenarios == 1, "Recognize supported original directory layout");
        ++scenarios;

        write(source / "Saved Games" / "PRIVATE.SV5", { 9 });
        write(source / "password.txt", { 9 });
        write(source / "Data" / "settings.cfg", { 9 });
        size_t progress = 0;
        Data::install(source, support, cancelled, [&](size_t done, size_t total) { require(done == ++progress && total == 4, "Accurate progress"); });
        require(progress == 4 && Data::recover(support), "Persist and rediscover import");
        require(!fs::exists(support / "Locomotion" / "Saved Games") && !fs::exists(support / "Locomotion" / "password.txt") && !fs::exists(support / "Locomotion" / "Data" / "settings.cfg"), "Do not import saves, configuration or unrelated files");
        const auto saved = contents(support / "Locomotion" / "Data" / "g1.dat");
        ++scenarios;

        rejects([&] { Data::install(support / "Locomotion", support, cancelled); }, "Reject import from private active storage");
        fixture(support / "Locomotion.importing");
        rejects([&] { Data::install(support / "Locomotion.importing", support, cancelled); }, "Reject private staging source before recovery deletes it");
        require(fs::exists(support / "Locomotion.importing" / "Data" / "g1.DAT"), "Rejected selection remains read only");
        rejects([&] { Data::install(source, source / "new-private-storage", cancelled); }, "Reject private destination inside source");
        require(!fs::exists(source / "new-private-storage"), "Reject overlap before creating anything inside source");
        Data::recover(support);
        ++scenarios;

        fixture(source, 0x0F38, 8);
        cancelled.store(true);
        rejects([&] { Data::install(source, support, cancelled); }, "Pre-cancel must fail");
        cancelled.store(false);
        require(contents(support / "Locomotion" / "Data" / "g1.dat") == saved, "Pre-cancel preserves prior data");
        ++scenarios;

        rejects([&] { Data::install(source, support, cancelled, [&](size_t, size_t) { cancelled.store(true); }); }, "Mid-copy cancellation must fail");
        cancelled.store(false);
        require(contents(support / "Locomotion" / "Data" / "g1.dat") == saved && !fs::exists(support / "Locomotion.importing"), "Mid-copy cancellation preserves prior data and cleans staging");
        ++scenarios;

        rejects([&] { Data::install(source, support, cancelled, {}, [](const auto&, const auto& destination, const auto&) { write(destination, { 1 }); throw fs::filesystem_error("Simulated full disk/provider failure", std::make_error_code(std::errc::no_space_on_device)); }); }, "Partial-copy failure must fail");
        require(contents(support / "Locomotion" / "Data" / "g1.dat") == saved && !fs::exists(support / "Locomotion.importing"), "Write failure preserves prior data and cleans staging");
        ++scenarios;

        rejects([&] { Data::install(source, support, cancelled, {}, [](const auto& from, const auto& to, const auto& stop) { Data::copyFile(from, to, stop); auto bytes = contents(to); bytes.back() ^= 1; write(to, bytes); }); }, "Same-size corrupt copy must fail byte comparison");
        require(contents(support / "Locomotion" / "Data" / "g1.dat") == saved, "Corrupt copy preserves prior data");
        ++scenarios;

        rejects([&] { Data::install(source, support, cancelled, {}, [](const auto& from, const auto& to, const auto& stop) { Data::copyFile(from, to, stop); auto bytes = contents(from); bytes.push_back(0); write(from, bytes); }); }, "Changed source length must fail verification");
        require(contents(support / "Locomotion" / "Data" / "g1.dat") == saved, "Changed source preserves prior data");
        fixture(source, 0x0F38, 8);
        ++scenarios;

        rejects([&] { Data::install(source, support, cancelled, {}, [](const auto& from, const auto& to, const auto& stop) {
                          Data::copyFile(from, to, stop);
                          if (Data::lower(from.filename().string()) == "g1.dat")
                          {
                              auto bytes = contents(to);
                              bytes[0] = 0;
                              write(from, bytes);
                              write(to, bytes);
                          }
                      }); }, "Staged structural validation rejects matching but now-invalid source and copy");
        require(contents(support / "Locomotion" / "Data" / "g1.dat") == saved, "Staged validation failure preserves prior data");
        fixture(source, 0x0F38, 8);
        ++scenarios;

        rejects([&] { Data::install(source, support, cancelled, [&](size_t done, size_t total) {
                          if (done == total)
                          {
                              write(support / "Locomotion.previous" / "block", { 1 });
                          }
                      }); }, "Commit rename failure must fail");
        require(contents(support / "Locomotion" / "Data" / "g1.dat") == saved && !fs::exists(support / "Locomotion.importing"), "Failed commit preserves active copy and cleans staging");
        fs::remove(support / "Locomotion.previous" / "block");
        fs::remove(support / "Locomotion.previous");
        ++scenarios;

        Data::install(source, support, cancelled);
        require(contents(support / "Locomotion" / "Data" / "g1.dat") != saved && Data::recover(support), "Steam replacement commits");
        ++scenarios;

        // Emulate process interruption after old -> previous, before staging -> active.
        fs::rename(support / "Locomotion", support / "Locomotion.previous");
        write(support / "Locomotion.importing" / "partial", { 1 });
        require(Data::recover(support) && !fs::exists(support / "Locomotion.importing"), "Recover interrupted replacement");
        ++scenarios;

        fs::copy(support / "Locomotion", support / "Locomotion.previous", fs::copy_options::recursive);
        require(Data::recover(support) && !fs::exists(support / "Locomotion.previous"), "Recover after successful commit before backup cleanup");
        ++scenarios;

        fs::copy(support / "Locomotion", support / "Locomotion.previous", fs::copy_options::recursive);
        write(support / "Locomotion" / "Data" / "g1.dat", { 0 });
        require(Data::recover(support), "Restore valid backup over broken active copy");
        ++scenarios;

        const auto first = root / "first";
        write(first / "Locomotion.importing" / "partial", { 1 });
        require(!Data::recover(first) && !fs::exists(first / "Locomotion.importing"), "Clean interrupted first import");
        ++scenarios;

        const auto damaged = root / "damaged";
        write(damaged / "Locomotion.previous" / "keep", { 1 });
        rejects([&] { Data::recover(damaged); }, "Invalid backup requires recovery error");
        require(fs::exists(damaged / "Locomotion.previous" / "keep"), "Never discard unrecoverable backup");
        ++scenarios;

        const auto invalid = root / "invalid";
        fixture(invalid);
        rejects([&] { Data::inspect(invalid / "Data", cancelled); }, "Reject Data subfolder selection");
        rejects([&] { Data::inspect(invalid / "Scenarios" / "TEST.SC5", cancelled); }, "Reject individual file selection");
        fs::remove(invalid / "Data" / "CSS1.DAT");
        rejects([&] { Data::inspect(invalid, cancelled); }, "Reject missing sounds");
        fixture(invalid);
        write(invalid / "Data" / "g1.DAT", { 0, 1 });
        rejects([&] { Data::inspect(invalid, cancelled); }, "Reject truncated graphics");
        ++scenarios;

        fixture(invalid);
        fs::remove(invalid / "ObjData" / "TEST.DAT");
        rejects([&] { Data::inspect(invalid, cancelled); }, "Reject missing objects");
        fixture(invalid);
        fs::remove(invalid / "Scenarios" / "TEST.SC5");
        rejects([&] { Data::inspect(invalid, cancelled); }, "Reject missing scenarios");
        fixture(invalid);
        write(invalid / "Data" / "CSS1.DAT", {});
        rejects([&] { Data::inspect(invalid, cancelled); }, "Reject empty sound file");
        ++scenarios;

        fixture(invalid);
        auto bad = contents(invalid / "Data" / "g1.DAT");
        bad[0] = 0;
        write(invalid / "Data" / "g1.DAT", bad);
        rejects([&] { Data::inspect(invalid, cancelled); }, "Reject unsupported graphics variant");
        fixture(invalid);
        bad = contents(invalid / "Data" / "g1.DAT");
        bad[8] = 2;
        write(invalid / "Data" / "g1.DAT", bad);
        rejects([&] { Data::inspect(invalid, cancelled); }, "Reject out-of-range sprite offsets");
        ++scenarios;

        fixture(invalid);
        bad = contents(invalid / "Data" / "CSS1.DAT");
        bad[4] = 255;
        write(invalid / "Data" / "CSS1.DAT", bad);
        rejects([&] { Data::inspect(invalid, cancelled); }, "Reject invalid sound offsets");
        ++scenarios;

        fixture(invalid);
        write(invalid / "ObjData" / "TEST.DAT", std::vector<unsigned char>(20, 0));
        rejects([&] { Data::inspect(invalid, cancelled); }, "Reject truncated object header/chunk");
        fixture(invalid);
        bad = contents(invalid / "ObjData" / "TEST.DAT");
        bad[16] = 4;
        write(invalid / "ObjData" / "TEST.DAT", bad);
        rejects([&] { Data::inspect(invalid, cancelled); }, "Reject unknown chunk encoding");
        ++scenarios;

        fixture(invalid);
        bad = contents(invalid / "Scenarios" / "TEST.SC5");
        bad.back() ^= 1;
        write(invalid / "Scenarios" / "TEST.SC5", bad);
        rejects([&] { Data::inspect(invalid, cancelled); }, "Reject corrupt scenario checksum");
        ++scenarios;

        const auto mixed = root / "mixed";
        fixture(mixed);
        fs::rename(mixed / "Data", mixed / "DATA-move");
        fs::rename(mixed / "DATA-move", mixed / "dAtA");
        require(Data::inspect(mixed, cancelled).files.size() == 4, "Accept case variations in original folder");
        ++scenarios;

#ifdef _WIN32
        const fs::path unicodeName(L"Tra\u00EEns \u65E5\u672C.dat");
        const fs::path lowerUnicodeName(L"tra\u00EEns \u65E5\u672C.dat");
#else
        const fs::path unicodeName("Tra\xC3\xAE"
                                   "ns \xE6\x97\xA5\xE6\x9C\xAC.dat");
        const fs::path lowerUnicodeName("tra\xC3\xAE"
                                        "ns \xE6\x97\xA5\xE6\x9C\xAC.dat");
#endif
        fs::copy_file(mixed / "ObjData" / "TEST.DAT", mixed / "ObjData" / unicodeName);
        Data::install(mixed, support, cancelled);
        require(fs::exists(support / "Locomotion" / "ObjData" / lowerUnicodeName), "Preserve UTF-8 names through private copy");
        ++scenarios;

        if (!fs::exists(mixed / "dAtA" / "G1.dat"))
        {
            fs::copy_file(mixed / "dAtA" / "g1.DAT", mixed / "dAtA" / "G1.dat");
            rejects([&] { Data::inspect(mixed, cancelled); }, "Reject case-colliding source files");
            ++scenarios;
        }
        else
        {
            std::cout << "SKIP case-colliding names unavailable on this filesystem\n";
        }

        // Directory links do not need Windows symlink privilege: junction/symlink
        // creation may be unavailable. Run real link checks when the OS permits it.
        const auto linked = root / "linked";
        fixture(linked);
        fs::rename(linked / "ObjData", linked / "Objects");
        std::error_code linkError;
        fs::create_directory_symlink(linked / "Objects", linked / "ObjData", linkError);
        if (!linkError)
        {
            rejects([&] { Data::inspect(linked, cancelled); }, "Reject linked game directory");
            ++scenarios;
        }
        else
        {
            std::cout << "SKIP symlink creation unavailable on this host\n";
        }

        std::cout << "PASS " << scenarios << " importer scenarios\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL " << error.what() << "\nFixtures retained at " << root << '\n';
        return 1;
    }
    // Root is a fixed temp child owned by this test, never a user-selected folder.
    fs::remove_all(root);
}

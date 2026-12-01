// SPDX-License-Identifier: GPL-2.0-only
// Alpha 24 files: SBC 6, SBB 6-10, and saving a data folder. With PAFTA_ALPHA24_DATA set
// to a real data folder, its files are also checked (on a copy; the folder is only read).
#include "app_internal.hpp"
#include <imgui.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>

namespace {
using namespace pafta;
using namespace pafta::app_internal;
namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void rejects(auto&& action, const std::string& message) {
    try {
        action();
    } catch (const std::runtime_error&) {
        return;
    }
    throw std::runtime_error("accepted: " + message);
}

void u32(Bytes& bytes, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}

// A name field with leftovers after the NUL, like the game's own saves have.
void dirty_name(Bytes& bytes, std::string text, std::size_t length) {
    text += '\0';
    text += "left";
    text.resize(length, '\0');
    bytes.insert(bytes.end(), text.begin(), text.end());
}

Bytes make_sbb(std::uint32_t version) {
    Bytes b;
    u32(b, version);
    dirty_name(b, "house", 64);
    u32(b, 2); u32(b, 1); u32(b, 2);
    u32(b, 2); dirty_name(b, "concrete", 64); dirty_name(b, "brick", 64);
    u32(b, 1); dirty_name(b, "stairs", 64);
    for (std::uint32_t cell = 0; cell < 2 * 2 * 3; ++cell) {
        u32(b, cell == 0 ? 0x40000000U : cell == 1 ? 0x81000000U : 0U);
        u32(b, cell == 0 ? 0x40000000U : 0U);
        if (version > 6) u32(b, cell % 4);
        u32(b, cell); u32(b, 12 - cell); u32(b, 1);
        for (std::uint32_t slot = 0; slot < 16; ++slot) {
            b.push_back(static_cast<std::uint8_t>(slot % 2));
            b.push_back(slot == 3 ? 0x30 : 0);
        }
        u32(b, 700 + cell); u32(b, 0x1234);
        if (version > 9) { u32(b, cell % 5); u32(b, cell); }
    }
    if (version > 8) for (std::uint32_t i = 0; i < 96; ++i) u32(b, i);
    return b;
}

Bytes make_sbc() {
    Bytes b;
    u32(b, 6);
    u32(b, 2);
    u32(b, 160); u32(b, 0); u32(b, 32);
    u32(b, 160); u32(b, 0); u32(b, 64);
    u32(b, 1);
    u32(b, 0); u32(b, 1); u32(b, 1); u32(b, 3); u32(b, 3); dirty_name(b, "Main", 32);
    for (std::size_t i = 0; i < alpha24_tile_bytes; ++i) b.push_back(static_cast<std::uint8_t>(i % 251));
    u32(b, 1);
    dirty_name(b, "house", 64); u32(b, 10); u32(b, 6); u32(b, 20); u32(b, 3);
    return b;
}

void test_formats() {
    for (std::uint32_t version = 6; version <= 10; ++version) {
        const auto bytes = make_sbb(version);
        auto building = parse_sbb(bytes);
        require(building.name == "house" && building.cells.size() == 12 && building.materials[1] == "brick", "SBB fields");
        require(building.cells[1].shorts[3] == 1 && building.cells[1].alpha24_texture_flags[3] == 0x30, "SBB texture split");
        require(rebuild_sbb_alpha24(building, bytes) == bytes, "SBB round trip " + std::to_string(version));
        for (std::size_t size = 0; size < bytes.size(); size += 3) {
            rejects([&] { (void)parse_sbb(Bytes(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(size))); }, "truncated SBB");
        }
        auto longer = bytes; longer.push_back(0);
        rejects([&] { (void)parse_sbb(longer); }, "SBB with extra data");
        building.name = "renamed";
        const auto renamed = parse_sbb(rebuild_sbb_alpha24(building, bytes));
        require(renamed.name == "renamed" && renamed.version == version && renamed.cells == building.cells &&
            renamed.alpha24_areas == building.alpha24_areas, "SBB edit changed other fields");
        auto bad = building; bad.cells[0].exterior_portal_face() = 13;
        rejects([&] { (void)rebuild_sbb_alpha24(bad, bytes); }, "wall type 13");
        bad = building; bad.cells[0].item_set_index = 0x40000000U;
        rejects([&] { (void)rebuild_sbb_alpha24(bad, bytes); }, "item set");
        bad = building; bad.cells[0].exterior_block() = 0x80000001U;
        rejects([&] { (void)rebuild_sbb_alpha24(bad, bytes); }, "unknown block");
        bad = building; bad.cells.push_back({12, 64, 0, 0, {0x40000000U}});
        rejects([&] { (void)rebuild_sbb_alpha24(bad, bytes); }, "cell outside the grid");
    }
    auto old = parse_sbb(make_sbb(6));
    old.cells[0].alpha24[2] = 2; // a guard needs version 10
    const auto upgraded = parse_sbb(rebuild_sbb_alpha24(old, make_sbb(6)));
    require(upgraded.version == 10 && upgraded.cells[0].alpha24[2] == 2 && upgraded.cells[0].alpha24[1] == 0, "SBB upgrade");
    auto fresh = parse_sbb(make_sbb(10));
    fresh.cells[0].shorts.fill(0xffffU);
    fresh.cells[0].interior_block() = 0xffffU; // "no interior", in Alpha 24 too
    const auto written = parse_sbb(rebuild_sbb_alpha24(fresh, {}));
    require(written.cells[0].shorts[0] == 0 && written.cells[0].interior_block() == 0xffffU, "empty values");

    const auto bytes = make_sbc();
    const auto map = parse_sbc(bytes);
    require(rebuild_sbc_alpha24(map, bytes) == bytes, "SBC round trip");
    require(parse_sbc(rebuild_sbc(map)) == map, "SBC without a source");
    for (const std::size_t size : {std::size_t{3}, std::size_t{7}, std::size_t{20}, std::size_t{90}, bytes.size() - 1}) {
        rejects([&] { (void)parse_sbc(Bytes(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(size))); }, "truncated SBC");
    }
    auto longer = bytes; longer.push_back(0);
    rejects([&] { (void)parse_sbc(longer); }, "SBC with extra data");
    auto moved = map.buildings[0];
    moved.x = 99;
    require(parse_sbc(patch_sbc_building(bytes, moved, 6)).buildings[0].x == 99, "SBC building patch offset");
    const auto refuses = [&](auto&& change, const char* what) {
        auto bad = map;
        change(bad);
        rejects([&] { (void)rebuild_sbc_alpha24(bad, bytes); }, what);
    };
    refuses([](SbcMap& m) { m.portals.emplace_back(); }, "pieces");
    refuses([](SbcMap& m) { m.streets.resize(513, m.streets[0]); }, "513 streets");
    refuses([](SbcMap& m) { m.intersections.resize(1025); }, "1025 intersections");
    refuses([](SbcMap& m) { m.buildings.resize(1025, m.buildings[0]); }, "1025 buildings");
    refuses([](SbcMap& m) { m.streets[0].to_intersection = 2; }, "missing intersection");
    refuses([](SbcMap& m) { m.intersections[1].x = 170; }, "diagonal street");
    refuses([](SbcMap& m) { std::swap(m.streets[0].from_intersection, m.streets[0].to_intersection); }, "reversed street");
    refuses([](SbcMap& m) { m.buildings[0].name = "../x"; }, "folder in a name");
    refuses([](SbcMap& m) { m.alpha24_tiles.bytes.reset(); }, "no tiles");
}

std::map<std::string, Bytes> folder_files(const fs::path& root) {
    std::map<std::string, Bytes> files;
    for (const auto& entry : fs::recursive_directory_iterator{root}) {
        const auto name = entry.path().lexically_relative(root).generic_string();
        if (entry.is_regular_file() && !name.starts_with("pafta_backups/")) files[name] = read_file_bytes(entry.path());
    }
    return files;
}

std::size_t backup_count(const fs::path& root) {
    std::size_t count = 0;
    if (!fs::exists(root / "pafta_backups")) return 0;
    for (const auto& entry : fs::recursive_directory_iterator{root / "pafta_backups"}) count += entry.is_regular_file();
    return count;
}

void save(EditorProject& project, EditorUi& ui, const fs::path& folder, std::string& status) {
    request_map_save(project, ui, folder, status);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (project_file_jobs_pending(project)) {
        service_project_file_jobs(project, ui, status);
        require(std::chrono::steady_clock::now() < deadline, "save did not finish");
    }
}

// `game` holds data/. It is a copy the test may change.
void test_folder(const fs::path& game) {
    const auto data = game / "data";
    const auto original = folder_files(data);
    std::string error;
    auto loaded = load_project_folder(game, error, false, nullptr, false);
    require(loaded.has_value(), "open: " + error);
    auto& project = *loaded;
    EditorUi ui;
    std::string status;
    require(project.city && project.save_blocking_load_errors.empty(),
        "load errors: " + (project.save_blocking_load_errors.empty() ? "no city" : project.save_blocking_load_errors.front()));
    for (std::size_t i = 0; i < project.buildings.size(); ++i) {
        require(rebuild_sbb_alpha24(project.buildings[i].data, project.building_bytes[i]) == project.building_bytes[i],
            "rebuilt building differs: " + project.buildings[i].name);
    }
    save(project, ui, data, status);
    require(status.find("no file had to change") != std::string::npos, "unchanged save: " + status);
    require(folder_files(data) == original && backup_count(data) == 0, "an unchanged save changed files");

    // Only the edited file changes, and its old copy is kept.
    project.city->data.buildings[0].x += 1;
    ui.city_dirty = true;
    save(project, ui, data, status);
    auto now = folder_files(data);
    require(now.size() == original.size() && now.at("city.sbc") != original.at("city.sbc"), "city edit not saved: " + status);
    now["city.sbc"] = original.at("city.sbc");
    require(now == original && backup_count(data) == 1, "a city edit changed other files, or has no backup");
    require(!ui.city_dirty && status.find("Newer edits") == std::string::npos, "save did not mark the map as clean");
    for (const auto& entry : fs::recursive_directory_iterator{data / "pafta_backups"}) {
        if (entry.is_regular_file()) require(read_file_bytes(entry.path()) == original.at("city.sbc"), "backup is not the old file");
    }
    project.city->data.buildings[0].x -= 1;
    save(project, ui, data, status);
    require(folder_files(data) == original, "moving a building back did not restore the same bytes");

    const auto name = project.buildings[0].name;
    project.buildings[0].data.cells[0].alpha24[1] ^= 1U;
    project.buildings[0].dirty = ui.building_dirty = true;
    save(project, ui, data, status);
    require(folder_files(data).at("building/" + name + ".sbb") != original.at("building/" + name + ".sbb"), "building edit not saved: " + status);
    project.buildings[0].data.cells[0].alpha24[1] ^= 1U;
    save(project, ui, data, status);
    require(folder_files(data) == original, "undoing a building edit did not restore the same bytes");

    // A rejected save leaves everything alone.
    const auto backups = backup_count(data);
    project.city->data.portals.emplace_back();
    save(project, ui, data, status);
    require(status.starts_with("Map save failed:") && folder_files(data) == original && backup_count(data) == backups,
        "a rejected save wrote files: " + status);
    project.city->data.portals.clear();

    const auto copy = game / "copy";
    save(project, ui, copy, status);
    for (const auto& [file, bytes] : folder_files(copy)) require(original.contains(file) && original.at(file) == bytes, "copy differs: " + file);
    require(fs::exists(copy / "city.sbc") && !fs::exists(copy / "test.csx") && !fs::exists(copy / "city2.sbc"), "copy has the wrong files");
    write_file_bytes(game / "newer" / "city2.sbc", {1, 2, 3, 4});
    save(project, ui, game / "newer", status);
    require(status.starts_with("Map save failed:") && !fs::exists(game / "newer" / "city.sbc"), "saved over a newer map");
    rejects([&] { (void)project_archive(project); }, "Alpha 24 building in an archive");
    rejects([&] { promote_city(project); }, "upgrade of an Alpha 24 city");
}
} // namespace

int main() {
    const auto root = fs::temp_directory_path() /
        ("pafta-alpha24-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup {
        fs::path root;
        ~Cleanup() { std::error_code error; fs::remove_all(root, error); }
    } cleanup{root};
    ImGui::CreateContext();
    try {
        test_formats();
        write_file_bytes(root / "made/data/city.sbc", make_sbc());
        write_file_bytes(root / "made/data/building/house.sbb", make_sbb(10));
        write_file_bytes(root / "made/data/building/old.sbb", make_sbb(6));
        write_file_bytes(root / "made/data/texture/brick.png", {1, 2, 3});
        test_folder(root / "made");
        if (const char* real = std::getenv("PAFTA_ALPHA24_DATA")) {
            fs::create_directories(root / "real");
            fs::copy(real, root / "real/data", fs::copy_options::recursive);
            test_folder(root / "real");
            std::cout << "Real data folder checked.\n";
        }
        ImGui::DestroyContext();
        std::cout << "Alpha 24 checks passed.\n";
        return 0;
    } catch (const std::exception& error) {
        ImGui::DestroyContext();
        std::cerr << error.what() << '\n';
        return 1;
    }
}

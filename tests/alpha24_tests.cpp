// SPDX-License-Identifier: GPL-2.0-only
// Alpha 24 files: SBC 6, SBB 6-10, and saving a data folder. With PAFTA_ALPHA24_DATA set
// to a real data folder, its files are also checked (on a copy; the folder is only read).
#include "app_internal.hpp"
#include "scene.hpp"
#include <imgui.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <set>
#include <cmath>
#include <stdexcept>
#include <ranges>
#include <string>

namespace pafta::app_internal {
enum class UiLanguage { English, Portuguese };
void set_ui_language(UiLanguage language);
UiLanguage ui_language();
const char* tr(const char* text);
std::string tr_text(std::string_view text);
std::string tr_label(const char* label);
std::string tr_items(const char* items);
std::size_t ui_text_count();
std::pair<std::string_view, const char*> ui_text_entry(std::size_t index);
}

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

// The walls of one room: what is drawn for each code, and where.
void test_walls() {
    const auto room = [](std::uint32_t code, std::uint32_t kind) {
        SbbBuilding b;
        b.version = 10;
        b.materials = {"concrete"};
        b.size_x = b.size_y = b.size_z = 1;
        for (std::uint32_t z = 0; z < 2; ++z) for (std::uint32_t x = 0; x < 2; ++x) {
            SbbCell cell{};
            cell.index = b.cells.size();
            cell.x = x; cell.z = z;
            b.cells.push_back(cell);
        }
        b.cells[0].words = {0x40000000U, 0xffffU, kind, code, 0U, 0U};
        refresh_sbb_cell_payloads(b.cells[0]);
        return b;
    };
    struct Seen { float glass_min = 9, glass_max = -9, low = 9, high = -9; std::size_t glass = 0, wall = 0; };
    const auto look = [](const SbbBuilding& b) {
        Seen seen;
        const auto buffer = build_native_building_render_buffer(b, {}, {}, std::nullopt, false);
        for (const auto& t : buffer.triangles) {
            if (!t.interior) continue;
            ++(t.city_window_surface ? seen.glass : seen.wall);
            if (!t.city_window_surface) continue;
            for (const auto i : t.indices) {
                const auto& p = buffer.vertices[i].position;
                seen.glass_min = std::min(seen.glass_min, p.x / 4); seen.glass_max = std::max(seen.glass_max, p.x / 4);
                seen.low = std::min(seen.low, p.y / 4); seen.high = std::max(seen.high, p.y / 4);
            }
        }
        return seen;
    };
    const auto near_to = [](float a, float b) { return std::abs(a - b) < 1e-4F; };
    require(look(room(0, 0)).wall == 0, "an open side has a wall");
    require(look(room(9, 0)).wall == 2 && look(room(9, 0)).glass == 0, "a solid wall");
    const auto off = look(room(4, 0)); // Off the middle: 0.25 to 0.5 from the west end of a north wall.
    require(off.glass == 2 && near_to(off.glass_min, 0.25F) && near_to(off.glass_max, 0.5F) && near_to(off.low, 0.125F) &&
        near_to(off.high, 0.625F), "where a window is");
    const auto glass = look(room(1, 2));
    require(glass.wall == 0 && glass.glass == 2 && near_to(glass.glass_max, 1.0F), "a glass wall");
    require(look(room(1, 3)).glass == 0 && look(room(1, 3)).wall > 0, "a parking gap has glass");
    for (const auto door : {10U, 12U}) require(look(room(door, 0)).glass == 0 && look(room(door, 0)).wall > 0, "a door");
    require(look(room(6, 0)).wall == 0 && look(room(6, 0)).glass == 0, "an opening that does not exist");
    auto shown = room(4, 0);
    const auto kept = shown.cells;
    (void)build_native_building_render_buffer(shown, {}, {});
    require(shown.cells == kept, "drawing changed the walls");

    // Painting, placing, and erasing use the Alpha 24 codes.
    EditorProject project;
    project.buildings.push_back({});
    project.buildings[0].name = "house";
    project.buildings[0].data = room(9, 0);
    auto& b = project.buildings[0].data;
    EditorUi ui;
    std::string status;
    ui.paint_side_code = true;
    ui.paint_code = 12;
    paint_building_side_code(project, ui, 0, 1, status);
    require(*building_wall(b, 0, 0, 0, 1) == 12 && *building_wall(b, 1, 0, 0, 3) == 12 && b.cells[0].cell_type() == 0, "painting a door");
    ui.paint_code = 2;
    ui.block_config.buildblock_index = 2;
    paint_building_side_code(project, ui, 0, 2, status);
    require(*building_wall(b, 0, 0, 0, 2) == 2 && b.cells[0].cell_type() == 2, "painting an opening");
    ui.block_config = {};
    ui.block_config.interior = true;
    ui.block_config.buildblock_index = 1;
    *building_wall(b, 0, 0, 0, 1) = 1;
    require(fill_building_cell(project, ui, {1, 0, 0}, status).has_value(), "place: " + status);
    require(*building_wall(b, 0, 0, 0, 1) == 0 && *building_wall(b, 1, 0, 0, 0) == 1 && *building_wall(b, 1, 0, 0, 1) == 1 &&
        *building_wall(b, 1, 0, 0, 2) == 1 && *building_wall(b, 0, 0, 0, 0) == 9, "walls around a placed block");
    require(building_cell_at(b, 1, 0, 0)->cell_type() == 1 && b.size_x == 2, "the placed block");
    require(parse_sbb(rebuild_sbb_alpha24(b, {})).size_x == 2, "the placed block is not written");
    require(!fill_building_cell(project, ui, {-1, 0, 0}, status) && b.anchor_x == 0, "grew past the corner");
    erase_building_cells(project, ui, {{1, 0, 0}}, status);
    require(*building_wall(b, 0, 0, 0, 1) == 1 && *building_wall(b, 1, 0, 0, 0) == 0 && *building_wall(b, 1, 0, 0, 1) == 0 &&
        *building_wall(b, 1, 0, 0, 2) == 0, "walls around an erased block");
    (void)rebuild_sbb_alpha24(b, {});

    // Deleting, and moving: the walls of a block go with it, and the rest are made again.
    require(fill_building_cell(project, ui, {1, 0, 0}, status).has_value(), "place again");
    {
        // Loaded from a file, the empty cell east of a block has that block's wall and
        // may have a floor flag: still empty.
        EditorProject loaded;
        loaded.buildings.push_back({});
        loaded.buildings[0].name = "house";
        auto& l = loaded.buildings[0].data;
        l = parse_sbb(rebuild_sbb_alpha24(b, {}));
        EditorUi other;
        other.block_config = ui.block_config;
        auto& empty = *building_cell_at(l, 2, 0, 0);
        empty.placed_flag() = 1;
        refresh_sbb_cell_payloads(empty);
        require(empty.occupied && empty.interior_portal_face() == 1 && occupied_cell_indices(l).size() == 2, "a wall looks like a block");
        erase_building_cells(loaded, other, {{2, 0, 0}}, status);
        require(*building_wall(l, 2, 0, 0, 3) == 1, "erasing an empty cell took a wall");
        auto moving = l;
        require(move_sbb_cells(moving, {building_cell_at(moving, 1, 0, 0)->index}, {1, 0, 0}).has_value(), "a wall blocked a move");
        require(fill_building_cell(loaded, other, {2, 0, 0}, status).has_value(), "place beside a loaded block: " + status);
        require(*building_wall(l, 2, 0, 0, 3) == 0 && !fill_building_cell(loaded, other, {2, 0, 0}, status), "the block placed beside it");
    }
    delete_building_cell(b, static_cast<std::size_t>(building_cell_at(b, 1, 0, 0) - b.cells.data()));
    require(*building_wall(b, 0, 0, 0, 1) == 1 && *building_wall(b, 1, 0, 0, 1) == 0, "walls around a deleted block");
    require(fill_building_cell(project, ui, {1, 0, 0}, status).has_value(), "place before moving");
    *building_wall(b, 1, 0, 0, 2) = 12;
    const auto select = [&](std::uint32_t x, std::uint32_t z) {
        const auto index = static_cast<std::size_t>(building_cell_at(b, x, 0, z) - b.cells.data());
        const auto occupied = occupied_cell_indices(b);
        ui.selected_building_cell = static_cast<std::size_t>(std::ranges::find(occupied, index) - occupied.begin());
        ui.building_cell_picked = true;
        ui.building_selection.clear();
    };
    select(1, 0);
    move_selected_building_cells(project, ui, {2, 0, 0}, status);
    require(*building_wall(b, 3, 0, 0, 2) == 12 && *building_wall(b, 3, 0, 0, 3) == 1 && *building_wall(b, 3, 0, 0, 1) == 1 &&
        *building_wall(b, 0, 0, 0, 1) == 1 && *building_wall(b, 1, 0, 0, 1) == 0 && *building_wall(b, 1, 0, 0, 2) == 0, "walls of a moved block");
    move_selected_building_cells(project, ui, {-2, 0, 0}, status);
    require(*building_wall(b, 0, 0, 0, 1) == 0 && *building_wall(b, 1, 0, 0, 2) == 12 && *building_wall(b, 3, 0, 0, 1) == 0 &&
        *building_wall(b, 0, 0, 0, 0) == 9, "walls of a block moved back");
    *building_wall(b, 0, 0, 0, 1) = 10; // A doorway between two blocks that move together stays.
    select(0, 0);
    ui.building_selection = {static_cast<std::size_t>(building_cell_at(b, 1, 0, 0) - b.cells.data())};
    move_selected_building_cells(project, ui, {1, 0, 2}, status);
    require(*building_wall(b, 1, 0, 2, 1) == 10 && *building_wall(b, 1, 0, 2, 0) == 9 && *building_wall(b, 2, 0, 2, 2) == 12 &&
        *building_wall(b, 0, 0, 0, 1) == 0 && *building_wall(b, 0, 0, 0, 0) == 0, "walls of blocks moved together");
    move_selected_building_cells(project, ui, {-9, 0, 0}, status);
    require(b.anchor_x == 0 && building_cell_at(b, 1, 0, 2)->exterior_block() != 0U, "moved past the corner");

    {
        // Rooms and solid blocks side by side.
        EditorProject made;
        made.buildings.push_back({});
        made.buildings[0].name = "house";
        auto& m = made.buildings[0].data;
        m = room(9, 0);
        EditorUi add;
        const auto put = [&](Alpha24Add kind, std::int32_t x, std::int32_t z) {
            set_alpha24_add_kind(add.block_config, kind);
            require(fill_building_cell(made, add, {x, 0, z}, status).has_value(), "side by side: " + status);
        };
        put(Alpha24Add::Solid, 1, 0);
        require(*building_wall(m, 0, 0, 0, 1) == 9, "no wall between a room and a solid block");
        put(Alpha24Add::Solid, 2, 0);
        require(*building_wall(m, 1, 0, 0, 1) == 0, "a wall between solid blocks");
        put(Alpha24Add::Room, 3, 0);
        require(*building_wall(m, 3, 0, 0, 3) == 9, "no wall between a solid block and a room");
        add.block_config.alpha24_plain_walls = true;
        put(Alpha24Add::Room, 4, 0);
        require(*building_wall(m, 4, 0, 0, 3) == 0 && *building_wall(m, 4, 0, 0, 1) == 9, "plain walls");
        put(Alpha24Add::Room, 5, 0);
        require(*building_wall(m, 5, 0, 0, 3) == 0 && *building_wall(m, 5, 0, 0, 0) == 9, "dragging plain rooms left walls between them");
        add.block_config.alpha24_join = false;
        put(Alpha24Add::Room, 6, 0);
        require(*building_wall(m, 6, 0, 0, 3) == 9, "a room apart");
        *building_wall(m, 6, 0, 0, 1) = 12;
        add.block_config.alpha24_join = true;
        put(Alpha24Add::Room, 7, 0);
        require(*building_wall(m, 7, 0, 0, 3) == 12, "placing took a door");
        add.block_config.apply_to_clicked = true;
        put(Alpha24Add::Room, 2, 0);
        require(*building_wall(m, 2, 0, 0, 3) == 9 && *building_wall(m, 2, 0, 0, 1) == 0 && *building_wall(m, 2, 0, 0, 0) == 9, "a solid block made a room");
        put(Alpha24Add::Solid, 2, 0);
        require(*building_wall(m, 2, 0, 0, 3) == 0 && *building_wall(m, 2, 0, 0, 1) == 9, "a room made solid");
        const auto seen = build_native_building_render_buffer(m, {}, {}, 0U, false);
        require(std::ranges::any_of(seen.triangles, [&](const auto& t) {
            return t.cell == building_cell_at(m, 2, 0, 0)->index &&
                std::ranges::all_of(t.indices, [&](auto i) { return seen.vertices[i].position.y > 3.9F; });
        }), "a solid block has no top with the roofs hidden");
        (void)rebuild_sbb_alpha24(m, {});
    }

    {
        // Materials are picked by name, and the list looks after itself.
        EditorProject made;
        made.buildings.push_back({});
        made.buildings[0].name = "house";
        auto& m = made.buildings[0].data;
        m = room(9, 0);
        m.cells[0].shorts.fill(0);
        EditorUi use;
        require(use_building_material(made, use, "Concrete") == 0U && use_building_material(made, use, "brick") == 1U &&
            use_building_material(made, use, "red") == 2U && m.materials.size() == 3, "using a material");
        m.cells[0].shorts[2] = 2;
        use.paint_material_index = 2;
        require(building_material_uses(m) == std::vector<std::size_t>{15, 0, 1}, "counting materials");
        remove_unused_materials(made, use);
        require(m.materials == std::vector<std::string>{"concrete", "red"} && m.cells[0].shorts[2] == 1 && m.cells[0].shorts[0] == 0 &&
            use.paint_material_index == 1, "removing unused materials");
        swap_building_material(made, use, 0, "tile");
        require(m.materials[0] == "tile" && m.cells[0].shorts[0] == 0, "swapping for a new material");
        swap_building_material(made, use, 0, "RED");
        require(m.materials == std::vector<std::string>{"red"} && building_material_uses(m)[0] == 16, "swapping for one it has");
        // The texture of new blocks, and of the selected one.
        const auto tile = use_building_material(made, use, "tile");
        set_alpha24_add_kind(use.block_config, Alpha24Add::Room);
        set_alpha24_add_material(use.block_config, 0, 0U);
        set_alpha24_add_material(use.block_config, 2, *tile);
        require(fill_building_cell(made, use, {4, 0, 0}, status).has_value(), "place a textured block: " + status);
        const auto& textured = *building_cell_at(m, 4, 0, 0);
        require(std::ranges::all_of(textured.shorts | std::views::take(8), [](auto s) { return s == 0; }) &&
            std::ranges::all_of(textured.shorts | std::views::drop(8), [&](auto s) { return s == *tile; }), "the texture of a new block");
        use.selected_building_cell = 1;
        use.building_cell_picked = true;
        set_selected_material(made, use, 1, 4, *tile);
        require(building_cell_at(m, 4, 0, 0)->shorts[1] == *tile && building_cell_at(m, 4, 0, 0)->shorts[5] == 0 && m.cells[0].shorts[1] == 0,
            "the material of one block");
        // A piece for inside, clicked on a room, goes in it; the room keeps its walls.
        {
            auto& room = *building_cell_at(m, 4, 0, 0);
            const auto walls = room.shorts;
            const auto outside = room.exterior_block();
            set_alpha24_add_kind(use.block_config, Alpha24Add::Piece);
            if (made.blocks.empty()) made.blocks.push_back({fs::path{"stairs.sbl"}, "stairs", SblBlockMesh{}, false, false});
            made.blocks[0].data.faces = {{.material = 3}, {.material = 0}, {.material = 3}, {.material = 9}};
            require(piece_material_slots(made, "STAIRS") == std::vector<std::uint32_t>{0, 3, 9}, "the parts of a piece");
            use.block_config.interior_piece_block = 0;
            require(alpha24_piece_goes_in(m, use.block_config, room), "a room takes a piece");
            require(fill_building_cell(made, use, {4, 0, 0}, status).has_value(), "piece in a room: " + status);
            require((room.interior_block() & 0xe0000000U) == 0x80000000U && room.exterior_block() == outside &&
                std::equal(walls.begin(), walls.begin() + 8, room.shorts.begin()), "the room keeps its outside");
            require(room.shorts[8] == use.block_config.interior_textures[0], "the piece has its material");
            room.interior_block() = 0xffffU;
            set_alpha24_add_kind(use.block_config, Alpha24Add::Room);
        }
        // A piece in a room moves to the room beside it; the outsides stay.
        {
            auto* next = building_cell_at(m, 5, 0, 0);
            if (next == nullptr || next->interior_block() != 0xffffU) {
                set_alpha24_add_kind(use.block_config, Alpha24Add::Room);
                require(fill_building_cell(made, use, {5, 0, 0}, status).has_value(), "a room beside: " + status);
            }
            auto& from = *building_cell_at(m, 4, 0, 0);
            const auto piece = 0x80000000U | 2U << 24U;
            from.interior_block() = piece;
            const auto outside = from.exterior_block();
            const auto occupied = occupied_cell_indices(m);
            use.selected_building_cell = static_cast<std::size_t>(std::ranges::find(occupied, from.index) - occupied.begin());
            use.building_cell_picked = true;
            use.building_selection.clear();
            move_selected_building_cells(made, use, {1, 0, 0}, status);
            require(building_cell_at(m, 5, 0, 0)->interior_block() == piece && building_cell_at(m, 4, 0, 0)->interior_block() == 0xffffU &&
                building_cell_at(m, 4, 0, 0)->exterior_block() == outside, "move a piece to the next room: " + status);
            require(selected_building_cells(made, use) == std::vector<std::size_t>{building_cell_at(m, 5, 0, 0)->index}, "the moved piece stays selected");
            building_cell_at(m, 5, 0, 0)->interior_block() = 0xffffU;
            use.selected_building_cell = 1;
        }
        // A placed piece turns; a room does not.
        require(turn_selected_pieces(made, use, 1U) == 0U, "a room turned");
        auto& placed = *building_cell_at(m, 4, 0, 0);
        placed.interior_block() = 0x80000000U | 1U << 24U;
        require(turn_selected_pieces(made, use, 1U) == 1U && (placed.interior_block() >> 24U & 3U) == 2U, "turn a piece");
        require(turn_selected_pieces(made, use, 3U) == 1U && placed.interior_block() == (0x80000000U | 1U << 24U), "turn it back");
        m.cells.clear();
        remove_unused_materials(made, use);
        require(m.materials.size() == 1, "removed the last material");
    }
    ui.building_show_below = true;
    ui.building_view_floor_only = true;
    ui.building_view_floor = 2;
    require(!alpha24_floor_below(project, ui) || *alpha24_floor_below(project, ui) == 1U, "the floor below");
    ui.building_view_floor = 0;
    require(!alpha24_floor_below(project, ui), "a floor below the ground");
    ui.building_show_below = ui.building_view_floor_only = false;

    // The kinds of block Add places, and their look.
    for (const auto kind : {Alpha24Add::Solid, Alpha24Add::Piece, Alpha24Add::Room}) {
        set_alpha24_add_kind(ui.block_config, kind);
        require(alpha24_add_kind(ui.block_config) == kind, "kind of block");
    }
    {
        EditorProject copy;
        copy.buildings.push_back({});
        copy.buildings[0].name = "house";
        copy.buildings[0].data = b;
        auto& c = copy.buildings[0].data;
        c.materials = {"concrete", "brick"};
        auto& from = *building_cell_at(c, 1, 0, 2);
        from.shorts[3] = 1;
        from.alpha24[1] = 0x445;
        EditorUi other;
        set_alpha24_add_kind(other.block_config, Alpha24Add::Room);
        take_alpha24_look(other.block_config, from, 10U);
        require(fill_building_cell(copy, other, {4, 0, 4}, status).has_value(), "place a look: " + status);
        const auto& made = *building_cell_at(c, 4, 0, 4);
        require(made.shorts[3] == 1 && made.shorts[1] == 0 && made.alpha24[1] == 0x445 && made.interior_block() == 0xffffU, "look of a block");
        set_alpha24_add_kind(other.block_config, Alpha24Add::Solid);
        require(fill_building_cell(copy, other, {6, 0, 6}, status) && building_cell_at(c, 6, 0, 6)->interior_block() == 0U, "solid block");
        (void)rebuild_sbb_alpha24(c, {});
    }

    // Every tool of the toolbar can be picked, and only it is then active.
    for (const auto& entry : alpha24_building_tools) {
        pick_alpha24_building_tool(ui, entry);
        std::size_t active = 0;
        for (const auto& other : alpha24_building_tools) active += alpha24_building_tool_active(ui, other);
        require(active == 1 && alpha24_building_tool_active(ui, entry), "toolbar tools");
    }
    // Page Up/Down: from the whole building, through the floors, and, with Add, above them.
    b.size_z = 3;
    ui.building_view_floor_only = ui.building_level_locked = false;
    ui.building_tool = BuildingTool::Erase;
    step_alpha24_floor(project, ui, 1);
    require(ui.building_view_floor_only && ui.building_view_floor == 0, "first floor step");
    for (int i = 0; i < 5; ++i) step_alpha24_floor(project, ui, 1);
    require(ui.building_view_floor == 2 && ui.building_view_floor_only, "went above the top floor without Add");
    ui.building_tool = BuildingTool::PlaceBlock;
    step_alpha24_floor(project, ui, 1);
    step_alpha24_floor(project, ui, 1);
    require(ui.building_view_floor == 3 && !ui.building_view_floor_only && building_locked_level(project, ui) == 3, "new floor step");
    step_alpha24_floor(project, ui, -1);
    require(ui.building_view_floor == 2 && ui.building_view_floor_only, "step back from a new floor");
    for (int i = 0; i < 5; ++i) step_alpha24_floor(project, ui, -1);
    require(ui.building_view_floor == 0, "went below the ground floor");
    b.size_z = 1;
    show_alpha24_floor(project, ui, 0);
    require(ui.building_view_floor_only && ui.building_hide_roofs && building_locked_level(project, ui) == 0, "showing a floor");

    // Floors: copy, swap, delete.
    b.alpha24_areas[0] = {0, 1, 0, 1, 1, 1};
    const auto floor_walls = [&](std::uint32_t y) {
        std::array<std::uint32_t, 4> out{};
        for (int side = 0; side < 4; ++side) out[static_cast<std::size_t>(side)] = *building_wall(b, 2, y, 2, side);
        return out;
    };
    const auto ground = floor_walls(0);
    duplicate_building_floor(project, ui, 0, status);
    require(b.size_z == 2 && floor_walls(1) == ground && b.alpha24_areas[0][1] == 2, "a copied floor lost walls");
    b.alpha24_areas[0][1] = 1;
    *building_wall(b, 2, 1, 2, 2) = 2;
    move_building_floor(project, ui, 1, false, status);
    require(floor_walls(1) == ground && *building_wall(b, 2, 0, 2, 2) == 2 && b.alpha24_areas[0][1] == 0, "moving a floor down");
    move_building_floor(project, ui, 0, false, status);
    move_building_floor(project, ui, 1, true, status);
    require(floor_walls(1) == ground && b.size_z == 2, "moved the bottom floor down, or the top one up");
    delete_building_floor(project, ui, 0, status);
    require(floor_walls(0) == ground && b.size_z == 1 && parse_sbb(rebuild_sbb_alpha24(b, {})).size_z == 1, "deleting a floor");
    delete_building_floor(project, ui, 0, status);
    require(b.size_z == 1 && building_cell_at(b, 1, 0, 2)->exterior_block() != 0U, "deleted the only floor");
    auto moved = b;
    moved.anchor_x = 1;
    rejects([&] { (void)rebuild_sbb_alpha24(moved, {}); }, "moved anchor");
}

// Translations keep printf fields and IDs, and leave everything else alone.
void test_language() {
    for (std::size_t i = 0; i < ui_text_count(); ++i) {
        const auto [english, portuguese] = ui_text_entry(i);
        const auto fields = [](std::string_view text) {
            std::string out;
            for (std::size_t at = text.find('%'); at != std::string_view::npos; at = text.find('%', at + 1)) {
                for (auto end = at + 1; end < text.size(); ++end) {
                    out += text[end];
                    if (std::string_view{"diuxfgsc"}.find(text[end]) != std::string_view::npos) break;
                }
            }
            return out;
        };
        require(fields(english) == fields(portuguese) && !std::string_view{portuguese}.empty(), "translation of " + std::string{english});
    }
    require(std::string{tr("Delete")} == "Delete" && tr_label("Delete") == "Delete" && ui_language() == UiLanguage::English, "English");
    set_ui_language(UiLanguage::Portuguese);
    require(std::string{tr("Delete")} == "Apagar" && tr_label("Delete") == "Apagar###Delete", "Portuguese");
    require(tr_label("Delete##2") == "Apagar###Delete##2" && tr_label("x Delete###w") == "x Delete###w", "IDs");
    require(tr_label("Delete###w") == "Apagar###w" && tr_label("##only") == "##only" && tr_label("skyscraper1") == "skyscraper1", "kept IDs");
    require(tr_label("\xef\x8b\xad Delete") == "\xef\x8b\xad Apagar###\xef\x8b\xad Delete", "icons");
    require(tr_text("placed block at [1,2,3]") == "bloco colocado em [1,2,3]" && tr_text("no such text") == "no such text", "messages");
    require(tr_text("Properties - Building bank1") == "Propriedades - Pr\xc3\xa9" "dio bank1", "titles");
    require(tr_text("loaded data") == "carregado: data" && tr_label("+ New building") == "+ Novo pr\xc3\xa9" "dio###+ New building", "plus sign");
    const auto items = tr_items("Off\0x\0");
    require(items == std::string("Desligado\0x\0", 12), "combo items");
    set_ui_language(UiLanguage::English);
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

// The world cell of every turn, against the game's rule: a quarter turn moves cell (x, z)
// of a size_x by size_z building to (size_z - 1 - z, x) and swaps the sizes.
void test_city() {
    for (int turns = 0; turns < 4; ++turns) {
        SbcBuilding placement{0, "house", 100, 6, 200, turns};
        placement.footprint = {true, 24, 16};
        for (int z = 0; z < 16; ++z) {
            for (int x = 0; x < 24; ++x) {
                int ex = x, ez = z, sx = 24, sz = 16;
                for (int t = 0; t < turns; ++t) { const int old = ex; ex = sz - 1 - ez; ez = old; std::swap(sx, sz); }
                const auto p = native_city_building_transform_point(placement, {x * 4.0F + 2.0F, 0.0F, z * 4.0F + 2.0F}, 4.0F);
                require(std::abs(p.x - ((100 + ex) * 4.0F + 2.0F)) < 0.01F && std::abs(p.z - ((200 + ez) * 4.0F + 2.0F)) < 0.01F,
                    "turned building cell is in the wrong place");
            }
        }
    }
    auto map = parse_sbc(make_sbc());
    const auto before = map;
    const auto revision = map.alpha24_tiles.revision;
    const auto index = std::size_t{200} * 1024 + 300;
    require(set_alpha24_tile(map, 300, 200, 0x91), "paint");
    require((*map.alpha24_tiles.bytes)[index] == 0x91 && map.alpha24_tiles.revision != revision, "tile not painted");
    require(*before.alpha24_tiles.bytes != *map.alpha24_tiles.bytes && before != map, "painting changed the undo copy");
    const auto* held = map.alpha24_tiles.bytes.get();
    require(set_alpha24_tile(map, 301, 200, 0x91) && map.alpha24_tiles.bytes.get() == held, "a stroke copied the tiles again");
    for (const auto& [x, z] : {std::pair{0, 5}, {5, 0}, {511, 5}, {5, 511}, {-1, 5}}) {
        require(!set_alpha24_tile(map, x, z, 1), "painted outside the cells the game reads");
    }
    require(parse_sbc(rebuild_sbc_alpha24(map, make_sbc())).alpha24_tiles == map.alpha24_tiles, "painted tiles not saved");

    std::set<std::uint8_t> values;
    EditorUi ui;
    for (std::size_t kind = 0; kind < alpha24_ground_kinds.size(); ++kind) {
        for (std::size_t turn = 0; turn < 4; ++turn) {
            ui.ground_kind = kind;
            ui.selected_piece_rotation = turn;
            const auto value = alpha24_brush_tile(ui);
            values.insert(static_cast<std::uint8_t>(value >> 4U));
            require((value >> 4U) == alpha24_ground_kinds[kind].kind + (alpha24_ground_kinds[kind].turns ? turn : 0U), "brush value");
        }
    }
    require(values.size() == 16, "the brush cannot paint every kind");

    const auto scene = build_map_scene(before, {}, false, true, MapSceneBuild::Complete);
    require(!scene.city_tiles.empty() || !scene.city_tile_buffer.triangles.empty(), "no ground");
    for (const auto& tile : scene.city_tiles) require(tile.y == 5 && tile.kind == CityTileKind::Road, "road height or curb");
    require(scene.terrain && scene.terrain->alpha24 && terrain_height_at(*scene.terrain, 100.0F, 100.0F) == 24.0F &&
        terrain_height_at(*scene.terrain, 100.0F, 144.0F * 4.0F) == 16.0F, "ground height");
    // The ground must face up, or it would be invisible from above.
    const auto& mesh = scene.city_tile_buffer;
    std::size_t up = 0;
    for (const auto& t : mesh.triangles) {
        const auto& a = mesh.vertices[t.indices[0]].position;
        const auto& b = mesh.vertices[t.indices[1]].position;
        const auto& c = mesh.vertices[t.indices[2]].position;
        const auto n = (b.z - a.z) * (c.x - a.x) - (b.x - a.x) * (c.z - a.z);
        if (std::abs(a.y - b.y) < 1e-5F && std::abs(a.y - c.y) < 1e-5F && a.y > 24.0F) { require(n < 0.0F, "ground faces down"); ++up; }
    }
    require(up > 1000, "ground tiles missing");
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
    for (const auto& block : project.blocks) {
        if (const auto slots = piece_material_slots(project, block.name); slots.size() > 1U) {
            std::cout << "piece " << block.name << " parts:";
            for (const auto slot : slots) std::cout << ' ' << slot;
            std::cout << '\n';
        }
    }
    for (std::size_t i = 0; i < project.buildings.size(); ++i) {
        require(rebuild_sbb_alpha24(project.buildings[i].data, project.building_bytes[i]) == project.building_bytes[i],
            "rebuilt building differs: " + project.buildings[i].name);
    }
    // With the footprints known, no building stands on a road (checked on real cities).
    const auto placements = resolve_placement_buildings(project);
    const auto scene = build_map_scene(project.city->data, placements, false, true, MapSceneBuild::Complete);
    std::set<std::pair<int, int>> roads;
    for (const auto& tile : scene.city_tiles) roads.insert({tile.x, tile.z});
    std::size_t on_road = 0;
    for (std::size_t i = 0; i < placements.size(); ++i) {
        const auto& placement = project.city->data.buildings[i];
        require(placement.footprint.active && placements[i] &&
            placement.footprint.size_x == static_cast<int>(placements[i]->size_x), "footprint not filled in");
        for (const auto& cell : placements[i]->cells) {
            if (cell.y != 0 || cell.exterior_block() == 0 || cell.x == placements[i]->size_x || cell.z == placements[i]->size_y) continue;
            const auto p = native_city_building_transform_point(placement, {cell.x * 4.0F + 2.0F, 0.0F, cell.z * 4.0F + 2.0F}, 4.0F);
            on_road += roads.contains({static_cast<int>(std::floor(p.x / 4)), static_cast<int>(std::floor(p.z / 4))});
        }
    }
    require(on_road == 0, std::to_string(on_road) + " building cells stand on roads");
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

    // Moving any road sideways alone leaves every other road in its direction alone.
    const auto before_moves = project.city->data;
    std::size_t moves = 0;
    for (std::size_t i = 0; i < before_moves.streets.size(); ++i) {
        const auto cells = [](const SbcMap& map, bool along_x) {
            std::multiset<std::pair<int, int>> out;
            for (const auto& street : map.streets) {
                const auto& a = map.intersections.at(static_cast<std::size_t>(street.from_intersection));
                const auto& b = map.intersections.at(static_cast<std::size_t>(street.to_intersection));
                require((a.x == b.x) != (a.z == b.z) && a.x <= b.x && a.z <= b.z, "a moved road is not straight");
                if ((a.z == b.z) != along_x) continue;
                for (int p = along_x ? a.x : a.z; p < (along_x ? b.x : b.z); ++p) out.insert({along_x ? a.z : a.x, p});
            }
            return out;
        };
        const auto& a = before_moves.intersections.at(static_cast<std::size_t>(before_moves.streets[i].from_intersection));
        const auto& b = before_moves.intersections.at(static_cast<std::size_t>(before_moves.streets[i].to_intersection));
        const bool along_x = a.z == b.z;
        for (const int by : {-12, -3, 3, 12, 40}) {
            auto map = before_moves;
            if (!move_city_road_alone(map, i, along_x ? 0 : by, along_x ? by : 0)) continue;
            ++moves;
            auto expected = cells(before_moves, along_x);
            for (int p = along_x ? a.x : a.z; p < (along_x ? b.x : b.z); ++p) {
                const auto line = along_x ? a.z : a.x;
                expected.erase(expected.find({line, p}));
                expected.insert({line + by, p});
            }
            require(cells(map, along_x) == expected, "moving a road alone changed the roads in line with it");
            require(parse_sbc(rebuild_sbc_alpha24(map, original.at("city.sbc"))).streets.size() == map.streets.size(), "moved road not written");
        }
    }
    std::cout << moves << " road moves checked." << char(10);

    set_city_piece_voxel(project, ui, {400, 6, 400});
    require(ui.city_dirty && (*project.city->data.alpha24_tiles.bytes)[400 * 1024 + 400] == 0x10, "paint tool");
    save(project, ui, data, status);
    require(parse_sbc_file(data / "city.sbc").alpha24_tiles == project.city->data.alpha24_tiles, "painted map not saved: " + status);
    set_alpha24_tile(project.city->data, 400, 400, parse_sbc(original.at("city.sbc")).alpha24_tiles.bytes->at(400 * 1024 + 400));
    save(project, ui, data, status);
    require(folder_files(data) == original, "clearing the paint did not restore the same bytes");

    // Painted ground shows before the city's mesh is built again.
    {
        const auto keep = project.city->data.alpha24_tiles;
        project.pending_ground.cells.clear();
        ui.ground_kind = 1;
        ui.ground_material = 0;
        set_city_piece_voxel(project, ui, {401, 6, 401});
        set_city_piece_voxel(project, ui, {401, 6, 401});
        require(project.pending_ground.cells.size() == 1, "painting the same cell twice");
        const auto painted = pending_ground_buffer(project, ui, {});
        require(!painted.triangles.empty() && std::ranges::all_of(painted.vertices, [](const auto& v) {
            return v.position.x >= 1604.0F && v.position.x <= 1608.0F && v.position.z >= 1604.0F && v.position.z <= 1608.0F;
        }), "painted ground is not shown");
        const auto revision = project.city->data.alpha24_tiles.revision;
        require(pending_ground_buffer(project, ui, {{402, 6, 401}}).triangles.size() > painted.triangles.size() &&
            project.city->data.alpha24_tiles.revision == revision, "the brush's preview");
        project.city_scene_gpu_valid = true;
        project.city_scene_cache_fingerprint = 1;
        project.city_scene_current_fingerprint = 2;
        project.city_scene_cache.alpha24_revision = revision - 1;
        prune_pending_ground(project);
        require(project.pending_ground.cells.size() == 1, "forgot ground that is not shown");
        project.city_scene_cache.alpha24_revision = revision;
        prune_pending_ground(project);
        require(project.pending_ground.cells.empty(), "kept ground that is shown");
        require(stroke_cells({0, 6, 0}, {4, 6, 2}).size() == 4 && stroke_cells({0, 6, 0}, {4, 6, 2}).back() == GridCell{4, 6, 2}, "a quick drag");
        project.city->data.alpha24_tiles = keep;
        project.city_scene_gpu_valid = false;
        project.city_scene_cache.alpha24_revision = 0;
    }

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

// Wall colours: each side of a cell has its own, from version 8 on.
void test_tint() {
    SbbCell cell{};
    cell.alpha24[1] = 0x1dd100U; // sides 1-4: 4, 4, 7, 7
    require(alpha24_wall_tint(cell, 10, 1) == 4U && alpha24_wall_tint(cell, 10, 3) == 7U && alpha24_wall_tint(cell, 10, 12) == 7U, "wall colours");
    require(alpha24_wall_tint(cell, 10, 0) == 0U && alpha24_wall_tint(cell, 10, 5) == 0U && alpha24_wall_tint(cell, 10, 8) == 0U, "floors and roofs are not tinted");
    require(alpha24_wall_tint(cell, 6, 1) == 0U, "no colour before version 8");
    require(alpha24_tint_color(4)[0] == 0.75F && alpha24_tint_color(0)[1] == 1.0F, "the colours");
    require(alpha24_color_word(4) == 0x111100U && alpha24_color_word(7) == 0x1dddc0U && alpha24_color_word(0) == 0U, "colour words");
    require(alpha24_word_color(0x111100U) == 4U && !alpha24_word_color(0x1dd100U) && !alpha24_word_color(0xffffffU), "the colour of a word");
    SbbBuilding old{};
    old.version = 6;
    old.cells.resize(2);
    old.cells[0].alpha24[1] = 0xffffffU;
    allow_alpha24_colors(old);
    require(old.version == 8U && old.cells[0].alpha24[1] == 0U, "an old building takes colours");
    auto& side = old.cells[1];
    set_alpha24_side_color(old, side, 3, 7);
    set_alpha24_side_color(old, side, 9, 4);
    require(alpha24_wall_tint(side, 8, 3) == 7U && alpha24_wall_tint(side, 8, 1) == 4U && alpha24_wall_tint(side, 8, 2) == 0U, "one wall's colour");
    set_alpha24_side_color(old, side, 5, 5);
    require(alpha24_word_color(side.alpha24[1]) == 5U, "a roof click colours the block");
}

// "Test in game" makes a copy with the map as edited, and changes nothing else.
void test_play(const fs::path& game, const fs::path& test) {
    std::string error;
    auto loaded = load_project_folder(game, error, false, nullptr, false);
    require(loaded.has_value(), "open: " + error);
    auto& project = *loaded;
    require(find_alpha24_game(project.root).empty(), "found a game that is not there");
    for (const char* name : {"subrosa.exe", "subrosadedicated.exe", "tool.exe", "lib.dll", "notes.zip", "texture/font.png", "data/weapon/gun.csm"}) {
        write_file_bytes(game / name, {1, 2, 3});
    }
    const auto exe = find_alpha24_game(project.root);
    require(exe.filename() == "subrosa.exe", "find the game");
    const auto before = folder_files(game);
    project.city->data.buildings.front().x += 4;
    const auto edited = project.city->data;
    require(prepare_alpha24_test(project, exe, test) == test / "subrosa.exe", "the copied game");
    write_file_bytes(test / "data/building/stale.sbb", {1});
    prepare_alpha24_test(project, exe, test);
    require(folder_files(game) == before, "the game or the map changed");
    require(parse_sbc(read_file_bytes(test / "data/city.sbc")).buildings.front().x == edited.buildings.front().x, "the edited map");
    require(fs::exists(test / "lib.dll") && fs::exists(test / "texture/font.png") && fs::exists(test / "data/weapon/gun.csm"), "the game's files");
    require(!fs::exists(test / "notes.zip") && !fs::exists(test / "tool.exe") && !fs::exists(test / "data/building/stale.sbb"), "other files");
    write_file_bytes(test.parent_path() / "mine/file.txt", {1});
    rejects([&] { prepare_alpha24_test(project, exe, test.parent_path() / "mine"); }, "a folder with other files");
    rejects([&] { prepare_alpha24_test(project, game / "data/city.sbc", test); }, "a program outside a game's folder");
}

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
        test_walls();
        test_tint();
        test_language();
        test_city();
        write_file_bytes(root / "made/data/city.sbc", make_sbc());
        write_file_bytes(root / "made/data/building/house.sbb", make_sbb(10));
        write_file_bytes(root / "made/data/building/old.sbb", make_sbb(6));
        write_file_bytes(root / "made/data/texture/brick.png", {1, 2, 3});
        fs::copy(root / "made", root / "play", fs::copy_options::recursive);
        test_play(root / "play", root / "test_game");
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

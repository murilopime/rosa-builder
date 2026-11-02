// SPDX-License-Identifier: GPL-2.0-only
#include "editor_state.hpp"

#include <algorithm>
#include <cstdint>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void test_building_grid_expansion() {
    pafta::SbbBuilding building;
    building.size_x = 63;
    building.size_y = 63;
    building.size_z = 64;
    building.anchor_x = building.anchor_y = building.anchor_z = 4;
    pafta::SbbCell cell;
    cell.x = cell.y = cell.z = 63;
    cell.exterior_block() = 0x40000000U;
    pafta::refresh_sbb_cell_payloads(cell);
    building.cells.push_back(cell);
    const auto original = building;
    for (const auto target : {std::array<std::int64_t, 3>{64, 63, 63}, {63, 64, 63}, {63, 63, 64},
                             {-1, 63, 63}, {63, -1, 63}, {63, 63, -1}}) {
        require(!pafta::shift_sbb_grid_for_cell(building, target[0], target[1], target[2]),
            "unsupported building grid expansion was accepted");
        require(building == original, "rejected grid expansion changed the building");
    }

    // A filled cell may reach floor 63, but X and Z stop at max_filled_sbb_xz.
    building.cells[0].x = building.cells[0].z = pafta::max_filled_sbb_xz - 1U;
    building.cells[0].y = 62;
    const auto coordinate = pafta::shift_sbb_grid_for_cell(building, -1, -1, -1);
    require(coordinate == std::array<std::uint32_t, 3>{0, 0, 0}, "negative expansion did not return the shifted target");
    require(building.cells[0].x == pafta::max_filled_sbb_xz && building.cells[0].y == 63 && building.cells[0].z == pafta::max_filled_sbb_xz,
        "supported expansion did not move the existing cell");
    require(building.anchor_x == 5 && building.anchor_y == 5 && building.anchor_z == 5,
        "supported expansion did not preserve the anchor-relative cell position");
}

void test_control_presets() {
    const auto near = [](float a, float b) { return std::abs(a - b) < 0.001F; };
    const pafta::Vec3 forward{0.0F, 1.0F, -1.0F};
    const auto blender = pafta::fly_camera_step(forward, {.forward = true}, 10.0F, 1.0F);
    require(blender.y > 0.0F && near(blender.y, -blender.z), "Blender flying did not follow the view");
    const auto alex = pafta::fly_camera_step(forward, {.forward = true, .alex_controls = true}, 10.0F, 1.0F);
    require(near(alex.y, 0.0F) && near(alex.z, -10.0F), "Alex WASD did not stay level");
    const auto lift = pafta::fly_camera_step(forward, {.up = true, .alex_controls = true}, 10.0F, 1.0F);
    require(near(lift.y, 10.0F) && near(lift.z, 0.0F), "Alex vertical movement followed the view");
    require(near(pafta::fly_speed_multiplier(false, true, true), 4.0F) &&
        near(pafta::fly_speed_multiplier(true, false, true), 0.25F) &&
        near(pafta::fly_speed_multiplier(true, true, true), 16.0F), "Alex native editor speed modifiers changed");
    require(near(pafta::fly_speed_multiplier(true, true), 0.0625F), "Blender slowest movement changed");
    const auto diagonal = pafta::fly_camera_step(forward,
        {.forward = true, .right = true, .up = true, .alex_controls = true}, 10.0F, 1.0F);
    require(near(std::sqrt(diagonal.x * diagonal.x + diagonal.y * diagonal.y + diagonal.z * diagonal.z), 10.0F),
        "Alex diagonal flying changed the configured speed");
}

void test_locked_placement_plane() {
    const auto hit = pafta::ray_horizontal_plane_hit({10.0F, 20.0F, 30.0F}, {1.0F, -2.0F, 3.0F}, 4.0F);
    require(hit && hit->x == 18.0F && hit->y == 4.0F && hit->z == 54.0F,
        "placement ray did not intersect the locked Y plane");
    require(!pafta::ray_horizontal_plane_hit({0, 20, 0}, {1, 0, 0}, 4), "parallel placement ray hit a plane");
    require(!pafta::ray_horizontal_plane_hit({0, 20, 0}, {0, 1, 0}, 4), "placement plane behind the camera was accepted");
    const auto upward = pafta::ray_horizontal_plane_hit({0, -8, 0}, {0, 1, 0}, -4);
    require(upward && upward->y == -4, "negative locked Y levels did not work");
}

void test_brush_shapes() {
    const auto box = pafta::brush_box_cells({3, 2, 5}, {1, 9, 6});
    require(box.size() == 6 && std::ranges::all_of(box, [](const auto& c) { return c[1] == 2; }),
        "box brush did not fill the rectangle on its start level");
    require(pafta::brush_box_cells({0, 0, 0}, {500, 0, 0}).size() == static_cast<std::size_t>(pafta::kMaxBrushSide),
        "box brush was not capped");
    require(pafta::brush_disc_cells({0, 0, 0}, 0).size() == 1, "radius 0 disc is not one cell");
    const auto disc = pafta::brush_disc_cells({0, 4, 0}, 2);
    require(disc.size() == 21, "radius 2 disc has the wrong cells");

    // An L of three cells on level 0 with outside walls, a floor, and a wall upstairs.
    const std::vector<pafta::BrushFace> faces{
        {{0, 0, 0}, 1}, {{1, 0, 0}, 3}, {{1, 0, 1}, 4}, {{0, 0, 0}, 0}, {{0, 1, 0}, 1}, {{5, 0, 5}, 1}, {{0, 0, 0}, 9}};
    require(pafta::brush_face_loop(faces, 0) == std::vector<std::size_t>{0, 1, 2},
        "wall loop did not stay on its level, layer, kind, and connected cells");
    require(pafta::brush_face_loop(faces, 3) == std::vector<std::size_t>{3}, "floor loop picked up walls");
}

} // namespace

void test_building_cell_edits() {
    const auto filled = [](std::uint32_t x, std::uint32_t y, std::uint32_t z, std::uint32_t word) {
        pafta::SbbCell cell{};
        cell.x = x; cell.y = y; cell.z = z;
        cell.occupied = true;
        cell.words[0] = word;
        return cell;
    };
    pafta::SbbBuilding building;
    building.cells = {filled(0, 0, 0, 1), filled(1, 0, 0, 2), filled(0, 1, 0, 3)};
    for (std::size_t i = 0; i < building.cells.size(); ++i) building.cells[i].index = i;
    building.anchor_y = 1;

    // Into a cell that is also moving: fine. Into a still one: refused, unchanged.
    auto moved = pafta::move_sbb_cells(building, {0, 1}, {1, 0, 0});
    require(moved && building.cells[(*moved)[0]].x == 1 && building.cells[(*moved)[0]].words[0] == 1 &&
        building.cells[(*moved)[1]].x == 2 && !building.cells[0].occupied, "moving two cells along a row failed");
    const auto before = building;
    require(!pafta::move_sbb_cells(building, {(*moved)[0]}, {-1, 1, 0}) && building == before,
        "a move onto a filled cell was not refused");
    // Below the grid: everything shifts so the moved cell lands at 0.
    moved = pafta::move_sbb_cells(building, {(*moved)[0]}, {-2, 0, 0});
    require(moved && building.cells[(*moved)[0]].x == 0 && building.anchor_x == 1, "a move past the grid edge did not grow it");
    // The last X/Z row stays empty (the game drops it when turning), for moves and growth.
    const auto edge = building;
    require(!pafta::move_sbb_cells(building, {(*moved)[0]}, {static_cast<std::int32_t>(pafta::max_filled_sbb_xz) + 1, 0, 0}) &&
        building == edge, "a move into the last X row was not refused");
    pafta::SbbBuilding wide;
    wide.cells = {filled(pafta::max_filled_sbb_xz, 0, 0, 1)};
    require(!pafta::shift_sbb_grid_for_cell(wide, -1, 0, 0) && wide.cells[0].x == pafta::max_filled_sbb_xz,
        "growing the grid pushed a filled cell into the last X row");
    // Fixing the edge pulls filled cells one row in with the anchor; with no room it refuses.
    wide.anchor_x = 5;
    wide.cells = {filled(pafta::max_filled_sbb_xz + 1U, 0, 5, 1), filled(1, 0, pafta::max_filled_sbb_xz + 1U, 2)};
    wide.cells[1].index = 1;
    wide.anchor_z = 3;
    const auto word_in = [](const pafta::SbbBuilding& b, std::uint32_t x, std::uint32_t z) {
        for (const auto& c : b.cells) if (c.x == x && c.y == 0 && c.z == z && c.occupied) return c.words[0];
        return 0U;
    };
    require(pafta::pull_sbb_edge_inward(wide) && wide.anchor_x == 4 && wide.anchor_z == 2 &&
        word_in(wide, pafta::max_filled_sbb_xz, 4) == 1 && word_in(wide, 0, pafta::max_filled_sbb_xz) == 2,
        "the edge fix did not pull the cells in");
    pafta::SbbBuilding full;
    full.anchor_x = 5;
    full.cells = {filled(0, 0, 0, 1), filled(pafta::max_filled_sbb_xz + 1U, 0, 0, 2)};
    full.cells[1].index = 1;
    const auto full_before = full;
    require(!pafta::pull_sbb_edge_inward(full) && full == full_before, "the edge fix shifted a building with no room");

    // Duplicate level 0: level 1 moves to 2, level 0's cells copy to 1, the anchor rises.
    pafta::SbbBuilding tower;
    tower.cells = {filled(0, 0, 0, 7), filled(0, 1, 0, 8)};
    tower.anchor_y = 1;
    require(pafta::duplicate_sbb_level(tower, 0), "duplicating a level failed");
    const auto word_at = [&](std::uint32_t y) {
        for (const auto& c : tower.cells) if (c.y == y && c.occupied) return c.words[0];
        return 0U;
    };
    require(word_at(0) == 7 && word_at(1) == 7 && word_at(2) == 8 && tower.anchor_y == 2, "the duplicated level is wrong");
}

int main() {
    try {
        test_building_grid_expansion();
        test_control_presets();
        test_locked_placement_plane();
        test_brush_shapes();
        test_building_cell_edits();
        std::cout << "Editor state tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

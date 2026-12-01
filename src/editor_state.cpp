// SPDX-License-Identifier: GPL-2.0-only
#include "editor_state.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace pafta {
std::optional<std::array<std::uint32_t, 3>> shift_sbb_grid_for_cell(
    SbbBuilding& building, std::int64_t x, std::int64_t y, std::int64_t z) {
    constexpr auto side = static_cast<std::int64_t>(supported_sbb_grid_side);
    if (x <= -side || x >= side || y <= -side || y >= side || z <= -side || z >= side) return std::nullopt;
    const auto sx = static_cast<std::uint32_t>(std::max<std::int64_t>(0, -x));
    const auto sy = static_cast<std::uint32_t>(std::max<std::int64_t>(0, -y));
    const auto sz = static_cast<std::uint32_t>(std::max<std::int64_t>(0, -z));
    for (const auto& cell : building.cells) {
        if (cell.x >= supported_sbb_grid_side - sx || cell.y >= supported_sbb_grid_side - sy ||
            cell.z >= supported_sbb_grid_side - sz) return std::nullopt;
        if (cell.occupied && (cell.x + sx > max_filled_sbb_xz || cell.z + sz > max_filled_sbb_xz)) return std::nullopt;
    }
    if (building.anchor_x > std::numeric_limits<std::uint32_t>::max() - sx ||
        building.anchor_y > std::numeric_limits<std::uint32_t>::max() - sy ||
        building.anchor_z > std::numeric_limits<std::uint32_t>::max() - sz) return std::nullopt;

    // Moving both the cells and the anchor keeps every world position the same.
    // Check the whole move first, so a refused placement can't half move it.
    for (auto& cell : building.cells) {
        cell.x += sx;
        cell.y += sy;
        cell.z += sz;
    }
    building.anchor_x += sx;
    building.anchor_y += sy;
    building.anchor_z += sz;
    return std::array<std::uint32_t, 3>{static_cast<std::uint32_t>(x + sx),
        static_cast<std::uint32_t>(y + sy), static_cast<std::uint32_t>(z + sz)};
}

float fly_speed_multiplier(bool slow, bool fast, bool alex_controls) {
    if (alex_controls && fast) return slow ? 16.0F : 4.0F;
    if (slow) {
        return fast ? 1.0F / 16.0F : 0.25F;
    }
    return fast ? 4.0F : 1.0F;
}

Vec3 fly_camera_step(Vec3 forward, const FlyInput& input, float speed, float seconds) {
    const auto length = [](Vec3 vector) {
        return std::sqrt(vector.x * vector.x + vector.y * vector.y + vector.z * vector.z);
    };
    // The native editor moves WASD in its horizontal plane. Blender-style fly
    // follows the view instead, so looking up and pressing W climbs.
    if (input.alex_controls) forward.y = 0.0F;
    const auto forward_length = length(forward);
    if (forward_length <= 0.0F) {
        return {};
    }
    const Vec3 direction{forward.x / forward_length, forward.y / forward_length, forward.z / forward_length};
    // Level right (forward x up), so moving sideways never climbs or sinks.
    Vec3 right{-direction.z, 0.0F, direction.x};
    const auto right_length = length(right);
    if (right_length > 1e-6F) {
        right = {right.x / right_length, 0.0F, right.z / right_length};
    } else {
        right = {1.0F, 0.0F, 0.0F};
    }
    const auto axis = [](bool plus, bool minus) {
        return (plus ? 1.0F : 0.0F) - (minus ? 1.0F : 0.0F);
    };
    const auto along = axis(input.forward, input.back);
    const auto side = axis(input.right, input.left);
    const auto lift = axis(input.up, input.down);
    const Vec3 move{direction.x * along + right.x * side, direction.y * along + lift, direction.z * along + right.z * side};
    const auto move_length = length(move);
    if (move_length <= 1e-6F) {
        return {};
    }
    const auto step = speed * fly_speed_multiplier(input.slow, input.fast, input.alex_controls) * seconds / move_length;
    return {move.x * step, move.y * step, move.z * step};
}

std::optional<Vec3> ray_horizontal_plane_hit(Vec3 origin, Vec3 direction, float y) {
    if (std::abs(direction.y) < 0.0001F) return std::nullopt;
    const auto distance = (y - origin.y) / direction.y;
    if (distance < 0.0F) return std::nullopt;
    return Vec3{origin.x + direction.x * distance, y, origin.z + direction.z * distance};
}

std::vector<GridCell> brush_box_cells(GridCell a, GridCell b) {
    const auto x1 = std::clamp(b[0], a[0] - kMaxBrushSide + 1, a[0] + kMaxBrushSide - 1);
    const auto z1 = std::clamp(b[2], a[2] - kMaxBrushSide + 1, a[2] + kMaxBrushSide - 1);
    std::vector<GridCell> cells;
    for (auto x = std::min(a[0], x1); x <= std::max(a[0], x1); ++x)
        for (auto z = std::min(a[2], z1); z <= std::max(a[2], z1); ++z) cells.push_back({x, a[1], z});
    return cells;
}

std::vector<GridCell> brush_disc_cells(GridCell center, int radius) {
    radius = std::clamp(radius, 0, kMaxBrushSide / 2);
    std::vector<GridCell> cells;
    for (int dx = -radius; dx <= radius; ++dx)
        for (int dz = -radius; dz <= radius; ++dz)
            // + radius keeps the rim cells a circle drawn at that radius mostly covers.
            if (dx * dx + dz * dz <= radius * radius + radius) cells.push_back({center[0] + dx, center[1], center[2] + dz});
    return cells;
}

std::vector<std::size_t> brush_face_loop(const std::vector<BrushFace>& faces, std::size_t start) {
    if (start >= faces.size()) return {};
    const auto kind = [](std::uint32_t slot) {
        const auto face = slot % 8U;
        return (slot >= 8U ? 16U : 0U) + (face >= 1U && face <= 4U ? 1U : face);
    };
    const auto level = faces[start].cell[1];
    const auto wanted = kind(faces[start].slot);
    std::map<GridCell, std::vector<std::size_t>> by_cell;
    for (std::size_t i = 0; i < faces.size(); ++i)
        if (faces[i].cell[1] == level && kind(faces[i].slot) == wanted) by_cell[faces[i].cell].push_back(i);
    std::set<GridCell> seen{faces[start].cell};
    std::vector<GridCell> todo{faces[start].cell};
    std::vector<std::size_t> loop;
    while (!todo.empty()) {
        const auto cell = todo.back();
        todo.pop_back();
        const auto& here = by_cell[cell];
        loop.insert(loop.end(), here.begin(), here.end());
        for (int dx = -1; dx <= 1; ++dx)
            for (int dz = -1; dz <= 1; ++dz) {
                const GridCell next{cell[0] + dx, level, cell[2] + dz};
                if (by_cell.contains(next) && seen.insert(next).second) todo.push_back(next);
            }
    }
    std::ranges::sort(loop);
    return loop;
}

void clear_sbb_cell(SbbCell& cell) {
    cell.words.fill(0);
    cell.item_set_index = 0;
    cell.payloads.clear();
    cell.occupied = false;
    cell.shorts.fill(0xffffU);
}

namespace {
SbbCell* sbb_cell_at(SbbBuilding& building, std::uint32_t x, std::uint32_t y, std::uint32_t z) {
    const auto found = std::ranges::find_if(building.cells, [&](const SbbCell& c) { return c.x == x && c.y == y && c.z == z; });
    return found == building.cells.end() ? nullptr : &*found;
}

// The cell at x, y, z, made (empty) when the grid has none there yet.
std::size_t sbb_cell_index_at(SbbBuilding& building, std::uint32_t x, std::uint32_t y, std::uint32_t z) {
    if (auto* cell = sbb_cell_at(building, x, y, z)) return static_cast<std::size_t>(cell - building.cells.data());
    SbbCell cell{};
    cell.index = building.cells.size();
    cell.x = x;
    cell.y = y;
    cell.z = z;
    cell.shorts.fill(0xffffU);
    building.cells.push_back(cell);
    return building.cells.size() - 1U;
}
} // namespace

std::optional<std::vector<std::size_t>> move_sbb_cells(
    SbbBuilding& building, const std::vector<std::size_t>& cells, std::array<std::int32_t, 3> delta) {
    constexpr auto side = static_cast<std::int64_t>(supported_sbb_grid_side);
    std::array<std::int64_t, 3> low{0, 0, 0};
    std::vector<std::array<std::int64_t, 3>> targets;
    for (const auto index : cells) {
        if (index >= building.cells.size() || !sbb_cell_filled(building.version, building.cells[index])) return std::nullopt;
        const auto& c = building.cells[index];
        const std::array<std::int64_t, 3> t{std::int64_t{c.x} + delta[0], std::int64_t{c.y} + delta[1], std::int64_t{c.z} + delta[2]};
        if (t[0] > max_filled_sbb_xz || t[1] >= side || t[2] > max_filled_sbb_xz) return std::nullopt;
        for (std::size_t a = 0; a < 3; ++a) low[a] = std::min(low[a], t[a]);
        targets.push_back(t);
    }
    // Every target must be empty or one of the moving cells.
    for (const auto& t : targets) {
        if (t[0] < 0 || t[1] < 0 || t[2] < 0) continue;  // past the grid's edge: nothing there yet
        const auto* there = sbb_cell_at(building, static_cast<std::uint32_t>(t[0]), static_cast<std::uint32_t>(t[1]), static_cast<std::uint32_t>(t[2]));
        if (there != nullptr && sbb_cell_filled(building.version, *there) &&
            std::ranges::find(cells, static_cast<std::size_t>(there - building.cells.data())) == cells.end()) return std::nullopt;
    }
    if (low != std::array<std::int64_t, 3>{0, 0, 0}) {
        // Grow the grid once for the lowest target; it moves every cell, so the targets too.
        auto copy = building;
        if (!shift_sbb_grid_for_cell(copy, low[0], low[1], low[2])) return std::nullopt;
        for (auto& t : targets) {
            t[0] -= low[0];
            t[1] -= low[1];
            t[2] -= low[2];
            if (t[0] > max_filled_sbb_xz || t[1] >= side || t[2] > max_filled_sbb_xz) return std::nullopt;
        }
        building = std::move(copy);
    }
    std::vector<SbbCell> contents;
    for (const auto index : cells) contents.push_back(building.cells[index]);
    for (const auto index : cells) clear_sbb_cell(building.cells[index]);
    std::vector<std::size_t> moved;
    for (std::size_t i = 0; i < cells.size(); ++i) {
        const auto at = sbb_cell_index_at(building, static_cast<std::uint32_t>(targets[i][0]),
            static_cast<std::uint32_t>(targets[i][1]), static_cast<std::uint32_t>(targets[i][2]));
        auto& target = building.cells[at];
        const auto keep = std::tuple{target.index, target.x, target.y, target.z};
        target = contents[i];
        std::tie(target.index, target.x, target.y, target.z) = keep;
        moved.push_back(at);
    }
    return moved;
}

bool pull_sbb_edge_inward(SbbBuilding& building) {
    std::vector<std::size_t> filled;
    std::array<std::int32_t, 3> delta{};
    for (std::size_t i = 0; i < building.cells.size(); ++i) {
        const auto& cell = building.cells[i];
        if (!cell.occupied) continue;
        filled.push_back(i);
        if (cell.x > max_filled_sbb_xz) delta[0] = -1;
        if (cell.z > max_filled_sbb_xz) delta[2] = -1;
    }
    if (delta == std::array<std::int32_t, 3>{}) return true;
    if ((delta[0] != 0 && building.anchor_x == 0) || (delta[2] != 0 && building.anchor_z == 0)) return false;
    // Both axes in one move: a cell can sit in both last rows. With a first row filled
    // the move would grow the grid, which pushes the edge cells off it, so it refuses.
    if (!move_sbb_cells(building, filled, delta)) return false;
    building.anchor_x -= delta[0] != 0 ? 1U : 0U;
    building.anchor_z -= delta[2] != 0 ? 1U : 0U;
    return true;
}

bool duplicate_sbb_level(SbbBuilding& building, std::uint32_t level) {
    for (const auto& cell : building.cells) {
        if (cell.y >= level && cell.y + 1U >= supported_sbb_grid_side) return false;
    }
    for (auto& cell : building.cells) {
        if (cell.y > level) ++cell.y;
    }
    const bool alpha24 = sbb_is_alpha24(building.version);
    if (alpha24) {
        for (auto& area : building.alpha24_areas) {
            if (area[4] != 0 && area[1] > static_cast<std::int32_t>(level)) ++area[1];
        }
    }
    if (building.anchor_y > level) ++building.anchor_y;
    std::vector<SbbCell> copies;
    for (const auto& cell : building.cells) {
        // The empty cells of an Alpha 24 level keep the walls of its east and south edges.
        if (cell.y == level && (cell.occupied || alpha24)) copies.push_back(cell);
    }
    for (const auto& copy : copies) {
        auto& target = building.cells[sbb_cell_index_at(building, copy.x, level + 1U, copy.z)];
        const auto keep = std::tuple{target.index, target.x, target.y, target.z};
        target = copy;
        std::tie(target.index, target.x, target.y, target.z) = keep;
    }
    return true;
}

namespace {
std::uint32_t sbb_level_count(const SbbBuilding& building) {
    std::uint32_t count = 0;
    for (const auto& cell : building.cells) count = std::max(count, cell.y + 1U);
    return count;
}
} // namespace

bool delete_sbb_level(SbbBuilding& building, std::uint32_t level) {
    const auto count = sbb_level_count(building);
    if (level >= count || count < 2U) return false;
    std::erase_if(building.cells, [level](const SbbCell& cell) { return cell.y == level; });
    for (auto& cell : building.cells) {
        if (cell.y > level) --cell.y;
    }
    for (auto& area : building.alpha24_areas) {
        if (area[4] != 0 && area[1] > static_cast<std::int32_t>(level)) --area[1];
    }
    return true;
}

bool swap_sbb_levels(SbbBuilding& building, std::uint32_t lower) {
    const auto count = sbb_level_count(building);
    if (count < 2U || lower >= count - 1U) return false;
    for (auto& cell : building.cells) {
        if (cell.y == lower) ++cell.y;
        else if (cell.y == lower + 1U) --cell.y;
    }
    for (auto& area : building.alpha24_areas) {
        if (area[4] != 1) continue; // Taller areas cover both levels or more.
        if (area[1] == static_cast<std::int32_t>(lower)) ++area[1];
        else if (area[1] == static_cast<std::int32_t>(lower) + 1) --area[1];
    }
    return true;
}

} // namespace pafta

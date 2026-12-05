// SPDX-License-Identifier: GPL-2.0-only
#include "app_internal.hpp"

#include <imgui.h>
#include <rlImGui.h>

#include <algorithm>
#include <functional>
#include <array>
#include <cfloat>
#include <cstdint>
#include <iomanip>
#include <optional>
#include <sstream>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "ui_text.hpp"

namespace pafta::app_internal {

// A label on the left, in a shared column, for the next widget, so fields line up
// down a panel. The widget takes the rest of the row (give it a "##" id).
void field_label(const char* label) {
    // A label too long for its column gets more of the line, when the line has room.
    const auto shown = tr_text(label);
    const float column = ImGui::GetFontSize() * 7.5F;
    const float needed = ImGui::GetCursorPosX() + ImGui::CalcTextSize(shown.c_str()).x + ImGui::GetStyle().ItemSpacing.x;
    const float most = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x * 0.6F;
    ImGui::AlignTextToFramePadding();
    ::ImGui::TextUnformatted(shown.c_str());
    ImGui::SameLine(std::max(column, std::min(needed, most)));
    ImGui::SetNextItemWidth(-FLT_MIN);
}

void draw_struct_inspector_header(const char* file_type, const char* struct_name, const std::string& record_name) {
    (void)file_type;
    if (ImGui::CollapsingHeader(struct_name, ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextUnformatted(record_name.c_str());
    }
}

bool draw_struct_section(const char* name) {
    return ImGui::CollapsingHeader(name, ImGuiTreeNodeFlags_DefaultOpen);
}

void invalidate_buildblock_preview_scene(EditorProject& project) {
    project.cached_buildblock_preview_index.reset();
}

const BuildblockPreviewScene& buildblock_preview_scene(EditorProject& project, std::size_t index) {
    // Changing the selection rebuilds here; edits go through mark_buildblock_changed.
    if (!project.cached_buildblock_preview_index.has_value() ||
        *project.cached_buildblock_preview_index != index) {
        project.cached_buildblock_preview_scene =
            build_buildblock_preview_scene(project.buildblocks[index].data);
        project.cached_buildblock_preview_index = index;
        }
    return project.cached_buildblock_preview_scene;
}

std::string hex_u32(std::uint32_t value) {
    std::ostringstream stream;
    stream << "0x" << std::uppercase << std::hex << std::setw(8) << std::setfill('0') << value;
    return stream.str();
}

const LoadedAsset<SblTemplate>* find_buildblock_asset(const EditorProject& project, std::string_view name) {
    const auto match = std::ranges::find_if(project.buildblocks, [name](const LoadedAsset<SblTemplate>& asset) {
        return asset.name == name;
    });
    return match == project.buildblocks.end() ? nullptr : &*match;
}

const LoadedAsset<SblTemplate>* buildblock_for_cell(const EditorProject& project, const SbbBuilding& building, const SbbCell& cell) {
    if (cell.interior_block() != 0xffffU || cell.cell_type() >= building.block_names.size()) {
        return nullptr;
    }
    return find_buildblock_asset(project, building.block_names[cell.cell_type()]);
}

// The building's buildblocks as a grid; each tile shows its first four faces.
// Changes `selected` (an index into building.block_names); true when it changed.
bool buildblock_picker(const EditorProject& project, const SbbBuilding& building, std::size_t& selected) {
    if (building.block_names.empty()) {
        ImGui::TextDisabled("(no buildblocks; add one under Buildblocks)");
        return false;
    }
    selected = std::min(selected, building.block_names.size() - 1U);
    GridOptions options{.size = 52.0F, .height = 128.0F};
    options.paint = [&](std::size_t i, ImDrawList* draw_list, ImVec2 min, ImVec2 max) {
        const auto* asset = find_buildblock_asset(project, building.block_names[i]);
        if (asset == nullptr) return;
        const float half = (max.x - min.x - 8.0F) * 0.5F;
        for (std::size_t l = 0; l < std::min<std::size_t>(asset->data.layers.size(), 4U); ++l) {
            draw_buildblock_layer(draw_list, ImVec2(min.x + 4.0F + static_cast<float>(l % 2U) * half, min.y + 4.0F + static_cast<float>(l / 2U) * half),
                half - 1.0F, asset->data.layers[l]);
        }
    };
    const auto picked = asset_grid("buildblock_picker", building.block_names.size(), selected, options,
        [&](std::size_t i) {
            return find_buildblock_asset(project, building.block_names[i]) == nullptr
                ? building.block_names[i] + " (not loaded)" : building.block_names[i];
        },
        [](std::size_t) { return Thumb{}; });
    if (picked) selected = *picked;
    return picked.has_value();
}

// Alpha 24's kinds of openings (an index into alpha24_openings).
void alpha24_opening_picker(std::size_t& kind) {
    kind = std::min<std::size_t>(kind, 3U);
    static constexpr std::array<const char*, 4> names{"Windows", "Window strips", "Glass walls", "Parking gaps"};
    field_label("Openings");
    ImGui::SetNextItemWidth(-FLT_MIN);
    int chosen = static_cast<int>(kind);
    if (ImGui::Combo("##alpha24_openings", &chosen, names.data(), 4)) kind = static_cast<std::size_t>(chosen);
}

// Alpha 24's walls, all kinds at once: a tile sets the wall and its kind together.
void draw_alpha24_wall_panel(EditorUi& ui) {
    constexpr float tile = 46.0F;
    std::string chosen;
    const auto choice = [&](std::uint32_t code, std::optional<std::size_t> kind, const SblLayer& layer, const char* name) {
        const bool selected = ui.paint_code == code && (!kind || ui.block_config.buildblock_index == *kind);
        ImGui::PushID(static_cast<int>(code + 16U * (kind ? *kind + 1U : 0U)));
        const auto at = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##wall", ImVec2(tile, tile))) {
            ui.paint_code = code;
            if (kind) ui.block_config.buildblock_index = *kind;
        }
        draw_buildblock_layer(ImGui::GetWindowDrawList(), at, tile, layer);
        if (selected || ImGui::IsItemHovered()) {
            ImGui::GetWindowDrawList()->AddRect(at, ImVec2(at.x + tile, at.y + tile),
                selected ? IM_COL32(255, 200, 60, 255) : IM_COL32(120, 200, 255, 255), 0.0F, 0, 3.0F);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr(name));
        ImGui::PopID();
        if (selected) chosen = name;
    };
    const auto next = [&] {
        ImGui::SameLine();
        if (ImGui::GetContentRegionAvail().x < tile) ImGui::NewLine();
    };
    const auto& openings = alpha24_openings();
    SblLayer open{};
    open.bounds = {0.0F, 1.0F, 0.0F, 1.0F};
    ImGui::TextDisabled("Walls and doors");
    choice(0U, std::nullopt, open, "No wall");
    next();
    choice(9U, std::nullopt, SblLayer{}, "Solid wall");
    next();
    choice(10U, std::nullopt, openings[0].template_file.layers[8], "Door between rooms");
    next();
    choice(12U, std::nullopt, openings[0].template_file.layers[9], "Door to the outside");
    static constexpr std::array<const char*, 4> titles{"Windows", "Window strips", "Glass walls", "Parking gaps"};
    static constexpr std::array<std::array<const char*, 5>, 4> names{{
        {"Window", "Tall window", "Shop window", "Narrow window", "High window"},
        {"Window", "Strip: first end", "Strip: second end", "Strip: middle", nullptr},
        {"Whole glass", "Glass: first end", "Glass: second end", "Glass with pillars", nullptr},
        {"Gap", "Gap: first end", "Gap: second end", "Way through: first side", "Way through: second side"},
    }};
    for (std::size_t kind = 0; kind < titles.size(); ++kind) {
        ImGui::TextDisabled("%s", tr(titles[kind]));
        for (std::size_t i = 0; i < names[kind].size() && names[kind][i] != nullptr; ++i) {
            if (i != 0U) next();
            choice(static_cast<std::uint32_t>(i + 1U), kind, openings[kind].template_file.layers[i], names[kind][i]);
        }
    }
    if (chosen.empty()) { // A wall this kind does not have.
        ui.paint_code = 9U;
        chosen = "Solid wall";
    }
    ImGui::Text("Chosen: %s", tr(chosen.c_str()));
    ImGui::TextWrapped("Click a wall, or the floor next to a side with no wall. A room has one kind of opening, "
                       "so its other openings take the new kind.");
}

// A building's materials as a grid (a material with no loaded texture shows its name).
// Every material a building can use: the textures, and the names without a texture here
// that some building has (the game has some of its own).
std::vector<std::string> material_choices(const EditorProject& project) {
    std::vector<std::string> names;
    std::set<std::string> seen;
    const auto add = [&](const std::string& name) {
        if (!name.empty() && seen.insert(lower_name(name)).second) names.push_back(name);
    };
    for (const auto& texture : project.textures) add(texture.name);
    add("concrete");
    for (const auto& building : project.buildings) for (const auto& name : building.data.materials) add(name);
    return names;
}

std::size_t material_choice(const std::vector<std::string>& names, const std::string& name) {
    const auto key = lower_name(name);
    return static_cast<std::size_t>(std::ranges::find_if(names, [&](const std::string& n) { return lower_name(n) == key; }) - names.begin());
}

Thumb material_thumb(const EditorProject& project, const std::string& name) {
    const auto* texture = texture_for_material(project, name);
    if (texture == nullptr && lower_name(name) == "concrete") texture = &game_slot0_texture(false);
    return Thumb{texture != nullptr ? texture->id : 0U, false};
}

// A material's picture and name; a click picks another, which the building then has.
std::optional<std::size_t> material_button(EditorProject& project, EditorUi& ui, const std::vector<std::string>& choices,
    const char* label, std::size_t material) {
    const auto& materials = project.buildings[ui.selected_building].data.materials;
    const auto name = material < materials.size() ? materials[material] : std::string{};
    auto chosen = material_choice(choices, name);
    std::optional<std::size_t> picked;
    ImGui::PushID(label);
    if (grid_button("##material", 26.0F, choices.size(), chosen, [&](std::size_t i) { return choices[i]; },
            [&](std::size_t i) { return material_thumb(project, choices[i]); }, tr(label), {.size = 52.0F, .labels = true})) {
        picked = use_building_material(project, ui, choices[chosen]);
    }
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::Text("%s: %s", tr(label), name.c_str());
    ImGui::PopID();
    return picked;
}

// The game's wall colours, as swatches; returns the one clicked. `current` is none
// when the blocks have several.
std::optional<std::uint32_t> alpha24_color_row(const char* label, std::optional<std::uint32_t> current) {
    static constexpr std::pair<std::uint32_t, const char*> colours[] = {{0U, "No colour"}, {1U, "Brown"}, {2U, "Dark"},
        {4U, "Gold"}, {5U, "Blue"}, {6U, "Grey"}, {7U, "Red"}, {8U, "Light"}};
    std::optional<std::uint32_t> picked;
    ImGui::PushID(label);
    ImGui::AlignTextToFramePadding();
    const auto name = std::ranges::find(colours, current.value_or(99U), &std::pair<std::uint32_t, const char*>::first);
    ImGui::TextUnformatted((std::string{tr(label)} + ": " + (name != std::end(colours) ? tr(name->second) : current ? "?" : tr("several"))).c_str());
    const float size = ImGui::GetFrameHeight() * 1.2F;
    for (const auto& [colour, colour_name] : colours) {
        if (colour != 0U) ImGui::SameLine();
        const auto rgb = alpha24_tint_color(colour);
        const bool chosen = current == colour;
        ImGui::PushID(static_cast<int>(colour));
        if (chosen) {
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 3.0F);
            ImGui::PushStyleColor(ImGuiCol_Border, ImGui::GetStyleColorVec4(ImGuiCol_CheckMark));
        }
        if (::ImGui::ColorButton("##colour", ImVec4(rgb[0], rgb[1], rgb[2], 1.0F), ImGuiColorEditFlags_NoTooltip, ImVec2(size, size))) picked = colour;
        if (chosen) {
            ImGui::PopStyleColor();
            ImGui::PopStyleVar();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr(colour_name));
        ImGui::PopID();
    }
    ImGui::PopID();
    return picked;
}

// "Material of each part": one row for each place the piece's faces use. `place`
// says which of the 16 materials (0-7 outside, 8-15 inside) a face place reads, or
// none when it is not set here; `show` gives that material, `set` changes it.
void piece_part_rows(EditorProject& project, EditorUi& ui, const std::vector<std::string>& choices, const std::string& piece,
    const std::function<std::optional<std::size_t>(std::uint32_t)>& place,
    const std::function<std::size_t(std::size_t)>& show, const std::function<void(std::size_t, std::size_t)>& set) {
    const auto slots = piece_material_slots(project, piece);
    if (slots.size() < 2U) return;
    if (!ImGui::TreeNodeEx(tr_label("Material of each part").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) return;
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", tr("Each part of this piece can have its own material."));
    ImGui::PopStyleColor();
    for (const auto slot : slots) {
        const auto material = place(slot);
        const auto label = std::string{tr("Part")} + " " + std::to_string(slot + 1U);
        if (!material) {
            ImGui::TextDisabled("%s: %s", label.c_str(), tr("from the room's outside"));
            continue;
        }
        if (const auto index = material_button(project, ui, choices, label.c_str(), show(*material))) set(*material, *index);
    }
    ImGui::TreePop();
}

std::optional<std::size_t> material_grid(const EditorProject& project, const char* id, const std::vector<std::string>& materials,
    std::size_t selected, float height) {
    return asset_grid(id, materials.size(), selected, {.size = 40.0F, .height = height},
        [&](std::size_t i) { return materials[i].empty() ? "material " + std::to_string(i) : materials[i]; },
        [&](std::size_t i) {
            const auto* texture = texture_for_material(project, materials[i]);
            return Thumb{texture != nullptr ? texture->id : 0U, false};
        });
}

// Each layer that is turned on replaces its own block word and textures. A layer
// that is off leaves the cell's data alone (BuildingTool_WriteCellFromCurrentSelection).
void draw_block_tool_panel(EditorProject& project, EditorUi& ui) {
    ui.selected_building = std::min(ui.selected_building, project.buildings.size() - 1U);
    auto& building = project.buildings[ui.selected_building].data;
    auto& cfg = ui.block_config;

    // What each texture slot paints. The shell's sides use slots 1..4 as S/W/N/E. The
    // room's walls use 1..4 as N/E/S/W, and slot 6 for the frames around openings
    // (add_native_interior_room). Pieces use whatever slots their faces name.
    static constexpr std::array<const char*, 8> exterior_slots{"Bottom", "South", "West", "North", "East", "Top", "Slot 6", "Slot 7"};
    static constexpr std::array<const char*, 8> interior_slots{"Floor material", "North wall", "East wall", "South wall", "West wall", "Ceiling", "Opening frame", "Slot 7"};

    const auto piece_picker = [&](const char* id, std::size_t& block) {
        if (project.blocks.empty()) {
            ImGui::TextDisabled("No blocks loaded.");
            return;
        }
        block = std::min(block, project.blocks.size() - 1U);
        ImGui::Text("Piece: %s", project.blocks[block].name.c_str());
        const bool named = sbb_is_alpha24(building.version);
        const auto picked = asset_grid(id, project.blocks.size(), block, {.size = named ? 72.0F : 48.0F, .height = named ? 260.0F : 132.0F, .labels = named},
            [&](std::size_t i) { return project.blocks[i].name; },
            [&](std::size_t i) {
                const auto* t = block_thumbnail(project, i);
                return Thumb{t != nullptr ? t->texture.id : 0U, true};
            });
        if (picked) block = *picked;
    };
    // Each slot shows its material as a thumbnail; clicking opens a grid of swatches.
    const auto texture_grid = [&](const char* label, std::array<std::size_t, 8>& materials, const std::array<const char*, 8>& names) {
        if (!ImGui::TreeNodeEx(tr_label(label).c_str(), ImGuiTreeNodeFlags_DefaultOpen)) return;
        if (sbb_is_alpha24(building.version)) {
            const auto choices = material_choices(project);
            for (std::size_t slot = 0; slot < materials.size(); ++slot) {
                if (const auto index = material_button(project, ui, choices, names[slot], materials[slot])) materials[slot] = *index;
            }
            if (ImGui::SmallButton("Use the first slot for all")) materials.fill(materials[0]);
            ImGui::TreePop();
            return;
        }
        if (building.materials.empty()) {
            ImGui::TextDisabled("No materials yet. Add some under Materials above.");
            ImGui::TreePop();
            return;
        }
        for (std::size_t slot = 0; slot < materials.size(); ++slot) {
            ImGui::PushID(static_cast<int>(slot));
            materials[slot] = std::min(materials[slot], building.materials.size() - 1U);
            grid_button("##slot", 30.0F, building.materials.size(), materials[slot],
                [&](std::size_t i) { return building.materials[i].empty() ? "material " + std::to_string(i) : building.materials[i]; },
                [&](std::size_t i) {
                    const auto* texture = texture_for_material(project, building.materials[i]);
                    return Thumb{texture != nullptr ? texture->id : 0U, false};
                }, names[slot], {.size = 40.0F});
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(names[slot]);
            if (slot % 2U == 0U) ImGui::SameLine(170.0F);
            ImGui::PopID();
        }
        if (ImGui::SmallButton("Use the first slot for all")) materials.fill(materials[0]);
        ImGui::TreePop();
    };

    const bool alpha24 = sbb_is_alpha24(building.version);
    if (alpha24 && ImGui::CollapsingHeader("What to add", ImGuiTreeNodeFlags_DefaultOpen)) {
        // A new building's blocks start out looking like the ones it has.
        const auto& asset_name = project.buildings[ui.selected_building].name;
        const auto occupied = occupied_cell_indices(building);
        if (ui.alpha24_look_building != asset_name) {
            ui.alpha24_look_building = asset_name;
            set_alpha24_add_kind(cfg, Alpha24Add::Room);
            const auto room = std::ranges::find_if(building.cells, [](const SbbCell& cell) {
                return cell.exterior_block() == 0x40000000U && cell.interior_block() == 0xffffU;
            });
            if (room != building.cells.end()) take_alpha24_look(cfg, *room, building.version);
        }
        const auto kind = alpha24_add_kind(cfg);
        if (ImGui::RadioButton("Room", kind == Alpha24Add::Room)) set_alpha24_add_kind(cfg, Alpha24Add::Room);
        ImGui::SameLine();
        if (ImGui::RadioButton("Solid block", kind == Alpha24Add::Solid)) set_alpha24_add_kind(cfg, Alpha24Add::Solid);
        ImGui::SameLine();
        if (ImGui::RadioButton("Piece", kind == Alpha24Add::Piece)) set_alpha24_add_kind(cfg, Alpha24Add::Piece);
        const auto now = alpha24_add_kind(cfg);
        const auto choices = material_choices(project);
        const auto material_row = [&](const char* label, std::array<std::size_t, 8>& slots, std::size_t first, std::size_t last) {
            if (const auto index = material_button(project, ui, choices, label, slots[first])) {
                for (auto slot = first; slot <= last; ++slot) slots[slot] = *index;
            }
        };
        if (now == Alpha24Add::Room) {
            ImGui::TextWrapped("A room one cell big, with its walls. Drag to make a bigger one.");
            static constexpr std::array<const char*, 5> walls{"Solid wall", "Windows", "Window strips", "Glass walls", "Parking gaps"};
            int wall = cfg.alpha24_plain_walls ? 0 : static_cast<int>(std::min<std::size_t>(cfg.buildblock_index, 3U)) + 1;
            field_label("Outside walls have");
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::Combo("##alpha24_room_walls", &wall, walls.data(), static_cast<int>(walls.size()))) {
                cfg.alpha24_plain_walls = wall == 0;
                if (wall > 0) cfg.buildblock_index = static_cast<std::size_t>(wall - 1);
            }
            ImGui::Checkbox("Join the rooms beside it", &cfg.alpha24_join);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("On: no wall between this room and the ones it touches. Off: a solid wall.\nDoors that are already there stay.");
            ImGui::Checkbox("Has a floor", &cfg.room_floor);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Off: it joins the room below into one tall room.");
        } else if (now == Alpha24Add::Solid) {
            ImGui::TextWrapped("A full block: nobody can get inside.");
        } else if (now == Alpha24Add::Piece) {
            ImGui::TextWrapped("A ready-made shape: stairs, columns, roof edges, signs. Pick one, R turns it, click to place it.");
            bool alone = cfg.exterior && cfg.exterior_piece;
            if (ImGui::RadioButton("Inside the building", !alone)) alone = false;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("With the building's outside around it, like stairs.");
            ImGui::SameLine();
            if (ImGui::RadioButton("In the open", alone)) alone = true;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("With nothing around it, like the edge of a roof.");
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("%s", alone ? tr("Click a face: the piece goes in the cell beside it.")
                : tr("Click a room: the piece goes in it, and the room keeps its walls. Elsewhere it gets a closed block around it."));
            ImGui::PopStyleColor();
            cfg.exterior = true;
            cfg.interior = cfg.interior_piece = !alone;
            cfg.exterior_piece = alone;
            auto& block = alone ? cfg.exterior_piece_block : cfg.interior_piece_block;
            piece_picker("alpha24_piece", block);
            cfg.exterior_piece_block = cfg.interior_piece_block = block;
            if (ImGui::Button(ICON_FA_ROTATE " Turn")) cfg.rotation = (cfg.rotation + 1U) & 3U;
            ImGui::SameLine();
            ImGui::Text("%u degrees", (cfg.rotation & 3U) * 90U);
        } else {
            ImGui::TextWrapped("Set under Advanced.");
        }
        if (now == Alpha24Add::Room || now == Alpha24Add::Solid) {
            if (now == Alpha24Add::Solid) ui.alpha24_texture_part = 0;
            const auto& slots = ui.alpha24_texture_part == 2 ? cfg.interior_textures : cfg.exterior_textures;
            const auto name = slots[1] < building.materials.size() ? building.materials[slots[1]] : std::string{};
            ImGui::TextDisabled("Texture of the new blocks");
            const auto named = [&](const std::array<std::size_t, 8>& of) {
                return of[1] < building.materials.size() ? building.materials[of[1]] : std::string{};
            };
            const auto outside = named(cfg.exterior_textures), inside = named(cfg.interior_textures);
            const bool apart = ui.alpha24_texture_part == 0 && now == Alpha24Add::Room && lower_name(outside) != lower_name(inside);
            if (now == Alpha24Add::Room) {
                // What the picture clicked below changes, and what each part has now.
                const auto part = [&](const char* label, int value, const std::string& has) {
                    if (has.empty()) {
                        if (ImGui::RadioButton(label, ui.alpha24_texture_part == value)) ui.alpha24_texture_part = value;
                        return;
                    }
                    if (::ImGui::RadioButton((std::string{"###part"} + std::to_string(value)).c_str(), ui.alpha24_texture_part == value)) ui.alpha24_texture_part = value;
                    ImGui::SameLine();
                    const auto thumb = material_thumb(project, has);
                    const float size = ImGui::GetFrameHeight();
                    if (thumb.texture != 0U) {
                        ImGui::Image(ImTextureID(thumb.texture), ImVec2(size, size));
                        ImGui::SameLine();
                    }
                    ImGui::AlignTextToFramePadding();
                    ImGui::Text("%s: %s", tr(label), has.c_str());
                    if (ImGui::IsItemClicked()) ui.alpha24_texture_part = value;
                };
                part("Outside and inside together", 0, {});
                part("Outside", 1, outside);
                part("Inside", 2, inside);
                ImGui::TextDisabled(ui.alpha24_texture_part == 0 ? "Click a picture: it goes on both."
                    : ui.alpha24_texture_part == 1 ? "Click a picture: it goes on the outside." : "Click a picture: it goes on the inside.");
            } else {
                ImGui::Text("Chosen: %s", name.c_str());
            }
            if (const auto picked = asset_grid("alpha24_texture", choices.size(), apart ? choices.size() : material_choice(choices, name),
                    {.size = 44.0F, .height = 150.0F}, [&](std::size_t i) { return choices[i]; },
                    [&](std::size_t i) { return material_thumb(project, choices[i]); })) {
                if (const auto index = use_building_material(project, ui, choices[*picked])) {
                    set_alpha24_add_material(cfg, ui.alpha24_texture_part, *index);
                }
            }
            if (const auto colour = alpha24_color_row("Colour of the walls", alpha24_word_color(cfg.alpha24_color))) {
                cfg.alpha24_color = alpha24_color_word(*colour);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("The game tints the walls with one of its colours.");
        }
        if (now == Alpha24Add::Piece) {
            const bool alone = cfg.exterior_piece;
            material_row("Piece material", alone ? cfg.exterior_textures : cfg.interior_textures, 0U, 7U);
            const auto block = alone ? cfg.exterior_piece_block : cfg.interior_piece_block;
            if (block < project.blocks.size()) {
                // Inside, places 0-7 are the cell's inside materials and 8-15 its outside;
                // in the open, a piece reads the outside materials.
                piece_part_rows(project, ui, choices, project.blocks[block].name,
                    [&](std::uint32_t slot) -> std::optional<std::size_t> {
                        if (alone) return std::min(slot, 7U);
                        if (slot < 8U) return 8U + slot;
                        return std::nullopt;
                    },
                    [&](std::size_t material) { return material < 8U ? cfg.exterior_textures[material] : cfg.interior_textures[material - 8U]; },
                    [&](std::size_t material, std::size_t index) {
                        (material < 8U ? cfg.exterior_textures[material] : cfg.interior_textures[material - 8U]) = index;
                    });
            }
        } else if ((now == Alpha24Add::Room || now == Alpha24Add::Solid) && ImGui::TreeNode(tr_label("Look: materials of each part").c_str())) {
            material_row("Outside walls", cfg.exterior_textures, 1U, 4U);
            material_row("Roof", cfg.exterior_textures, 5U, 5U);
            if (now == Alpha24Add::Room) {
                material_row("Inside walls", cfg.interior_textures, 1U, 4U);
                material_row("Floor material", cfg.interior_textures, 0U, 0U);
                material_row("Ceiling", cfg.interior_textures, 5U, 5U);
            }
            ImGui::TreePop();
        }
        if (!occupied.empty() && ui.building_cell_picked) {
            if (ImGui::Button("Copy the selected block's look")) {
                take_alpha24_look(cfg, building.cells[occupied[std::min(ui.selected_building_cell, occupied.size() - 1U)]], building.version);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Its materials, colors, and kind of openings. Pick a block with Select first.");
        }
        if (now == Alpha24Add::Room && ImGui::Button("Change walls and doors")) pick_alpha24_building_tool(ui, alpha24_building_tools[4]);
        if (now == Alpha24Add::Room && ImGui::IsItemHovered()) ImGui::SetTooltip("The Walls tool: put a door, a window, or nothing on one wall.");
        if (now == Alpha24Add::Piece) {
            cfg.apply_to_clicked = false;
        } else {
            ImGui::Checkbox("Replace the block I click", &cfg.apply_to_clicked);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Off: adds a block next to the face you click.");
        }
    }
    // A piece has all it needs above; Advanced would show the same list again.
    const bool piece_kind = alpha24 && alpha24_add_kind(cfg) == Alpha24Add::Piece;
    if (!piece_kind && ImGui::CollapsingHeader(alpha24 ? "Advanced" : "Block to place", alpha24 ? 0 : ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("Exterior", &cfg.exterior);
        ImGui::SameLine(110.0F);
        ImGui::BeginDisabled(!cfg.exterior);
        ImGui::Checkbox("Piece##exterior", &cfg.exterior_piece);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Off: a plain solid block. On: a piece mesh (.sbl).");
        if (cfg.exterior) {
            if (cfg.exterior_piece) piece_picker("exterior_piece", cfg.exterior_piece_block);
            texture_grid("Exterior textures", cfg.exterior_textures, exterior_slots);
        }
        ImGui::EndDisabled();

        ImGui::Checkbox("Interior", &cfg.interior);
        ImGui::SameLine(110.0F);
        ImGui::BeginDisabled(!cfg.interior);
        ImGui::Checkbox("Piece##interior", &cfg.interior_piece);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Off: a room. On: a piece mesh (.sbl) inside the block.");
        if (cfg.interior) {
            if (cfg.interior_piece) {
                piece_picker("interior_piece", cfg.interior_piece_block);
                ImGui::TextWrapped("A piece replaces this cell's room, as in the game: no room walls or floor here. "
                                   "Paint > Wall type can still give its sides walls for the rooms next to it.");
            } else if (sbb_is_alpha24(building.version)) {
                alpha24_opening_picker(cfg.buildblock_index);
            } else if (!building.block_names.empty()) {
                ImGui::TextUnformatted("Room walls from buildblock");
                buildblock_picker(project, building, cfg.buildblock_index);
            }
            if (!cfg.interior_piece) {
                ImGui::Checkbox("Has a floor", &cfg.room_floor);
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Off: the room has no floor and the room below has no ceiling,\n"
                                      "so stacked rooms join into one tall room.");
                }
            }
            texture_grid("Interior textures", cfg.interior_textures, interior_slots);
        }
        ImGui::EndDisabled();

        if ((cfg.exterior && cfg.exterior_piece) || (cfg.interior && cfg.interior_piece)) {
            static constexpr std::array<const char*, 4> rotations{"0\xC2\xB0", "90\xC2\xB0", "180\xC2\xB0", "270\xC2\xB0"};
            int rotation = static_cast<int>(cfg.rotation & 3U);
            field_label("Piece rotation");
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::Combo("##block_rotation", &rotation, rotations.data(), 4)) cfg.rotation = static_cast<std::uint32_t>(rotation);
        }

        ImGui::Spacing();
        ImGui::Checkbox("Change the clicked block", &cfg.apply_to_clicked);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("On: a click writes the enabled layers into the block you click, e.g. to add a room to a shell.\n"
                              "Off: a click adds a block in the empty cell in front of the face.");
        }
        if (cfg.apply_to_clicked && cfg.exterior) {
            ImGui::TextColored(ImVec4(1.0F, 0.8F, 0.2F, 1.0F), "Also replaces the clicked block's shell and its textures.");
            ImGui::TextWrapped("Untick Exterior to change only the inside.");
        }
        if (!cfg.exterior && !cfg.interior) ImGui::TextColored(ImVec4(1.0F, 0.8F, 0.2F, 1.0F), "Tick Exterior or Interior to place.");
    }
}

// A building's material list, and adding to it.
void draw_building_materials(EditorProject& project, EditorUi& ui, SbbBuilding& building, bool open) {
    if (ImGui::CollapsingHeader("Materials", open ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
        ImGui::TextDisabled("Ctrl/Cmd-click to select several materials.");
        if (ImGui::BeginListBox("##materials", ImVec2(-FLT_MIN, 150))) {
            for (std::size_t i = 0; i < building.materials.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                const auto* tex = texture_for_material(project, building.materials[i]);
                if (tex != nullptr && tex->id != 0U) rlImGuiImageSize(tex, 22, 22);
                else ImGui::Dummy(ImVec2(22.0F, 22.0F));
                ImGui::SameLine();
                const auto it = std::find(ui.selected_materials.begin(), ui.selected_materials.end(), i);
                const auto label = std::to_string(i) + "  " + building.materials[i] + (tex == nullptr ? "  (no texture)" : "");
                if (ImGui::Selectable(label.c_str(), it != ui.selected_materials.end(), 0, ImVec2(0.0F, 22.0F))) {
                    if (!ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeySuper) ui.selected_materials = {i};
                    else if (it == ui.selected_materials.end()) ui.selected_materials.push_back(i);
                    else ui.selected_materials.erase(it);
                    ui.paint_material_index = i;
                }
                ImGui::PopID();
            }
            ImGui::EndListBox();
        }
        // Add: click a texture, or type a name that isn't loaded and press Enter.
        const auto add_material = [&](const std::string& material) {
            if (material.empty() || building.materials.size() >= 1024) return;
            const auto key = lower_name(material);
            if (std::ranges::none_of(building.materials, [&](const std::string& m) { return lower_name(m) == key; })) {
                building.materials.push_back(material);
                mark_building_changed(project, ui);
            }
        };
        if (ImGui::CollapsingHeader("Add material", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##add_material_search", ICON_FA_MAGNIFYING_GLASS " Search or type a name", ui.new_material_name.data(),
                ui.new_material_name.size());
            const auto picked = asset_grid("add_material", project.textures.size(), project.textures.size(),
                {.size = 36.0F, .height = 120.0F, .search = &ui.new_material_name},
                [&](std::size_t i) { return project.textures[i].name; },
                [&](std::size_t i) { return Thumb{project.textures[i].texture.id, false}; });
            if (picked) add_material(project.textures[*picked].name);
            ImGui::BeginDisabled(ui.new_material_name[0] == '\0' || building.materials.size() >= 1024);
            if (ImGui::Button("Add typed name")) {
                add_material(ui.new_material_name.data());
                ui.new_material_name.fill(0);
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Adds the search text as a material name, for a texture that is not loaded here.");
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(ui.selected_materials.empty());
            if (ImGui::Button("Remove selected")) {
                // Material indices are in both texture sets, so renumber them together.
                // A removed material becomes the format's 0xffff missing-texture slot.
                std::vector<std::uint16_t> remap(building.materials.size(), 0xffffU);
                std::vector<std::string> kept;
                for (std::size_t i = 0; i < building.materials.size(); ++i) {
                    if (std::find(ui.selected_materials.begin(), ui.selected_materials.end(), i) == ui.selected_materials.end()) {
                        remap[i] = static_cast<std::uint16_t>(kept.size());
                        kept.push_back(building.materials[i]);
                    }
                }
                for (auto& cell : building.cells) {
                    for (const auto base : {0U, 8U}) for (std::size_t face = 0; face < 8; ++face) {
                        auto& value = cell.shorts[base + face];
                        if (value < remap.size()) value = remap[value];
                    }
                }
                building.materials = std::move(kept);
                ui.selected_materials.clear();
                ui.paint_material_index = 0;
                ui.block_config.exterior_textures.fill(0);
                ui.block_config.interior_textures.fill(0);
                mark_building_changed(project, ui);
            }
            ImGui::EndDisabled();
        }
    }
}

// One of a building's name lists, and adding to it from `library`.
void draw_building_names(EditorProject& project, EditorUi& ui, SbbBuilding& building, const char* header, std::vector<std::string>& names,
    const std::vector<std::string>& library, bool removable) {
        if (!ImGui::CollapsingHeader(header)) return;
        ImGui::PushID(header);
        if (names.empty()) ImGui::TextDisabled("None yet. Add one below.");
        for (std::size_t i = 0; i < names.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            ImGui::Text("%zu  %s", i, names[i].c_str());
            if (removable) {
                const bool used = std::ranges::any_of(building.cells, [&](const SbbCell& c) { return c.occupied && c.cell_type() == i; });
                ImGui::SameLine();
                ImGui::BeginDisabled(used);
                if (ImGui::SmallButton(ICON_FA_XMARK)) {
                    names.erase(names.begin() + static_cast<std::ptrdiff_t>(i));
                    for (auto& c : building.cells) if (c.cell_type() > i) --c.cell_type();
                    mark_building_changed(project, ui);
                    ImGui::EndDisabled();
                    ImGui::PopID();
                    break;
                }
                ImGui::EndDisabled();
                if (used && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("In use by blocks");
            }
            ImGui::PopID();
        }
        // Add: pick one from the map's library (the same grid as everywhere else).
        if (library.empty()) {
            ImGui::TextDisabled("Nothing to add.");
        } else {
            ImGui::TextUnformatted("Add:");
            ImGui::SameLine();
            std::size_t add = library.size();
            if (grid_button("##add", 22.0F, library.size(), add, [&](std::size_t i) { return library[i]; },
                    [](std::size_t) { return Thumb{}; }, "Add")) {
                if (std::ranges::find(names, library[add]) == names.end()) {
                    names.push_back(library[add]);
                    mark_building_changed(project, ui);
                }
                    }
        }
        ImGui::PopID();
                               }

// Alpha 24's floors: a click shows one, and the buttons copy, move, and delete it.
void draw_alpha24_floors(EditorProject& project, EditorUi& ui, SbbBuilding& building, std::string& status) {
    if (!ImGui::CollapsingHeader("Floors", ImGuiTreeNodeFlags_DefaultOpen)) return;
    const int count = std::max(1, static_cast<int>(building.size_z));
    const bool adding = ui.building_tool == BuildingTool::PlaceBlock && ui.building_level_locked &&
        !ui.building_view_floor_only && ui.building_view_floor == count;
    const bool on_level = ui.building_tool == BuildingTool::PlaceBlock && ui.building_level_locked;
    if (ImGui::Selectable(ICON_FA_BUILDING " Whole building", !ui.building_view_floor_only && !on_level)) {
        ui.building_view_floor_only = ui.building_hide_roofs = ui.building_level_locked = false;
        project.building_floor_preview_dirty = true;
    }
    ImGui::Checkbox("See the floor below", &ui.building_show_below);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Lines over the floor you edit show the one under it.\nOrange: walls. Blue: windows. Green: doors. Purple: pieces. Grey: solid blocks.");
    std::optional<std::uint32_t> copy, remove, raise, lower;
    const float row = ImGui::GetFrameHeightWithSpacing();
    if (ImGui::BeginChild("##floors", ImVec2(0.0F, row * static_cast<float>(std::min(count, 8)) + 4.0F))) {
        const float small = ImGui::GetFrameHeight();
        const float gap = ImGui::GetStyle().ItemSpacing.x;
        for (int i = count - 1; i >= 0; --i) { // The top floor first, as they stand.
            ImGui::PushID(i);
            char label[64];
            std::snprintf(label, sizeof(label), tr(i == 0 ? "Floor 0 (ground)" : "Floor %d"), i);
            const auto level = static_cast<std::uint32_t>(i);
            const bool shown = (ui.building_view_floor_only || on_level) && ui.building_view_floor == i;
            ImGui::AlignTextToFramePadding();
            if (::ImGui::Selectable((std::string{label} + "###floor").c_str(), shown, 0,
                    ImVec2(ImGui::GetContentRegionAvail().x - (small + gap) * 2.0F, 0.0F))) {
                show_alpha24_floor(project, ui, i);
            }
            static int last_shown = -1; // Scroll to the floor when a key or the toolbar changes it.
            if (shown && last_shown != i) {
                last_shown = i;
                ImGui::SetScrollHereY(0.5F);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Click to edit this floor. Right-click to move it."));
            if (ImGui::BeginPopupContextItem("##floor_menu")) {
                if (ImGui::MenuItem(ICON_FA_ARROW_UP " Move this floor up", nullptr, false, i + 1 < count)) raise = level;
                if (ImGui::MenuItem(ICON_FA_ARROW_DOWN " Move this floor down", nullptr, false, i > 0)) lower = level;
                ImGui::EndPopup();
            }
            const auto button = [&](const char* icon, const char* tip, bool enabled) {
                ImGui::SameLine();
                ImGui::BeginDisabled(!enabled);
                const bool pressed = ImGui::Button(icon, ImVec2(small, small));
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr(tip));
                return pressed;
            };
            if (button(ICON_FA_CLONE, "Copy this floor above itself; the floors above move up", count < 63)) copy = level;
            if (button(ICON_FA_TRASH, "Delete this floor; the floors above move down. Ctrl+Z brings it back.", count > 1)) remove = level;
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::BeginDisabled(count >= 63);
    if (ImGui::Button(ICON_FA_PLUS " New floor on top")) {
        ui.building_tool = BuildingTool::PlaceBlock;
        ui.building_view_floor_only = false;
        ui.building_level_locked = true;
        ui.building_view_floor = count;
        project.building_floor_preview_dirty = true;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add blocks on the level above the top floor.\nThe floor exists once it has a block.");
    if (adding) ImGui::TextWrapped("Click over the building to add the new floor's blocks.");
    // One change at a time, after the list: these change the cells.
    if (copy) duplicate_building_floor(project, ui, *copy, status);
    else if (remove) delete_building_floor(project, ui, *remove, status);
    else if (raise) move_building_floor(project, ui, *raise, true, status);
    else if (lower) move_building_floor(project, ui, *lower, false, status);
    if (copy) show_alpha24_floor(project, ui, static_cast<int>(*copy) + 1);
    else if (remove) show_alpha24_floor(project, ui, std::max(0, static_cast<int>(*remove) - 1));
    else if (raise) show_alpha24_floor(project, ui, static_cast<int>(*raise) + 1);
    else if (lower) show_alpha24_floor(project, ui, static_cast<int>(*lower) - 1);
}

// The materials a building uses. New ones come from Paint and from Add's look.
void draw_alpha24_materials(EditorProject& project, EditorUi& ui, SbbBuilding& building) {
    if (!ImGui::CollapsingHeader("Materials this building uses")) return;
    ImGui::TextWrapped("Click a picture to swap that material in the whole building. To change one wall, use Paint.");
    const auto uses = building_material_uses(building);
    const auto names = material_choices(project);
    std::optional<std::pair<std::size_t, std::size_t>> swap;
    for (std::size_t i = 0; i < building.materials.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        auto chosen = material_choice(names, building.materials[i]);
        if (grid_button("##swap", 32.0F, names.size(), chosen, [&](std::size_t n) { return names[n]; },
                [&](std::size_t n) { return material_thumb(project, names[n]); }, tr("Swap"), {.size = 52.0F, .labels = true})) {
            swap = {i, chosen};
        }
        ImGui::SameLine();
        ImGui::BeginGroup();
        ::ImGui::TextUnformatted(building.materials[i].c_str());
        if (uses[i] == 0U) ImGui::TextDisabled("Not used");
        else ImGui::TextDisabled("On %zu faces", uses[i]);
        ImGui::EndGroup();
        ImGui::PopID();
    }
    if (swap) {
        swap_building_material(project, ui, swap->first, names[swap->second]);
    } else if (std::ranges::find(uses, 0U) != uses.end() && ImGui::Button("Remove the ones not used")) {
        remove_unused_materials(project, ui);
    }
}

// The Alpha 24 building panel: the floors, what the current tool needs, and, closed,
// what belongs to the whole building.
void draw_alpha24_building_inspector(EditorProject& project, EditorUi& ui, std::string& status) {
    auto& asset = project.buildings[ui.selected_building];
    auto& building = asset.data;
    std::optional<std::size_t> picked;
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##alpha24_building", (std::string{ICON_FA_BUILDING " "} + asset.name).c_str(), ImGuiComboFlags_HeightLarge)) {
        for (std::size_t i = 0; i < project.buildings.size(); ++i) {
            const bool current = i == ui.selected_building;
            ImGui::PushID(static_cast<int>(i));
            if (::ImGui::Selectable(project.buildings[i].name.c_str(), current) && !current) picked = i;
            if (current && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY();
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Edit which building");
    if (picked) {
        edit_building(project, ui, *picked);
        project.building_floor_preview_dirty = true;
        return;
    }
    ImGui::TextDisabled("%u x %u, %s: %u", building.size_x, building.size_y, tr("Floors"), building.size_z);
    draw_alpha24_floors(project, ui, building, status);

    const auto occupied = occupied_cell_indices(building);
    const bool edge = std::ranges::any_of(occupied, [&](std::size_t i) {
        return building.cells[i].x > max_filled_sbb_xz || building.cells[i].z > max_filled_sbb_xz;
    });
    if (edge) ImGui::TextColored(ImVec4(1.0F, 0.55F, 0.45F, 1.0F), "Blocks in row 63 are lost in the game. Move them.");

    switch (ui.building_tool) {
        case BuildingTool::Select:
        case BuildingTool::Move:
            if (!occupied.empty() && !ui.building_cell_picked) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                ImGui::TextWrapped("Nothing selected. Click a block; Shift+click or drag a box for more. Esc selects nothing.");
                ImGui::PopStyleColor();
            }
            if (!occupied.empty() && ui.building_cell_picked && ImGui::CollapsingHeader("Selected block", ImGuiTreeNodeFlags_DefaultOpen)) {
                auto& cell = building.cells[occupied[std::min(ui.selected_building_cell, occupied.size() - 1U)]];
                ImGui::TextUnformatted(building_cell_label(building, cell).c_str());
                ImGui::TextDisabled("Cell %u, %u on floor %u", cell.x, cell.z, cell.y);
                if (const auto count = selected_building_cells(project, ui).size(); count > 1U) {
                    ImGui::TextDisabled("%zu blocks selected", count);
                }
                ImGui::TextWrapped("The arrow keys and Page Up/Down move it. Delete removes it.");
                for (const auto word : {cell.exterior_block(), cell.interior_block()}) {
                    if ((word & 0xe0000000U) != 0x80000000U) continue;
                    if (ImGui::Button(ICON_FA_ROTATE " Turn the piece")) turn_selected_pieces(project, ui, 1U);
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("R turns it too, Shift+R the other way.");
                    ImGui::SameLine();
                    ImGui::Text("%u degrees", ((word >> 24U) & 3U) * 90U);
                    break;
                }
                if (cell.interior_block() == 0xffffU) {
                    bool floor = (cell.placed_flag() & 1U) != 0U;
                    if (ImGui::Checkbox("Room floor", &floor)) {
                        cell.placed_flag() = floor ? (cell.placed_flag() | 1U) : (cell.placed_flag() & ~1U);
                        refresh_sbb_cell_payloads(cell);
                        mark_building_changed(project, ui);
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Off: this room and the one below join into one tall room.");
                }
                ImGui::Spacing();
                ImGui::TextDisabled("Materials of the selected blocks");
                const auto choices = material_choices(project);
                const bool shell = cell.exterior_block() != 0U, room = cell.interior_block() == 0xffffU;
                const auto row = [&](const char* label, std::size_t first, std::size_t last, std::size_t shown) {
                    if (const auto index = material_button(project, ui, choices, label, cell.shorts[shown])) {
                        set_selected_material(project, ui, first, last, *index);
                    }
                };
                row("All of the block", 0U, 15U, shell ? 1U : 9U);
                if (shell && (cell.exterior_block() & 0x80000000U) == 0U) {
                    row("Outside walls", 1U, 4U, 1U);
                    row("Roof", 5U, 5U, 5U);
                }
                if (room) {
                    row("Inside walls", 9U, 12U, 9U);
                    row("Floor material", 8U, 8U, 8U);
                    row("Ceiling", 13U, 13U, 13U);
                    row("Opening frame", 14U, 14U, 14U);
                }
                // A piece: all of it, then each part it has.
                for (const auto word : {cell.interior_block(), cell.exterior_block()}) {
                    if (room || (word & 0xe0000000U) != 0x80000000U) continue;
                    const bool inside = word == cell.interior_block() && cell.interior_block() != 0U;
                    const auto first = inside ? 8U : 0U;
                    row("Piece material", first, first + 7U, first);
                    const auto name = (word & 0x3ffU) < building.piece_names.size() ? building.piece_names[word & 0x3ffU] : std::string{};
                    piece_part_rows(project, ui, choices, name,
                        [&](std::uint32_t slot) -> std::optional<std::size_t> {
                            if (!inside) return std::min(slot, 7U);
                            return slot < 8U ? 8U + slot : slot - 8U;
                        },
                        [&](std::size_t material) { return static_cast<std::size_t>(cell.shorts[material]); },
                        [&](std::size_t material, std::size_t index) { set_selected_material(project, ui, material, material, index); });
                    break;
                }
                if (sbb_is_alpha24(building.version) && (shell || room)) {
                    std::optional<std::uint32_t> shown = building.version < 8U ? 0U : alpha24_word_color(cell.alpha24[1]).value_or(99U);
                    for (const auto index : selected_building_cells(project, ui)) {
                        const auto other = building.version < 8U ? 0U : alpha24_word_color(building.cells[index].alpha24[1]).value_or(99U);
                        if (other != shown) shown.reset();
                    }
                    if (shown == 99U) shown.reset();
                    if (const auto colour = alpha24_color_row("Colour of the walls", shown)) set_selected_color(project, ui, *colour);
                }
            }
            break;
        case BuildingTool::PlaceBlock: draw_block_tool_panel(project, ui); break;
        case BuildingTool::Erase: ImGui::TextWrapped("Click or drag over blocks to remove them. With one floor shown, only its blocks are removed."); break;
        case BuildingTool::PaintTexture:
            if (ui.paint_side_code) {
                if (ImGui::CollapsingHeader("Walls", ImGuiTreeNodeFlags_DefaultOpen)) draw_alpha24_wall_panel(ui);
            } else if (ImGui::CollapsingHeader("Paint", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (sbb_is_alpha24(building.version)) {
                    if (ImGui::RadioButton("Texture", !ui.paint_colour)) ui.paint_colour = false;
                    ImGui::SameLine();
                    if (ImGui::RadioButton("Colour", ui.paint_colour)) ui.paint_colour = true;
                }
                if (ui.paint_colour && sbb_is_alpha24(building.version)) {
                    ImGui::TextWrapped("Pick a colour, then click walls. A click on a floor or a roof colours all the block's walls.");
                    if (const auto colour = alpha24_color_row("Colour of the walls", ui.paint_colour_index)) ui.paint_colour_index = *colour;
                    break;
                }
                ImGui::TextWrapped("Pick a material, then click faces.");
                const auto names = material_choices(project);
                const auto chosen = ui.paint_material_index < building.materials.size() ? building.materials[ui.paint_material_index] : std::string{};
                ImGui::Text("Chosen: %s", chosen.c_str());
                if (const auto picked = asset_grid("paint_material", names.size(), material_choice(names, chosen),
                        {.size = 52.0F, .height = 300.0F, .labels = true}, [&](std::size_t i) { return names[i]; },
                        [&](std::size_t i) { return material_thumb(project, names[i]); })) {
                    if (const auto index = use_building_material(project, ui, names[*picked])) ui.paint_material_index = *index;
                    else status = "this building already has 256 materials";
                }
            }
            break;
        default: break;
    }

    ImGui::Spacing();
    ImGui::Separator();
    if (ImGui::CollapsingHeader("Building name")) {
        std::array<char, 52> name{};
        std::copy_n(asset.name.data(), std::min(asset.name.size(), name.size() - 1), name.data());
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputText("##asset_name", name.data(), name.size(), ImGuiInputTextFlags_EnterReturnsTrue)) {
            rename_building(project, ui, name.data(), status);
        }
        ImGui::TextDisabled("Press Enter to rename it and all its copies.");
    }
    draw_alpha24_materials(project, ui, building);
}

void draw_building_inspector(EditorProject& project, EditorUi& ui, std::string& status) {
    if (project.buildings.empty()) return;
    ui.selected_building = std::min(ui.selected_building, project.buildings.size() - 1U);
    auto& asset = project.buildings[ui.selected_building];
    auto& building = asset.data;
    if (ui.material_selection_building != ui.selected_building) {
        ui.selected_materials.clear();
        ui.material_selection_building = ui.selected_building;
    }
    if (alpha24_building_mode(project, ui)) {
        draw_alpha24_building_inspector(project, ui, status);
        return;
    }
    // Placements and archive entries use the asset name. The name in the SBB header is
    // stored separately, and changing it doesn't rename those references.
    std::array<char, 52> asset_name{};
    std::copy_n(asset.name.data(), std::min(asset.name.size(), asset_name.size() - 1), asset_name.data());
    field_label("Name");
    if (ImGui::InputText("##asset_name", asset_name.data(), asset_name.size(), ImGuiInputTextFlags_EnterReturnsTrue)) {
        rename_building(project, ui, asset_name.data(), status);
    }
    if (ImGui::IsItemActive()) ImGui::TextDisabled("Press Enter to rename. Every placement of it is renamed too.");
    std::array<char, 64> name{};
    std::copy_n(building.name.data(), std::min(building.name.size(), name.size() - 1), name.data());
    field_label("Name in file");
    if (ImGui::InputTextWithHint("##name_in_file", "(blank)", name.data(), name.size())) {
        building.name = name.data();
        mark_building_changed(project, ui);
    }
    ImGui::Text("Size: %u x %u x %u", building.size_x, building.size_z, building.size_y);
    ImGui::TextDisabled("Size follows blocks. Materials: %zu", building.materials.size());
    if (!sbb_is_alpha24(building.version)) {
        if (ImGui::Button("Move anchor")) ui.building_tool = BuildingTool::Anchor;
        ImGui::SameLine();
    }
    if (ImGui::Button("Anchor at origin")) {
        building.anchor_x = building.anchor_y = building.anchor_z = 0;
        mark_building_changed(project, ui);
    }
    if (ui.building_tool == BuildingTool::Anchor)
        ImGui::TextWrapped("Drag an anchor arrow. The anchor snaps to whole cells.");
    draw_building_materials(project, ui, building, true);
    // The buildblocks (cell_type) and piece meshes (piece words) this building can use.
    // Entries are used by index, so only a buildblock nothing uses can be removed, and
    // pieces can only be added.
    std::vector<std::string> buildblock_library;
    for (const auto& asset : project.buildblocks) buildblock_library.push_back(asset.name);
    if (!sbb_is_alpha24(building.version)) draw_building_names(project, ui, building, "Buildblocks", building.block_names, buildblock_library, true);
    draw_building_names(project, ui, building, "Pieces", building.piece_names, block_names(project), false);

    if (!sbb_is_alpha24(building.version) && ImGui::CollapsingHeader("Item sets", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextDisabled("Names stored in this building. The game reads definitions from data/itemset/*.sis.");
        // Removing a name clears the blocks that place it and renumbers the blocks that
        // place a later name, since blocks store the name's position in this list.
        const auto remove_item_set = [&](std::size_t index) {
            for (auto& cell : building.cells) {
                if (!is_sbb_item_set_payload(cell.item_set_index)) continue;
                const auto used = sbb_item_set_name_index(cell.item_set_index);
                if (used == index) cell.item_set_index = 0U;
                else if (used > index) cell.item_set_index = (cell.item_set_index & ~0x3ffU) | (used - 1U);
                else continue;
                refresh_sbb_cell_payloads(cell);
            }
            building.item_set_names.erase(building.item_set_names.begin() + static_cast<std::ptrdiff_t>(index));
            if (ui.selected_item_set >= index && ui.selected_item_set > 0U) --ui.selected_item_set;
            mark_building_changed(project, ui);
        };
        std::optional<std::size_t> remove;
        for (std::size_t i = 0; i < building.item_set_names.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            const auto uses = static_cast<std::size_t>(std::ranges::count_if(building.cells, [&](const SbbCell& cell) {
                return cell.occupied && is_sbb_item_set_payload(cell.item_set_index) && sbb_item_set_name_index(cell.item_set_index) == i;
            }));
            const auto label = std::to_string(i) + "  " + building.item_set_names[i] + (uses ? "  (" + std::to_string(uses) + " placed)" : "");
            // A small preview of the set; hover the row for a bigger one.
            const float thumb = ImGui::GetFrameHeight() * 1.4F;
            const auto* preview = item_set_thumbnail(project, building.item_set_names[i]);
            if (preview != nullptr) {
                ImGui::Image(ImTextureID(preview->texture.id), ImVec2(thumb, thumb), ImVec2(0.0F, 1.0F), ImVec2(1.0F, 0.0F));
            } else {
                ImGui::Dummy(ImVec2(thumb, thumb));
            }
            ImGui::SameLine();
            if (ImGui::Selectable(label.c_str(), ui.selected_item_set == i, ImGuiSelectableFlags_AllowOverlap, ImVec2(0.0F, thumb))) ui.selected_item_set = i;
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
                ImGui::BeginTooltip();
                ImGui::TextUnformatted(building.item_set_names[i].c_str());
                if (preview != nullptr) {
                    ImGui::Image(ImTextureID(preview->texture.id), ImVec2(192.0F, 192.0F), ImVec2(0.0F, 1.0F), ImVec2(1.0F, 0.0F));
                } else {
                    ImGui::TextDisabled("No %s.sis found next to the map, so no preview", building.item_set_names[i].c_str());
                }
                ImGui::EndTooltip();
            }
            if (ImGui::BeginPopupContextItem("##item_set_menu")) {
                if (ImGui::MenuItem(ICON_FA_OBJECT_GROUP " Place this set")) {
                    ui.selected_item_set = i;
                    ui.clear_item_set = false;
                    ui.building_tool = BuildingTool::ItemSet;
                }
                if (ImGui::MenuItem(ICON_FA_TRASH " Remove")) remove = i;
                ImGui::EndPopup();
            }
            ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight());
            if (ImGui::SmallButton(ICON_FA_XMARK)) remove = i;
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip(uses ? "Remove this set and clear the %zu blocks that place it" : "Remove this set", uses);
            }
            ImGui::PopID();
        }
        if (remove) remove_item_set(*remove);
        const auto add_name = [&](std::string_view name) {
            if (lower_name(name).ends_with(".sis")) name.remove_suffix(4);
            if (name.empty() || name.size() > 63U || name == "." || name == ".." ||
                name.find_first_of("/\\:") != std::string_view::npos) {
                status = "An item-set name needs 1-63 bytes and no / \\ or :";
                return false;
                }
            const auto found = std::ranges::find_if(building.item_set_names, [&](const std::string& existing) {
                return lower_name(existing) == lower_name(name);
            });
            if (found != building.item_set_names.end()) {
                ui.selected_item_set = static_cast<std::size_t>(found - building.item_set_names.begin());
                return true;
            }
            if (building.item_set_names.size() >= 1024U) {
                status = "A building can have at most 1024 item-set names";
                return false;
            }
            building.item_set_names.emplace_back(name);
            ui.selected_item_set = building.item_set_names.size() - 1U;
            mark_building_changed(project, ui);
            return true;
        };
        if (ImGui::CollapsingHeader("Add item set", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (project.item_set_catalog.empty()) {
                ImGui::TextDisabled("No local .sis files found. Enter a name below.");
            } else {
                // Every .sis found, as previews; click one to add it to this building.
                const auto picked = asset_grid("item_set_catalog", project.item_set_catalog.size(),
                    project.item_set_catalog.size(), {.size = 56.0F, .height = 150.0F},
                    [&](std::size_t i) { return project.item_set_catalog[i]; },
                    [&](std::size_t i) {
                        const auto* t = item_set_thumbnail(project, project.item_set_catalog[i]);
                        return Thumb{t != nullptr ? t->texture.id : 0U, true};
                    });
                if (picked && building.item_set_names.size() < 1024U) add_name(project.item_set_catalog[*picked]);
            }
            ImGui::InputTextWithHint("##new_item_set_name", "Other item-set name", ui.new_item_set_name.data(), ui.new_item_set_name.size());
            ImGui::SameLine();
            ImGui::BeginDisabled(ui.new_item_set_name[0] == '\0' || building.item_set_names.size() >= 1024U);
            if (ImGui::Button("Add##typed_item_set") && add_name(ui.new_item_set_name.data())) ui.new_item_set_name.fill(0);
            ImGui::EndDisabled();
        }
    }

    if (ui.building_tool == BuildingTool::ItemSet) {
        if (ImGui::CollapsingHeader("Place item set", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::RadioButton("Place", !ui.clear_item_set)) ui.clear_item_set = false;
            ImGui::SameLine();
            if (ImGui::RadioButton("Clear", ui.clear_item_set)) ui.clear_item_set = true;
            if (!ui.clear_item_set) {
                const auto picked = asset_grid("item_set_to_place", building.item_set_names.size(),
                    ui.selected_item_set, {.size = 56.0F, .height = 150.0F},
                    [&](std::size_t i) { return building.item_set_names[i]; },
                    [&](std::size_t i) {
                        const auto* t = item_set_thumbnail(project, building.item_set_names[i]);
                        return Thumb{t != nullptr ? t->texture.id : 0U, true};
                    });
                if (picked) ui.selected_item_set = *picked;
                static constexpr std::array<const char*, 4> rotations{"0\xC2\xB0", "90\xC2\xB0", "180\xC2\xB0", "270\xC2\xB0"};
                int rotation = static_cast<int>(ui.item_set_rotation & 3U);
                field_label("Rotation");
                if (ImGui::Combo("##item_set_rotation", &rotation, rotations.data(), 4)) ui.item_set_rotation = static_cast<std::uint32_t>(rotation);
            }
            ImGui::TextWrapped("Click a block to %s its item set. Yellow markers show placed sets.", ui.clear_item_set ? "clear" : "place");
        }
    }

    const auto occupied = occupied_cell_indices(building);
    // The game drops the last X/Z row when it turns a building (native_rotation_drops_cell).
    const auto edge_blocks = std::ranges::count_if(occupied, [&](std::size_t i) {
        return building.cells[i].x > max_filled_sbb_xz || building.cells[i].z > max_filled_sbb_xz;
    });
    bool fix_edge = false;
    if (edge_blocks > 0) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0F, 0.55F, 0.45F, 1.0F));
        ImGui::TextWrapped("%td block(s) sit in the last X or Z row (63): the game drops them when the building "
                           "is turned.", edge_blocks);
        ImGui::PopStyleColor();
        fix_edge = ImGui::Button(ICON_FA_WRENCH " Fix");
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Moves the building one row inward and keeps it in place in the city.\n"
                              "If the first row is used too, selects the blocks to move or delete instead.");
        }
    }
    // Run after the panel stops using `cell`: duplicating can grow building.cells.
    std::optional<std::uint32_t> duplicate_level, delete_level, raise_level, lower_level;
    if (!occupied.empty() && ui.building_cell_picked) {
        auto& cell = building.cells[occupied[std::min(ui.selected_building_cell, occupied.size() - 1U)]];
        if (ImGui::CollapsingHeader("Selected block", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::TextUnformatted(building_cell_label(building, cell).c_str());
            ImGui::Text("Cell %u, %u, %u", cell.x, cell.y, cell.z);
            if (const auto count = selected_building_cells(project, ui).size(); count > 1U) {
                ImGui::TextDisabled("%zu blocks selected (arrows move them, Delete removes them)", count);
            }
            if (ImGui::Button(ICON_FA_CLONE " Duplicate this floor")) duplicate_level = cell.y;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Copies floor %u above itself; the floors above move up one.", cell.y);
            if (sbb_is_alpha24(building.version)) {
                if (ImGui::Button(ICON_FA_ARROW_UP " Floor up")) raise_level = cell.y;
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Swaps floor %u with the one above.", cell.y);
                ImGui::SameLine();
                if (ImGui::Button(ICON_FA_ARROW_DOWN " Floor down")) lower_level = cell.y;
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Swaps floor %u with the one below.", cell.y);
                if (ImGui::Button(ICON_FA_TRASH " Delete this floor")) delete_level = cell.y;
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Removes floor %u; the floors above move down one. Ctrl+Z brings it back.", cell.y);
            }
            if (cell.interior_block() == 0xffffU) {
                bool floor = (cell.placed_flag() & 1U) != 0U;
                if (ImGui::Checkbox("Room floor", &floor)) {
                    cell.placed_flag() = floor ? (cell.placed_flag() | 1U) : (cell.placed_flag() & ~1U);
                    refresh_sbb_cell_payloads(cell);
                    mark_building_changed(project, ui);
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Off: no floor here and no ceiling on the room below,\n"
                                      "so the two rooms join into one tall room.");
                }
            }
            if (cell.item_set_index != 0U) {
                if (is_sbb_item_set_payload(cell.item_set_index) &&
                    sbb_item_set_name_index(cell.item_set_index) < building.item_set_names.size()) {
                    const auto name_index = sbb_item_set_name_index(cell.item_set_index);
                    ImGui::Text("Selected block item set: %s (%u\xC2\xB0)",
                        building.item_set_names[name_index].c_str(),
                        sbb_item_set_rotation(cell.item_set_index) * 90U);
                    if (ImGui::SmallButton("Use selected block's item set")) {
                        ui.selected_item_set = name_index;
                        ui.item_set_rotation = sbb_item_set_rotation(cell.item_set_index);
                        ui.clear_item_set = false;
                        ui.building_tool = BuildingTool::ItemSet;
                    }
                    } else {
                    ImGui::Text("Selected block item set: %s", hex_u32(cell.item_set_index).c_str());
                    }
            } else ImGui::TextDisabled("Selected block item set: none");
        }
    }
    if (duplicate_level) duplicate_building_floor(project, ui, *duplicate_level, status);
    else if (delete_level) delete_building_floor(project, ui, *delete_level, status);
    else if (raise_level) move_building_floor(project, ui, *raise_level, true, status);
    else if (lower_level) move_building_floor(project, ui, *lower_level, false, status);
    if (fix_edge) fix_building_edge(project, ui, status);

    if (ui.building_tool == BuildingTool::PlaceBlock) draw_block_tool_panel(project, ui);
    if (ui.building_tool == BuildingTool::PaintTexture) {
        if (ImGui::CollapsingHeader("Paint", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::RadioButton("Texture", !ui.paint_side_code)) ui.paint_side_code = false;
            ImGui::SameLine();
            if (ImGui::RadioButton("Wall type", ui.paint_side_code)) ui.paint_side_code = true;
            if (!ui.paint_side_code) {
                if (const auto picked = material_grid(project, "paint_material", building.materials, ui.paint_material_index, 140.0F)) {
                    ui.paint_material_index = *picked;
                }
            } else if (sbb_is_alpha24(building.version)) {
                draw_alpha24_wall_panel(ui);
            } else {
                // Side code 0 leaves the side open, 1 is a plain wall, and 3 and up pick a
                // face of the block's buildblock, shown as previews.
                ImGui::TextUnformatted("Buildblock");
                buildblock_picker(project, building, ui.block_config.buildblock_index);
                const auto* asset = building.block_names.empty()
                    ? nullptr
                    : find_buildblock_asset(project, building.block_names[std::min(ui.block_config.buildblock_index, building.block_names.size() - 1U)]);
                ImGui::TextUnformatted("Wall type");
                // Entry 0 is open, 1 a plain wall, then the buildblock's faces (codes 3 and up).
                SblLayer open_face{};
                open_face.bounds = {0.0F, 1.0F, 0.0F, 1.0F};
                const auto layers = asset != nullptr ? std::min<std::size_t>(asset->data.layers.size(), 13U) : 0U;
                const auto layer_of = [&](std::size_t i) -> const SblLayer& {
                    static const SblLayer wall{};
                    return i == 0U ? open_face : i == 1U ? wall : asset->data.layers[i - 2U];
                };
                const auto code_of = [](std::size_t i) { return static_cast<std::uint32_t>(i < 2U ? i : i + 1U); };
                GridOptions options{.size = ImGui::GetFrameHeight() * 2.2F, .height = 120.0F};
                options.paint = [&](std::size_t i, ImDrawList* draw_list, ImVec2 min, ImVec2 max) {
                    draw_buildblock_layer(draw_list, min, max.x - min.x, layer_of(i));
                };
                const auto selected = static_cast<std::size_t>(ui.paint_code == 0U ? 0U : ui.paint_code == 1U ? 1U : ui.paint_code - 1U);
                if (const auto picked = asset_grid("wall_type", 2U + layers, selected, options,
                        [&](std::size_t i) {
                            return i == 0U ? std::string{"Open: no wall on this side"} : i == 1U ? std::string{"Plain wall"}
                                : "Face " + std::to_string(i - 1U) + " of " + asset->name;
                        },
                        [](std::size_t) { return Thumb{}; })) {
                    ui.paint_code = code_of(*picked);
                        }
                if (asset == nullptr && !building.block_names.empty()) {
                    ImGui::TextDisabled("Buildblock not loaded.");
                }
                ImGui::TextWrapped("Click a wall face. Layers also set the block's buildblock.");
            }
        }
    }
}

void draw_buildblock_inspector(EditorProject& project, EditorUi& ui, std::string&) {
    if (project.buildblocks.empty()) return;
    ui.selected_buildblock = std::min(ui.selected_buildblock, project.buildblocks.size() - 1U);
    auto& asset = project.buildblocks[ui.selected_buildblock];
    auto& model = asset.data;
    bool changed = false;
    if (ImGui::CollapsingHeader(asset.name.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextDisabled("All sizes use the same 0-1 cell scale.");
        if (model.layers.empty()) {
            if (ImGui::Button("Add face")) {
                SblLayer face{}; face.bounds = {0, 1, 0, 1}; model.layers.push_back(face);
                mark_buildblock_changed(project, ui);
            }
            return;
        }
        float overall_size = 0;
        for (const auto& face : model.layers) {
            overall_size = std::max({overall_size, face.bounds[0] + face.bounds[1], face.bounds[2] + face.bounds[3]});
        }
        float requested_size = overall_size;
        if (ImGui::SliderFloat("Overall size", &requested_size, .0625F, 1.0F, "%.3f cells") && overall_size > 0) {
            const auto factor = requested_size / overall_size;
            for (auto& face : model.layers) {
                for (auto& value : face.bounds) value *= factor;
                for (auto& door : face.doors) { door.x *= factor; door.y *= factor; }
                for (auto* rects : {&face.windows, &face.beams}) for (auto& rect : *rects) {
                    rect.x *= factor; rect.y *= factor; rect.width *= factor; rect.height *= factor;
                }
            }
            mark_buildblock_changed(project, ui);
        }
        ui.selected_buildblock_layer = std::min(ui.selected_buildblock_layer, model.layers.size() - 1);
        const auto face_name = "Face " + std::to_string(ui.selected_buildblock_layer + 1);
        if (ImGui::BeginCombo("Face", face_name.c_str())) {
            for (std::size_t i = 0; i < model.layers.size(); ++i)
                if (ImGui::Selectable(("Face " + std::to_string(i + 1)).c_str(), i == ui.selected_buildblock_layer))
                    ui.selected_buildblock_layer = i;
            ImGui::EndCombo();
        }
        ImGui::BeginDisabled(model.layers.size() >= 16);
        if (ImGui::Button("Add face")) {
            SblLayer face{}; face.index = model.layers.size(); face.bounds = {0, 1, 0, 1};
            model.layers.push_back(face); ui.selected_buildblock_layer = model.layers.size() - 1;
            mark_buildblock_changed(project, ui);
        }
        ImGui::EndDisabled();
        // Buildings refer to faces by number. Clear in place instead of moving every
        // later face down, which would quietly change those references.
        ImGui::SameLine();
        if (ImGui::Button("Clear face")) {
            model.layers[ui.selected_buildblock_layer] = SblLayer{};
            model.layers[ui.selected_buildblock_layer].index = ui.selected_buildblock_layer;
            mark_buildblock_changed(project, ui);
        }
        auto& layer = model.layers[ui.selected_buildblock_layer];
        auto rectangle = [&](const char* id, float& x, float& y, float& width, float& height) {
            ImGui::PushID(id);
            float position[]{x, y}, size[]{width, height};
            bool edit = ImGui::SliderFloat2("Position", position, 0, 1, "%.3f");
            edit |= ImGui::SliderFloat2("Size", size, 0, 1, "%.3f");
            if (edit) {
                x = position[0]; y = position[1];
                width = std::min(size[0], 1 - x); height = std::min(size[1], 1 - y);
            }
            ImGui::PopID();
            return edit;
        };
        ImGui::TextDisabled("Opening (the hole in the wall; windows are glass inside it)");
        changed |= rectangle("face", layer.bounds[0], layer.bounds[2], layer.bounds[1], layer.bounds[3]);
        // Only portal types 0 and 1 are understood; keep any other value as it is.
        if (layer.portal_type <= 1) {
            int type = static_cast<int>(layer.portal_type);
            changed |= ImGui::RadioButton("Exterior", &type, 0);
            ImGui::SameLine();
            changed |= ImGui::RadioButton("Interior (doorway)", &type, 1);
            layer.portal_type = static_cast<std::uint32_t>(type);
        }
        if (ImGui::Button("Make doorway")) { make_buildblock_doorway(layer); changed = true; }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("An Interior opening from the floor, with no glass.");
        if (const int hidden = buildblock_hidden_windows(layer); hidden > 0) {
            ImGui::TextColored(ImVec4(1.0F, 0.55F, 0.45F, 1.0F), "%d window(s) outside the opening are hidden by the wall.", hidden);
            if (ImGui::Button("Grow opening to fit")) changed |= grow_buildblock_opening(layer);
        }
        // The game never reads door records; show old ones so they can be removed.
        if (!layer.doors.empty() && ImGui::CollapsingHeader("Door markers (unused by the game)")) {
            for (std::size_t i = 0; i < layer.doors.size();) {
                ImGui::PushID(static_cast<int>(i));
                float position[]{layer.doors[i].x, layer.doors[i].y};
                if (ImGui::SliderFloat2("Position", position, 0, 1, "%.3f")) {
                    layer.doors[i].x = position[0]; layer.doors[i].y = position[1]; changed = true;
                }
                if (ImGui::Button("Remove door")) { layer.doors.erase(layer.doors.begin() + i); changed = true; }
                else ++i;
                ImGui::PopID();
            }
        }
        auto openings = [&](const char* label, std::vector<SblPortalRect>& rects) {
            ImGui::PushID(label);
            if (ImGui::CollapsingHeader(label, ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::BeginDisabled(rects.size() >= 16);
                if (ImGui::Button("Add")) {
                    if (&rects == &layer.windows) add_buildblock_window(layer, .5F, .5F);
                    else rects.push_back({0, 0, 1, .5F, .0625F});
                    changed = true;
                }
                ImGui::EndDisabled();
                for (std::size_t i = 0; i < rects.size();) {
                    ImGui::PushID(static_cast<int>(i));
                    auto& rect = rects[i];
                    changed |= rectangle("opening", rect.x, rect.y, rect.width, rect.height);
                    if (ImGui::Button("Remove")) { rects.erase(rects.begin() + i); changed = true; }
                    else ++i;
                    ImGui::PopID();
                }
            }
            ImGui::PopID();
        };
        openings("Windows", layer.windows); openings("Beams", layer.beams);
    }
    if (changed) mark_buildblock_changed(project, ui);
}

} // namespace pafta::app_internal

// SPDX-License-Identifier: GPL-2.0-only
// The editor's language. Include this last in a UI source file: from then on, the
// file's ImGui calls show their texts in the chosen language. IDs stay the English ones,
// except that "Label" becomes "###Label" when it is translated.
#pragma once

#include <imgui.h>

#include <cstdarg>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pafta::app_internal {

enum class UiLanguage { English, Portuguese };
void set_ui_language(UiLanguage language);
UiLanguage ui_language();
// A text, whole, in the chosen language (or as it is, when it has no translation).
const char* tr(const char* text);
// The same for a message, which may start with an icon or end with details.
std::string tr_text(std::string_view text);
// A widget's label, keeping its ID.
std::string tr_label(const char* label);
// A combo's items, each ended by a NUL.
std::string tr_items(const char* items);
std::size_t ui_text_count();
std::pair<std::string_view, const char*> ui_text_entry(std::size_t index);

namespace ImGui {
using namespace ::ImGui;

// A format starting with an icon is looked up without it.
inline std::string format_text(const char* fmt) {
    const std::string_view text{fmt};
    if (text.size() > 4U && (text[0] == '\xee' || text[0] == '\xef') && text[3] == ' ') return std::string{text.substr(0, 4)} + tr(fmt + 4);
    return tr(fmt);
}

inline void Text(const char* fmt, ...) IM_FMTARGS(1);
inline void Text(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    ::ImGui::TextV(format_text(fmt).c_str(), args);
    va_end(args);
}
inline void TextDisabled(const char* fmt, ...) IM_FMTARGS(1);
inline void TextDisabled(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    ::ImGui::TextDisabledV(format_text(fmt).c_str(), args);
    va_end(args);
}
inline void TextWrapped(const char* fmt, ...) IM_FMTARGS(1);
inline void TextWrapped(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    ::ImGui::TextWrappedV(format_text(fmt).c_str(), args);
    va_end(args);
}
inline void SetTooltip(const char* fmt, ...) IM_FMTARGS(1);
inline void SetTooltip(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    ::ImGui::SetTooltipV(format_text(fmt).c_str(), args);
    va_end(args);
}
inline void TextColored(const ImVec4& color, const char* fmt, ...) IM_FMTARGS(2);
inline void TextColored(const ImVec4& color, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    ::ImGui::TextColoredV(color, format_text(fmt).c_str(), args);
    va_end(args);
}
inline void TextUnformatted(const char* text) { ::ImGui::TextUnformatted(tr_text(text).c_str()); }
inline bool Begin(const char* name, bool* open = nullptr, ImGuiWindowFlags flags = 0) { return ::ImGui::Begin(tr_label(name).c_str(), open, flags); }
inline bool Button(const char* label, const ImVec2& size = ImVec2(0, 0)) { return ::ImGui::Button(tr_label(label).c_str(), size); }
inline bool SmallButton(const char* label) { return ::ImGui::SmallButton(tr_label(label).c_str()); }
inline bool Checkbox(const char* label, bool* value) { return ::ImGui::Checkbox(tr_label(label).c_str(), value); }
inline bool RadioButton(const char* label, bool active) { return ::ImGui::RadioButton(tr_label(label).c_str(), active); }
inline bool RadioButton(const char* label, int* value, int button) { return ::ImGui::RadioButton(tr_label(label).c_str(), value, button); }
inline bool MenuItem(const char* label, const char* shortcut = nullptr, bool selected = false, bool enabled = true) {
    return ::ImGui::MenuItem(tr_label(label).c_str(), shortcut, selected, enabled);
}
inline bool MenuItem(const char* label, const char* shortcut, bool* selected, bool enabled = true) {
    return ::ImGui::MenuItem(tr_label(label).c_str(), shortcut, selected, enabled);
}
inline bool BeginMenu(const char* label, bool enabled = true) { return ::ImGui::BeginMenu(tr_label(label).c_str(), enabled); }
inline bool BeginTabItem(const char* label, bool* open = nullptr, ImGuiTabItemFlags flags = 0) {
    return ::ImGui::BeginTabItem(tr_label(label).c_str(), open, flags);
}
inline bool CollapsingHeader(const char* label, ImGuiTreeNodeFlags flags = 0) { return ::ImGui::CollapsingHeader(tr_label(label).c_str(), flags); }
inline bool Selectable(const char* label, bool selected = false, ImGuiSelectableFlags flags = 0, const ImVec2& size = ImVec2(0, 0)) {
    return ::ImGui::Selectable(tr_label(label).c_str(), selected, flags, size);
}
inline bool Combo(const char* label, int* current, const char* const items[], int count, int height = -1) {
    std::vector<const char*> shown;
    for (int i = 0; i < count; ++i) shown.push_back(tr(items[i]));
    return ::ImGui::Combo(tr_label(label).c_str(), current, shown.data(), count, height);
}
inline bool Combo(const char* label, int* current, const char* items, int height = -1) {
    return ::ImGui::Combo(tr_label(label).c_str(), current, tr_items(items).c_str(), height);
}
inline bool SliderFloat(const char* label, float* value, float low, float high, const char* format = "%.3f", ImGuiSliderFlags flags = 0) {
    return ::ImGui::SliderFloat(tr_label(label).c_str(), value, low, high, tr(format), flags);
}
inline bool SliderInt(const char* label, int* value, int low, int high, const char* format = "%d", ImGuiSliderFlags flags = 0) {
    return ::ImGui::SliderInt(tr_label(label).c_str(), value, low, high, tr(format), flags);
}
template <typename... Args>
bool InputTextWithHint(const char* label, const char* hint, Args&&... args) {
    return ::ImGui::InputTextWithHint(label, tr_text(hint).c_str(), std::forward<Args>(args)...);
}
inline void TableSetupColumn(const char* label, ImGuiTableColumnFlags flags = 0, float width = 0.0F, ImGuiID id = 0) {
    ::ImGui::TableSetupColumn(tr_label(label).c_str(), flags, width, id);
}
// A modal's name is its ID, so these three translate it the same way.
inline void OpenPopup(const char* name, ImGuiPopupFlags flags = 0) { ::ImGui::OpenPopup(tr_label(name).c_str(), flags); }
inline bool BeginPopupModal(const char* name, bool* open = nullptr, ImGuiWindowFlags flags = 0) {
    return ::ImGui::BeginPopupModal(tr_label(name).c_str(), open, flags);
}
inline bool IsPopupOpen(const char* name, ImGuiPopupFlags flags = 0) {
    return ::ImGui::IsPopupOpen(name == nullptr ? nullptr : tr_label(name).c_str(), flags);
}
} // namespace ImGui
} // namespace pafta::app_internal

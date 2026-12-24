#pragma once
#include <algorithm>
#include <string_view>
#include <vector>

#include "imgui.h"
#include "menu/game_font.h"

// Shapes and texts of a screen laid out at one size, drawn as large as the window lets it be, in the middle
class Canvas {
public:
    Canvas(ImDrawList* list, ImVec2 window, ImVec2 size, float alpha) : list_(list), alpha_(alpha) {
        scale_ = std::min(window.x / size.x, window.y / size.y);
        origin_ = {(window.x - size.x * scale_) / 2, (window.y - size.y * scale_) / 2};
    }
    ImVec2 At(ImVec2 p) const { return {origin_.x + p.x * scale_, origin_.y + p.y * scale_}; }
    ImVec2 From(ImVec2 screen) const { return {(screen.x - origin_.x) / scale_, (screen.y - origin_.y) / scale_}; }
    float Scale() const { return scale_; }
    ImDrawList* List() const { return list_; }

    void Fill(ImVec2 from, ImVec2 to, ImU32 color, float round = 0) const {
        list_->AddRectFilled(At(from), At(to), Faded(color), round * scale_);
    }
    void Frame(ImVec2 from, ImVec2 to, ImU32 color, float line, float round = 0) const {
        list_->AddRect(At(from), At(to), Faded(color), round * scale_, 0, line * scale_);
    }
    void Line(const std::vector<ImVec2>& points, ImU32 color, float line) const {
        std::vector<ImVec2> on;
        for (ImVec2 p : points) on.push_back(At(p));
        list_->AddPolyline(on.data(), int(on.size()), Faded(color), 0, line * scale_);
        list_->AddCircleFilled(on.front(), line * 1.8f * scale_, Faded(color));
    }
    void Arrow(ImVec2 tip, float size, ImU32 color) const {  // a negative size points left
        list_->AddTriangleFilled(At(tip), At({tip.x - size, tip.y - size * 0.7f}),
                                 At({tip.x - size, tip.y + size * 0.7f}), Faded(color));
    }
    // made smaller if it is wider than most
    float Text(game_font::Face face, ImVec2 at, float size, ImU32 color, std::u16string_view text,
               float most = 1e9f) const {
        size = std::min(size, size * most / std::max(1.0f, game_font::Width(face, text, size)));
        game_font::Draw(list_, face, At(at), size * scale_, Faded(color), text);
        return game_font::Width(face, text, size);
    }
    void Centered(game_font::Face face, ImVec2 at, float size, ImU32 color, std::u16string_view text) const {
        Text(face, {at.x - game_font::Width(face, text, size) / 2, at.y}, size, color, text);
    }

private:
    ImU32 Faded(ImU32 color) const {
        auto alpha = ImU32(float(color >> IM_COL32_A_SHIFT) * alpha_);
        return (color & ~IM_COL32_A_MASK) | alpha << IM_COL32_A_SHIFT;
    }
    ImDrawList* list_;
    ImVec2 origin_;
    float scale_ = 1, alpha_;
};

// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "widgets.h"

#include "textures.h"
#include "theme.h"

#include <algorithm>
#include <cctype>

namespace aaocm::ui {
    namespace {
        float currentScale = 1.0f;
    }

    void setScale(float scale) { currentScale = scale; }
    float scale() { return currentScale; }

    void text(const std::string &value, unsigned color) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(color));
        ImGui::TextUnformatted(value.c_str());
        ImGui::PopStyleColor();
    }

    void wrapped(const std::string &value, unsigned color) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(color));
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(value.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }

    void wrappedSmall(const std::string &value, unsigned color) {
        ImGui::PushFont(nullptr, theme::smallSize);
        wrapped(value, color);
        ImGui::PopFont();
    }

    void heading(const std::string &value, float size, unsigned color) {
        ImGui::PushFont(theme::fonts().heading, size);
        text(value, color);
        ImGui::PopFont();
    }

    void boldText(const std::string &value, unsigned color) {
        ImGui::PushFont(theme::fonts().bold, 0.0f);
        text(value, color);
        ImGui::PopFont();
    }

    std::string fallbackLabel(const std::string &name) { return name; }

    namespace {
        // A missing picture: a framed box with the item's name, wrapped and set as large as fits (lang.h, resources.h:
        // a missing picture never hides what the item is).
        void drawFallback(ImVec2 min, float size, const std::string &label, float alpha) {
            ImDrawList *draw = ImGui::GetWindowDrawList();
            const ImVec2 max(min.x + size, min.y + size);
            draw->AddRectFilled(min, max, theme::u32(0x2a2219, alpha), px(4));
            draw->AddRect(min, max, theme::u32(theme::border, alpha), px(4));
            if (label.empty()) return;
            ImFont *font = theme::fonts().bold;
            const float inner = size - px(6);
            float fontSize = std::max(px(8), std::min(size * 0.26f, px(15)));
            ImVec2 textSize = font->CalcTextSizeA(fontSize, FLT_MAX, inner, label.c_str());
            while (fontSize > px(8) && (textSize.y > inner || textSize.x > inner)) {
                fontSize -= px(0.5f);
                textSize = font->CalcTextSizeA(fontSize, FLT_MAX, inner, label.c_str());
            }
            const ImVec4 clip(min.x + px(2), min.y + px(2), max.x - px(2), max.y - px(2));
            draw->AddText(font, fontSize,
                          ImVec2(min.x + std::max(px(3), (size - textSize.x) * 0.5f),
                                 min.y + std::max(px(3), (size - textSize.y) * 0.5f)),
                          theme::u32(theme::goldDim, alpha), label.c_str(), nullptr, inner, &clip);
        }
    }

    void picture(const std::string &name, float size, const std::string &fallback, float alpha, bool grey) {
        const Picture image = textures().get(name);
        if (image) {
            const ImVec4 tint = grey ? ImVec4(0.55f, 0.52f, 0.48f, alpha) : ImVec4(1, 1, 1, alpha);
            ImGui::ImageWithBg(ImTextureRef(image.id), ImVec2(size, size * image.height / image.width), ImVec2(0, 0),
                               ImVec2(1, 1), ImVec4(0, 0, 0, 0), tint);
            return;
        }
        const ImVec2 min = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(size, size));
        drawFallback(min, size, fallback, alpha);
    }

    bool dragPicture(const char *id, const std::string &name, const std::string &fallback, float size, float alpha,
                     bool grey) {
        const ImVec2 min = ImGui::GetCursorScreenPos();
        // Left: drag; right: the caller's menu or removal. The button is the item a drag source and a drop target
        // need (a plain image has no identity, so ImGui would never start a drag from it).
        const bool clicked = ImGui::InvisibleButton(id, ImVec2(size, size),
                                                    ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
        const bool hovered = ImGui::IsItemHovered();
        const bool held = ImGui::IsItemActive();
        ImDrawList *draw = ImGui::GetWindowDrawList();
        const ImVec2 max(min.x + size, min.y + size);
        const Picture image = textures().get(name);
        if (image) {
            const ImVec4 tint = grey ? ImVec4(0.55f, 0.52f, 0.48f, alpha) : ImVec4(1, 1, 1, alpha);
            draw->AddImage(ImTextureRef(image.id), min, max, ImVec2(0, 0), ImVec2(1, 1),
                           ImGui::ColorConvertFloat4ToU32(tint));
        } else {
            drawFallback(min, size, fallback, alpha);
        }
        if (held) draw->AddRect(min, max, theme::u32(theme::gold), px(3), 0, px(2));
        else if (hovered) draw->AddRect(min, max, theme::u32(theme::goldDim), px(3));
        return clicked;
    }

    bool pictureToggle(const char *id, const std::string &name, const std::string &fallback, float size, bool selected,
                       const std::string &tip) {
        const ImVec2 min = ImGui::GetCursorScreenPos();
        const bool clicked = ImGui::InvisibleButton(id, ImVec2(size, size));
        const bool hovered = ImGui::IsItemHovered();
        ImDrawList *draw = ImGui::GetWindowDrawList();
        const ImVec2 max(min.x + size, min.y + size);
        const Picture image = textures().get(name);
        const float alpha = selected ? 1.0f : hovered ? 0.7f : 0.38f;
        if (image) {
            const ImU32 tint = selected ? IM_COL32(255, 255, 255, 255)
                                        : ImGui::ColorConvertFloat4ToU32(ImVec4(0.6f, 0.57f, 0.52f, alpha));
            draw->AddImage(ImTextureRef(image.id), min, max, ImVec2(0, 0), ImVec2(1, 1), tint);
        } else {
            drawFallback(min, size, fallback, alpha);
        }
        if (selected) draw->AddRect(min, max, theme::u32(theme::gold), px(3), 0, px(2));
        else if (hovered) draw->AddRect(min, max, theme::u32(theme::goldDim), px(3));
        if (hovered && !tip.empty()) ImGui::SetTooltip("%s", tip.c_str());
        return clicked;
    }

    void tag(const std::string &value, unsigned color, bool sameLine) {
        if (sameLine) ImGui::SameLine();
        ImGui::PushFont(nullptr, theme::smallSize);
        const ImVec2 size = ImGui::CalcTextSize(value.c_str());
        const ImVec2 padding(px(5), px(1));
        const ImVec2 min = ImGui::GetCursorScreenPos();
        const float lineHeight = ImGui::GetFrameHeight();
        const float top = min.y + (lineHeight - size.y - padding.y * 2) * 0.5f;
        ImDrawList *draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(ImVec2(min.x, top), ImVec2(min.x + size.x + padding.x * 2, top + size.y + padding.y * 2),
                            theme::u32(color, 0.16f), px(3));
        draw->AddRect(ImVec2(min.x, top), ImVec2(min.x + size.x + padding.x * 2, top + size.y + padding.y * 2),
                      theme::u32(color, 0.55f), px(3));
        draw->AddText(ImVec2(min.x + padding.x, top + padding.y), theme::u32(color), value.c_str());
        ImGui::Dummy(ImVec2(size.x + padding.x * 2, lineHeight));
        ImGui::PopFont();
    }

    void dot(unsigned color, const char *tip) {
        ImGui::SameLine(0, px(4));
        const ImVec2 min = ImGui::GetCursorScreenPos();
        const float height = ImGui::GetTextLineHeight();
        ImGui::Dummy(ImVec2(px(8), height));
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(min.x + px(4), min.y + height * 0.55f), px(3.5f),
                                                    theme::u32(color));
        if (ImGui::IsItemHovered() && tip) ImGui::SetTooltip("%s", tip);
    }

    void tooltip(const std::string &title, const std::string &body, const std::string &footer) {
        if (!ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled)) return;
        ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(px(460), FLT_MAX));
        if (!ImGui::BeginTooltip()) return;
        ImGui::PushTextWrapPos(px(440));
        if (!title.empty()) boldText(title, theme::gold);
        if (!body.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::text));
            ImGui::TextUnformatted(body.c_str());
            ImGui::PopStyleColor();
        }
        if (!footer.empty()) {
            ImGui::Spacing();
            ImGui::PushFont(nullptr, theme::smallSize);
            ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::textDim));
            ImGui::TextUnformatted(footer.c_str());
            ImGui::PopStyleColor();
            ImGui::PopFont();
        }
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }

    void beginCard(const char *id) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::rgb(theme::card));
        ImGui::PushStyleColor(ImGuiCol_Border, theme::rgb(theme::border, 0.8f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(14), px(10)));
        ImGui::BeginChild(id, ImVec2(0, 0),
                          ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    }

    void endCard() {
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
        ImGui::Spacing();
    }

    void stoneBand(ImVec2 min, ImVec2 max, float darken) {
        ImDrawList *draw = ImGui::GetWindowDrawList();
        const Picture rock = textures().get("MapRock.png");
        draw->PushClipRect(min, max, true);
        if (rock) {
            // The middle of the texture tiles without its dark rim.
            const float tile = px(256);
            for (float y = min.y; y < max.y; y += tile)
                for (float x = min.x; x < max.x; x += tile)
                    draw->AddImage(ImTextureRef(rock.id), ImVec2(x, y), ImVec2(x + tile, y + tile), ImVec2(0.12f, 0.12f),
                                   ImVec2(0.88f, 0.88f));
            draw->AddRectFilled(min, max, theme::u32(0x0c0a07, darken));
        } else {
            draw->AddRectFilled(min, max, theme::u32(0x221c15));
        }
        draw->PopClipRect();
    }
}

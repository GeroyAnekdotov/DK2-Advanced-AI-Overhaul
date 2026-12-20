// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "theme.h"

#include <windows.h>

#include <filesystem>
#include <string>

namespace aaocm::theme {
    namespace {
        Fonts loaded;

        std::filesystem::path fontFolder() {
            wchar_t windows[MAX_PATH + 1] = {};
            GetWindowsDirectoryW(windows, MAX_PATH);
            return std::filesystem::path(windows) / L"Fonts";
        }

        ImFont *load(ImGuiIO &io, std::initializer_list<const wchar_t *> names) {
            const auto folder = fontFolder();
            for (const wchar_t *name : names) {
                const auto path = folder / name;
                std::error_code error;
                if (!std::filesystem::exists(path, error)) continue;
                ImFontConfig config;
                config.OversampleH = 2;
                if (ImFont *font = io.Fonts->AddFontFromFileTTF(path.string().c_str(), bodySize, &config)) return font;
            }
            return nullptr;
        }
    }

    ImVec4 rgb(unsigned hex, float alpha) {
        return ImVec4(float((hex >> 16) & 0xFF) / 255.0f, float((hex >> 8) & 0xFF) / 255.0f, float(hex & 0xFF) / 255.0f,
                      alpha);
    }

    ImU32 u32(unsigned hex, float alpha) { return ImGui::ColorConvertFloat4ToU32(rgb(hex, alpha)); }

    Fonts loadFonts() {
        ImGuiIO &io = ImGui::GetIO();
        loaded.body = load(io, {L"segoeui.ttf", L"tahoma.ttf", L"arial.ttf"});
        if (!loaded.body) loaded.body = io.Fonts->AddFontDefault();
        loaded.bold = load(io, {L"seguisb.ttf", L"segoeuib.ttf", L"tahomabd.ttf", L"arialbd.ttf"});
        if (!loaded.bold) loaded.bold = loaded.body;
        loaded.heading = load(io, {L"palab.ttf", L"pala.ttf", L"georgiab.ttf", L"georgia.ttf"});
        if (!loaded.heading) loaded.heading = loaded.bold;
        io.FontDefault = loaded.body;
        return loaded;
    }

    const Fonts &fonts() { return loaded; }

    void apply(float dpiScale) {
        ImGuiStyle &style = ImGui::GetStyle();
        style = ImGuiStyle();
        style.WindowPadding = ImVec2(14, 12);
        style.FramePadding = ImVec2(8, 5);
        style.ItemSpacing = ImVec2(8, 6);
        style.ItemInnerSpacing = ImVec2(6, 4);
        style.CellPadding = ImVec2(6, 4);
        style.ScrollbarSize = 13;
        style.GrabMinSize = 10;
        style.WindowRounding = 0;
        style.ChildRounding = 4;
        style.FrameRounding = 3;
        style.PopupRounding = 4;
        style.ScrollbarRounding = 3;
        style.GrabRounding = 3;
        style.TabRounding = 3;
        style.WindowBorderSize = 0;
        style.ChildBorderSize = 1;
        style.PopupBorderSize = 1;
        style.FrameBorderSize = 1;
        style.SeparatorTextBorderSize = 1;

        ImVec4 *c = style.Colors;
        c[ImGuiCol_Text] = rgb(text);
        c[ImGuiCol_TextDisabled] = rgb(textFaint);
        c[ImGuiCol_WindowBg] = rgb(background);
        c[ImGuiCol_ChildBg] = rgb(panel, 0.0f);
        c[ImGuiCol_PopupBg] = rgb(0x221d16, 0.98f);
        c[ImGuiCol_Border] = rgb(border, 0.85f);
        c[ImGuiCol_BorderShadow] = rgb(0, 0);
        c[ImGuiCol_FrameBg] = rgb(0x120f0b);
        c[ImGuiCol_FrameBgHovered] = rgb(0x231d15);
        c[ImGuiCol_FrameBgActive] = rgb(0x2c2419);
        c[ImGuiCol_TitleBg] = rgb(background);
        c[ImGuiCol_TitleBgActive] = rgb(0x241e16);
        c[ImGuiCol_TitleBgCollapsed] = rgb(background);
        c[ImGuiCol_MenuBarBg] = rgb(panel);
        c[ImGuiCol_ScrollbarBg] = rgb(background, 0.0f);
        c[ImGuiCol_ScrollbarGrab] = rgb(0x4a3d2c);
        c[ImGuiCol_ScrollbarGrabHovered] = rgb(0x5e4d37);
        c[ImGuiCol_ScrollbarGrabActive] = rgb(goldDim);
        c[ImGuiCol_CheckMark] = rgb(gold);
        c[ImGuiCol_SliderGrab] = rgb(goldDim);
        c[ImGuiCol_SliderGrabActive] = rgb(gold);
        c[ImGuiCol_Button] = rgb(0x3a2f22);
        c[ImGuiCol_ButtonHovered] = rgb(0x4d3e2b);
        c[ImGuiCol_ButtonActive] = rgb(0x5c4a32);
        c[ImGuiCol_Header] = rgb(0x3a2f22);
        c[ImGuiCol_HeaderHovered] = rgb(0x463828);
        c[ImGuiCol_HeaderActive] = rgb(0x524130);
        c[ImGuiCol_Separator] = rgb(border, 0.7f);
        c[ImGuiCol_SeparatorHovered] = rgb(goldDim);
        c[ImGuiCol_SeparatorActive] = rgb(gold);
        c[ImGuiCol_ResizeGrip] = rgb(border, 0.3f);
        c[ImGuiCol_ResizeGripHovered] = rgb(goldDim, 0.6f);
        c[ImGuiCol_ResizeGripActive] = rgb(gold, 0.8f);
        c[ImGuiCol_Tab] = rgb(0x2a2219);
        c[ImGuiCol_TabHovered] = rgb(0x4d3e2b);
        c[ImGuiCol_TabSelected] = rgb(0x3e3224);
        c[ImGuiCol_TableHeaderBg] = rgb(0x231d15);
        c[ImGuiCol_TableBorderStrong] = rgb(border, 0.9f);
        c[ImGuiCol_TableBorderLight] = rgb(border, 0.45f);
        c[ImGuiCol_TableRowBg] = rgb(0, 0);
        c[ImGuiCol_TableRowBgAlt] = rgb(0xffffff, 0.025f);
        c[ImGuiCol_TextSelectedBg] = rgb(goldDim, 0.45f);
        c[ImGuiCol_DragDropTarget] = rgb(gold, 0.9f);
        c[ImGuiCol_NavCursor] = rgb(gold);
        c[ImGuiCol_ModalWindowDimBg] = rgb(0, 0.6f);
        c[ImGuiCol_PlotHistogram] = rgb(goldDim);

        style.ScaleAllSizes(dpiScale);
        style.FontScaleDpi = dpiScale;
        style.FontSizeBase = bodySize;
    }
}

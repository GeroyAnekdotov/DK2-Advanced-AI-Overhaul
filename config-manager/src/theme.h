// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The look of the manager: a dark, warm stone palette after the game's own interface, Palatino for headings and Segoe UI
// for text (both are fonts of every Windows installation; nothing is copied from the game).

#include "imgui.h"

namespace aaocm::theme {
    // Colours, as ImGui colours (RGBA 0..1).
    ImVec4 rgb(unsigned hex, float alpha = 1.0f);
    ImU32 u32(unsigned hex, float alpha = 1.0f);

    inline constexpr unsigned background = 0x15120e;
    inline constexpr unsigned panel = 0x1d1913;
    inline constexpr unsigned card = 0x26201a;
    inline constexpr unsigned cardHover = 0x2f281f;
    inline constexpr unsigned border = 0x4a3d2c;
    inline constexpr unsigned text = 0xe6d6b0;
    inline constexpr unsigned textDim = 0xa8977a;
    inline constexpr unsigned textFaint = 0x7a6c57;
    inline constexpr unsigned gold = 0xd8a94a;
    inline constexpr unsigned goldDim = 0x9c7a35;
    inline constexpr unsigned green = 0x6fa77c;
    inline constexpr unsigned red = 0xc8553a;
    inline constexpr unsigned orange = 0xe0903a;
    inline constexpr unsigned original = 0x7fa3a0; // the original game's value

    struct Fonts {
        ImFont *body = nullptr;
        ImFont *bold = nullptr;
        ImFont *heading = nullptr;
    };
    // Loads the fonts from the Windows font folder; a missing font falls back to the built-in one.
    Fonts loadFonts();
    const Fonts &fonts();

    // Font sizes before DPI scaling.
    inline constexpr float bodySize = 16.0f, smallSize = 14.0f, headingSize = 20.0f, titleSize = 27.0f;

    // Sets the style for a DPI scale (1.0 at 96 DPI).
    void apply(float dpiScale);
}

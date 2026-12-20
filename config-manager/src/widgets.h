// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// Small drawing helpers of the manager's interface on top of Dear ImGui: pictures of the game with a plain fallback,
// tags, cards, wrapped dim text, tooltips and the stone band of the title bar.

#include "imgui.h"

#include <string>

namespace aaocm::ui {
    // The DPI scale of the window (1.0 at 96 DPI) and a length in scaled pixels.
    void setScale(float scale);
    float scale();
    inline float px(float value) { return value * scale(); }

    void text(const std::string &text, unsigned color);
    void wrapped(const std::string &text, unsigned color);
    void wrappedSmall(const std::string &text, unsigned color);
    void heading(const std::string &text, float size, unsigned color);
    void boldText(const std::string &text, unsigned color);

    // A picture of the game's archive or of the launcher's resources, or a framed box with `fallback` (the item's name,
    // wrapped to fit) when the picture is missing.
    void picture(const std::string &name, float size, const std::string &fallback, float alpha = 1.0f,
                 bool grey = false);
    // A picture that can be dragged: an invisible button of the picture's size, so that the caller can
    // open a drag source and a drop target on it; hovered or held, it is framed. Returns true when clicked.
    bool dragPicture(const char *id, const std::string &name, const std::string &fallback, float size,
                     float alpha = 1.0f, bool grey = false);
    // A clickable picture: a selected one is bright and framed in gold, another dim. Returns true when clicked.
    bool pictureToggle(const char *id, const std::string &name, const std::string &fallback, float size, bool selected,
                       const std::string &tooltip);

    // A small rounded label after the last item.
    void tag(const std::string &text, unsigned color, bool sameLine = true);
    // A coloured dot after the last item (unsaved, changed), with a tooltip.
    void dot(unsigned color, const char *tooltip);

    // A tooltip with a title and wrapped paragraphs, shown while the last item is hovered.
    void tooltip(const std::string &title, const std::string &body, const std::string &footer = {});

    // A card: a framed child with the card colour that grows with its content.
    void beginCard(const char *id);
    void endCard();

    // The stone texture of the game across a rectangle, darkened, or a plain colour without it.
    void stoneBand(ImVec2 min, ImVec2 max, float darken);

    // The label of a missing picture: the item's name.
    std::string fallbackLabel(const std::string &name);
}

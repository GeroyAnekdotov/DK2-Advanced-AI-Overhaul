// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The size of the game window in windowed mode (0.9.0, the launcher's "Window size"). Pure rules, testable without the
// game; Flame applies them where it already sizes and places the window
// (Flame/src/patches/remember_window_location_and_size.cpp).
//
// The choice comes from Flame's option flame:window-size (the launcher passes -window-size=<value> for one start):
// - original: the window's client area has the size of the resolution in use (the menu's, then the match's), as Flame
//   does with no-initial-size; a size larger than the usable desktop area is reduced to fit it;
// - 50, 75: the window, frame included, fits that percentage of the width and height of the monitor's usable desktop
//   area (the screen without the taskbar), with the aspect ratio of the resolution in use;
// - fit: the same with the whole usable desktop area;
// - last: the size and position the window had when the game last closed (flame:window-last), when that rectangle is
//   still on a monitor; without one, 75.
// The window is centred in the usable desktop area. Once the player has moved or resized it, the player's size and
// position are kept for the rest of the session, through every change between the menu and a match.
// Without the option (empty, an unknown value) Flame's own behaviour stays: no-initial-size decides.

#include <algorithm>
#include <cstdio>
#include <string>

namespace aao::window_size {
    enum class Choice { Flame, Original, Half, ThreeQuarters, Fit, Last };

    inline Choice parse(const std::string &text) {
        if (text == "original") return Choice::Original;
        if (text == "50") return Choice::Half;
        if (text == "75") return Choice::ThreeQuarters;
        if (text == "fit") return Choice::Fit;
        if (text == "last") return Choice::Last;
        return Choice::Flame;
    }

    struct Rect {
        int left = 0, top = 0, right = 0, bottom = 0;
        int width() const { return right - left; }
        int height() const { return bottom - top; }
        bool operator==(const Rect &) const = default;
    };

    // The smallest client area a computed window gets, so that a tiny desktop never yields an unusable window.
    constexpr int minimumClientWidth = 320;
    constexpr int minimumClientHeight = 240;

    // The outer rectangle of the window for a choice other than Flame and Last. render: the resolution in use; work:
    // the monitor's usable desktop area; frameWidth and frameHeight: what the window's frame and title bar add to its
    // client area. The window is centred in the work area.
    inline Rect place(Choice choice, int renderWidth, int renderHeight, const Rect &work, int frameWidth,
                      int frameHeight) {
        renderWidth = (std::max)(renderWidth, 1);
        renderHeight = (std::max)(renderHeight, 1);
        const int percent = choice == Choice::Half ? 50 : choice == Choice::ThreeQuarters || choice == Choice::Last ? 75
                                                                                                                    : 100;
        const int availableWidth = (std::max)(work.width() * percent / 100 - frameWidth, minimumClientWidth);
        const int availableHeight = (std::max)(work.height() * percent / 100 - frameHeight, minimumClientHeight);
        int width = renderWidth, height = renderHeight;
        // The original size is reduced only when it does not fit; the other choices fill their share of the area.
        if (choice != Choice::Original || width > availableWidth || height > availableHeight) {
            // The largest client of the resolution's aspect ratio within the available area (integer arithmetic).
            if (static_cast<long long>(availableWidth) * renderHeight <= static_cast<long long>(availableHeight) * renderWidth) {
                width = availableWidth;
                height = int(static_cast<long long>(availableWidth) * renderHeight / renderWidth);
            } else {
                height = availableHeight;
                width = int(static_cast<long long>(availableHeight) * renderWidth / renderHeight);
            }
        }
        const int outerWidth = width + frameWidth, outerHeight = height + frameHeight;
        const int left = work.left + (work.width() - outerWidth) / 2;
        const int top = work.top + (std::max)((work.height() - outerHeight) / 2, 0);
        return {left, top, left + outerWidth, top + outerHeight};
    }

    // flame:window-last: "left,top,width,height" of the window's outer rectangle.
    inline std::string format(const Rect &rect) {
        return std::to_string(rect.left) + "," + std::to_string(rect.top) + "," + std::to_string(rect.width()) + "," +
               std::to_string(rect.height());
    }

    inline bool parseLast(const std::string &text, Rect &rect) {
        int left = 0, top = 0, width = 0, height = 0;
        char tail = 0;
        if (std::sscanf(text.c_str(), "%d,%d,%d,%d%c", &left, &top, &width, &height, &tail) != 4) return false;
        if (width < minimumClientWidth || height < minimumClientHeight || width > 32767 || height > 32767) return false;
        if (left < -32767 || left > 32767 || top < -32767 || top > 32767) return false;
        rect = {left, top, left + width, top + height};
        return true;
    }
}

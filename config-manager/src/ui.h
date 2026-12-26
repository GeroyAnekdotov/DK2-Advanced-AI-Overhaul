// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

// The manager's window: the configuration of one keeper profile, edited page by page, checked by the game's reader and
// saved through the installed checker, with a backup of the previous file.

#include "install.h"

#include <d3d9.h>

#include <memory>

namespace aaocm {
    class App {
    public:
        explicit App(CommandLine command);
        ~App();
        // The window and the device, once they exist: the pictures are read through the device.
        void attach(void *window, IDirect3DDevice9 *device);
        // Draws one frame between ImGui::NewFrame() and ImGui::Render().
        void frame();
        // The window's close button: closes at once without unsaved changes, else asks.
        void requestClose();
        bool quit() const;
        // The configuration has changes that are not saved (the device failure message warns that closing loses them).
        bool unsavedChanges() const;
        // The title of the window: without "Launcher" when the program is the configurator of a mod.
        const char *title() const;
        // --self-check: loads the configuration and checks it, without a window. 0 valid, 1 invalid, 2 not found.
        int selfCheck();
        // --launch-plan: writes the start Launch game would make with the remembered options (its summary, the
        // environment of the AAO module and the missing files) and starts nothing. 0 nothing missing, 2 a file is
        // missing or no game was found, 1 the file could not be written.
        int writeLaunchPlan();
        // --ui-test: the input of the next frame (call before ImGui::NewFrame()), whether the test has ended, and its
        // report (0 when every check passed).
        void beforeFrame();
        bool testFinished() const;
        int writeTestReport();
        // --ui-test: the picture to save of the frame just drawn, beside the report; empty: none.
        std::filesystem::path takeTestPicture();

    private:
        struct State;
        std::unique_ptr<State> s_;
    };
}

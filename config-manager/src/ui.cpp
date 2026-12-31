// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#include "ui.h"

#include "app_version.h"
#include "catalog.h"
#include "config_document.h"
#include "consistency.h"
#include "launcher.h"
#include "import.h"
#include "lang.h"
#include "names.h"
#include "requirements.h"
#include "search.h"
#include "textures.h"
#include "theme.h"
#include "value_codec.h"
#include "widgets.h"

#include "imgui.h"
#include "imgui_internal.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>

namespace aaocm {
    namespace B = aao::behavior;
    using ui::px;

    namespace {
        constexpr int objectiveCount = 6; // portal .. magic_item (objectiveNames 1..6)
        constexpr int rankCount = 7;

        const B::Id objectiveRank[objectiveCount + 1] = {B::PrAttack, B::PrPortal, B::PrInfiniteGold, B::PrFiniteGold,
                                                         B::PrManaVault, B::PrNeutralCreature, B::PrMagicItem};

        std::string lower(std::string text) {
            for (auto &c : text) c = char(std::tolower(static_cast<unsigned char>(c)));
            return text;
        }

        bool contains(const std::vector<int> &items, int item) {
            return std::find(items.begin(), items.end(), item) != items.end();
        }

        std::string joinNames(ItemSpace space, const std::vector<int> &items, size_t limit = 6) {
            if (items.empty()) return lang::text("ui.list.none");
            std::string text;
            for (size_t i = 0; i < items.size() && i < limit; ++i)
                text += (i ? ", " : "") + itemDisplayName(space, items[i]);
            if (items.size() > limit) text = lang::format("ui.list.and_more", {text, std::to_string(items.size() - limit)});
            return text;
        }

        // The picture of an item; creatures use their portrait (an elite the ordinary creature's), objectives a fitting
        // room picture where the archive has one.
        std::string itemIcon(ItemSpace space, int item) {
            if (space == ItemSpace::Creatures || space == ItemSpace::CreaturesAndHeroes) {
                const int base = isEliteCreature(item) ? baseCreature(item) : item;
                return itemIconName(space, base);
            }
            return itemIconName(space, item);
        }

        struct DragItem {
            int source; // the entry the item comes from, or a board number
            int item;
            int index;  // its position in an ordered list
        };
    }

    struct App::State {
        CommandLine command;
        HWND window = nullptr;
        std::vector<std::string> upgradeNotes, importLines;
        std::string importTitle;
        bool openImportResult = false;
        IDirect3DDevice9 *device = nullptr;
        bool quit = false;

        // The installation and the configuration of the chosen profile.
        std::optional<Install> install;
        unsigned profile = 0;
        ProfileFiles files;
        bool loaded = false, missing = false;
        std::string loadError;
        std::string loadedBytes; // the file as read or last saved
        fs::file_time_type loadedTime{};
        ConfigDocument document;
        bool hasDefaults = false;
        ConfigDocument defaults;
        // `supplied` is what the profile is compared with and reset to: its supplied default, or for My Keeper the values
        // of its starting point (`defaults` holds the same as a file).
        std::array<Value, B::Count> current{}, saved{}, supplied{};
        StartingPoint start;                      // My Keeper's; Original for every other profile
        unsigned startChanged = 0;                // supplied settings of its profile that are others now
        std::optional<std::array<Value, B::Count>> reference; // AAO - Normal's supplied values, for lists a capability needs
        std::vector<consistency::Finding> findings; // the logical checks of `current`, renewed at every frame
        std::vector<Problem> problems;
        bool dirty = false;
        bool externalChange = false;
        double nextDiskCheck = 0;

        // Navigation. The application opens on Launch game (0.9.2); --page chooses another.
        Page page = Page::Launch;
        char search[128] = {};
        std::string searched;                          // the text searchMatches was made for
        std::map<EntryId, SearchMatch> searchMatches;  // every setting it finds, whatever the filter
        // The sidebar's filter of every page, the Advanced and Developer cards and the search. Its two comparisons are
        // independent: with the original Master Keeper (differsOriginal), with the profile's supplied defaults
        // (changedFromDefault, with the unsaved changes).
        enum class Filter { All, Original, Defaults };
        Filter filter = Filter::All;
        std::string scrollToGroup;
        bool scrollTop = false;

        // Messages and dialogs.
        std::string message;
        unsigned messageColor = theme::textDim;
        std::string checkerOutput;
        bool openProblems = false, openBackups = false, openAbout = false, openClose = false, openRestoreAll = false,
             openOriginalAll = false, openRestoreOfficial = false, openCheckFailed = false, openExternal = false, openProfile = false,
             openCopy = false, openNeeds = false, openStops = false, openStart = false;
        // The switch whose dialog is open, its value before, and what the dialog names.
        EntryId askedId = B::Count;
        Value askedBefore;
        requirements::Plan askedPlan;
        std::vector<EntryId> askedStops;
        int startChoice = fromOriginal;
        unsigned pendingProfile = 0;
        unsigned copyTarget = 0; // the profile "Copy settings to profile" asks about
        bool setFailed = false; // a --set option named no entry
        std::map<ImGuiID, int> pendingNumbers;

        // Developer options (shown only on request, remembered in AAO_ConfigManager.ini; hiding them
        // never changes a value) and the Launch game page.
        bool developer = false;
        bool openDeveloperWarning = false;
        LaunchOptions launch;
        std::vector<std::string> modes;  // the monitor's display modes
        std::string launchOutput;        // what the last start or validation reported
        int launchExit = 0;
        bool openLaunchOutput = false;
        std::string launchTitle;

        // The rectangles of named controls in the last frame, for the interaction test (--ui-test).
        bool recordMarks = false;
        std::map<std::string, ImRect> marks;
        void mark(const std::string &name) {
            if (recordMarks) marks[name] = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        }
        void markRect(const std::string &name, ImVec2 min, ImVec2 max) {
            if (recordMarks) marks[name] = ImRect(min, max);
        }

        // ---------------------------------------------------------------------------------------------------------
        // The model.

        void say(const std::string &text, unsigned color = theme::textDim) {
            message = text;
            messageColor = color;
        }

        void findAndLoad() {
            install = findInstall(command);
            if (!install) {
                say(lang::text("ui.status.choose_game_folder"), theme::orange);
                return;
            }
            const auto offered = offeredProfiles();
            profile = offered.empty() ? 0 : offered.front();
            // The profile edited last is remembered; files of an older version are carried to this one.
            const auto remembered = readSettings();
            if (const auto last = remembered.find("profile"); last != remembered.end())
                for (unsigned p : offered)
                    if (toUtf8(aao::profiles::table[p].file) == last->second ||
                        (aao::profiles::table[p].legacyFile && toUtf8(aao::profiles::table[p].legacyFile) == last->second))
                        profile = p;
            upgradeNotes = upgradeProfiles(*install, remembered);
            if (!command.profile.empty())
                for (unsigned p : offered)
                    // The shown label, the English one of aao_profiles.h (whatever the language) or the file name.
                    if (lower(profileLabel(p)).find(lower(command.profile)) != std::string::npos ||
                        lower(toUtf8(aao::profiles::table[p].label)).find(lower(command.profile)) != std::string::npos ||
                        lower(toUtf8(aao::profiles::table[p].file)).find(lower(command.profile)) != std::string::npos)
                        profile = p;
            load();
        }

        // The text shortened in the middle ("D:\\Games\\...\\Dungeon Keeper 2") to fit the width in the current font;
        // empty when not even the ellipsis fits.
        static std::string elideMiddle(const std::string &text, float width) {
            if (ImGui::CalcTextSize(text.c_str()).x <= width) return text;
            const std::string dots = "\u2026";
            if (ImGui::CalcTextSize(dots.c_str()).x > width) return {};
            // Whole UTF-8 characters only: a cut never falls inside a character.
            std::vector<size_t> starts;
            for (size_t i = 0; i < text.size(); ++i)
                if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) starts.push_back(i);
            // The first `head` and the last `tail` characters around the ellipsis.
            const auto shortened = [&](size_t head, size_t tail) {
                return text.substr(0, starts[head]) + dots + (tail ? text.substr(starts[starts.size() - tail]) : std::string());
            };
            size_t keepHead = 0, keepTail = 0;
            for (;;) {
                const bool head = keepHead <= keepTail;
                const size_t nextHead = keepHead + (head ? 1 : 0), nextTail = keepTail + (head ? 0 : 1);
                if (nextHead + nextTail >= starts.size()) break;
                if (ImGui::CalcTextSize(shortened(nextHead, nextTail).c_str()).x > width) break;
                keepHead = nextHead;
                keepTail = nextTail;
            }
            return shortened(keepHead, keepTail);
        }

        void load() {
            loaded = false;
            missing = false;
            loadError.clear();
            externalChange = false;
            pendingNumbers.clear();
            files = profileFiles(*install, profile);
            if (fixedProfile()) search[0] = 0; // its settings are not listed
            std::string bytes, error;
            hasDefaults = readFile(files.defaults, bytes, error);
            defaults = ConfigDocument::fromBytes(hasDefaults ? bytes : std::string());
            start = profile == myKeeper() ? readStartingPoint(*install) : StartingPoint{};
            startChanged = changedSince(*install, start);
            if (start.profile != fromOriginal) {
                defaults = start.values;
                hasDefaults = true;
                bytes = defaults.toBytes(); // a missing file is made as its starting point, not as another keeper
            }
            for (int i = 0; i < B::Count; ++i)
                supplied[size_t(i)] = hasDefaults ? decode(EntryId(i), defaults.valueText(EntryId(i))) : Value{};
            reference.reset();
            if (std::string other; readFile(profileFiles(*install, aao::profiles::defaultProfile).defaults, other, error)) {
                const ConfigDocument normal = ConfigDocument::fromBytes(other);
                reference.emplace();
                for (int i = 0; i < B::Count; ++i) (*reference)[size_t(i)] = decode(EntryId(i), normal.valueText(EntryId(i)));
            }
            error.clear();
            std::error_code code;
            // A release archive holds only the supplied defaults, so that extracting an update never
            // replaces the player's settings; a profile's own file is made from its default when it is first opened
            // (the game reads the default until then).
            bool created = false;
            if (!fs::exists(files.active, code) && hasDefaults) created = writeProfileFile(*install, profile, bytes, error);
            if (!fs::exists(files.active, code)) {
                missing = true;
                return;
            }
            if (!readFile(files.active, bytes, error)) {
                loadError = error;
                return;
            }
            loadedBytes = bytes;
            loadedTime = fs::last_write_time(files.active, code);
            document = ConfigDocument::fromBytes(bytes);
            for (int i = 0; i < B::Count; ++i) current[size_t(i)] = decode(EntryId(i), document.valueText(EntryId(i)));
            saved = current;
            problems = document.validate();
            dirty = false;
            loaded = true;
            fixedState = fixedProfile() ? officialState(document, defaults) : OfficialState{};
            say(!problems.empty() ? std::string(lang::text("ui.status.loaded_rejected"))
                : created         ? lang::format("ui.status.made_from_default", {toUtf8(files.active.filename().wstring())})
                                  : lang::format("ui.status.loaded", {toUtf8(files.active.filename().wstring())}),
                problems.empty() ? theme::textDim : theme::red);
        }

        void refreshAll() {
            for (int i = 0; i < B::Count; ++i) current[size_t(i)] = decode(EntryId(i), document.valueText(EntryId(i)));
            problems = document.validate();
            dirty = document.toBytes() != loadedBytes;
        }

        void setText(EntryId id, const std::string &text) {
            if (fixedProfile()) return;
            if (!document.setValueText(id, text)) {
                say(lang::format("ui.status.cannot_write_value", {text}), theme::red);
                return;
            }
            current[id] = decode(id, document.valueText(id));
            problems = document.validate();
            dirty = document.toBytes() != loadedBytes;
        }

        void set(EntryId id, const Value &value) {
            if (current[id] == value) return;
            setText(id, encode(id, value));
        }

        void setNative(EntryId id) {
            Value value;
            set(id, value);
        }

        void restoreDefault(EntryId id) {
            if (hasDefaults) setText(id, defaults.valueText(id));
            else setNative(id);
        }

        void undo(EntryId id) { set(id, saved[id]); }

        // "Restore all AAO defaults": every setting takes the profile's supplied default (its *.default.toml).
        void restoreAllDefaults() {
            for (int i = 0; i < B::Count; ++i) restoreDefault(EntryId(i));
        }

        bool modified(EntryId id) const { return !(current[id] == saved[id]); }
        bool changedFromDefault(EntryId id) const { return !(current[id] == supplied[id]); }

        static Value explicitValue(int number) {
            Value value;
            value.native = false;
            value.number = number;
            return value;
        }
        static Value explicitItems(std::vector<int> items) {
            Value value;
            value.native = false;
            value.items = std::move(items);
            return value;
        }

        // The value the keeper uses when the entry is "native", where the schema or another entry tells it.
        Value nativeValue(EntryId id) const { return consistency::nativeValue(current, id); }

        Value effective(EntryId id) const { return consistency::effective(current, id); }

        // The second comparison, apart from changedFromDefault: whether the setting makes the keeper differ from the
        // original Master Keeper. An approved profile default can itself differ, so a reset to the profile's defaults
        // leaves this marker where the default differs from Original.
        bool differsOriginal(EntryId id) const { return differsFromOriginal(id, current[id], nativeValue(id)); }

        // The markers after a setting's name: unsaved (orange) or differs from the AAO default (gold), and, separately,
        // differs from the original Master Keeper.
        void markers(EntryId id) const {
            if (modified(id)) ui::dot(theme::orange, lang::text("ui.setting.unsaved_change"));
            else if (changedFromDefault(id)) ui::dot(theme::gold, own("ui.setting.differs_from_default"));
            if (differsOriginal(id)) ui::dot(theme::original, lang::text("ui.setting.differs_from_original"));
        }

        bool on(EntryId id) const {
            const Value value = effective(id);
            return value.valid && value.number != 0;
        }

        // A room size is offered up to the largest verified size (B::areaSafeMaximum, 100 tiles); the
        // game reads up to B::areaMaximum (120) from a file edited by hand.
        static bool isRoomArea(EntryId id) {
            return B::descriptors[id].kind == Kind::RoomArea || id == B::RoomAreaDefault;
        }

        std::pair<int, int> range(EntryId id) const {
            const auto &d = B::descriptors[id];
            if (isRoomArea(id)) return {d.minimum, std::min(d.maximum, B::areaSafeMaximum)};
            return {d.minimum, d.maximum};
        }

        std::string plain(EntryId id, const Value &value) const {
            const SettingInfo &info = settingInfo(id);
            const ItemSpace space = itemSpace(id);
            if (requirements::eliteCreature(id)) return lang::text(value.number ? "ui.value.on" : "ui.value.off");
            switch (shapeOf(id)) {
            case Shape::Switch: return lang::text(value.number ? "ui.value.on" : "ui.value.off");
            case Shape::Choice: {
                const auto names = info.choices.empty() ? choiceValues(id) : info.choices;
                return value.number >= 0 && value.number < int(names.size()) ? names[size_t(value.number)] : "?";
            }
            case Shape::Count: return value.number == 0 ? std::string(lang::text("ui.value.all")) : std::to_string(value.number);
            case Shape::Set:
            case Shape::OrderedList: return joinNames(space, value.items);
            default:
                if (!info.choices.empty() && value.number >= 0 && value.number < int(info.choices.size()))
                    return info.choices[size_t(value.number)];
                return std::to_string(value.number) + (info.unit.empty() ? "" : " " + unitText(info, value.number));
            }
        }

        // What Original means for an entry: the words inside "Original (...)", also used by the tooltips' footer.
        std::string originalMeaning(EntryId id) const {
            const SettingInfo &info = settingInfo(id);
            const Value native = nativeValue(id);
            if (B::descriptors[id].kind == Kind::RoomArea)
                return lang::format("ui.value.original_default_size", {plain(id, native)});
            if (!info.nativeText.empty()) return info.nativeText;
            return native.valid ? plain(id, native) : std::string(lang::text("ui.value.set_by_game"));
        }

        std::string format(EntryId id, const Value &value) const {
            if (!value.valid) return lang::text("ui.value.not_valid");
            if (!value.native) return plain(id, value);
            return lang::format("ui.value.original", {originalMeaning(id)});
        }

        // A detail whose feature is off, or one that another setting takes the place of: it rests, which is no mistake.
        bool inactive(const SettingInfo &info) const {
            return requirements::featureOff(current, info.id) || requirements::replacedBy(current, info.id) != B::Count;
        }

        // Whether the edited profile offers a setting: the advanced AI features belong to My Keeper only. Hidden,
        // they keep the values of the file.
        bool offered(const SettingInfo &info) const { return !info.advancedAi || offersAdvancedAi(profile); }

        // AAO - Hard: a description in place of its settings; nothing here changes them.
        bool fixedProfile() const { return keepsItsStrategy(profile); }
        OfficialState fixedState; // of the file as loaded
        const OfficialState &official() const { return fixedState; }

        // A text with the wording of My Keeper, whose reset returns to its starting point, where there is one.
        const char *own(const char *key) const {
            if (profile == myKeeper())
                if (const std::string mine = std::string(key) + "_my_keeper"; lang::has(mine)) return lang::text(mine);
            return lang::text(key);
        }
        std::string ownFormat(const char *key, std::initializer_list<std::string> values) const {
            if (profile == myKeeper())
                if (const std::string mine = std::string(key) + "_my_keeper"; lang::has(mine)) return lang::format(mine.c_str(), values);
            return lang::format(key, values);
        }
        std::string startName(int from) const {
            return from == fromOriginal ? std::string(lang::text("ui.start.original")) : profileLabel(unsigned(from));
        }

        // What a setting needs, as one text: "“A”, “B” or “C”".
        static std::string needsText(const std::vector<requirements::Rule> &rules) {
            std::string text;
            for (const auto &rule : rules) text += (text.empty() ? "" : ", ") + requirements::describe(rule);
            return text;
        }
        static bool changeable(EntryId id) { return !settingInfo(id).advancedAi; }
        requirements::Plan planFor(EntryId id) const {
            return requirements::plan(current, id, reference ? &*reference : nullptr,
                                      offersAdvancedAi(profile) ? nullptr : &changeable);
        }
        // Everything a setting lacks: what the launcher would change, then what only the player can choose.
        std::string idleText(EntryId id) const {
            const requirements::Plan plan = planFor(id);
            std::string names;
            for (const auto &change : plan.changes)
                names += (names.empty() ? "" : ", ") + lang::format("ui.needs.setting", {settingInfo(change.first).label});
            if (!plan.open.empty()) names += (names.empty() ? "" : ", ") + needsText(plan.open);
            return lang::format("ui.needs.row", {names});
        }
        void apply(EntryId id, const requirements::Plan &plan) {
            std::string names;
            for (const auto &[what, value] : plan.changes) {
                set(what, value);
                names += (names.empty() ? "" : ", ") + settingInfo(what).label;
            }
            if (!names.empty()) say(lang::format("ui.needs.done", {settingInfo(id).label, names}), theme::orange);
        }

        // A switch turned by the player. On, but it needs others: the launcher offers to turn them on. Off, and others stop
        // working with it: the launcher names them. Nothing is changed without the player's word.
        void switchTo(EntryId id, bool wanted) {
            const auto before = current;
            set(id, explicitValue(wanted ? 1 : 0));
            askedId = id;
            askedBefore = before[id];
            if (wanted) {
                if (requirements::working(current, id) || requirements::featureOff(current, id)) return;
                if (id == B::ElEnabled) return; // its row says what is missing, and turns it on
                askedPlan = planFor(id);
                openNeeds = true;
            } else if (askedStops = requirements::stopped(before, current, id); !askedStops.empty()) {
                openStops = true;
            }
        }

        // ---------------------------------------------------------------------------------------------------------
        // Saving.

        bool save() {
            if (!loaded || fixedProfile()) return false;
            if (!problems.empty()) {
                say(lang::text("ui.status.not_saved_rejected"), theme::red);
                openProblems = true;
                return false;
            }
            const std::string bytes = document.toBytes();
            std::string disk, error;
            if (fs::exists(files.active) && readFile(files.active, disk, error) && disk != loadedBytes) {
                openExternal = true;
                return false;
            }
            return write(bytes);
        }

        bool write(const std::string &bytes) {
            bool ran = false;
            if (!acceptedByChecker(*install, bytes, ran, checkerOutput)) {
                openCheckFailed = true;
                say(lang::text("ui.status.not_saved_checker"), theme::red);
                return false;
            }
            std::string error;
            const auto backup = backupProfileFile(*install, profile, error);
            if (!backup && !error.empty()) {
                say(lang::format("ui.status.not_saved_backup", {error}), theme::red);
                return false;
            }
            if (!writeProfileFile(*install, profile, bytes, error)) {
                say(lang::format("ui.status.not_saved_error", {error}), theme::red);
                return false;
            }
            loadedBytes = bytes;
            std::error_code code;
            loadedTime = fs::last_write_time(files.active, code);
            saved = current;
            dirty = false;
            externalChange = false;
            say(lang::text(ran ? (backup ? "ui.status.saved_verified_backup" : "ui.status.saved_verified")
                               : (backup ? "ui.status.saved_backup" : "ui.status.saved")),
                theme::green);
            return true;
        }

        void checkDisk() {
            if (!loaded || ImGui::GetTime() < nextDiskCheck) return;
            nextDiskCheck = ImGui::GetTime() + 2.0;
            std::error_code code;
            const auto time = fs::last_write_time(files.active, code);
            if (code || time == loadedTime) return;
            std::string disk, error;
            if (readFile(files.active, disk, error) && disk != loadedBytes) externalChange = true;
            else loadedTime = time;
        }

        // ---------------------------------------------------------------------------------------------------------
        // Small controls.

        // The reset menu of a setting: the AAO default, the original game value, the value before the unsaved change.
        void resetButton(EntryId id) {
            const bool canDefault = changedFromDefault(id);
            const bool canOriginal = !current[id].native;
            const bool canUndo = modified(id);
            ImGui::BeginDisabled(!canDefault && !canOriginal && !canUndo);
            const ImVec2 min = ImGui::GetCursorScreenPos();
            const float size = ImGui::GetFrameHeight();
            if (ImGui::InvisibleButton("reset", ImVec2(size, size))) ImGui::OpenPopup("reset menu");
            const bool hovered = ImGui::IsItemHovered();
            ImDrawList *draw = ImGui::GetWindowDrawList();
            const ImVec2 centre(min.x + size * 0.5f, min.y + size * 0.5f);
            const ImU32 colour = theme::u32(hovered ? theme::gold : theme::textDim,
                                            (canDefault || canOriginal || canUndo) ? 1.0f : 0.3f);
            const float r = size * 0.27f;
            draw->PathArcTo(centre, r, 3.14159f * 0.15f, 3.14159f * 1.75f, 16);
            draw->PathStroke(colour, 0, px(1.6f));
            const ImVec2 tip(centre.x + r * cosf(3.14159f * 0.15f), centre.y + r * sinf(3.14159f * 0.15f));
            draw->AddTriangleFilled(ImVec2(tip.x - px(3.5f), tip.y - px(1)), ImVec2(tip.x + px(3.5f), tip.y - px(1)),
                                    ImVec2(tip.x, tip.y + px(4)), colour);
            ImGui::EndDisabled();
            if (hovered) ImGui::SetTooltip("%s", lang::text("ui.setting.restore_tooltip"));
            if (ImGui::BeginPopup("reset menu")) {
                if (ImGui::MenuItem(ownFormat("ui.setting.aao_default_value", {format(id, supplied[id])}).c_str(), nullptr,
                                    false, canDefault))
                    restoreDefault(id);
                if (ImGui::MenuItem(lang::format("ui.setting.original_value", {format(id, Value{})}).c_str(), nullptr, false,
                                    canOriginal))
                    setNative(id);
                if (ImGui::MenuItem(lang::format("ui.setting.undo_value", {format(id, saved[id])}).c_str(), nullptr, false,
                                    canUndo))
                    undo(id);
                ImGui::EndPopup();
            }
        }

        // A whole number with its range; typed values apply when the field is left.
        void numberControl(EntryId id, const SettingInfo &info, float width) {
            const auto [minimum, maximum] = range(id);
            const Value value = effective(id);
            if (current[id].native && !value.valid) {
                ui::text(lang::format("ui.value.original_is",
                                      {info.nativeText.empty() ? std::string(lang::text("ui.value.set_by_game"))
                                                               : info.nativeText}),
                         theme::original);
                ImGui::SameLine();
                if (ImGui::SmallButton(lang::text("ui.setting.set_a_value"))) {
                    const Value aao = supplied[id];
                    set(id, !aao.native && aao.valid ? aao : explicitValue(minimum));
                }
                return;
            }
            const ImGuiID key = ImGui::GetID("number");
            const auto pending = pendingNumbers.find(key);
            int number = pending != pendingNumbers.end() ? pending->second : value.number;
            const auto commit = [&](int wanted) {
                const int clamped = std::clamp(wanted, minimum, maximum);
                if (clamped != wanted)
                    say(lang::format("ui.status.kept_within", {std::to_string(minimum), std::to_string(maximum)}),
                        theme::orange);
                set(id, explicitValue(clamped));
            };
            if (current[id].native) ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::original));
            ImGui::SetNextItemWidth(width);
            if (ImGui::InputInt("##number", &number, 0, 0)) pendingNumbers[key] = number;
            if (current[id].native) ImGui::PopStyleColor();
            if (ImGui::IsItemDeactivated()) {
                const auto it = pendingNumbers.find(key);
                if (it != pendingNumbers.end()) {
                    commit(it->second);
                    pendingNumbers.erase(it);
                }
            }
            ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
            ImGui::SameLine(0, px(3));
            if (ImGui::Button("-", ImVec2(ImGui::GetFrameHeight(), 0))) commit(std::max(value.number - 1, minimum));
            ImGui::SameLine(0, px(3));
            if (ImGui::Button("+", ImVec2(ImGui::GetFrameHeight(), 0))) commit(std::min(value.number + 1, maximum));
            ImGui::PopItemFlag();
            if (!info.unit.empty()) {
                // The number as it stands in the field, so that the game time of a tick value follows the typing.
                ImGui::SameLine();
                ui::text(unitText(info, number), theme::textDim);
            }
            if (current[id].native) ui::tag(lang::text("shared.original"), theme::original);
        }

        void choiceControl(EntryId id, const SettingInfo &info, float width) {
            const auto names = info.choices.empty() ? choiceValues(id) : info.choices;
            const Value value = effective(id);
            const std::string preview = current[id].native ? format(id, current[id]) : plain(id, value);
            if (current[id].native) ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::original));
            ImGui::SetNextItemWidth(width);
            const bool open = ImGui::BeginCombo("##choice", preview.c_str());
            if (current[id].native) ImGui::PopStyleColor();
            if (open) {
                if (ImGui::Selectable(format(id, Value{}).c_str(), current[id].native)) setNative(id);
                for (int i = 0; i < int(names.size()); ++i)
                    if (ImGui::Selectable(names[size_t(i)].c_str(), !current[id].native && value.number == i))
                        set(id, explicitValue(i));
                ImGui::EndCombo();
            }
        }

        void switchControl(EntryId id) {
            bool value = on(id);
            const bool native = current[id].native;
            if (native) ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::original));
            if (ImGui::Checkbox((std::string(lang::text(value ? "ui.value.on" : "ui.value.off")) + "##switch").c_str(), &value))
                switchTo(id, value);
            mark("switch:" + entryName(id));
            if (native) ImGui::PopStyleColor();
            if (native) ui::tag(lang::text("shared.original"), theme::original);
        }

        // An elite creature: on or off here, a number in the file. A number the file or the profile's defaults hold stays the
        // creature's; otherwise it gets its place in the fixed order (requirements::eliteNumber).
        void eliteControl(EntryId id) {
            bool value = !current[id].native;
            if (ImGui::Checkbox((std::string(lang::text(value ? "ui.value.on" : "ui.value.off")) + "##elite").c_str(), &value)) {
                if (!value) setNative(id);
                else if (!saved[id].native && saved[id].valid) set(id, saved[id]);
                else if (!supplied[id].native && supplied[id].valid) set(id, supplied[id]);
                else set(id, explicitValue(requirements::eliteNumber(current, id)));
            }
            mark("elite:" + entryName(id));
        }

        void countControl(EntryId id, const SettingInfo &info, float width) {
            const Value value = effective(id);
            bool all = value.number == 0;
            if (current[id].native) ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::original));
            if (ImGui::Checkbox(lang::text("ui.value.all"), &all)) set(id, explicitValue(all ? 0 : std::max(1, range(id).first)));
            if (current[id].native) ImGui::PopStyleColor();
            if (!all) {
                ImGui::SameLine();
                numberControl(id, info, width * 0.6f);
            } else if (current[id].native) {
                ui::tag(lang::text("shared.original"), theme::original);
            }
        }

        // The items of a list as toggles: every item that may be named, the chosen ones bright.
        void itemToggles(EntryId id, float size) {
            const ItemSpace space = itemSpace(id);
            const Value value = effective(id);
            const auto allowed = allowedItems(id);
            const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
            for (size_t i = 0; i < allowed.size(); ++i) {
                const int item = allowed[i];
                ImGui::PushID(item);
                const bool chosen = contains(value.items, item);
                const std::string name = itemDisplayName(space, item);
                if (ui::pictureToggle("item", itemIcon(space, item), ui::fallbackLabel(name), size, chosen, name)) {
                    std::vector<int> items = value.items;
                    if (chosen) items.erase(std::find(items.begin(), items.end(), item));
                    else items.push_back(item);
                    if (!items.empty() || listMayBeEmpty(id)) set(id, explicitItems(items));
                    else say(lang::text("ui.status.list_needs_entry"), theme::orange);
                }
                if (isEliteCreature(item)) eliteMark();
                ImGui::PopID();
                const float next = ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + size;
                if (i + 1 < allowed.size() && next < right) ImGui::SameLine();
            }
        }

        void eliteMark() {
            const ImVec2 max = ImGui::GetItemRectMax();
            const ImVec2 min = ImGui::GetItemRectMin();
            const float s = (max.x - min.x) * 0.3f;
            ImGui::GetWindowDrawList()->AddTriangleFilled(ImVec2(max.x - s, min.y), ImVec2(max.x, min.y),
                                                          ImVec2(max.x, min.y + s), theme::u32(theme::gold));
        }

        // Whether every item a list may name has a picture of the DK2 World Editor (the keeper spells, which have no
        // other picture: local_art.h; built in). Only then does a spell list show pictures;
        // otherwise (a build made without the editor) it shows the names.
        bool localPictures(EntryId id) {
            const ItemSpace space = itemSpace(id);
            const auto items = allowedItems(id);
            return !items.empty() && std::all_of(items.begin(), items.end(), [&](int item) {
                return textures().hasLocal(itemIcon(space, item));
            });
        }

        // A list shown by its chosen items, edited in a popup with every item.
        void itemListPopup(EntryId id, float iconSize) {
            const ItemSpace space = itemSpace(id);
            const Value value = effective(id);
            const bool pictures = space == ItemSpace::Rooms || space == ItemSpace::Creatures ||
                                  space == ItemSpace::CreaturesAndHeroes ||
                                  (space == ItemSpace::Spells && localPictures(id));
            if (current[id].native) ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::original));
            if (value.items.empty()) {
                ImGui::AlignTextToFramePadding();
                ui::text(current[id].native ? format(id, current[id]) : std::string(lang::text("ui.list.none_alone")),
                         theme::textDim);
                ImGui::SameLine();
            } else if (pictures) {
                for (int item : value.items) {
                    ui::picture(itemIcon(space, item), iconSize, ui::fallbackLabel(itemDisplayName(space, item)),
                                current[id].native ? 0.7f : 1.0f);
                    if (isEliteCreature(item)) eliteMark();
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", itemDisplayName(space, item).c_str());
                    ImGui::SameLine(0, px(3));
                }
            } else {
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(joinNames(space, value.items, 4).c_str());
                ImGui::SameLine();
            }
            if (current[id].native) ImGui::PopStyleColor();
            if (ImGui::SmallButton(lang::text("ui.list.edit"))) ImGui::OpenPopup("list editor");
            if (ImGui::BeginPopup("list editor")) {
                ui::boldText(settingInfo(id).label, theme::gold);
                ui::wrappedSmall(lang::text("ui.list.click_to_toggle"), theme::textDim);
                if (pictures) {
                    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(4), px(4)));
                    ImGui::BeginChild("grid", ImVec2(px(9 * 44), 0), ImGuiChildFlags_AutoResizeY);
                    itemToggles(id, px(40));
                    ImGui::EndChild();
                    ImGui::PopStyleVar();
                } else {
                    for (int item : allowedItems(id)) {
                        bool chosen = contains(value.items, item);
                        if (ImGui::Checkbox(itemDisplayName(space, item).c_str(), &chosen)) {
                            std::vector<int> items = value.items;
                            if (!chosen) items.erase(std::find(items.begin(), items.end(), item));
                            else items.push_back(item);
                            if (!items.empty() || listMayBeEmpty(id)) set(id, explicitItems(items));
                        }
                    }
                }
                ImGui::Spacing();
                if (listMayBeEmpty(id) && ImGui::SmallButton(lang::text("ui.list.clear"))) set(id, explicitItems({}));
                ImGui::SameLine();
                if (ImGui::SmallButton(lang::text("ui.common.close"))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
        }

        // The room order: the listed rooms in order (drag to reorder), then the rest of the original order.
        void roomOrderControl(EntryId id) {
            const Value value = effective(id);
            const std::vector<int> original = nativeEquivalent(id).items;
            std::vector<int> items = value.items;
            const float size = px(46);
            const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
            int moveFrom = -1, moveTo = -1, removeAt = -1;
            // Every room is a button of its picture, so a drag starts on it and a drop lands on it (a plain picture has
            // no identity in ImGui, so no drag could start on it).
            for (size_t i = 0; i < items.size(); ++i) {
                ImGui::PushID(int(i));
                const std::string name = itemDisplayName(ItemSpace::Rooms, items[i]);
                ui::dragPicture("room", itemIcon(ItemSpace::Rooms, items[i]), ui::fallbackLabel(name), size,
                                current[id].native ? 0.75f : 1.0f);
                mark("order:" + std::to_string(i));
                const ImVec2 min = ImGui::GetItemRectMin();
                const std::string number = std::to_string(i + 1);
                ImGui::GetWindowDrawList()->AddRectFilled(min, ImVec2(min.x + px(16), min.y + px(16)),
                                                          theme::u32(0x000000, 0.7f), px(3));
                ImGui::GetWindowDrawList()->AddText(ImVec2(min.x + px(4), min.y + px(1)), theme::u32(theme::gold),
                                                    number.c_str());
                if (ImGui::IsItemHovered() && !ImGui::GetDragDropPayload())
                    ImGui::SetTooltip("%s", lang::format("ui.rooms.order_item_tooltip", {name}).c_str());
                if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) removeAt = int(i);
                if (ImGui::BeginDragDropSource()) {
                    DragItem drag{int(id), items[i], int(i)};
                    ImGui::SetDragDropPayload("AAO_ORDER", &drag, sizeof(drag));
                    ui::picture(itemIcon(ItemSpace::Rooms, items[i]), size, ui::fallbackLabel(name));
                    ImGui::EndDragDropSource();
                }
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload("AAO_ORDER")) {
                        const auto *drag = static_cast<const DragItem *>(payload->Data);
                        if (drag->source == int(id)) {
                            moveFrom = drag->index;
                            moveTo = int(i);
                        }
                    }
                    ImGui::EndDragDropTarget();
                }
                ImGui::PopID();
                const float next = ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + size;
                if (next < right) ImGui::SameLine();
            }
            // Adding a room.
            std::vector<int> missing;
            for (int room : allowedItems(id))
                if (!contains(items, room)) missing.push_back(room);
            if (!missing.empty()) {
                if (ImGui::Button("+", ImVec2(size, size))) ImGui::OpenPopup("add room");
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", lang::text("ui.rooms.add_to_order"));
                if (ImGui::BeginPopup("add room")) {
                    for (int room : missing) {
                        ImGui::PushID(room);
                        if (ui::pictureToggle("add", itemIcon(ItemSpace::Rooms, room),
                                              ui::fallbackLabel(itemDisplayName(ItemSpace::Rooms, room)), px(40), false,
                                              itemDisplayName(ItemSpace::Rooms, room))) {
                            std::vector<int> next = items;
                            next.push_back(room);
                            set(id, explicitItems(next));
                            ImGui::CloseCurrentPopup();
                        }
                        ImGui::SameLine();
                        ImGui::PopID();
                    }
                    ImGui::NewLine();
                    ImGui::EndPopup();
                }
            } else {
                ImGui::NewLine();
            }
            if (moveFrom >= 0 && moveTo >= 0 && moveFrom != moveTo) {
                const int room = items[size_t(moveFrom)];
                items.erase(items.begin() + moveFrom);
                items.insert(items.begin() + moveTo, room);
                set(id, explicitItems(items));
            } else if (removeAt >= 0) {
                if (items.size() > 1) {
                    items.erase(items.begin() + removeAt);
                    set(id, explicitItems(items));
                } else {
                    say(lang::text("ui.status.order_needs_room"), theme::orange);
                }
            }
            // The rooms that follow in the original order.
            std::vector<int> rest;
            for (int room : original)
                if (!contains(effective(id).items, room)) rest.push_back(room);
            if (current[id].native) {
                ui::wrappedSmall(lang::text("ui.rooms.order_original"), theme::original);
            } else if (!rest.empty()) {
                ui::wrappedSmall(lang::format("ui.rooms.order_rest", {joinNames(ItemSpace::Rooms, rest, 12)}),
                                 theme::textDim);
            }
        }

        // The control of any setting.
        void control(const SettingInfo &info, float width) {
            const EntryId id = info.id;
            if (!current[id].valid) {
                ui::text(lang::format("ui.setting.not_valid", {current[id].error}), theme::red);
                ImGui::SameLine();
                if (ImGui::SmallButton(own("ui.setting.use_default"))) restoreDefault(id);
                return;
            }
            if (requirements::eliteCreature(id)) return eliteControl(id);
            switch (shapeOf(id)) {
            case Shape::Switch: switchControl(id); break;
            case Shape::Choice: choiceControl(id, info, width); break;
            case Shape::Count: countControl(id, info, px(150)); break;
            case Shape::Set:
                if (itemSpace(id) == ItemSpace::Rooms) itemToggles(id, px(30));
                else itemListPopup(id, px(26));
                if (current[id].native && itemSpace(id) == ItemSpace::Rooms) ui::tag(lang::text("shared.original"), theme::original, false);
                break;
            case Shape::OrderedList:
                if (B::descriptors[id].kind == Kind::RoomOrder) roomOrderControl(id);
                else itemListPopup(id, px(26));
                break;
            default:
                if (!info.choices.empty()) choiceControl(id, info, width);
                else numberControl(id, info, px(90));
            }
        }

        std::string footer(const SettingInfo &info) const {
            const EntryId id = info.id;
            std::string text;
            if (shapeOf(id) == Shape::Number && info.choices.empty() && !requirements::eliteCreature(id)) {
                const auto [minimum, maximum] = range(id);
                text += (info.unit.empty()
                             ? lang::format("ui.footer.range", {std::to_string(minimum), std::to_string(maximum)})
                             : lang::format("ui.footer.range_unit",
                                            {std::to_string(minimum), std::to_string(maximum), info.unit})) +
                        " ";
                if (isRoomArea(id))
                    text += lang::format("ui.footer.room_area_safe",
                                         {std::to_string(maximum), std::to_string(B::descriptors[id].maximum)}) +
                            " ";
            }
            text += ownFormat("ui.footer.original_and_default", {originalMeaning(id), format(id, supplied[id])});
            if (B::descriptors[id].kind == Kind::Profile || B::descriptors[id].kind == Kind::ProfileSwitch)
                text += std::string(" ") + lang::text("ui.footer.profile_original");
            text += "\n" + lang::format("ui.footer.in_file", {B::descriptors[id].section, B::descriptors[id].key});
            return text;
        }

        bool visible(const SettingInfo &info) const {
            switch (filter) {
            case Filter::Original: return differsOriginal(info.id);
            case Filter::Defaults: return changedFromDefault(info.id) || modified(info.id);
            default: return true;
            }
        }

        bool filtering() const { return filter != Filter::All; }

        // The text shown where a filter leaves nothing.
        const char *nothingText() const {
            return own(filter == Filter::Original ? "ui.filter.nothing_original" : "ui.filter.nothing_defaults");
        }

        // Why a setting has no effect now, from the actual label of the setting it depends on.
        std::string inactiveText(const SettingInfo &info) const {
            if (const EntryId by = requirements::replacedBy(current, info.id); by != B::Count)
                return lang::format("ui.needs.replaced", {settingInfo(by).label});
            // The outermost feature that is off.
            EntryId owner = EntryId(info.dependsOn);
            for (int up = info.dependsOn; up >= 0; up = settingInfo(EntryId(up)).dependsOn)
                if (!requirements::askedFor(current, EntryId(up))) owner = EntryId(up);
            const std::string &label = settingInfo(owner).label;
            return lang::format(shapeOf(owner) == Shape::Switch ? "ui.setting.requires" : "ui.setting.inactive_original",
                                {label});
        }

        // Why the search found a setting, when its name, description and shown unit do not say it.
        std::string matchReason(const SettingInfo &info, const SearchMatch &match) const {
            std::string reason;
            const auto add = [&](const std::string &text) { reason += (reason.empty() ? "" : "  ") + text; };
            if (match.unit && current[info.id].native && !effective(info.id).valid) // no number, so no unit in the control
                add(lang::format("ui.search.found_unit", {info.unit}));
            if (!match.details.empty()) add(lang::format("ui.search.found_details", {match.details}));
            if (match.fileKey) add(lang::format("ui.search.found_file", {entryName(info.id)}));
            return reason;
        }

        // One row of a settings table: the label and description, the control, the reset menu. Listed: outside its
        // page (search, the Advanced page), with the label that names its context. With a match of the search, an Advanced
        // or Developer setting is tagged, and a match that the row's own texts do not show is explained.
        void row(const SettingInfo &info, bool listed = false, const SearchMatch *match = nullptr) {
            const EntryId id = info.id;
            ImGui::PushID(int(id));
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            const bool off = inactive(info);
            if (off) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.55f);
            if (requirements::eliteCreature(id)) {
                ui::picture(itemIcon(ItemSpace::Creatures, info.item), px(26),
                            ui::fallbackLabel(itemDisplayName(ItemSpace::Creatures, info.item)));
                eliteMark();
                ImGui::SameLine();
            }
            ImGui::AlignTextToFramePadding();
            const std::string &label = listed && !info.listLabel.empty() ? info.listLabel : info.label;
            ui::boldText(label, theme::text);
            mark("row:" + std::string(B::descriptors[id].section) + "." + B::descriptors[id].key);
            std::string details = info.details;
            if (off) details += (details.empty() ? "" : "\n\n") + inactiveText(info);
            ui::tooltip(label, details.empty() ? info.summary : info.summary + "\n\n" + details, footer(info));
            markers(id);
            // On, but without effect: told apart from a setting that works and from one that is simply off.
            const bool asked = !current[id].native && requirements::askedFor(current, id);
            const bool unchosen = asked && !off && requirements::nothingChosen(current, id);
            const bool idle = asked && !off && !unchosen && shapeOf(id) == Shape::Switch && !requirements::working(current, id);
            if (idle) {
                ui::tag(lang::text("ui.needs.tag"), theme::red);
                mark("idle:" + entryName(id));
            }
            if (match && info.tier != Tier::Everyday)
                ui::tag(lang::text(info.tier == Tier::Advanced ? "ui.search.tag_advanced" : "ui.search.tag_developer"),
                        info.tier == Tier::Advanced ? theme::textDim : theme::orange);
            if (!info.summary.empty()) ui::wrappedSmall(info.summary, theme::textDim);
            if (idle) {
                ui::wrappedSmall(idleText(id), theme::orange);
                const requirements::Plan plan = planFor(id);
                if (!plan.changes.empty() && ImGui::SmallButton(lang::text("ui.needs.fix"))) apply(id, plan);
                if (!plan.changes.empty()) mark("fix:" + entryName(id));
            } else if (unchosen) {
                ui::wrappedSmall(lang::text("ui.elite.choose"), theme::gold);
                mark("choose:" + entryName(id));
            } else if (asked && off) {
                ui::wrappedSmall(inactiveText(info), theme::textFaint);
            }
            if (match) {
                const std::string reason = matchReason(info, *match);
                if (!reason.empty()) {
                    ui::wrappedSmall(reason, theme::textFaint);
                    mark("reason:" + entryName(id));
                }
            }
            ImGui::TableSetColumnIndex(1);
            control(info, std::max(px(200), ImGui::GetContentRegionAvail().x * 0.8f));
            if (changedFromDefault(id))
                ui::wrappedSmall(ownFormat("ui.setting.aao_default_value", {format(id, supplied[id])}), theme::textFaint);
            ImGui::TableSetColumnIndex(2);
            resetButton(id);
            if (off) ImGui::PopStyleVar();
            ImGui::PopID();
        }

        bool beginRows(const char *id) {
            if (!ImGui::BeginTable(id, 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg |
                                             ImGuiTableFlags_BordersInnerH))
                return false;
            ImGui::TableSetupColumn("Setting", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 0.95f);
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight());
            return true;
        }

        // A compact cell of a table: the value as text; a click opens the full control in a popup.
        void cell(EntryId id, float width) {
            ImGui::PushID(int(id));
            const SettingInfo &info = settingInfo(id);
            const Value value = current[id];
            std::string text = value.native ? "-" : plain(id, value);
            if (shapeOf(id) == Shape::OrderedList || shapeOf(id) == Shape::Set) {
                const Value e = effective(id);
                if (itemSpace(id) == ItemSpace::Rooms && !e.items.empty()) {
                    for (int item : e.items) {
                        ui::picture(itemIcon(ItemSpace::Rooms, item), px(22),
                                    ui::fallbackLabel(itemDisplayName(ItemSpace::Rooms, item)), value.native ? 0.6f : 1.0f);
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("%s", itemDisplayName(ItemSpace::Rooms, item).c_str());
                        ImGui::SameLine(0, px(2));
                    }
                    text = "...";
                } else if (!value.native && e.items.empty()) {
                    text = lang::text("ui.list.none");
                }
            }
            const unsigned colour = modified(id) ? theme::orange : changedFromDefault(id) ? theme::gold
                                    : differsOriginal(id) ? theme::original : value.native ? theme::textFaint : theme::text;
            ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(colour));
            ImGui::PushStyleColor(ImGuiCol_Button, theme::rgb(0x120f0b));
            if (ImGui::Button(text.c_str(), ImVec2(text == "..." ? 0 : width, 0))) ImGui::OpenPopup("cell");
            ImGui::PopStyleColor(2);
            const std::string &label = info.listLabel.empty() ? info.label : info.listLabel;
            ui::tooltip(label, info.details.empty() ? info.summary : info.summary + "\n\n" + info.details,
                        format(id, value) + "\n" + footer(info));
            if (ImGui::BeginPopup("cell")) {
                ui::boldText(label, theme::gold);
                if (!info.summary.empty()) {
                    ImGui::PushTextWrapPos(px(380));
                    ui::wrappedSmall(info.summary, theme::textDim);
                    ImGui::PopTextWrapPos();
                }
                ImGui::Spacing();
                control(info, px(220));
                ImGui::Spacing();
                if (ImGui::SmallButton(lang::text("shared.original"))) setNative(id);
                ImGui::SameLine();
                if (ImGui::SmallButton(own("shared.aao_default"))) restoreDefault(id);
                ImGui::SameLine();
                if (ImGui::SmallButton(lang::text("ui.common.close"))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }

        // ---------------------------------------------------------------------------------------------------------
        // Layouts of groups.

        std::vector<const SettingInfo *> settingsOf(const GroupInfo &group, Tier tier) const {
            std::vector<const SettingInfo *> result;
            for (const auto &info : settings())
                if (info.group == group.key && info.tier == tier && offered(info)) result.push_back(&info);
            return result;
        }

        void rowsLayout(const GroupInfo &group, Tier tier) {
            const auto list = settingsOf(group, tier);
            bool any = false;
            for (const auto *info : list) any |= visible(*info);
            if (!any) {
                if (filtering()) ui::wrappedSmall(nothingText(), theme::textFaint);
                return;
            }
            if (beginRows("rows")) {
                for (const auto *info : list)
                    if (visible(*info)) row(*info, tier != Tier::Everyday);
                ImGui::EndTable();
            }
        }

        // A room size is a number of tiles typed or stepped, within the verified range,
        // or Original (the profile's default size). A size above the verified range read from the file (101 to 120,
        // a manual edit) is shown as it is and kept until the user changes it.
        void roomAreaControl(EntryId id) {
            const auto [minimum, maximum] = range(id);
            const Value value = effective(id);
            const std::string name = std::string("size:") + B::descriptors[id].key;
            bool original = current[id].native;
            if (ImGui::Checkbox((std::string(lang::text("shared.original")) + "##original").c_str(), &original)) {
                if (original) setNative(id);
                else set(id, explicitValue(std::clamp(nativeValue(id).number, minimum, maximum)));
            }
            mark(name + ":original");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", (std::string(copyText("shared.original_help")) + "\n" +
                                         lang::format("ui.rooms.original_size", {std::to_string(nativeValue(id).number)}))
                                            .c_str());
            ImGui::BeginDisabled(original);
            const ImGuiID key = ImGui::GetID("area");
            const auto pending = pendingNumbers.find(key);
            int number = pending != pendingNumbers.end() ? pending->second : value.number;
            const auto commit = [&](int wanted) {
                const int clamped = std::clamp(wanted, minimum, maximum);
                if (clamped != wanted)
                    say(lang::format("ui.status.room_size_kept_within", {std::to_string(minimum), std::to_string(maximum)}),
                        theme::orange);
                set(id, explicitValue(clamped));
            };
            const bool aboveSafe = !original && value.number > maximum;
            if (original) ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::original));
            else if (aboveSafe) ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::orange));
            ImGui::SetNextItemWidth(px(52));
            if (ImGui::InputInt("##area", &number, 0, 0)) pendingNumbers[key] = number;
            if (original || aboveSafe) ImGui::PopStyleColor();
            mark(name + ":number");
            if (ImGui::IsItemDeactivated()) {
                const auto it = pendingNumbers.find(key);
                if (it != pendingNumbers.end()) {
                    commit(it->second);
                    pendingNumbers.erase(it);
                }
            }
            ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
            ImGui::SameLine(0, px(2));
            if (ImGui::Button("-", ImVec2(ImGui::GetFrameHeight(), 0))) commit(std::clamp(value.number - 1, minimum, maximum));
            mark(name + ":minus");
            ImGui::SameLine(0, px(2));
            if (ImGui::Button("+", ImVec2(ImGui::GetFrameHeight(), 0))) commit(std::clamp(value.number + 1, minimum, maximum));
            mark(name + ":plus");
            ImGui::PopItemFlag();
            ImGui::EndDisabled();
            if (aboveSafe && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", lang::format("ui.rooms.above_safe", {std::to_string(maximum)}).c_str());
        }

        void roomSizesLayout(const GroupInfo &group) {
            const float cardWidth = px(232);
            const int columns = std::max(1, int(ImGui::GetContentRegionAvail().x / (cardWidth + px(8))));
            if (ImGui::BeginTable("sizes", columns, ImGuiTableFlags_SizingFixedFit)) {
                for (const auto *info : settingsOf(group, Tier::Everyday)) {
                    if (info->id == B::RoomAreaDefault) continue;
                    ImGui::TableNextColumn();
                    ImGui::PushID(int(info->id));
                    const EntryId id = info->id;
                    ImGui::BeginGroup();
                    ui::picture(itemIcon(ItemSpace::Rooms, info->item), px(48), ui::fallbackLabel(info->label));
                    ImGui::SameLine();
                    ImGui::BeginGroup();
                    ui::boldText(info->label, theme::text);
                    markers(id);
                    roomAreaControl(id);
                    ImGui::SameLine(0, px(2));
                    resetButton(id);
                    ImGui::EndGroup();
                    ImGui::EndGroup();
                    ui::tooltip(info->label, info->details.empty() ? info->summary : info->summary + "\n\n" + info->details,
                                footer(*info));
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::Spacing();
            if (beginRows("default")) {
                row(settingInfo(B::RoomAreaDefault));
                ImGui::EndTable();
            }
        }

        void buildOrderLayout(const GroupInfo &group) {
            // The creature requests are a group of their own (rooms.requests); any other entry of this
            // group would follow the order in rows.
            const SettingInfo &order = settingInfo(B::PriOrder);
            ImGui::PushID("order");
            ui::boldText(order.label, theme::text);
            markers(B::PriOrder);
            ImGui::SameLine();
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight());
            resetButton(B::PriOrder);
            ui::wrappedSmall(order.summary + " " + order.details, theme::textDim);
            roomOrderControl(B::PriOrder);
            ImGui::PopID();
            bool others = false;
            for (const auto *info : settingsOf(group, Tier::Everyday)) others |= info->id != B::PriOrder && visible(*info);
            if (others && beginRows("others")) {
                ImGui::Spacing();
                for (const auto *info : settingsOf(group, Tier::Everyday))
                    if (info->id != B::PriOrder && visible(*info)) row(*info);
                ImGui::EndTable();
            }
        }

        // Expansion goals: chips in rank lanes, dragged between them.
        void objectiveRanksLayout() {
            const EntryId list = B::ExpObjectives;
            if (current[list].native || !current[list].valid) {
                ui::wrapped(lang::text("ui.goals.original"), theme::original);
                if (ImGui::Button(lang::text("ui.goals.use_goals"))) {
                    if (!supplied[list].native && supplied[list].valid) set(list, supplied[list]);
                    else set(list, explicitItems(allowedItems(list)));
                }
                return;
            }
            const std::vector<int> pursued = current[list].items;
            const auto rankOf = [&](int objective) {
                const EntryId id = objectiveRank[objective];
                if (!current[id].native) return current[id].number;
                if (objective == 0) return 1;
                const auto at = std::find(pursued.begin(), pursued.end(), objective);
                return at == pursued.end() ? 0 : std::min(rankCount, int(at - pursued.begin()) + 1);
            };
            int dropObjective = -1, dropLane = -1;
            const float laneWidth = std::max(px(96), (ImGui::GetContentRegionAvail().x - px(8)) / float(rankCount + 1));
            if (ImGui::BeginTable("ranks", rankCount + 1,
                                  ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedSame)) {
                for (int lane = 1; lane <= rankCount + 1; ++lane)
                    ImGui::TableSetupColumn(lane <= rankCount ? lang::format("ui.goals.rank", {std::to_string(lane)}).c_str()
                                                              : copyText("shared.not_pursued"),
                                            ImGuiTableColumnFlags_WidthFixed, laneWidth - px(10));
                ImGui::TableHeadersRow();
                ImGui::TableNextRow(0, px(150));
                for (int lane = 1; lane <= rankCount + 1; ++lane) {
                    ImGui::TableSetColumnIndex(lane - 1);
                    ImGui::PushID(lane);
                    const ImVec2 laneMin = ImGui::GetCursorScreenPos();
                    for (int objective = 0; objective <= objectiveCount; ++objective) {
                        const bool inList = objective == 0 || contains(pursued, objective);
                        const int rank = inList ? rankOf(objective) : 0;
                        const int at = inList ? std::clamp(rank, 1, rankCount) : rankCount + 1;
                        if (at != lane) continue;
                        objectiveChip(objective, laneWidth - px(16), inList && current[objectiveRank[objective]].native);
                    }
                    // The whole lane accepts a drop.
                    const ImVec2 laneMax(laneMin.x + laneWidth - px(10), laneMin.y + px(150));
                    markRect("rank:" + std::to_string(lane), laneMin, laneMax);
                    if (ImGui::BeginDragDropTargetCustom(ImRect(laneMin, laneMax), ImGui::GetID("lane"))) {
                        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload("AAO_OBJECTIVE")) {
                            dropObjective = *static_cast<const int *>(payload->Data);
                            dropLane = lane;
                        }
                        ImGui::EndDragDropTarget();
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            if (dropObjective >= 0) {
                if (dropLane > rankCount) {
                    if (dropObjective == 0) say(lang::text("ui.status.attacks_not_left_out"), theme::orange);
                    else if (pursued.size() <= 1) say(lang::text("ui.status.one_goal_needed"), theme::orange);
                    else {
                        std::vector<int> items = pursued;
                        items.erase(std::find(items.begin(), items.end(), dropObjective));
                        set(list, explicitItems(items));
                    }
                } else {
                    if (dropObjective != 0 && !contains(pursued, dropObjective)) {
                        std::vector<int> items = pursued;
                        items.push_back(dropObjective);
                        set(list, explicitItems(items));
                    }
                    set(objectiveRank[dropObjective], explicitValue(dropLane));
                }
            }
            ui::wrappedSmall(lang::text("ui.goals.hint"), theme::textDim);
            // The English title stays the node's ID, so that its state does not depend on the language.
            if (ImGui::TreeNode("Details of the goals", "%s", lang::text("ui.goals.details"))) {
                if (beginRows("goal rows")) {
                    row(settingInfo(list));
                    for (int objective = 0; objective <= objectiveCount; ++objective)
                        if (visible(settingInfo(objectiveRank[objective]))) row(settingInfo(objectiveRank[objective]));
                    ImGui::EndTable();
                }
                ImGui::TreePop();
            }
        }

        void objectiveChip(int objective, float width, bool originalRank) {
            ImGui::PushID(objective);
            const std::string name = objective == 0 ? std::string(lang::text("ui.goals.attacks"))
                                                    : itemDisplayName(ItemSpace::Objectives, objective);
            const std::string icon = objective == 0 ? "GUI\\Creatures\\Evil\\black_knight.png"
                                                    : itemIconName(ItemSpace::Objectives, objective);
            const ImVec2 min = ImGui::GetCursorScreenPos();
            const float height = px(34);
            ImGui::InvisibleButton("chip", ImVec2(width, height));
            mark("goal:" + std::to_string(objective));
            const bool hovered = ImGui::IsItemHovered();
            ImDrawList *draw = ImGui::GetWindowDrawList();
            const ImVec2 max(min.x + width, min.y + height);
            draw->AddRectFilled(min, max, theme::u32(objective == 0 ? 0x3a1f17 : 0x30281d), px(4));
            draw->AddRect(min, max, theme::u32(hovered ? theme::gold : originalRank ? theme::original : theme::border),
                          px(4));
            const Picture image = textures().get(icon);
            const float iconSize = height - px(6);
            if (image) draw->AddImage(ImTextureRef(image.id), ImVec2(min.x + px(3), min.y + px(3)),
                                      ImVec2(min.x + px(3) + iconSize, min.y + px(3) + iconSize));
            const float textX = min.x + (image ? iconSize + px(8) : px(8));
            ImGui::PushFont(nullptr, theme::smallSize);
            draw->PushClipRect(min, max, true);
            draw->AddText(ImVec2(textX, min.y + (height - ImGui::GetFontSize()) * 0.5f),
                          theme::u32(originalRank ? theme::original : theme::text), name.c_str());
            draw->PopClipRect();
            ImGui::PopFont();
            if (hovered && !ImGui::GetDragDropPayload())
                ImGui::SetTooltip("%s", lang::format(originalRank ? "ui.goals.chip_tooltip_original" : "ui.goals.chip_tooltip",
                                                     {name})
                                            .c_str());
            if (ImGui::BeginDragDropSource()) {
                ImGui::SetDragDropPayload("AAO_OBJECTIVE", &objective, sizeof(objective));
                ImGui::TextUnformatted(name.c_str());
                ImGui::EndDragDropSource();
            }
            ImGui::PopID();
        }

        void portalStagesLayout(const GroupInfo &group) {
            if (beginRows("switch")) {
                row(settingInfo(B::ExpStagedPortals));
                ImGui::EndTable();
            }
            ImGui::Spacing();
            const bool off = !on(B::ExpStagedPortals);
            if (off) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.55f);
            if (ImGui::BeginTable("stages", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn(lang::text("ui.stages.portals_owned"), ImGuiTableColumnFlags_WidthFixed, px(130));
                ImGui::TableSetupColumn(lang::text("ui.stages.all_of"));
                ImGui::TableSetupColumn(lang::text("ui.stages.one_of"));
                ImGui::TableSetupColumn(lang::text("ui.stages.and_one_of"));
                ImGui::TableHeadersRow();
                for (int stage = 1; stage <= 3; ++stage) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::AlignTextToFramePadding();
                    ui::text(lang::text(stage == 1   ? "ui.stages.one"
                                        : stage == 2 ? "ui.stages.two"
                                                     : "ui.stages.three_or_more"),
                             theme::text);
                    int column = 1;
                    for (const auto *info : settingsOf(group, Tier::Everyday)) {
                        if (info->item != stage) continue;
                        ImGui::TableSetColumnIndex(column++);
                        cell(info->id, px(60));
                    }
                }
                ImGui::EndTable();
            }
            if (off) ImGui::PopStyleVar();
        }

        // The requirements of the goals. The "every goal" column is everyday; the column of each goal
        // is advanced, shown on the Advanced page.
        void requirementsLayout(const GroupInfo &group, Tier tier) {
            static const char *const keys[] = {"required_rooms", "required_rooms2", "required_rooms3",
                                               "minimum_creatures", "minimum_average_level", "available_after_ticks",
                                               "take_guarded", "guarded_minimum_creatures",
                                               "guarded_minimum_average_level"};
            // The language file's keys of the rows' labels, in the order of `keys`.
            static const char *const labels[] = {"ui.requirements.rooms_all_of", "ui.requirements.rooms_one_of",
                                                 "ui.requirements.rooms_and_one_of", "ui.requirements.fighters",
                                                 "ui.requirements.average_level", "ui.requirements.not_before",
                                                 "ui.requirements.take_guarded", "ui.requirements.fighters_if_guarded",
                                                 "ui.requirements.level_if_guarded"};
            const auto inTier = settingsOf(group, tier);
            std::vector<int> objectives;
            for (int objective : {0, 1, 2, 4, 5, 6})
                if (std::any_of(inTier.begin(), inTier.end(), [&](const SettingInfo *info) { return info->item == objective; }))
                    objectives.push_back(objective);
            if (objectives.empty()) return;
            if (!ImGui::BeginTable("requirements", int(objectives.size()) + 1,
                                   ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_BordersInnerV |
                                       ImGuiTableFlags_SizingStretchSame))
                return;
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, px(150));
            for (int objective : objectives)
                ImGui::TableSetupColumn(objective == 0 ? lang::text("ui.requirements.every_goal")
                                                       : itemDisplayName(ItemSpace::Objectives, objective).c_str());
            ImGui::TableHeadersRow();
            for (int k = 0; k < 9; ++k) {
                const bool any = std::any_of(inTier.begin(), inTier.end(), [&](const SettingInfo *info) {
                    return std::string_view(B::descriptors[info->id].key) == keys[k];
                });
                if (!any) continue;
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::AlignTextToFramePadding();
                ui::text(lang::text(labels[k]), theme::text);
                for (size_t c = 0; c < objectives.size(); ++c) {
                    ImGui::TableSetColumnIndex(int(c) + 1);
                    for (const auto *info : inTier)
                        if (info->item == objectives[c] && std::string_view(B::descriptors[info->id].key) == keys[k])
                            cell(info->id, -FLT_MIN);
                }
            }
            ImGui::EndTable();
            ui::wrappedSmall(lang::text(tier == Tier::Everyday ? "ui.requirements.hint" : "ui.requirements.hint_advanced"),
                             theme::textDim);
        }

        // One row per creature type: always unwanted, (before the Temple) the rooms and the number kept, the maximum.
        void creatureTable(const GroupInfo &group, EntryId alwaysId, bool rooms, bool elites) {
            if (!ImGui::BeginTable(elites ? "elites" : "creatures", rooms ? 5 : 3,
                                   ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg))
                return;
            ImGui::TableSetupColumn(lang::text("ui.expel.creature"),
                                    rooms ? ImGuiTableColumnFlags_WidthFixed : ImGuiTableColumnFlags_WidthStretch,
                                    rooms ? px(190) : 1.0f);
            ImGui::TableSetupColumn(lang::text("ui.expel.always"), ImGuiTableColumnFlags_WidthFixed, px(rooms ? 64.0f : 110.0f));
            if (rooms) {
                ImGui::TableSetupColumn(lang::text("ui.expel.if_rooms_exist"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
                ImGui::TableSetupColumn(lang::text("ui.expel.keep"), ImGuiTableColumnFlags_WidthFixed, px(80));
            }
            ImGui::TableSetupColumn(lang::text("ui.expel.at_most"), ImGuiTableColumnFlags_WidthFixed, px(rooms ? 80.0f : 110.0f));
            ImGui::TableHeadersRow();
            for (const auto &named : B::creatureNames) {
                const int creature = named.type;
                if (isEliteCreature(creature) != elites) continue;
                ImGui::PushID(creature);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                const std::string name = itemDisplayName(ItemSpace::Creatures, creature);
                ui::picture(itemIcon(ItemSpace::Creatures, creature), px(30), ui::fallbackLabel(name));
                if (elites) eliteMark();
                ImGui::SameLine();
                ImGui::AlignTextToFramePadding();
                ui::text(name, theme::text);
                ImGui::TableSetColumnIndex(1);
                const Value always = effective(alwaysId);
                bool unwanted = contains(always.items, creature);
                if (ImGui::Checkbox("##always", &unwanted)) {
                    std::vector<int> items = always.items;
                    if (unwanted) items.push_back(creature);
                    else items.erase(std::find(items.begin(), items.end(), creature));
                    set(alwaysId, explicitItems(items));
                }
                for (const auto *info : settingsOf(group, Tier::Everyday)) {
                    if (info->item != creature) continue;
                    const std::string_view section = B::descriptors[info->id].section;
                    if (section.ends_with("recipes")) continue;
                    const bool roomRule = section.ends_with("if_rooms_exist");
                    ImGui::TableSetColumnIndex(roomRule ? 2 : section.ends_with("keep") ? 3 : rooms ? 4 : 2);
                    cell(info->id, roomRule ? px(70) : -FLT_MIN);
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }

        void creatureTables(const GroupInfo &group, EntryId alwaysId, bool rooms) {
            creatureTable(group, alwaysId, rooms, false);
            if (ImGui::TreeNode("Elite creatures", "%s", lang::text("ui.expel.elites"))) { // the English title stays the ID
                creatureTable(group, alwaysId, rooms, true);
                ImGui::TreePop();
            }
        }

        void creatureRulesLayout(const GroupInfo &group) {
            if (beginRows("always")) {
                row(settingInfo(B::ExpelAlways));
                ImGui::EndTable();
            }
            ImGui::Spacing();
            creatureTables(group, B::ExpelAlways, true);
            ui::wrappedSmall(lang::text("ui.expel.hint"), theme::textDim);
        }

        // The rules of one creature type while the keeper has a working Temple: its mode and the one number the mode
        // uses. The mode is read from the two lists: Exchange only (its list; it wins), Remove (the always list), else
        // Keep. The number is the type's [creatures.sacrifice.maximum]: the Maximum of Keep (none: Unlimited), the Keep
        // at least of Exchange only (none: 0); Remove has none. A change of mode clears the number, whose meaning changes.
        enum class TempleMode { Keep, Remove, Exchange };

        TempleMode templeMode(int creature) const {
            if (contains(effective(B::SacExchangeOnly).items, creature)) return TempleMode::Exchange;
            return contains(effective(B::SacAlways).items, creature) ? TempleMode::Remove : TempleMode::Keep;
        }

        void setTempleMode(int creature, TempleMode mode, EntryId numberId) {
            const auto list = [&](EntryId id, bool member) {
                std::vector<int> items = effective(id).items;
                const auto at = std::find(items.begin(), items.end(), creature);
                if (member == (at != items.end())) return;
                if (member) items.push_back(creature);
                else items.erase(at);
                set(id, explicitItems(items));
            };
            list(B::SacAlways, mode == TempleMode::Remove);
            list(B::SacExchangeOnly, mode == TempleMode::Exchange);
            setNative(numberId);
        }

        void templeCreatureTable(const GroupInfo &group, bool elites) {
            if (!ImGui::BeginTable(elites ? "temple elites" : "temple creatures", 3,
                                   ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg))
                return;
            ImGui::TableSetupColumn(lang::text("ui.expel.creature"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn(lang::text("ui.temple.mode"), ImGuiTableColumnFlags_WidthFixed, px(150));
            ImGui::TableSetupColumn(lang::text("ui.temple.number"), ImGuiTableColumnFlags_WidthFixed, px(250));
            ImGui::TableHeadersRow();
            const char *const modes[] = {lang::text("ui.temple.mode.keep"), lang::text("ui.temple.mode.remove"),
                                         lang::text("ui.temple.mode.exchange")};
            for (const auto &named : B::creatureNames) {
                const int creature = named.type;
                if (isEliteCreature(creature) != elites) continue;
                const SettingInfo *number = nullptr;
                for (const auto *info : settingsOf(group, Tier::Everyday))
                    if (info->item == creature &&
                        std::string_view(B::descriptors[info->id].section) == "creatures.sacrifice.maximum")
                        number = info;
                if (!number) continue;
                ImGui::PushID(creature);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                const std::string name = itemDisplayName(ItemSpace::Creatures, creature);
                ui::picture(itemIcon(ItemSpace::Creatures, creature), px(30), ui::fallbackLabel(name));
                if (elites) eliteMark();
                ImGui::SameLine();
                ImGui::AlignTextToFramePadding();
                ui::text(name, theme::text);

                ImGui::TableSetColumnIndex(1);
                const TempleMode mode = templeMode(creature);
                int chosen = int(mode);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##mode", &chosen, modes, 3) && chosen != int(mode))
                    setTempleMode(creature, TempleMode(chosen), number->id);
                mark("temple mode:" + std::to_string(creature));
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", lang::text("ui.temple.mode.tooltip"));

                ImGui::TableSetColumnIndex(2);
                const Value value = current[number->id];
                const unsigned colour = modified(number->id) ? theme::orange : changedFromDefault(number->id) ? theme::gold
                                        : differsOriginal(number->id) ? theme::original : theme::text;
                int count = value.native ? 0 : value.number;
                const auto store = [&](int wanted) {
                    if (wanted <= 0) {
                        setNative(number->id);
                        return;
                    }
                    Value next;
                    next.native = false;
                    next.number = std::min(wanted, 200);
                    set(number->id, next);
                };
                ImGui::AlignTextToFramePadding();
                if (mode == TempleMode::Remove) {
                    ui::text("-", theme::textFaint);
                } else if (mode == TempleMode::Keep) {
                    bool unlimited = count == 0;
                    if (ImGui::Checkbox(lang::text("ui.temple.unlimited"), &unlimited)) store(unlimited ? 0 : 5);
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", lang::text("ui.temple.maximum.tooltip"));
                    if (count != 0) {
                        ImGui::SameLine();
                        ui::text(lang::text("ui.temple.maximum"), theme::textDim);
                        ImGui::SameLine();
                        ImGui::SetNextItemWidth(px(90));
                        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(colour));
                        if (ImGui::InputInt("##maximum", &count, 1, 10)) store(std::max(count, 1));
                        ImGui::PopStyleColor();
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", lang::text("ui.temple.maximum.tooltip"));
                    }
                } else {
                    ui::text(lang::text("ui.temple.keep_at_least"), theme::textDim);
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(px(90));
                    ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(colour));
                    if (ImGui::InputInt("##least", &count, 1, 10)) store(count);
                    ImGui::PopStyleColor();
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", lang::text("ui.temple.keep_at_least.tooltip"));
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }

        // The rules while the keeper has a working Temple: the switch, which creatures are unwanted then, and one row per
        // recipe of the 1.7 data: its offerings and the creature it gives, with pictures where the game has them, its
        // checkbox, and the warnings that apply to it.
        void templeRecipesLayout(const GroupInfo &group) {
            if (beginRows("switch")) {
                row(settingInfo(B::SacEnabled));
                ImGui::EndTable();
            }
            const bool enabled = on(B::SacEnabled);
            for (const auto &finding : findings)
                if (finding.code == "temple.off") ui::wrappedSmall(finding.text, theme::orange);
            ImGui::Spacing();
            if (!enabled) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.55f);
            templeCreatureTable(group, false);
            if (ImGui::TreeNode("Elite creatures", "%s", lang::text("ui.expel.elites"))) { // the English title stays the ID
                templeCreatureTable(group, true);
                ImGui::TreePop();
            }
            if (!enabled) ImGui::PopStyleVar();
            ui::wrappedSmall(lang::text("ui.temple.modes_hint"), theme::textDim);
            for (const auto &finding : findings)
                if (finding.code == "temple.exchange_unused") ui::wrappedSmall(finding.text, theme::orange);
            ImGui::Spacing();
            const auto creatureName = [&](int type) { return itemDisplayName(ItemSpace::CreaturesAndHeroes, type); };
            if (ImGui::BeginTable("recipes", 3, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp |
                                                    ImGuiTableFlags_RowBg)) {
                ImGui::TableSetupColumn(lang::text("ui.temple.ingredients"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
                ImGui::TableSetupColumn(lang::text("ui.temple.reward"), ImGuiTableColumnFlags_WidthFixed, px(200));
                ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, px(40));
                ImGui::TableHeadersRow();
                int recipeIndex = -1;
                for (const auto &recipe : B::sacrificeRecipes) {
                    ++recipeIndex;
                    const SettingInfo *info = nullptr;
                    for (const auto *candidate : settingsOf(group, Tier::Everyday))
                        if (std::string_view(B::descriptors[candidate->id].section) == "creatures.sacrifice.recipes" &&
                            std::string_view(B::descriptors[candidate->id].key) == recipe.key)
                            info = candidate;
                    if (!info) continue;
                    ImGui::PushID(recipe.key);
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    const bool active = on(info->id);
                    if (!enabled) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.55f);
                    // The warnings of this recipe (consistency.h): an ingredient that is never unwanted, a reward that is
                    // itself unwanted, a hero as the reward.
                    std::vector<std::string> warnings;
                    for (const auto &finding : findings)
                        if (finding.item == recipeIndex && consistency::templeFinding(finding))
                            warnings.push_back(finding.text);
                    for (unsigned k = 0; k < recipe.count; ++k) {
                        if (k) {
                            ImGui::SameLine();
                            ImGui::AlignTextToFramePadding();
                            ui::text("+", theme::textDim);
                            ImGui::SameLine();
                        }
                        if (recipe.kinds[k] == 1) {
                            const std::string name = creatureName(recipe.ids[k]);
                            ui::picture(itemIcon(ItemSpace::CreaturesAndHeroes, recipe.ids[k]), px(30),
                                        ui::fallbackLabel(name));
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", name.c_str());
                            ImGui::SameLine();
                            ImGui::AlignTextToFramePadding();
                            ui::text(name, theme::text);
                        } else {
                            const std::string name = itemDisplayName(ItemSpace::Spells, recipe.ids[k]);
                            ui::picture(itemIcon(ItemSpace::Spells, recipe.ids[k]), px(30), ui::fallbackLabel(name));
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", name.c_str());
                            ImGui::SameLine();
                            ImGui::AlignTextToFramePadding();
                            ui::text(lang::format("ui.temple.spell", {name}), theme::text);
                        }
                    }
                    ImGui::TableSetColumnIndex(1);
                    const std::string reward = creatureName(recipe.reward);
                    ui::picture(itemIcon(ItemSpace::CreaturesAndHeroes, recipe.reward), px(30), ui::fallbackLabel(reward));
                    ImGui::SameLine();
                    ImGui::AlignTextToFramePadding();
                    ui::boldText(reward, theme::gold);
                    ImGui::TableSetColumnIndex(2);
                    bool checked = active;
                    if (ImGui::Checkbox("##recipe", &checked)) {
                        Value value;
                        value.native = false;
                        value.number = checked ? 1 : 0;
                        set(info->id, value);
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", info->summary.c_str());
                    if (!enabled) ImGui::PopStyleVar();
                    for (const auto &warning : warnings) {
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ui::wrappedSmall(warning, theme::orange);
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ui::wrappedSmall(lang::text("ui.temple.hint"), theme::textDim);
        }

        // Conversion boards: creatures dragged between the categories of one board.
        void conversionBoard(const GroupInfo &group, bool heroes) {
            const std::string section = heroes ? "prisoners.heroes" : "prisoners.keepers";
            std::vector<const SettingInfo *> lanes(6, nullptr);
            for (const auto *info : settingsOf(group, Tier::Everyday))
                if (B::descriptors[info->id].section == section) lanes[size_t(info->item)] = info;
            std::vector<int> pool;
            if (heroes)
                for (const auto &hero : B::heroNames) pool.push_back(hero.type);
            else
                for (const auto &creature : B::creatureNames) pool.push_back(creature.type);
            const auto laneOf = [&](int creature) {
                for (int lane = 0; lane < 6; ++lane)
                    if (lanes[size_t(lane)] && contains(effective(lanes[size_t(lane)]->id).items, creature)) return lane;
                return 6;
            };
            int dropCreature = -1, dropLane = -1;
            const std::string titles[] = {lang::text("ui.conversion.very_high"), lang::text("ui.conversion.high"),
                                          lang::text("ui.conversion.medium"),    lang::text("ui.conversion.low"),
                                          lang::text("ui.conversion.minimal"),   lang::text("ui.conversion.never"),
                                          copyText("shared.unlisted")};
            const float laneWidth = std::max(px(110), (ImGui::GetContentRegionAvail().x - px(8)) / 7.0f);
            ImGui::PushID(heroes ? "heroes" : "keepers");
            if (ImGui::BeginTable("board", 7, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedSame)) {
                for (int lane = 0; lane < 7; ++lane)
                    ImGui::TableSetupColumn(titles[lane].c_str(), ImGuiTableColumnFlags_WidthFixed, laneWidth - px(10));
                ImGui::TableHeadersRow();
                ImGui::TableNextRow(0, px(heroes ? 90.0f : 130.0f));
                for (int lane = 0; lane < 7; ++lane) {
                    ImGui::TableSetColumnIndex(lane);
                    ImGui::PushID(lane);
                    const ImVec2 laneMin = ImGui::GetCursorScreenPos();
                    const float icon = px(34);
                    const float right = laneMin.x + laneWidth - px(10);
                    // Every creature in a list, the other board's too; the pool's own when unlisted.
                    std::vector<int> shown;
                    if (lane < 6 && lanes[size_t(lane)]) shown = effective(lanes[size_t(lane)]->id).items;
                    else
                        for (int creature : pool)
                            if (laneOf(creature) == 6) shown.push_back(creature);
                    for (size_t i = 0; i < shown.size(); ++i) {
                        const int creature = shown[i];
                        ImGui::PushID(creature);
                        const std::string name = itemDisplayName(ItemSpace::CreaturesAndHeroes, creature);
                        // A button of the picture, so that a drag can start on it.
                        ui::dragPicture("creature", itemIcon(ItemSpace::CreaturesAndHeroes, creature), ui::fallbackLabel(name),
                                        icon, lane == 5 ? 0.6f : 1.0f, lane == 5);
                        mark(std::string(heroes ? "heroes" : "keepers") + ":creature:" + std::to_string(creature));
                        if (isEliteCreature(creature)) eliteMark();
                        if (ImGui::IsItemHovered() && !ImGui::GetDragDropPayload())
                            ImGui::SetTooltip("%s", lang::format("ui.conversion.creature_tooltip", {name}).c_str());
                        if (ImGui::BeginDragDropSource()) {
                            ImGui::SetDragDropPayload("AAO_PRISONER", &creature, sizeof(creature));
                            ui::picture(itemIcon(ItemSpace::CreaturesAndHeroes, creature), icon, ui::fallbackLabel(name));
                            ImGui::TextUnformatted(name.c_str());
                            ImGui::EndDragDropSource();
                        }
                        ImGui::PopID();
                        if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + icon < right &&
                            i + 1 < shown.size())
                            ImGui::SameLine(0, px(4));
                    }
                    const ImVec2 laneMax(laneMin.x + laneWidth - px(10),
                                         std::max(ImGui::GetCursorScreenPos().y, laneMin.y + px(heroes ? 90.0f : 130.0f)));
                    markRect(std::string(heroes ? "heroes" : "keepers") + ":lane:" + std::to_string(lane), laneMin, laneMax);
                    if (ImGui::BeginDragDropTargetCustom(ImRect(laneMin, laneMax), ImGui::GetID("lane"))) {
                        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload("AAO_PRISONER")) {
                            dropCreature = *static_cast<const int *>(payload->Data);
                            dropLane = lane;
                        }
                        ImGui::EndDragDropTarget();
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::PopID();
            if (dropCreature >= 0) {
                for (int lane = 0; lane < 6; ++lane) {
                    if (!lanes[size_t(lane)]) continue;
                    const EntryId id = lanes[size_t(lane)]->id;
                    std::vector<int> items = effective(id).items;
                    const bool had = contains(items, dropCreature);
                    if (lane == dropLane && !had) items.push_back(dropCreature);
                    else if (lane != dropLane && had) items.erase(std::find(items.begin(), items.end(), dropCreature));
                    else continue;
                    set(id, explicitItems(items));
                }
            }
        }

        void conversionLayout(const GroupInfo &group) {
            if (beginRows("switch")) {
                row(settingInfo(B::PrisConversionPriorities));
                ImGui::EndTable();
            }
            const bool off = !on(B::PrisConversionPriorities);
            if (off) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.55f);
            ui::boldText(lang::text("ui.conversion.heroes"), theme::gold);
            conversionBoard(group, true);
            ImGui::Spacing();
            ui::boldText(lang::text("ui.conversion.keepers"), theme::gold);
            conversionBoard(group, false);
            if (off) ImGui::PopStyleVar();
            if (ImGui::SmallButton(lang::text("ui.conversion.restore_defaults"))) {
                for (const auto *info : settingsOf(group, Tier::Everyday))
                    if (info->id != B::PrisConversionPriorities) restoreDefault(info->id);
            }
        }

        // My Keeper's starting point and the button that chooses another.
        void startingPointLine() {
            ImGui::Spacing();
            ImGui::AlignTextToFramePadding();
            ui::text(lang::format("ui.start.label", {startName(start.profile)}), theme::text);
            ImGui::SameLine();
            if (ImGui::Button(lang::text("ui.start.button"))) ImGui::OpenPopup("start");
            mark("start");
            if (ImGui::BeginPopup("start")) {
                const auto item = [&](int from, const char *name) {
                    if (ImGui::MenuItem(startName(from).c_str(), nullptr, from == start.profile)) {
                        startChoice = from;
                        openStart = true;
                    }
                    mark(std::string("start:") + name);
                };
                item(fromOriginal, "ORIGINAL");
                for (const unsigned p : startingProfiles()) item(int(p), aao::profiles::table[p].name);
                ImGui::EndPopup();
            }
            if (startChanged)
                ui::wrappedSmall(lang::format("ui.start.newer", {startName(start.profile), std::to_string(startChanged)}),
                                 theme::orange);
        }
        void startFrom(int from) {
            const TransferResult result = startMyKeeper(*install, from);
            if (!result.ok) {
                transferFailed(result, "ui.status.not_started");
                return;
            }
            pendingNumbers.clear();
            load();
            say(lang::format(result.backup ? "ui.status.started_backup" : "ui.status.started", {startName(from)}), theme::green);
        }

        void overviewLayout() {
            int changed = 0, original = 0, unsaved = 0, fromOriginal = 0;
            for (int i = 0; i < B::Count; ++i) {
                changed += changedFromDefault(EntryId(i));
                fromOriginal += differsOriginal(EntryId(i));
                original += current[size_t(i)].native;
                unsaved += modified(EntryId(i));
            }
            // The profile's own picture (the application icon for AAO - Normal).
            ui::picture(profileIcon(profile), px(64), "AAO");
            ImGui::SameLine();
            ImGui::BeginGroup();
            ui::heading(profileLabel(profile), theme::headingSize, theme::gold);
            ui::wrappedSmall(lang::format("ui.overview.profile_users", {profileLabel(profile)}), theme::textDim);
            ui::wrappedSmall(toUtf8(files.active.wstring()), theme::textFaint);
            ImGui::EndGroup();
            ImGui::Spacing();
            ui::wrapped(unsaved ? ownFormat("ui.overview.counts_unsaved", {std::to_string(changed), std::to_string(original),
                                                                              std::to_string(unsaved)})
                                : ownFormat("ui.overview.counts", {std::to_string(changed), std::to_string(original)}),
                        theme::text);
            ui::wrapped(lang::format("ui.overview.counts_original", {std::to_string(fromOriginal)}), theme::original);
            ImGui::Spacing();
            ui::text(lang::text("shared.original"), theme::original);
            ImGui::SameLine();
            ui::wrappedSmall(lang::text("ui.overview.original_legend"), theme::textDim);
            ui::text(own("shared.aao_default"), theme::gold);
            ImGui::SameLine();
            if (profile == myKeeper()) ui::wrappedSmall(lang::text("ui.start.help"), theme::textDim);
            else ui::wrappedSmall(lang::format("ui.overview.default_legend",
                                               {profileLabel(profile), toUtf8(files.defaults.filename().wstring())}),
                                  theme::textDim);
            if (profile == myKeeper()) startingPointLine();
            // Advanced AI settings a file edited by hand holds: kept, not offered here.
            int byHand = 0;
            for (const auto &info : settings()) byHand += !offered(info) && !(current[info.id] == supplied[info.id]);
            if (byHand) {
                ImGui::Spacing();
                ui::wrappedSmall(lang::format("ui.advanced.by_hand", {std::to_string(byHand)}), theme::orange);
            }
            // Settings that are on and do nothing, apart from the conflicts: each with what it needs and the way there.
            const auto idle = requirements::notWorking(current);
            if (!idle.empty()) {
                ImGui::Spacing();
                ui::wrappedSmall(lang::format("ui.needs.overview", {std::to_string(idle.size())}), theme::orange);
                mark("overview:not_working");
                for (const EntryId id : idle) {
                    const SettingInfo &info = settingInfo(id);
                    if (!offered(info)) continue;
                    ImGui::PushID(int(id));
                    if (ImGui::SmallButton(info.label.c_str())) {
                        std::snprintf(search, sizeof(search), "%s", entryName(id).c_str());
                        scrollTop = true;
                    }
                    ImGui::SameLine();
                    ui::wrappedSmall(idleText(id), theme::orange);
                    ImGui::PopID();
                }
            }
            // The logical checks of the whole profile; each is also shown in its own group.
            int conflicts = 0, advisories = 0;
            const auto warning = [](const consistency::Finding &finding) { // the overview lists warnings, not notes
                return !consistency::templeFinding(finding) && finding.severity != consistency::Severity::Note;
            };
            for (const auto &finding : findings) {
                if (!warning(finding)) continue;
                (finding.severity == consistency::Severity::Contradiction ? conflicts : advisories) += 1;
            }
            ImGui::Spacing();
            if (!conflicts && !advisories) {
                ui::wrappedSmall(lang::text("ui.check.overview.none"), theme::textDim);
            } else {
                ui::wrappedSmall(lang::format("ui.check.overview.counts", {std::to_string(conflicts), std::to_string(advisories)}),
                                 conflicts ? theme::red : theme::orange);
                int index = 0;
                for (const auto &finding : findings) {
                    if (!warning(finding)) continue;
                    ImGui::PushID(index++);
                    if (const GroupInfo *where = findGroup(finding.group)) {
                        if (ImGui::SmallButton(where->title.c_str())) goTo(where->page, where->key);
                        ImGui::SameLine();
                    }
                    drawFinding(finding);
                    ImGui::PopID();
                }
            }
        }

        // ---------------------------------------------------------------------------------------------------------
        // Pages.

        void goTo(Page target, const std::string &group = {}) {
            page = target;
            scrollToGroup = group;
            scrollTop = group.empty();
            search[0] = 0;
        }

        // The warnings of the logical checks (consistency.h) that belong to a group, below its settings: a conflict
        // between settings in red, a possible problem in orange, as the Temple recipes show theirs. They are computed
        // from the values on screen at every frame, so they follow an edit, an import and a copied profile at once.
        // The Temple's own warnings are drawn inside its layout.
        static bool usesGoldFigures(const consistency::Finding &finding) {
            return (finding.code.rfind("order.", 0) == 0 && finding.code != "order.treasury_not_first") ||
                   finding.code == "portals.stage_room_blocked" || finding.code == "attack.waits_for_blocked_room";
        }
        void drawFinding(const consistency::Finding &finding) const {
            const bool conflict = finding.severity == consistency::Severity::Contradiction;
            const bool note = finding.severity == consistency::Severity::Note; // what the keeper will do; no warning
            ui::wrappedSmall(std::string(lang::text(conflict ? "ui.check.label.contradiction"
                                                    : note ? "ui.check.label.note" : "ui.check.label.advisory")) +
                                 " " + finding.text,
                             conflict ? theme::red : note ? theme::textDim : theme::orange);
        }
        void drawFindings(const GroupInfo &group) const {
            bool any = false, gold = false;
            for (const auto &finding : findings) {
                if (finding.group != group.key || consistency::templeFinding(finding)) continue;
                if (!any) ImGui::Spacing();
                any = true;
                gold |= usesGoldFigures(finding);
                drawFinding(finding);
            }
            if (gold) ui::wrappedSmall(lang::text("ui.check.standard_data"), theme::textFaint);
        }

        // A group's heading (no picture in headings) with its reset menu for the settings of one tier.
        void groupHeader(const GroupInfo &group, const std::string &title, Tier tier) {
            const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
            ui::heading(title, theme::headingSize, theme::gold);
            // The group's reset menu, at the right.
            const bool hasSettings = tierCount(group, tier) > 0;
            if (hasSettings) {
                ImGui::SameLine(right - px(70));
                if (ImGui::SmallButton(lang::text("ui.group.reset"))) ImGui::OpenPopup("group reset");
                if (ImGui::BeginPopup("group reset")) {
                    const auto apply = [&](bool defaultsWanted, Tier tier) {
                        for (const auto &info : settings())
                            if (info.group == group.key && info.tier == tier && offered(info))
                                defaultsWanted ? restoreDefault(info.id) : setNative(info.id);
                    };
                    if (ImGui::MenuItem(own("ui.group.restore_defaults"))) apply(true, tier);
                    if (ImGui::MenuItem(lang::text("ui.group.use_original"))) apply(false, tier);
                    ImGui::EndPopup();
                }
            }
            if (!group.intro.empty())
                ui::wrappedSmall(group.key == "general.overview" ? std::string(own("group.general.overview.intro")) : std::string(group.intro),
                                 theme::textDim);
            ImGui::Spacing();
        }

        // Whether a group has anything for the active filter: its own settings, or its Advanced or Developer ones.
        bool groupShown(const GroupInfo &group) const {
            if (group.layout == Layout::Overview) return true;
            // A group with nothing for this page and profile is no empty card.
            if (!filtering()) return tierCount(group, Tier::Everyday) || tierCount(group, Tier::Advanced);
            return tierTouched(group, Tier::Everyday) || tierTouched(group, Tier::Advanced) ||
                   (developer && tierTouched(group, Tier::Developer));
        }

        void drawGroup(const GroupInfo &group) {
            ImGui::PushID(group.key.c_str());
            if (scrollToGroup == group.key) {
                ImGui::SetScrollHereY(0.0f);
                scrollToGroup.clear();
            }
            ui::beginCard("card");
            groupHeader(group, group.title, Tier::Everyday);
            // A filter shows the matching settings of every layout as rows: the pictures of room sizes, the order, the
            // ranks, the stages, the creature rules and the conversion boards would show the others too.
            if (filtering() && group.layout != Layout::Overview) rowsLayout(group, Tier::Everyday);
            else switch (group.layout) {
            case Layout::Rows: rowsLayout(group, Tier::Everyday); break;
            case Layout::RoomSizes: roomSizesLayout(group); break;
            case Layout::BuildOrder: buildOrderLayout(group); break;
            case Layout::ObjectiveRanks: objectiveRanksLayout(); break;
            case Layout::PortalStages: portalStagesLayout(group); break;
            case Layout::Requirements: requirementsLayout(group, Tier::Everyday); break;
            case Layout::CreatureRules: creatureRulesLayout(group); break;
            case Layout::TempleRecipes: templeRecipesLayout(group); break;
            case Layout::ConversionBoards: conversionLayout(group); break;
            case Layout::Overview: overviewLayout(); break;
            }
            drawFindings(group);
            const int advanced = tierCount(group, Tier::Advanced);
            if (advanced > 0) {
                ImGui::Spacing();
                if (ImGui::SmallButton(lang::format(advanced == 1 ? "ui.group.advanced_one" : "ui.group.advanced_many",
                                                    {std::to_string(advanced)})
                                           .c_str()))
                    goTo(Page::Advanced, group.key);
            }
            ui::endCard();
            ImGui::PopID();
        }

        // A page's heading (no picture; the navigation shows the page's picture).
        // As the configurator of a mod the program starts nothing: its Launch game page is the page of the Testing mode.
        bool moduleMode() const { return install && install->module(); }
        PageInfo shown(PageInfo info) const {
            if (moduleMode() && info.page == Page::Launch) {
                info.title = copyText("launcher.testing_mode.display_name");
                info.icon = "GUI\\Rooms\\pit.png";
            }
            return info;
        }

        void drawPageHeader(const PageInfo &info) {
            ui::heading(info.title, theme::titleSize, theme::gold);
            if (info.intro && *info.intro) ui::wrapped(info.intro, theme::textDim);
            ImGui::Spacing();
        }

        int tierCount(const GroupInfo &group, Tier tier) const {
            int count = 0;
            for (const auto &info : settings())
                if (info.group == group.key && info.tier == tier && offered(info)) ++count;
            return count;
        }

        bool tierTouched(const GroupInfo &group, Tier tier) const {
            for (const auto &info : settings())
                if (info.group == group.key && info.tier == tier && offered(info) && visible(info)) return true;
            return false;
        }

        // Advanced and Developer settings of one group, under "Page > Group".
        void tierCard(const GroupInfo &group, Tier tier) {
            ImGui::PushID(group.key.c_str());
            ImGui::PushID(int(tier));
            if (scrollToGroup == group.key && tier == Tier::Advanced) {
                ImGui::SetScrollHereY(0.0f);
                scrollToGroup.clear();
            }
            ui::beginCard("card");
            const std::string title = group.key.starts_with("developer.")
                ? group.title : std::string(pageInfo(group.page).title) + "  >  " + group.title;
            groupHeader(group, title, tier);
            if (group.layout == Layout::Requirements && !filtering()) requirementsLayout(group, tier);
            else rowsLayout(group, tier);
            ui::endCard();
            ImGui::PopID();
            ImGui::PopID();
        }

        void setDeveloper(bool wanted) {
            developer = wanted;
            writeSettings({{"developer", wanted ? "1" : "0"}});
            writeModuleStart(*install, launch, developer);
        }

        void rememberLaunch() {
            auto values = launchSettings(launch);
            if (moduleMode()) // the display, the sound and the process belong to the Flame Mod Manager and Flame
                for (const char *name : {"display", "window_size", "menu_resolution", "resolution", "sound", "priority", "background"})
                    std::erase_if(values, [&](const auto &value) { return value.first == std::string("launch.") + name; });
            writeSettings(values);
            writeModuleStart(*install, launch, developer);
        }

        void drawAdvancedPage() {
            drawPageHeader(pageInfo(Page::Advanced));
            for (const auto &group : groups()) {
                if (tierCount(group, Tier::Advanced) == 0) continue;
                if (filtering() && !tierTouched(group, Tier::Advanced)) continue;
                tierCard(group, Tier::Advanced);
            }
            // Developer options: listed only while the user has turned them on (the navigation's switch).
            if (!developer) return;
            ImGui::Spacing();
            ui::heading(lang::text("ui.developer.title"), theme::headingSize, theme::orange);
            ui::wrapped(copyText("shared.developer_warning"), theme::orange);
            ImGui::Spacing();
            for (const auto &group : groups()) {
                if (tierCount(group, Tier::Developer) == 0) continue;
                if (filtering() && !tierTouched(group, Tier::Developer)) continue;
                tierCard(group, Tier::Developer);
            }
        }

        // ---------------------------------------------------------------------------------------------------------
        // The Launch game page. The manager starts DKII-DX.exe itself, with the arguments and environment
        // Play-DK2-AAO.cmd gives for the options of launchArguments() (launcher.h); Testing mode is remembered while
        // off and never applied then.

        // A choice among named values, its labels and tooltips from the launcher's texts ("launcher.<name>.options.X").
        void launchChoice(const char *name, std::string &value, std::initializer_list<const char *> values,
                          float width) {
            const std::string base = std::string("launcher.") + name;
            const auto label = [&](const char *v) { return std::string(copyText((base + ".options." + v).c_str())); };
            ImGui::SetNextItemWidth(width);
            if (ImGui::BeginCombo((std::string("##") + name).c_str(), label(value.c_str()).c_str())) {
                for (const char *v : values) {
                    if (ImGui::Selectable(label(v).c_str(), value == v)) value = v;
                    const std::string help = optionalCopyText((base + ".option_descriptions." + v).c_str());
                    if (!help.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", help.c_str());
                }
                ImGui::EndCombo();
            }
            mark(std::string("launch:") + name);
        }

        // The label column of a launcher option: its name, and its description below.
        void launchLabel(const char *name) {
            const std::string base = std::string("launcher.") + name;
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ui::boldText(copyText((base + ".display_name").c_str()), theme::text);
            const std::string details = optionalCopyText((base + ".details").c_str());
            const std::string description = copyText((base + ".description").c_str());
            if (!details.empty()) ui::tooltip(copyText((base + ".display_name").c_str()), description + "\n\n" + details, {});
            ui::wrappedSmall(description, theme::textDim);
            ImGui::TableSetColumnIndex(1);
        }

        // The Local Keeper profile's choices: their names and pictures.
        static std::string localProfileLabel(const std::string &choice) {
            return copyText(("launcher.local_profile.options." + choice).c_str());
        }
        static std::string localProfileIcon(const std::string &choice) {
            if (choice == "ORIGINAL") return "GUI\\Rooms\\heart.png";
            for (unsigned p : offeredProfiles())
                if (std::string(aao::profiles::table[p].name) ==
                    (choice == "EASY" ? "AAO_Easy" : choice == "HARD" ? "AAO_Hard" : choice == "MYKEEPER" ? "AAO_MyKeeper" : "AAO_Normal"))
                    return profileIcon(p);
            return {};
        }

        // Starts the game (DKII-DX.exe itself, with the plan of launchPlan()), or with validateOnly
        // shows what a start would do. The interaction test never starts the game.
        void runLauncher(bool validateOnly) {
            launchTitle = validateOnly ? copyText("launcher.validate_only.display_name")
                                       : copyText("launcher.launch.display_name");
            const LaunchPlan plan = launchPlan(*install, launch, developer);
            std::string summary;
            for (const auto &line : plan.summary) summary += line + "\n";
            if (validateOnly) {
                const std::string missing = missingForLaunch(*install, launch, developer);
                launchOutput = summary + (missing.empty() ? std::string()
                                                          : "\n" + std::string(lang::text("ui.launch.missing")) + "\n" + missing);
                launchExit = missing.empty() ? 0 : 2;
                if (!recordMarks) openLaunchOutput = true;
                return;
            }
            if (recordMarks) {
                launchOutput = "not started: interaction test";
                launchExit = 0;
                return;
            }
            const LaunchResult result = startGame(*install, launch, developer);
            launchOutput = result.started ? summary : result.message;
            launchExit = result.started ? 0 : 4;
            if (!result.started) openLaunchOutput = true;
            say(lang::text(result.started ? "ui.status.game_starting" : "ui.status.game_not_started"),
                result.started ? theme::green : theme::red);
        }

        // A resolution choice: "Game setting" (flame\config.toml, shown with its value) or one of the sizes.
        void resolutionChoice(const char *id, std::string &value, const std::vector<std::string> &sizes,
                              const std::string &gameValue) {
            const std::string game = gameValue.empty()
                                         ? std::string(copyText("launcher.resolution.options.GAME"))
                                         : lang::format("ui.launch.setting_with_value",
                                                        {copyText("launcher.resolution.options.GAME"), gameValue});
            ImGui::SetNextItemWidth(px(220));
            if (ImGui::BeginCombo((std::string("##") + id).c_str(), value.empty() ? game.c_str() : value.c_str())) {
                if (ImGui::Selectable(game.c_str(), value.empty())) value.clear();
                for (const auto &size : sizes)
                    if (ImGui::Selectable(size.c_str(), value == size)) value = size;
                ImGui::EndCombo();
            }
            mark(std::string("launch:") + id);
        }

        // Starting the game and its display: only in the standalone release. As a mod's configurator the program leaves
        // both to the Flame Mod Manager and Flame.
        void drawStartAndDisplay() {
            const std::string missing = missingForLaunch(*install, launch, developer);

            // Start.
            ui::beginCard("start");
            ImGui::BeginDisabled(dirty || !missing.empty());
            ImGui::PushStyleColor(ImGuiCol_Button, theme::rgb(0x6b5121));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::rgb(0x86672a));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::rgb(0x9c7a35));
            ImGui::PushFont(theme::fonts().heading, theme::headingSize);
            if (ImGui::Button(copyText("launcher.launch.display_name"), ImVec2(px(240), px(46)))) runLauncher(false);
            ImGui::PopFont();
            ImGui::PopStyleColor(3);
            ImGui::EndDisabled();
            mark("launch:start");
            ImGui::SameLine(0, px(14));
            ImGui::BeginGroup();
            ui::wrapped(copyText("launcher.launch.description"), theme::text);
            if (!missing.empty()) ui::wrappedSmall(std::string(copyText("launcher.missing")) + "\n" + missing, theme::red);
            else if (dirty) ui::wrappedSmall(copyText("launcher.unsaved"), theme::orange);
            else if (!launch.testing)
                ui::wrappedSmall(lang::text("ui.launch.normal_summary"), theme::textDim);
            else if (appliesLocalProfile(launch))
                ui::wrappedSmall(lang::format("ui.launch.testing_summary_profile", {localProfileLabel(launch.localProfile)}),
                                 theme::orange);
            else
                ui::wrappedSmall(lang::text("ui.launch.testing_summary"), theme::orange);
            ImGui::EndGroup();
            ui::endCard();

            // Display and sound, whatever the mode.
            ui::beginCard("display");
            ui::heading(lang::text("ui.launch.display_heading"), theme::headingSize, theme::gold);
            if (beginRows("display rows")) {
                launchLabel("display");
                const std::string game = gameDisplaySetting(*install);
                const struct { const char *value, *key; } displays[] = {
                    {"GAME", "launcher.display.options.GAME"},
                    {"WINDOWED", "launcher.windowed.display_name"},
                    {"FULLSCREEN", "launcher.fullscreen.display_name"}};
                for (const auto &entry : displays) {
                    std::string label = copyText(entry.key);
                    if (std::string_view(entry.value) == "GAME" && !game.empty())
                        label = lang::format("ui.launch.setting_with_value", {label, game});
                    if (ImGui::RadioButton(label.c_str(), launch.display == entry.value)) launch.display = entry.value;
                    mark(std::string("launch:display:") + entry.value);
                    const char *help = std::string_view(entry.value) == "GAME" ? "launcher.display.option_descriptions.GAME"
                                       : std::string_view(entry.value) == "WINDOWED" ? "launcher.windowed.description"
                                                                                     : "launcher.fullscreen.description";
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", copyText(help));
                }
                // The window's size (0.9.0): only when the game starts in a window.
                launchLabel("window_size");
                const bool windowed = startsWindowed(*install, launch);
                ImGui::BeginDisabled(!windowed);
                launchChoice("window_size", launch.windowSize, {"ORIGINAL", "50", "75", "FIT", "LAST"}, px(220));
                ImGui::EndDisabled();
                if (!windowed) ui::wrappedSmall(lang::text("ui.launch.only_windowed"), theme::textFaint);
                launchLabel("menu_resolution");
                resolutionChoice("menu_resolution", launch.menuResolution, verifiedMenuResolutions(),
                                 gameMenuSetting(*install));
                ui::wrappedSmall(copyText("launcher.menu_resolution.details"), theme::textFaint);
                launchLabel("resolution");
                if (modes.empty()) modes = displayModes();
                resolutionChoice("resolution", launch.resolution, modes, std::string());
                ui::wrappedSmall(lang::text("ui.launch.display_modes"), theme::textFaint);
                launchLabel("sound");
                ImGui::Checkbox("##sound", &launch.sound);
                mark("launch:sound");
                ImGui::EndTable();
            }
            ui::endCard();
        }

        void drawLaunchPage() {
            const auto before = launchSettings(launch);
            drawPageHeader(shown(pageInfo(Page::Launch)));
            if (moduleMode()) ui::wrapped(lang::text("ui.testing.module_note"), theme::textDim);
            else drawStartAndDisplay();

            // Testing mode.
            ui::beginCard("testing");
            ImGui::PushFont(theme::fonts().heading, theme::headingSize);
            ImGui::Checkbox(copyText("launcher.testing_mode.display_name"), &launch.testing);
            ImGui::PopFont();
            mark("launch:testing");
            ui::wrappedSmall(copyText("launcher.testing_mode.description"), theme::textDim);
            ui::wrappedSmall(copyText("launcher.testing_mode.details"), theme::textFaint);
            if (launch.testing && beginRows("test rows")) {
                launchLabel("ai_vs_ai");
                ImGui::Checkbox("##ai_vs_ai", &launch.aiVsAi);
                mark("launch:ai_vs_ai");
                // Who plays the local keeper in AI vs AI; only with AI vs AI, and independent of the
                // profile edited on the other pages.
                launchLabel("local_profile");
                ImGui::BeginDisabled(!launch.aiVsAi);
                ImGui::SetNextItemWidth(px(260));
                const bool open = ImGui::BeginCombo("##local_profile", localProfileLabel(launch.localProfile).c_str());
                mark("launch:local_profile");
                if (open) {
                    for (const char *choice : {"EASY", "NORMAL", "HARD", "MYKEEPER", "ORIGINAL"}) {
                        ImGui::PushID(choice);
                        const std::string icon = localProfileIcon(choice);
                        const bool chosen = launch.localProfile == choice;
                        if (ImGui::Selectable("##choice", chosen, 0, ImVec2(0, px(26)))) launch.localProfile = choice;
                        mark(std::string("launch:local_profile:") + choice);
                        const std::string help =
                            optionalCopyText((std::string("launcher.local_profile.option_descriptions.") + choice).c_str());
                        if (!help.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", help.c_str());
                        ImGui::SameLine(px(4));
                        ui::picture(icon, px(24), "MK");
                        ImGui::SameLine();
                        ImGui::AlignTextToFramePadding();
                        ui::text(localProfileLabel(choice), chosen ? theme::gold : theme::text);
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
                ImGui::EndDisabled();
                if (!launch.aiVsAi) ui::wrappedSmall(lang::text("ui.launch.only_ai_vs_ai"), theme::textFaint);
                launchLabel("observer");
                launchChoice("observer", launch.observer, {"OFF", "PLAYER", "FULL_MAP"}, px(200));
                if (launch.observer != "OFF") ui::wrappedSmall(copyText("launcher.observer.details"), theme::textFaint);
                launchLabel("seed");
                for (const char *seed : {"RANDOM", "NATIVE"}) {
                    if (ImGui::RadioButton(copyText(("launcher.seed.options." + std::string(seed)).c_str()),
                                           launch.seed == seed))
                        launch.seed = seed;
                    mark(std::string("launch:seed:") + seed);
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("%s", copyText(("launcher.seed.option_descriptions." + std::string(seed)).c_str()));
                    ImGui::SameLine();
                }
                ImGui::NewLine();
                launchLabel("diagnostics");
                launchChoice("diagnostics", launch.diagnostics, {"OFF", "STANDARD", "FULL"}, px(200));
                ui::wrappedSmall(copyText(("launcher.diagnostics.option_descriptions." + launch.diagnostics).c_str()),
                                 theme::textFaint);
                launchLabel("diagnostics_detail");
                ImGui::BeginDisabled(launch.diagnostics == "OFF");
                if (ImGui::BeginTable("subsystems", 4, ImGuiTableFlags_SizingStretchSame)) {
                    for (const auto &name : diagnosticSubsystems()) {
                        ImGui::TableNextColumn();
                        bool chosen = std::find(launch.detail.begin(), launch.detail.end(), name) != launch.detail.end();
                        if (ImGui::Checkbox(name.c_str(), &chosen)) {
                            if (chosen) launch.detail.push_back(name);
                            else launch.detail.erase(std::find(launch.detail.begin(), launch.detail.end(), name));
                        }
                        mark("launch:detail:" + name);
                    }
                    ImGui::EndTable();
                }
                const std::string every = copyText("launcher.diagnostics_detail.every_keeper");
                ImGui::SetNextItemWidth(px(200));
                if (ImGui::BeginCombo("##keeper", launch.detailKeeper
                                                      ? lang::format("ui.launch.keeper", {std::to_string(launch.detailKeeper)}).c_str()
                                                      : every.c_str())) {
                    if (ImGui::Selectable(every.c_str(), launch.detailKeeper == 0)) launch.detailKeeper = 0;
                    for (int keeper = 3; keeper <= 9; ++keeper)
                        if (ImGui::Selectable(lang::format("ui.launch.keeper", {std::to_string(keeper)}).c_str(),
                                              launch.detailKeeper == keeper))
                            launch.detailKeeper = keeper;
                    ImGui::EndCombo();
                }
                ImGui::EndDisabled();
                launchLabel("open_logs");
                const fs::path logs = install->dir / L"logs" / L"sessions";
                if (ImGui::Button(copyText("launcher.open_logs.display_name"))) {
                    std::error_code code;
                    if (fs::exists(logs, code)) openFolder(logs);
                    else say(lang::text("ui.status.no_logs"), theme::textDim);
                }
                if (!install->module()) {
                    launchLabel("background");
                    ImGui::Checkbox("##background", &launch.background);
                    mark("launch:background");
                    launchLabel("priority");
                    launchChoice("priority", launch.priority, {"NORMAL", "BELOWNORMAL"}, px(200));
                }
                ImGui::EndTable();
            }
            if (launch.testing && developer) {
                ImGui::Spacing();
                ui::boldText(copyText("launcher.developer.title"), theme::orange);
                if (beginRows("developer rows")) {
                    launchLabel("behaviour");
                    launchChoice("behaviour", launch.behavior, {"DEFAULT", "NATIVE"}, px(260));
                    launchLabel("reconstruction");
                    launchChoice("reconstruction", launch.reconstruction, {"DEFAULT", "NATIVE"}, px(260));
                    if (!moduleMode()) {
                        launchLabel("validate_only");
                        if (ImGui::Button(copyText("launcher.validate_only.display_name"))) runLauncher(true);
                        mark("launch:validate");
                        std::string command = "Play-DK2-AAO.cmd";
                        for (const auto &argument : launchArguments(launch, developer)) command += " " + argument;
                        ui::wrappedSmall(lang::format("ui.launch.command_line", {command}), theme::textFaint);
                    }
                    ImGui::EndTable();
                }
            }
            ui::endCard();
            if (launchSettings(launch) != before) rememberLaunch();
        }

        // Cheats & Sandbox (0.9.2): the original DK2 cheats for the player's own single-player games. The switch, the
        // start cheats and the hotkeys are launch options (AAO_ConfigManager.ini, the game's environment at the next
        // start); Activate asks a running game to apply a cheat now (sendCheat). The game applies every cheat through
        // its own original cheat code and refuses it outside single player (src/cheats.h).
        void drawCheatsPage() {
            namespace c = aao::cheats;
            const auto before = launchSettings(launch);
            drawPageHeader(pageInfo(Page::Cheats));
            auto &cheats = launch.cheats;

            ui::beginCard("cheats switch");
            ImGui::PushFont(theme::fonts().heading, theme::headingSize);
            ImGui::Checkbox(lang::text("ui.cheats.enable"), &cheats.enabled);
            ImGui::PopFont();
            mark("cheats:enabled");
            ui::wrappedSmall(lang::text("ui.cheats.enable_description"), theme::textDim);
            ui::wrappedSmall(lang::text("ui.cheats.enable_details"), theme::textFaint);
            ui::endCard();

            ui::beginCard("cheats list");
            ui::heading(lang::text("ui.cheats.list_heading"), theme::headingSize, theme::gold);
            if (!cheats.enabled) ui::wrappedSmall(lang::text("ui.cheats.disabled_hint"), theme::orange);
            ImGui::BeginDisabled(!cheats.enabled);
            if (ImGui::BeginTable("cheats", 4, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg |
                                                   ImGuiTableFlags_BordersInnerH)) {
                ImGui::TableSetupColumn(lang::text("ui.cheats.column.cheat"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
                ImGui::TableSetupColumn(lang::text("ui.cheats.column.activate"), ImGuiTableColumnFlags_WidthFixed, px(110));
                ImGui::TableSetupColumn(lang::text("ui.cheats.column.hotkey"), ImGuiTableColumnFlags_WidthFixed, px(170));
                ImGui::TableSetupColumn(lang::text("ui.cheats.column.start"), ImGuiTableColumnFlags_WidthFixed, px(130));
                ImGui::TableHeadersRow();
                // In the launcher's order: resources, then the map and the creatures, then what is unlocked, then Win.
                for (const c::Cheat cheat : {c::Cheat::Gold, c::Cheat::Mana, c::Cheat::Reveal, c::Cheat::Level,
                                             c::Cheat::Rooms, c::Cheat::TrapsDoors, c::Cheat::Spells, c::Cheat::Win}) {
                    const unsigned index = unsigned(cheat);
                    const std::string key = c::table[index].key;
                    const std::string base = "ui.cheats.item." + key;
                    ImGui::PushID(int(index));
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::AlignTextToFramePadding();
                    ui::boldText(lang::text((base + ".name").c_str()), theme::text);
                    ui::wrappedSmall(lang::text((base + ".description").c_str()), theme::textDim);
                    ui::wrappedSmall(lang::format("ui.cheats.code", {c::table[index].code}), theme::textFaint);

                    ImGui::TableSetColumnIndex(1);
                    if (ImGui::Button(lang::text("ui.cheats.activate"), ImVec2(px(96), 0))) {
                        const std::string name = lang::text((base + ".name").c_str());
                        switch (sendCheat(cheat)) {
                            case CheatDelivery::Sent: say(lang::format("ui.cheats.status.sent", {name}), theme::green); break;
                            case CheatDelivery::NoGame: say(lang::text("ui.cheats.status.no_game"), theme::orange); break;
                            default: say(lang::text("ui.cheats.status.failed"), theme::red); break;
                        }
                    }
                    mark("cheats:activate:" + key);

                    ImGui::TableSetColumnIndex(2);
                    const char *none = lang::text("ui.cheats.hotkey_none");
                    const std::string shown = cheats.key[index]
                                                  ? std::string(c::modifierName) + "+" + c::keyName(cheats.key[index])
                                                  : std::string(none);
                    ImGui::SetNextItemWidth(px(150));
                    const bool open = ImGui::BeginCombo("##hotkey", shown.c_str());
                    mark("cheats:hotkey:" + key);
                    if (open) {
                        if (ImGui::Selectable(none, cheats.key[index] == 0)) cheats.key[index] = 0;
                        for (const auto &choice : c::keys) {
                            const std::string label = std::string(c::modifierName) + "+" + choice.name;
                            if (ImGui::Selectable(label.c_str(), cheats.key[index] == choice.dik)) {
                                // A key serves one cheat: another cheat holding it loses it.
                                for (auto &other : cheats.key)
                                    if (other == choice.dik) other = 0;
                                cheats.key[index] = choice.dik;
                            }
                            mark("cheats:hotkey:" + key + ":" + choice.name);
                        }
                        ImGui::EndCombo();
                    }

                    ImGui::TableSetColumnIndex(3);
                    if (c::table[index].atStart) {
                        bool atStart = cheats.atStart[index];
                        if (ImGui::Checkbox("##start", &atStart)) cheats.atStart[index] = atStart;
                        mark("cheats:start:" + key);
                    } else {
                        ImGui::AlignTextToFramePadding();
                        ui::text("-", theme::textFaint);
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", lang::text("ui.cheats.not_at_start"));
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::EndDisabled();
            ui::endCard();

            ui::beginCard("cheats notes");
            ui::heading(lang::text("ui.cheats.notes_heading"), theme::headingSize, theme::gold);
            ui::wrappedSmall(lang::text("ui.cheats.notes"), theme::textDim);
            ui::endCard();
            if (launchSettings(launch) != before) rememberLaunch();
        }

        // Whether the search field holds a query (spaces alone are none).
        bool searching() const { return std::string_view(search).find_first_not_of(" \t") != std::string_view::npos; }

        // The results of the search by category: the settings of a page, its Advanced and (while shown) Developer ones
        // among them, under their groups. The filter applies; what it or hidden Developer options leave out is counted.
        void drawSearch() {
            if (searched != search) {
                searched = search;
                searchMatches.clear();
                const SearchQuery query(searched);
                for (const auto &info : settings())
                    if (SearchMatch match = query.match(info); match.found) searchMatches.emplace(info.id, std::move(match));
            }
            int shown = 0, filtered = 0, hidden = 0;
            const auto wanted = [&](const SettingInfo &info) {
                return searchMatches.count(info.id) && offered(info) && (info.tier != Tier::Developer || developer) && visible(info);
            };
            for (const auto &info : settings()) {
                if (!searchMatches.count(info.id) || !offered(info)) continue;
                if (info.tier == Tier::Developer && !developer) ++hidden;
                else if (!visible(info)) ++filtered;
                else ++shown;
            }
            ui::heading(lang::format("ui.search.heading", {searched}), theme::headingSize, theme::gold);
            if (shown) ui::wrappedSmall(lang::format("ui.search.count", {std::to_string(shown)}), theme::textDim);
            else ui::wrapped(lang::text("ui.search.no_match"), theme::textDim);
            if (filtered) {
                ui::wrappedSmall(lang::format("ui.search.filtered",
                                              {std::to_string(filtered), own(filter == Filter::Original
                                                                                        ? "ui.filter.original"
                                                                                        : "ui.filter.defaults")}),
                                 theme::orange);
                mark("search:filtered");
            }
            if (hidden) {
                ui::wrappedSmall(lang::format("ui.search.hidden_developer", {std::to_string(hidden)}), theme::textDim);
                mark("search:hidden");
            }
            ImGui::Spacing();
            for (const auto &pageEntry : pages()) {
                std::vector<const GroupInfo *> found;
                for (const auto &group : groups()) {
                    if (group.page != pageEntry.page) continue;
                    for (const auto &info : settings())
                        if (info.group == group.key && wanted(info)) {
                            found.push_back(&group);
                            break;
                        }
                }
                if (found.empty()) continue;
                ImGui::PushID(int(pageEntry.page));
                ui::beginCard("card");
                ui::heading(pageEntry.title, theme::headingSize, theme::gold);
                mark(std::string("result:") + pageKey(pageEntry.page));
                for (const auto *group : found) {
                    ImGui::PushID(group->key.c_str());
                    ui::boldText(group->title, theme::goldDim);
                    if (beginRows("rows")) {
                        for (const auto &info : settings())
                            if (info.group == group->key && wanted(info)) row(info, true, &searchMatches.at(info.id));
                        ImGui::EndTable();
                    }
                    ImGui::PopID();
                    ImGui::Spacing();
                }
                ui::endCard();
                ImGui::PopID();
            }
        }

        // AAO - Hard in place of the pages of its settings: what the profile is, whether its file is the supplied one, and the way
        // back to it.
        void drawFixedProfile() {
            ui::heading(lang::text("ui.fixed.title"), theme::titleSize, theme::gold);
            ImGui::Spacing();
            ui::beginCard("fixed");
            ui::picture(profileIcon(profile), px(64), "AAO");
            ImGui::SameLine();
            ImGui::BeginGroup();
            ui::heading(profileLabel(profile), theme::headingSize, theme::gold);
            ui::wrappedSmall(lang::text("ui.fixed.subtitle"), theme::textDim);
            ui::wrappedSmall(toUtf8(files.active.wstring()), theme::textFaint);
            ImGui::EndGroup();
            ImGui::Spacing();
            for (const char *key : {"ui.fixed.locked", "ui.fixed.own_keeper"}) {
                ui::wrapped(lang::text(key), theme::text);
                ImGui::Spacing();
            }
            ui::endCard();
            fixedStrategies();
            ui::beginCard("fixed state");
            const OfficialState state = official();
            if (!hasDefaults) {
                ui::wrapped(lang::format("ui.fixed.no_default", {toUtf8(files.defaults.filename().wstring())}), theme::orange);
                mark("fixed:unknown");
            } else if (state.official()) {
                ui::boldText(lang::text("ui.fixed.official"), theme::green);
                mark("fixed:official");
                ui::wrappedSmall(lang::text("ui.fixed.official_text"), theme::textDim);
            } else {
                ui::boldText(lang::text("ui.fixed.modified"), theme::orange);
                mark("fixed:modified");
                ui::wrapped(state.rejected ? std::string(lang::text("ui.fixed.rejected_text"))
                                           : lang::format("ui.fixed.modified_text", {std::to_string(state.differing)}),
                            theme::text);
                ImGui::Spacing();
                if (ImGui::Button(lang::text("ui.fixed.restore"))) openRestoreOfficial = true;
                mark("fixed:restore");
            }
            ui::endCard();
        }
        // A checked box in grey gold, and a small lock: drawn only, no controls, so that nothing answers the mouse or the keyboard.
        static constexpr unsigned lockedMark = 0x8f8263, lockedFrame = 0x55493a, lockedFill = 0x1f1a14;
        static void lockedCheck() {
            const float size = ImGui::GetFrameHeight();
            const ImVec2 min = ImGui::GetCursorScreenPos(), max(min.x + size, min.y + size);
            ImDrawList *const draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(min, max, theme::u32(lockedFill), ImGui::GetStyle().FrameRounding);
            draw->AddRect(min, max, theme::u32(lockedFrame), ImGui::GetStyle().FrameRounding, 0, px(1));
            const float pad = std::max(1.0f, float(int(size / 6.0f))); // as ImGui places its own mark
            ImGui::RenderCheckMark(draw, ImVec2(min.x + pad, min.y + pad), theme::u32(lockedMark), size - pad * 2);
            ImGui::Dummy(ImVec2(size, size));
        }
        static void lockIcon() {
            const float line = ImGui::GetTextLineHeight(), width = float(int(line * 0.56f)), body = float(int(line * 0.42f));
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float left = at.x, top = float(int(at.y + ImGui::GetCurrentWindow()->DC.CurrLineTextBaseOffset + line * 0.44f));
            ImDrawList *const draw = ImGui::GetWindowDrawList();
            const ImU32 colour = theme::u32(lockedMark);
            const float middle = left + width * 0.5f, radius = width * 0.29f, legs = top - line * 0.10f;
            draw->PathLineTo(ImVec2(middle - radius, top));
            draw->PathArcTo(ImVec2(middle, legs), radius, 3.14159f, 2.0f * 3.14159f, 12);
            draw->PathLineTo(ImVec2(middle + radius, top));
            draw->PathStroke(colour, 0, std::max(1.0f, px(1.5f)));
            draw->AddRectFilled(ImVec2(left, top), ImVec2(left + width, top + body), colour, px(1.5f));
            draw->AddCircleFilled(ImVec2(middle, top + body * 0.5f), std::max(1.0f, px(1.3f)), theme::u32(theme::card), 10);
            ImGui::Dummy(ImVec2(width, line));
        }

        // What the strategy of AAO - Hard does, as checked boxes that cannot be changed: a description only. They read no setting and
        // set none; tests/test_launcher_language.py checks that the supplied file has what they say turned on.
        void fixedStrategies() {
            ui::beginCard("fixed strategies");
            ui::boldText(lang::text("ui.fixed.strategies"), theme::gold);
            ImGui::Spacing();
            if (ImGui::BeginTable("strategies", ImGui::GetContentRegionAvail().x > px(760) ? 2 : 1, ImGuiTableFlags_SizingStretchSame)) {
                for (const char *name : {"opening", "construction", "elites", "exchanges", "hand", "resources", "combat", "expansion"}) {
                    ImGui::TableNextColumn();
                    ImGui::PushID(name);
                    lockedCheck();
                    mark(std::string("strategy:") + name);
                    ImGui::SameLine();
                    ImGui::BeginGroup();
                    ImGui::AlignTextToFramePadding();
                    ui::text(lang::text((std::string("ui.fixed.strategy.") + name + ".title").c_str()), theme::text);
                    ImGui::SameLine(0, px(8));
                    lockIcon();
                    mark(std::string("lock:") + name);
                    ui::wrappedSmall(lang::text((std::string("ui.fixed.strategy.") + name + ".text").c_str()), theme::textDim);
                    ImGui::EndGroup();
                    ImGui::Spacing();
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ui::endCard();
        }
        void restoreOfficialFile() {
            const TransferResult result = restoreOfficial(*install, profile);
            if (!result.ok) {
                transferFailed(result, "ui.status.official_not_restored");
                return;
            }
            load();
            say(lang::format(result.backup ? "ui.status.official_restored_backup" : "ui.status.official_restored",
                             {profileLabel(profile)}),
                theme::green);
        }

        void drawContent() {
            if (fixedProfile() && page != Page::Launch && page != Page::Cheats) {
                drawFixedProfile();
                return;
            }
            findings = consistency::check(current);
            if (searching()) {
                drawSearch();
                return;
            }
            if (page == Page::Advanced) {
                drawAdvancedPage();
                return;
            }
            if (page == Page::Launch) {
                drawLaunchPage();
                return;
            }
            if (page == Page::Cheats) {
                drawCheatsPage();
                return;
            }
            drawPageHeader(pageInfo(page));
            bool any = false;
            for (const auto &group : groups())
                if (group.page == page && groupShown(group)) {
                    drawGroup(group);
                    any |= group.layout != Layout::Overview;
                }
            if (filtering() && !any) ui::wrapped(nothingText(), theme::textDim);
        }

        // ---------------------------------------------------------------------------------------------------------
        // Frame parts.

        void drawTopBar(float height) {
            const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
            const ImVec2 min = ImGui::GetCursorScreenPos();
            const ImVec2 max(min.x + ImGui::GetContentRegionAvail().x, min.y + height);
            ui::stoneBand(ImVec2(min.x - ImGui::GetStyle().WindowPadding.x, min.y - ImGui::GetStyle().WindowPadding.y),
                          ImVec2(max.x + ImGui::GetStyle().WindowPadding.x, max.y), 0.55f);
            ImGui::GetWindowDrawList()->AddLine(ImVec2(min.x - ImGui::GetStyle().WindowPadding.x, max.y),
                                                ImVec2(max.x + ImGui::GetStyle().WindowPadding.x, max.y),
                                                theme::u32(theme::goldDim, 0.8f), px(1));
            // The product's name and its icon.
            ui::picture("@AAO_APP", height - px(8), "AAO");
            ImGui::SameLine(0, px(10));
            ImGui::BeginGroup();
            ui::heading(lang::text("ui.app.name"), theme::titleSize, theme::gold);
            std::string line = lang::text(moduleMode() ? "ui.app.subtitle_module" : "ui.app.subtitle");
            if (install && !install->version.empty()) line += "   " + install->version;
            // The game folder is shortened in the middle so that it ends before the profile panel; the whole path is in
            // its tooltip.
            const float buttons = px(330);
            const float profileX = right - buttons - px(296);
            const bool panel = install && loaded;
            if (install) {
                ImGui::PushFont(nullptr, theme::smallSize);
                const std::string full = toUtf8(install->game.wstring());
                const float room = (panel ? profileX - px(20) : right) - ImGui::GetCursorPosX() -
                                   ImGui::CalcTextSize((line + "   ").c_str()).x;
                ui::text(line + "   " + elideMiddle(full, room), theme::textDim);
                mark("title:folder");
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", full.c_str());
                ImGui::PopFont();
            } else {
                ui::wrappedSmall(line, theme::textDim);
            }
            ImGui::EndGroup();
            if (!panel) return;

            // Right side: profile, status, save.
            ImGui::SameLine(std::max(ImGui::GetCursorPosX(), profileX));
            ImGui::BeginGroup();
            ui::wrappedSmall(lang::text("ui.top.keeper_profile"), theme::textDim);
            const auto offered = offeredProfiles();
            ui::picture(profileIcon(profile), ImGui::GetFrameHeight(), "AAO");
            ImGui::SameLine(0, px(6));
            ImGui::SetNextItemWidth(px(220));
            const bool profileOpen = ImGui::BeginCombo("##profile", profileLabel(profile).c_str());
            mark("title:profile");
            if (profileOpen) {
                for (unsigned p : offered)
                    if (ImGui::Selectable(profileLabel(p).c_str(), p == profile) && p != profile) {
                        pendingProfile = p;
                        if (dirty) openProfile = true;
                        else {
                            profile = p;
                            rememberProfile();
                            load();
                        }
                    }
                ImGui::EndCombo();
            }
            ImGui::EndGroup();
            ImGui::SameLine(right - buttons);
            ImGui::BeginGroup();
            if (fixedProfile()) {
                const bool same = hasDefaults && official().official();
                ui::wrappedSmall(lang::text(same ? "ui.fixed.official" : "ui.fixed.modified"), same ? theme::green : theme::orange);
            } else if (dirty) {
                int changes = 0;
                for (int i = 0; i < B::Count; ++i) changes += modified(EntryId(i));
                ui::wrappedSmall(changes ? lang::format(changes == 1 ? "ui.top.unsaved_change" : "ui.top.unsaved_changes",
                                                        {std::to_string(changes)})
                                         : std::string(lang::text("ui.top.unsaved_uncounted")),
                                 theme::orange);
            } else {
                ui::wrappedSmall(lang::text("ui.top.all_saved"), theme::green);
            }
            if (!fixedProfile()) {
            ImGui::BeginDisabled(!dirty || !problems.empty());
            ImGui::PushStyleColor(ImGuiCol_Button, theme::rgb(0x6b5121));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::rgb(0x86672a));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::rgb(0x9c7a35));
            if (ImGui::Button(copyText("shared.save"), ImVec2(px(90), 0))) save();
            mark("save");
            ImGui::PopStyleColor(3);
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(!dirty);
            if (ImGui::Button(copyText("shared.revert"), ImVec2(px(80), 0))) {
                document = ConfigDocument::fromBytes(loadedBytes);
                refreshAll();
                pendingNumbers.clear();
                say(lang::text("ui.status.discarded"));
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            }
            if (ImGui::Button(lang::text("ui.top.more"), ImVec2(px(80), 0))) ImGui::OpenPopup("more");
            mark("more");
            if (ImGui::BeginPopup("more")) {
                if (fixedProfile()) {
                    if (ImGui::MenuItem(lang::text("ui.fixed.restore"), nullptr, false, hasDefaults && !official().official()))
                        openRestoreOfficial = true;
                    mark("more:restore_official");
                } else {
                    if (ImGui::MenuItem(lang::text("ui.menu.backups"))) openBackups = true;
                    if (ImGui::MenuItem(own("ui.menu.restore_all"), nullptr, false, hasDefaults)) openRestoreAll = true;
                    if (ImGui::MenuItem(lang::text("ui.menu.original_all"))) openOriginalAll = true;
                }
                if (ImGui::MenuItem(lang::text("ui.menu.import"))) importFromFolder();
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", lang::text("ui.menu.import_tooltip"));
                if (!fixedProfile()) {
                    if (ImGui::MenuItem(lang::text("ui.menu.import_file"))) importFromFile();
                    mark("more:import_file");
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("%s", lang::format("ui.menu.import_file_tooltip", {profileLabel(profile)}).c_str());
                }
                if (ImGui::MenuItem(lang::text("ui.menu.export"))) exportToFile();
                mark("more:export");
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", lang::format("ui.menu.export_tooltip", {profileLabel(profile)}).c_str());
                const bool copyOpen = ImGui::BeginMenu(lang::text("ui.menu.copy"));
                mark("more:copy");
                if (copyOpen) {
                    for (unsigned p : offeredProfiles()) {
                        if (p == profile || keepsItsStrategy(p)) continue;
                        if (ImGui::MenuItem(profileLabel(p).c_str()) && transferable()) {
                            copyTarget = p;
                            openCopy = true;
                        }
                        mark(std::string("more:copy:") + aao::profiles::table[p].name);
                    }
                    ImGui::EndMenu();
                }
                ImGui::Separator();
                if (ImGui::MenuItem(lang::text("ui.menu.open_game_folder"))) openFolder(install->dir);
                if (!install->module() && ImGui::MenuItem(lang::text("ui.menu.choose_game_folder"))) chooseInstall();
                ImGui::Separator();
                if (ImGui::MenuItem(lang::text("ui.about.title"))) openAbout = true;
                ImGui::EndPopup();
            }
            ImGui::EndGroup();
        }

        void drawBanners() {
            const auto banner = [&](unsigned colour, const std::string &text, const char *button, auto action) {
                ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::rgb(colour, 0.14f));
                ImGui::PushStyleColor(ImGuiCol_Border, theme::rgb(colour, 0.6f));
                ImGui::BeginChild(text.c_str(), ImVec2(0, 0),
                                  ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY |
                                      ImGuiChildFlags_AlwaysUseWindowPadding);
                ImGui::AlignTextToFramePadding();
                ui::text(text, colour);
                if (button) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton(button)) action();
                }
                ImGui::EndChild();
                ImGui::PopStyleColor(2);
            };
            if (!problems.empty() && !fixedProfile()) // AAO - Hard says so on its own page
                banner(theme::red,
                       lang::format(problems.size() == 1 ? "ui.banner.rejected_one" : "ui.banner.rejected_many",
                                    {std::to_string(problems.size())}),
                       lang::text("ui.banner.show_problems"), [&] { openProblems = true; });
            if (externalChange)
                banner(theme::orange, lang::text("ui.banner.changed_elsewhere"), lang::text("ui.banner.reload"),
                       [&] { load(); });
            if (install && !install->version.empty() && install->version != AAOCM_SCHEMA_VERSION)
                banner(theme::orange, lang::format("ui.banner.version_mismatch", {AAOCM_SCHEMA_VERSION, install->version}),
                       nullptr, [] {});
            if (install && !fs::exists(checkerPath(*install)))
                banner(theme::orange, lang::text("ui.banner.checker_missing"), nullptr, [] {});
        }

        void drawNavigation(float width) {
            ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::rgb(theme::panel));
            ImGui::BeginChild("navigation", ImVec2(width, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
            if (!fixedProfile()) { // nothing to search or filter
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::InputTextWithHint("##search", lang::text("ui.nav.search_hint"), search, sizeof(search)))
                scrollTop = true; // other results: from the first one
            mark("search");
            const char *filters[] = {lang::text("ui.filter.all"), lang::text("ui.filter.original"),
                                     own("ui.filter.defaults")};
            ImGui::SetNextItemWidth(-FLT_MIN);
            const bool open = ImGui::BeginCombo("##filter", filters[int(filter)]);
            mark("filter");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", own("ui.filter.help"));
            if (open) {
                for (int i = 0; i < 3; ++i) {
                    if (ImGui::Selectable(filters[i], int(filter) == i)) filter = Filter(i);
                    mark("filter:" + std::to_string(i));
                }
                ImGui::EndCombo();
            }
            }
            // Developer options: hidden by default, shown after a warning; hiding them changes no value.
            bool wanted = developer;
            if (ImGui::Checkbox(copyText("shared.show_developer_options"), &wanted)) {
                if (wanted) openDeveloperWarning = true;
                else setDeveloper(false);
            }
            mark("developer");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", copyText("shared.developer_warning"));
            ImGui::Spacing();
            std::vector<PageInfo> list = pages();
            if (moduleMode()) { // the Testing mode beside Cheats & Sandbox, below the keeper's configuration
                std::rotate(list.begin(), list.begin() + 1, list.end() - 1);
                list[list.size() - 2] = shown(list[list.size() - 2]);
            }
            if (fixedProfile()) { // one page, the description, in place of the pages of the settings
                std::erase_if(list, [](const PageInfo &info) {
                    return info.page != Page::General && info.page != Page::Launch && info.page != Page::Cheats;
                });
                for (auto &info : list)
                    if (info.page == Page::General) info.title = lang::text("ui.fixed.title");
            }
            for (const auto &info : list) {
                if (info.page == (moduleMode() ? Page::Launch : Page::Cheats)) {
                    // A faint rule sets the player utilities apart from the keeper's configuration above it.
                    ImGui::Dummy(ImVec2(0, px(4)));
                    const ImVec2 at = ImGui::GetCursorScreenPos();
                    const float width = ImGui::GetContentRegionAvail().x;
                    ImGui::GetWindowDrawList()->AddLine(ImVec2(at.x + px(8), at.y), ImVec2(at.x + width - px(8), at.y),
                                                        theme::u32(theme::goldDim, 0.35f), px(1));
                    ImGui::Dummy(ImVec2(0, px(6)));
                    mark("navigation:separator");
                }
                ImGui::PushID(int(info.page));
                int changed = 0, fromOriginal = 0;
                bool unsaved = false;
                for (const auto &setting : settings()) {
                    if (fixedProfile() || editingPage(setting) != info.page || !offered(setting)) continue;
                    if (setting.tier == Tier::Developer && !developer) continue;
                    changed += changedFromDefault(setting.id);
                    fromOriginal += differsOriginal(setting.id);
                    unsaved |= modified(setting.id);
                }
                const bool selected = !searching() && (page == info.page || (fixedProfile() && info.page == Page::General &&
                                                                             page != Page::Launch && page != Page::Cheats));
                const float rowHeight = px(38);
                const ImVec2 min = ImGui::GetCursorScreenPos();
                if (ImGui::Selectable("##page", selected, 0, ImVec2(0, rowHeight))) goTo(info.page);
                mark(std::string("page:") + pageKey(info.page));
                const ImVec2 max = ImGui::GetItemRectMax();
                ImDrawList *draw = ImGui::GetWindowDrawList();
                if (selected) draw->AddRectFilled(min, ImVec2(min.x + px(3), max.y), theme::u32(theme::gold));
                ImGui::SetCursorScreenPos(ImVec2(min.x + px(8), min.y + px(4)));
                ui::picture(fixedProfile() && info.page == Page::General ? profileIcon(profile) : std::string(info.icon), px(30),
                            ui::fallbackLabel(info.title));
                ImGui::SameLine();
                ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x,
                                                 min.y + (rowHeight - ImGui::GetTextLineHeight()) * 0.5f));
                ui::text(info.title, selected ? theme::gold : theme::text);
                // Two counters, kept apart: settings that differ from the original Master Keeper (left) and from the
                // profile's defaults (right).
                float right = max.x;
                if (changed) {
                    const std::string count = std::to_string(changed);
                    ImGui::PushFont(nullptr, theme::smallSize);
                    const ImVec2 size = ImGui::CalcTextSize(count.c_str());
                    const ImVec2 at(max.x - size.x - px(12), min.y + (rowHeight - size.y) * 0.5f);
                    right = at.x - px(5);
                    draw->AddRectFilled(ImVec2(at.x - px(5), at.y - px(1)), ImVec2(at.x + size.x + px(5), at.y + size.y + px(1)),
                                        theme::u32(unsaved ? theme::orange : theme::goldDim, 0.35f), px(8));
                    draw->AddText(at, theme::u32(unsaved ? theme::orange : theme::gold), count.c_str());
                    ImGui::PopFont();
                    if (ImGui::IsMouseHoveringRect(at, ImVec2(at.x + size.x, at.y + size.y)))
                        ImGui::SetTooltip("%s", ownFormat(unsaved ? "ui.nav.changed_unsaved" : "ui.nav.changed",
                                                             {std::to_string(changed)})
                                                    .c_str());
                }
                if (fromOriginal) {
                    const std::string count = std::to_string(fromOriginal);
                    ImGui::PushFont(nullptr, theme::smallSize);
                    const ImVec2 size = ImGui::CalcTextSize(count.c_str());
                    const ImVec2 at(right - size.x - px(12), min.y + (rowHeight - size.y) * 0.5f);
                    draw->AddRectFilled(ImVec2(at.x - px(5), at.y - px(1)), ImVec2(at.x + size.x + px(5), at.y + size.y + px(1)),
                                        theme::u32(theme::original, 0.25f), px(8));
                    draw->AddText(at, theme::u32(theme::original), count.c_str());
                    ImGui::PopFont();
                    if (ImGui::IsMouseHoveringRect(at, ImVec2(at.x + size.x, at.y + size.y)))
                        ImGui::SetTooltip("%s", lang::format("ui.nav.differs_from_original", {count}).c_str());
                }
                ImGui::SetCursorScreenPos(ImVec2(min.x, max.y + ImGui::GetStyle().ItemSpacing.y));
                ImGui::Dummy(ImVec2(0, 0));
                ImGui::PopID();
            }
            ImGui::EndChild();
            ImGui::PopStyleColor();
        }

        void drawStatusBar() {
            const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
            ImGui::Separator();
            ImGui::AlignTextToFramePadding();
            ui::text(message, messageColor);
            const std::string verdict = problems.empty()
                                            ? std::string(lang::text("ui.status.accepted"))
                                            : lang::format("ui.status.problem_count", {std::to_string(problems.size())});
            ImGui::SameLine(std::max(ImGui::GetCursorPosX() + px(20),
                                     right - ImGui::CalcTextSize(verdict.c_str()).x));
            ui::text(verdict, problems.empty() ? theme::green : theme::red);
        }

        // ---------------------------------------------------------------------------------------------------------
        // Dialogs.

        bool beginModal(const char *name, bool &open, float width) {
            if (open) {
                ImGui::OpenPopup(name);
                open = false;
            }
            ImGui::SetNextWindowSize(ImVec2(width, 0), ImGuiCond_Appearing);
            ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
            return ImGui::BeginPopupModal(name, nullptr, ImGuiWindowFlags_NoSavedSettings);
        }

        // A dialog's name for beginModal: its title from the language file, then after "###" an ID that does not change
        // with the language.
        static std::string dialogName(const char *key, const char *id) {
            return std::string(lang::text(key)) + "###" + id;
        }

        void drawDialogs() {
            if (beginModal(dialogName("ui.dialog.problems.title", "Problems").c_str(), openProblems, px(760))) {
                ui::wrapped(lang::text("ui.dialog.problems.text"), theme::textDim);
                ImGui::Spacing();
                ImGui::BeginChild("list", ImVec2(0, px(320)), ImGuiChildFlags_Borders);
                int index = 0;
                for (const auto &problem : std::vector<Problem>(problems)) {
                    ImGui::PushID(index++);
                    const std::string what =
                        problem.entry + (problem.value.empty() ? "" : " = " + problem.value) + "  -  " + problem.reason;
                    ui::wrapped(problem.line ? lang::format("ui.dialog.problems.at_line", {std::to_string(problem.line), what})
                                             : what,
                                theme::text);
                    if (problem.id >= 0 && !fixedProfile()) {
                        if (ImGui::SmallButton(lang::text("ui.dialog.problems.go_to"))) {
                            std::snprintf(search, sizeof(search), "%s", entryName(EntryId(problem.id)).c_str());
                            scrollTop = true;
                            ImGui::CloseCurrentPopup();
                        }
                        ImGui::SameLine();
                        if (ImGui::SmallButton(own("ui.setting.use_default"))) restoreDefault(EntryId(problem.id));
                        ImGui::SameLine();
                    }
                    if (problem.line > 0 && !fixedProfile() && ImGui::SmallButton(lang::text("ui.dialog.problems.comment_out"))) {
                        document.commentOutLine(problem.line);
                        refreshAll();
                    }
                    ImGui::Separator();
                    ImGui::PopID();
                }
                ImGui::EndChild();
                if (ImGui::Button(lang::text("ui.common.close"))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            if (beginModal(dialogName("ui.dialog.backups.title", "Backups").c_str(), openBackups, px(620))) {
                const auto backups = listBackups(*install, profile);
                ui::wrapped(lang::text("ui.dialog.backups.text"), theme::textDim);
                ImGui::Spacing();
                ImGui::BeginChild("list", ImVec2(0, px(280)), ImGuiChildFlags_Borders);
                if (backups.empty()) ui::text(lang::text("ui.dialog.backups.none"), theme::textFaint);
                for (const auto &backup : backups) {
                    ImGui::PushID(toUtf8(backup.path.wstring()).c_str());
                    ImGui::AlignTextToFramePadding();
                    ui::text(backup.stamp, theme::text);
                    ImGui::SameLine(px(220));
                    ui::text(lang::format("ui.dialog.backups.size_kb", {std::to_string(backup.size / 1024 + 1)}), theme::textDim);
                    ImGui::SameLine(px(320));
                    if (ImGui::SmallButton(lang::text("ui.dialog.backups.load"))) {
                        std::string bytes, error;
                        if (readFile(backup.path, bytes, error)) {
                            document = ConfigDocument::fromBytes(bytes);
                            refreshAll();
                            say(lang::format("ui.status.backup_loaded", {backup.stamp}), theme::orange);
                            ImGui::CloseCurrentPopup();
                        } else {
                            say(lang::format("ui.status.backup_unreadable", {error}), theme::red);
                        }
                    }
                    ImGui::PopID();
                }
                ImGui::EndChild();
                if (ImGui::Button(lang::text("ui.dialog.backups.open_folder"))) {
                    std::error_code code;
                    fs::create_directories(backupDir(*install), code);
                    openFolder(backupDir(*install));
                }
                ImGui::SameLine();
                if (ImGui::Button(lang::text("ui.common.close"))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            if (beginModal((std::string(own("ui.dialog.restore_all.title")) + "###Restore all AAO defaults").c_str(), openRestoreAll,
                           px(560))) {
                ui::wrapped(own("ui.dialog.restore_all.text"), theme::text);
                ImGui::Spacing();
                if (ImGui::Button(own("ui.dialog.restore_all.confirm"))) {
                    restoreAllDefaults();
                    say(own("ui.status.all_restored"), theme::orange);
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button(lang::text("ui.common.cancel"))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            if (beginModal(dialogName("ui.dialog.restore_official.title", "Restore the official configuration").c_str(), openRestoreOfficial,
                           px(560))) {
                ui::wrapped(lang::format("ui.dialog.restore_official.text", {profileLabel(profile)}), theme::text);
                ImGui::Spacing();
                if (ImGui::Button(lang::text("ui.dialog.restore_official.confirm"))) {
                    restoreOfficialFile();
                    ImGui::CloseCurrentPopup();
                }
                mark("official:confirm");
                ImGui::SameLine();
                if (ImGui::Button(lang::text("ui.common.cancel"))) ImGui::CloseCurrentPopup();
                mark("official:cancel");
                ImGui::EndPopup();
            }

            if (beginModal(dialogName("ui.dialog.original_all.title", "Use original game values").c_str(), openOriginalAll,
                           px(560))) {
                ui::wrapped(lang::text("ui.dialog.original_all.text"), theme::text);
                ImGui::Spacing();
                if (ImGui::Button(lang::text("ui.dialog.original_all.confirm"))) {
                    for (int i = 0; i < B::Count; ++i) setNative(EntryId(i));
                    say(lang::text("ui.status.all_original"), theme::orange);
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button(lang::text("ui.common.cancel"))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            if (beginModal(dialogName("ui.dialog.not_saved.title", "Not saved").c_str(), openCheckFailed, px(640))) {
                ui::wrapped(lang::text("ui.dialog.not_saved.text"), theme::red);
                ImGui::BeginChild("output", ImVec2(0, px(220)), ImGuiChildFlags_Borders);
                ui::wrapped(checkerOutput, theme::text);
                ImGui::EndChild();
                if (ImGui::Button(lang::text("ui.common.close"))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            if (beginModal(dialogName("ui.dialog.external.title", "Changed elsewhere").c_str(), openExternal, px(600))) {
                ui::wrapped(lang::text("ui.dialog.external.text"), theme::text);
                ImGui::Spacing();
                if (ImGui::Button(lang::text("ui.dialog.external.save_mine"))) {
                    write(document.toBytes());
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button(lang::text("ui.dialog.external.reload_theirs"))) {
                    load();
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button(lang::text("ui.common.cancel"))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            const auto unsavedPrompt = [&](const char *name, bool &open, auto proceed) {
                if (beginModal(name, open, px(520))) {
                    ui::wrapped(lang::text("ui.dialog.unsaved.text"), theme::text);
                    ImGui::Spacing();
                    if (ImGui::Button(lang::text("shared.save"))) {
                        if (save()) proceed();
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button(lang::text("ui.dialog.unsaved.discard"))) {
                        dirty = false;
                        proceed();
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button(lang::text("ui.common.cancel"))) ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                }
            };
            unsavedPrompt(dialogName("ui.dialog.unsaved.close_title", "Close the manager").c_str(), openClose,
                          [&] { quit = true; });
            unsavedPrompt(dialogName("ui.dialog.unsaved.switch_title", "Switch the profile").c_str(), openProfile, [&] {
                profile = pendingProfile;
                rememberProfile();
                load();
            });

            if (beginModal(dialogName("ui.dialog.copy.title", "Copy settings").c_str(), openCopy, px(600))) {
                const std::string from = profileLabel(profile), to = profileLabel(copyTarget);
                ui::wrapped(lang::format("ui.dialog.copy.question", {from, to}), theme::text);
                ImGui::Spacing();
                ui::wrapped(lang::format("ui.dialog.copy.effect", {from, to}), theme::textDim);
                if (dirty) ui::wrapped(lang::format("ui.dialog.copy.unsaved", {from}), theme::orange);
                ImGui::Spacing();
                if (ImGui::Button(lang::format("ui.dialog.copy.confirm", {to}).c_str())) {
                    copyToProfile(copyTarget);
                    ImGui::CloseCurrentPopup();
                }
                mark("copy:confirm");
                ImGui::SameLine();
                if (ImGui::Button(lang::text("ui.common.cancel"))) ImGui::CloseCurrentPopup();
                mark("copy:cancel");
                ImGui::EndPopup();
            }

            if (beginModal(dialogName("ui.dialog.start.title", "Starting point").c_str(), openStart, px(600))) {
                const std::string from = startName(startChoice);
                ui::wrapped(lang::format("ui.dialog.start.question", {from}), theme::text);
                ImGui::Spacing();
                ui::wrapped(lang::format("ui.dialog.start.effect", {from}), theme::textDim);
                if (dirty) ui::wrapped(lang::text("ui.dialog.start.unsaved"), theme::orange);
                ImGui::Spacing();
                if (ImGui::Button(lang::format("ui.dialog.start.confirm", {from}).c_str())) {
                    startFrom(startChoice);
                    ImGui::CloseCurrentPopup();
                }
                mark("start:confirm");
                ImGui::SameLine();
                if (ImGui::Button(lang::text("ui.common.cancel"))) ImGui::CloseCurrentPopup();
                mark("start:cancel");
                ImGui::EndPopup();
            }

            if (beginModal(dialogName("ui.dialog.needs.title", "Needs").c_str(), openNeeds, px(600))) {
                ui::wrapped(lang::format("ui.dialog.needs.text", {settingInfo(askedId).label}), theme::text);
                ImGui::Spacing();
                for (const auto &[what, value] : askedPlan.changes) {
                    const SettingInfo &info = settingInfo(what);
                    const GroupInfo *group = findGroup(info.group);
                    ImGui::Bullet();
                    ImGui::SameLine();
                    ui::wrapped(info.label + (shapeOf(what) == Shape::Switch ? std::string() : ": " + plain(what, value)) +
                                    (group ? "   (" + std::string(pageInfo(group->page).title) + " > " + group->title + ")" : ""),
                                theme::text);
                }
                if (!askedPlan.open.empty())
                    ui::wrapped(lang::format("ui.dialog.needs.open", {needsText(askedPlan.open)}), theme::orange);
                ImGui::Spacing();
                if (!askedPlan.changes.empty()) {
                    if (ImGui::Button(lang::text("ui.dialog.needs.fix"))) {
                        apply(askedId, askedPlan);
                        ImGui::CloseCurrentPopup();
                    }
                    mark("needs:fix");
                    ImGui::SameLine();
                }
                if (ImGui::Button(lang::text("ui.dialog.needs.keep"))) ImGui::CloseCurrentPopup();
                mark("needs:keep");
                ImGui::SameLine();
                if (ImGui::Button(lang::text("ui.common.cancel"))) {
                    set(askedId, askedBefore);
                    ImGui::CloseCurrentPopup();
                }
                mark("needs:cancel");
                ImGui::EndPopup();
            }

            if (beginModal(dialogName("ui.dialog.stops.title", "Stops").c_str(), openStops, px(600))) {
                ui::wrapped(lang::format("ui.dialog.stops.text", {settingInfo(askedId).label}), theme::text);
                ImGui::Spacing();
                constexpr size_t named = 12;
                for (size_t i = 0; i < askedStops.size() && i < named; ++i) {
                    ImGui::Bullet();
                    ImGui::SameLine();
                    ui::wrapped(settingInfo(askedStops[i]).label, theme::text);
                }
                if (askedStops.size() > named)
                    ui::wrapped(lang::format("ui.dialog.stops.more", {std::to_string(askedStops.size() - named)}), theme::textDim);
                ImGui::Spacing();
                if (ImGui::Button(lang::text("ui.dialog.stops.confirm"))) ImGui::CloseCurrentPopup();
                mark("stops:confirm");
                ImGui::SameLine();
                if (ImGui::Button(lang::text("ui.common.cancel"))) {
                    set(askedId, askedBefore);
                    ImGui::CloseCurrentPopup();
                }
                mark("stops:cancel");
                ImGui::EndPopup();
            }

            if (!upgradeNotes.empty() && !openImportResult) { // shown once, after the start
                importTitle = lang::text("ui.dialog.settings.carried");
                importLines = std::move(upgradeNotes);
                upgradeNotes.clear();
                openImportResult = true;
            }
            if (beginModal(dialogName("ui.dialog.settings.title", "Settings").c_str(), openImportResult, px(640))) {
                ui::wrapped(importTitle, theme::text);
                ImGui::Spacing();
                for (const auto &line : importLines) ui::wrapped(line, theme::textDim);
                ImGui::Spacing();
                if (ImGui::Button(lang::text("ui.common.close"))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            if (beginModal(dialogName("ui.developer.title", "Developer options").c_str(), openDeveloperWarning, px(560))) {
                ui::wrapped(copyText("shared.developer_warning"), theme::orange);
                ImGui::Spacing();
                ui::wrappedSmall(lang::text(moduleMode() ? "ui.developer.where_module" : "ui.developer.where"), theme::textDim);
                ImGui::Spacing();
                if (ImGui::Button(copyText("shared.show_developer_options"))) {
                    setDeveloper(true);
                    ImGui::CloseCurrentPopup();
                }
                mark("developer:confirm");
                ImGui::SameLine();
                if (ImGui::Button(lang::text("ui.common.cancel"))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            if (beginModal(((launchTitle.empty() ? std::string(lang::text("ui.dialog.launch.title")) : launchTitle) +
                            "###launch")
                               .c_str(),
                           openLaunchOutput, px(760))) {
                ui::wrapped(lang::text(launchExit == 0 ? "ui.dialog.launch.started" : "ui.dialog.launch.not_started"),
                            launchExit == 0 ? theme::textDim : theme::red);
                ImGui::BeginChild("output", ImVec2(0, px(300)), ImGuiChildFlags_Borders);
                ui::wrapped(launchOutput, theme::text);
                ImGui::EndChild();
                if (ImGui::Button(lang::text("ui.common.close"))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            if (beginModal(dialogName("ui.about.title", "About").c_str(), openAbout, px(600))) {
                ui::picture("@AAO_APP", px(64), "AAO");
                ImGui::SameLine(0, px(12));
                ImGui::BeginGroup();
                ui::heading(lang::text("ui.app.name"), theme::headingSize, theme::gold);
                ui::text(lang::text(moduleMode() ? "ui.app.subtitle_module" : "ui.app.subtitle"), theme::text);
                ui::wrappedSmall(lang::format("ui.about.version", {AAOCM_SCHEMA_VERSION}), theme::textDim);
                ImGui::EndGroup();
                ImGui::Spacing();
                ui::wrapped(lang::text(moduleMode() ? "ui.about.description_module" : "ui.about.description"), theme::text);
                ImGui::Spacing();
                ui::wrappedSmall(lang::text("ui.about.author"), theme::text);
                ui::wrappedSmall(lang::text(install && install->module() ? "ui.about.credits_module" : "ui.about.credits"), theme::textDim);
                ui::wrappedSmall(textures().status(), theme::textFaint);
                ui::wrappedSmall(lang::status(), theme::textFaint);
                ImGui::Spacing();
                if (ImGui::Button(lang::text("ui.common.close"))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
        }

        // ---------------------------------------------------------------------------------------------------------
        // The interaction test (--ui-test <report>). In a hidden window it moves the mouse, presses and
        // drags as a user does, through ImGui's own input queue, on the controls the frames drew (their rectangles are
        // recorded by mark()), and checks the values that result: the room order, room sizes, expansion ranks, both
        // prisoner boards, Developer options and the search, the save and a new reading of the file, and the launcher
        // options and the Local Keeper profile through the launcher's plan (what a start would do). It never starts
        // the game. Run by
        // tests\test_config_manager.ps1 on a sandbox copy.

        // One step per frame. A step that queues further steps has them run next, before the rest.
        std::deque<std::function<void()>> steps;
        std::deque<std::function<void()>> *queueInto = &steps;
        std::vector<std::string> report;
        int checks = 0, failures = 0;
        bool testFinished = false, testBuilt = false;

        void expect(const std::string &name, bool passed, const std::string &detail = {}) {
            ++checks;
            failures += !passed;
            report.push_back(std::string(passed ? "passed " : "FAILED ") + name + (detail.empty() ? "" : ": " + detail));
        }

        std::optional<ImVec2> centreOf(const std::string &name) const {
            const auto found = marks.find(name);
            if (found == marks.end()) return std::nullopt;
            return ImVec2((found->second.Min.x + found->second.Max.x) * 0.5f,
                          (found->second.Min.y + found->second.Max.y) * 0.5f);
        }

        void queue(std::function<void()> step) { queueInto->push_back(std::move(step)); }
        void queueCall(std::function<void()> call) { queue(std::move(call)); }
        fs::path testPicture; // --ui-test: saved after the frame it was asked in (App::takeTestPicture)
        void queuePicture(const wchar_t *name) {
            queueCall([this, name] { testPicture = command.uiTest.parent_path() / name; });
        }
        void queueWait(int frames) {
            for (int i = 0; i < frames; ++i) queue([] {});
        }

        // A press and release of the left (or right) button on a control.
        void queueClick(const std::string &name, int button = 0) {
            auto at = std::make_shared<std::optional<ImVec2>>();
            queue([this, name, at] {
                *at = centreOf(name);
                if (!*at) expect("control " + name, false, "not drawn");
                else ImGui::GetIO().AddMousePosEvent(at->value().x, at->value().y);
            });
            queue([at, button] {
                if (*at) ImGui::GetIO().AddMouseButtonEvent(button, true);
            });
            queue([at, button] {
                if (*at) ImGui::GetIO().AddMouseButtonEvent(button, false);
            });
            queueWait(2);
        }

        // A drag from one control to another, in small steps, released over the target.
        void queueDrag(const std::string &from, const std::string &to) {
            auto start = std::make_shared<std::optional<ImVec2>>();
            queue([this, from, start] {
                *start = centreOf(from);
                if (!*start) expect("drag source " + from, false, "not drawn");
                else ImGui::GetIO().AddMousePosEvent(start->value().x, start->value().y);
            });
            queue([start] {
                if (*start) ImGui::GetIO().AddMouseButtonEvent(0, true);
            });
            constexpr int moves = 8;
            auto end = std::make_shared<std::optional<ImVec2>>();
            for (int i = 1; i <= moves; ++i)
                queue([this, to, start, end, i] {
                    if (!*start) return;
                    if (!*end) *end = centreOf(to);
                    if (!*end) {
                        expect("drop target " + to, false, "not drawn");
                        *start = std::nullopt;
                        ImGui::GetIO().AddMouseButtonEvent(0, false);
                        return;
                    }
                    const float f = float(i) / moves;
                    ImGui::GetIO().AddMousePosEvent(start->value().x + (end->value().x - start->value().x) * f,
                                                    start->value().y + (end->value().y - start->value().y) * f);
                });
            queueWait(1);
            queue([start] {
                if (*start) ImGui::GetIO().AddMouseButtonEvent(0, false);
            });
            queueWait(3);
        }

        // Typing into the text field just clicked (a number field selects its text when clicked), then Enter.
        void queueType(const std::string &text) {
            for (char c : text)
                queue([c] {
                    ImGui::GetIO().AddInputCharacter(unsigned(c));
                });
            queue([] {
                ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
            });
            queue([] {
                ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
            });
            queueWait(2);
        }

        std::string listText(EntryId id) const { return encode(id, effective(id)); }

        std::vector<EntryId> boardLanes(bool heroes) const {
            std::vector<EntryId> lanes(6, EntryId(-1));
            for (const auto &info : settings())
                if (B::descriptors[info.id].section == std::string(heroes ? "prisoners.heroes" : "prisoners.keepers") &&
                    info.item >= 0 && info.item < 6)
                    lanes[size_t(info.item)] = info.id;
            return lanes;
        }

        // The lane (0..5) whose list holds the creature on a board; 6 when none does.
        int laneHolding(bool heroes, int creature) const {
            const auto lanes = boardLanes(heroes);
            for (int lane = 0; lane < 6; ++lane)
                if (lanes[size_t(lane)] >= 0 && contains(effective(lanes[size_t(lane)]).items, creature)) return lane;
            return 6;
        }

        void boardScenario(bool heroes) {
            const std::string board = heroes ? "heroes" : "keepers";
            auto creature = std::make_shared<int>(-1);
            queueCall([this, heroes, creature] {
                // A creature in a list of the board, else any of its pool.
                const auto lanes = boardLanes(heroes);
                for (int lane = 0; lane < 5 && *creature < 0; ++lane)
                    if (lanes[size_t(lane)] >= 0 && !effective(lanes[size_t(lane)]).items.empty())
                        *creature = effective(lanes[size_t(lane)]).items.front();
                if (*creature < 0) *creature = heroes ? B::heroNames[0].type : B::creatureNames[0].type;
            });
            const auto dragTo = [this, board, heroes, creature](int lane) {
                // The source is looked up when the drag starts: the creature's picture where the last frame drew it.
                queue([this, board, creature, lane] {
                    queueDrag(board + ":creature:" + std::to_string(*creature), board + ":lane:" + std::to_string(lane));
                });
                queueCall([this, board, heroes, creature, lane] {
                    const int held = laneHolding(heroes, *creature);
                    expect(board + " board: " + itemDisplayName(ItemSpace::CreaturesAndHeroes, *creature) + " to lane " +
                               std::to_string(lane),
                           held == lane, "held by lane " + std::to_string(held));
                });
            };
            dragTo(6); // Unlisted
            dragTo(5); // Never convert
            // An empty category, when one exists; else the first.
            auto empty = std::make_shared<int>(0);
            queueCall([this, heroes, empty] {
                const auto lanes = boardLanes(heroes);
                for (int lane = 4; lane >= 0; --lane)
                    if (lanes[size_t(lane)] >= 0 && effective(lanes[size_t(lane)]).items.empty()) *empty = lane;
            });
            queue([this, board, heroes, creature, empty] {
                queueDrag(board + ":creature:" + std::to_string(*creature), board + ":lane:" + std::to_string(*empty));
                queueCall([this, board, heroes, creature, empty] {
                    const int held = laneHolding(heroes, *creature);
                    expect(board + " board: to the empty or first category " + std::to_string(*empty), held == *empty,
                           "held by lane " + std::to_string(held));
                });
            });
        }

        // The search: every setting the model finds is drawn, by the filter and Developer options, and no other; Advanced
        // ones stand in their category; a match the row does not show has its reason.
        // Cards out of view are not drawn, so the results are scrolled through and what each view drew is collected.
        float testScroll = -1; // the content's scroll position while the test scrolls; -1: the window's own
        void searchScenario() {
            const auto results = [this](const std::string &query, Filter wanted, bool withDeveloper) {
                auto seen = std::make_shared<std::set<std::string>>();
                queueCall([this, query, wanted, withDeveloper] {
                    std::snprintf(search, sizeof(search), "%s", query.c_str());
                    filter = wanted;
                    developer = withDeveloper;
                });
                queueWait(3);
                for (int view = 0; view < 8; ++view) {
                    queueCall([this, view] { testScroll = float(view) * px(1000); });
                    queueWait(2);
                    queueCall([this, seen] {
                        for (const auto &[name, area] : marks) seen->insert(name);
                    });
                }
                queueCall([this] { testScroll = 0; });
                queueWait(3);
                queueCall([this, query, wanted, withDeveloper, seen] {
                    testScroll = -1;
                    int expected = 0, drawn = 0, wrong = 0, left = 0, hidden = 0;
                    std::string detail;
                    const SearchQuery model{query};
                    for (const auto &info : settings()) {
                        const std::string name = entryName(info.id);
                        const SearchMatch match = model.match(info);
                        if (!this->offered(info)) continue;
                        const bool offered = info.tier != Tier::Developer || withDeveloper;
                        const bool want = match.found && offered && visible(info), there = seen->count("row:" + name) == 1;
                        hidden += match.found && !offered;
                        left += match.found && offered && !visible(info);
                        expected += want;
                        drawn += there;
                        const bool explained = !want || (match.details.empty() && !match.fileKey) || seen->count("reason:" + name);
                        if ((want != there || !explained) && wrong++ < 3)
                            detail += " " + name + (want != there ? (want ? " missing" : " shown") : " without its reason");
                    }
                    expect("search \"" + query + "\"" + (wanted == Filter::All ? "" : ", filtered") +
                               (withDeveloper ? ", with Developer options" : ""),
                           wrong == 0 && expected > 0 && (left > 0) == (seen->count("search:filtered") == 1) &&
                               (hidden > 0) == (seen->count("search:hidden") == 1),
                           std::to_string(drawn) + " of " + std::to_string(expected) + ", filtered out " + std::to_string(left) +
                               ", Developer hidden " + std::to_string(hidden) + detail);
                });
            };
            results("tile", Filter::All, false);
            queueCall([this] {
                const auto before = marks.find("result:economy"), after = marks.find("result:rooms");
                bool grouped = before != marks.end() && after != marks.end();
                for (const char *name : {"row:economy.seam_tiles_per_action", "row:economy.route_dig_ahead"}) {
                    const auto at = marks.find(name);
                    grouped &= at != marks.end() && at->second.Min.y > before->second.Min.y && at->second.Min.y < after->second.Min.y;
                }
                expect("search: Advanced settings stand in their category (Mining tiles per action, Mark tunnels ahead)", grouped);
            });
            results("tile", Filter::All, true);
            results("tile", Filter::Original, false);
            results("tile", Filter::Defaults, true);
            results("Treasury distance", Filter::All, false);
            results("economy.route_dig_ahead", Filter::All, false);
            queueCall([this] {
                search[0] = 0;
                filter = Filter::All;
                developer = false;
            });
            queueWait(2);
        }

        // Export, import of the exported file and copying to another profile, with the menu and the question as a user
        // has them; the file dialogs of Windows are left out (their result is given).
        void transferScenario() {
            struct Files {
                std::string source, target, targetDefault, sourceDefault, shown;
                unsigned other = 0;
                size_t backups = 0;
            };
            auto files = std::make_shared<Files>();
            const auto read = [](const fs::path &path) {
                std::string bytes, error;
                readFile(path, bytes, error);
                return bytes;
            };
            const fs::path exported = command.uiTest.parent_path() / L"10-exported settings.toml";
            queueCall([this, files, read, exported] {
                for (unsigned p : offeredProfiles())
                    if (std::string_view(aao::profiles::table[p].name) == "AAO_Easy") files->other = p;
                const ProfileFiles other = profileFiles(*install, files->other);
                *files = {read(this->files.active), read(other.active), read(other.defaults), read(this->files.defaults),
                          document.toBytes(), files->other, listBackups(*install, files->other).size()};
                expect("export: the settings shown, unsaved changes included", exportTo(exported), message);
                expect("export: the file holds every setting as shown", completeSettings(ConfigDocument::fromBytes(read(exported)),
                                                                                        defaults.toBytes()) ==
                                                                            completeSettings(document, defaults.toBytes()));
                expect("export: the profile's file and its default are unchanged",
                       read(this->files.active) == files->source && read(this->files.defaults) == files->sourceDefault);
                expect("export: never over a profile's own file", !exportTo(other.active) && read(other.active) == files->target,
                       message);
            });
            queueClick("more");
            queueClick("more:copy");
            queuePicture(L"10-menu.png");
            queueClick("more:copy:AAO_Easy");
            queuePicture(L"10-copy.png");
            queueClick("copy:cancel");
            queueCall([this, files, read] {
                expect("copy: cancelled, nothing is written",
                       read(profileFiles(*install, files->other).active) == files->target &&
                           listBackups(*install, files->other).size() == files->backups);
            });
            queueClick("more");
            queueClick("more:copy");
            queueClick("more:copy:AAO_Easy");
            queueClick("copy:confirm");
            queueCall([this, files, read] {
                const ProfileFiles other = profileFiles(*install, files->other);
                const ConfigDocument copy = ConfigDocument::fromBytes(read(other.active));
                int differing = 0;
                for (int i = 0; i < B::Count; ++i) differing += copy.valueText(EntryId(i)) != document.valueText(EntryId(i));
                expect("copy: every setting is in the other profile's file", differing == 0, std::to_string(differing) + " differ; " + message);
                const auto backups = listBackups(*install, files->other);
                expect("copy: the replaced file is backed up",
                       backups.size() == files->backups + 1 && read(backups.front().path) == files->target);
                expect("copy: the source and the supplied defaults are unchanged",
                       read(this->files.active) == files->source && document.toBytes() == files->shown &&
                           read(this->files.defaults) == files->sourceDefault && read(other.defaults) == files->targetDefault);
            });
            // Independent editing: the other profile gets a value of its own; its reset brings back its own default.
            queueCall([this, files, read] {
                const ConfigDocument shownDocument = document;
                const unsigned first = profile;
                profile = files->other;
                load();
                const bool loadedCopy = loaded && problems.empty();
                const int own = current[B::ArmyMusterPercent].number == 61 ? 62 : 61;
                set(B::ArmyMusterPercent, explicitValue(own));
                const bool savedCopy = save();
                expect("copy: the other profile is edited and saved on its own",
                       loadedCopy && savedCopy && read(this->files.active) != files->target && read(profileFiles(*install, first).active) == files->source,
                       message);
                restoreAllDefaults();
                bool ownDefaults = true;
                const ConfigDocument itsDefault = ConfigDocument::fromBytes(files->targetDefault);
                for (int i = 0; i < B::Count; ++i)
                    ownDefaults &= document.valueText(EntryId(i)) == itsDefault.valueText(EntryId(i));
                expect("copy: a reset of the other profile still brings back its own defaults", ownDefaults);
                profile = first;
                load();
                // The exported file, imported into the profile it came from.
                const fs::path exported = command.uiTest.parent_path() / L"10-exported settings.toml";
                expect("import from a file: loaded into the editor", importFrom(exported), message);
                expect("import from a file: every setting is back, nothing is saved yet",
                       completeSettings(document, defaults.toBytes()) == completeSettings(shownDocument, defaults.toBytes()) &&
                           read(this->files.active) == files->source && importLines.empty());
            });
            queueWait(2);
        }

        // My Keeper: a switch that needs others, one that others need, the starting points; and what the other
        // profiles do not offer. The sandbox's file is put back at the end.
        void myKeeperScenario() {
            struct Kept {
                unsigned profile = 0;
                std::string file;
            };
            auto kept = std::make_shared<Kept>();
            const auto find = [this](const char *entry) {
                queueCall([this, entry] { std::snprintf(search, sizeof(search), "%s", entry); });
                queueWait(3);
            };
            find("scheduler.enabled");
            queueCall([this, kept] {
                setDeveloper(true);
                kept->profile = profile;
            });
            queueWait(3);
            queueCall([this] {
                expect("AAO - Normal does not offer the advanced AI settings, Developer options or not",
                       !marks.count("row:scheduler.enabled") && !offersAdvancedAi(profile));
                profile = myKeeper();
                load();
            });
            queueWait(3);
            queueCall([this, kept] {
                expect("My Keeper offers them among the Developer options", loaded && marks.count("row:scheduler.enabled") == 1);
                kept->file = loadedBytes;
                setDeveloper(false);
            });
            find("rooms.upkeep.restore_damaged");
            queueClick("switch:rooms.upkeep.restore_damaged");
            queueWait(2);
            queuePicture(L"10-needs.png");
            queueClick("needs:keep");
            queueWait(2);
            queueCall([this] {
                expect("needs: left alone, the setting is shown as not working",
                       on(B::UpRestoreDamaged) && !on(B::PlcHeartCentred) && marks.count("idle:rooms.upkeep.restore_damaged") == 1);
            });
            queuePicture(L"10-not-working.png");
            queueClick("fix:rooms.upkeep.restore_damaged");
            queueWait(2);
            queueCall([this] {
                expect("needs: turned on from the row, the setting works",
                       on(B::PlcHeartCentred) && on(B::PlcValidatePlots) && requirements::working(current, B::UpRestoreDamaged) &&
                           !marks.count("idle:rooms.upkeep.restore_damaged"));
            });
            find("rooms.placement.heart_centred");
            queueClick("switch:rooms.placement.heart_centred");
            queueWait(2);
            queuePicture(L"10-stops.png");
            queueClick("stops:cancel");
            queueWait(2);
            queueCall([this] { expect("stops: cancelled, the setting is on again", on(B::PlcHeartCentred)); });
            queueClick("switch:rooms.placement.heart_centred");
            queueWait(2);
            queueClick("stops:confirm");
            queueWait(2);
            queueCall([this] {
                expect("stops: confirmed, it is off and the other one no longer works",
                       !on(B::PlcHeartCentred) && !requirements::working(current, B::UpRestoreDamaged));
            });
            find("creatures.elite.enabled");
            queueClick("switch:creatures.elite.enabled");
            queueWait(2);
            queueCall([this] {
                expect("elite creatures: no dialog, the row says what is missing",
                       on(B::ElEnabled) && !marks.count("needs:keep") && marks.count("idle:creatures.elite.enabled") == 1);
            });
            queueClick("fix:creatures.elite.enabled");
            queueWait(2);
            queueCall([this] {
                expect("elite creatures: none selected, a hint and no \"not working\"",
                       marks.count("choose:creatures.elite.enabled") == 1 && !marks.count("idle:creatures.elite.enabled"));
            });
            find("creatures.elite");
            queuePicture(L"10-elite.png");
            queueClick("elite:creatures.elite.priority.goblin");
            queueWait(2);
            queueCall([this] {
                expect("elite creatures: one switched on gets its number, and the feature works",
                       !current[B::ElPriGoblin].native && current[B::ElPriGoblin].number == 4 && requirements::working(current, B::ElEnabled) &&
                           !marks.count("choose:creatures.elite.enabled"));
            });
            queueClick("elite:creatures.elite.priority.goblin");
            queueWait(2);
            queueCall([this] {
                expect("elite creatures: switched off, the file names no number", current[B::ElPriGoblin].native);
                setNative(B::ElEnabled);
                goTo(Page::General);
            });
            queueWait(3);
            queuePicture(L"10-my-keeper.png");
            queueClick("start");
            queueClick("start:AAO_Normal");
            queueWait(2);
            queuePicture(L"10-start.png");
            queueClick("start:cancel");
            queueCall([this, kept] { expect("start: cancelled, nothing is written", loadedBytes == kept->file && start.profile == fromOriginal); });
            queueWait(2);
            queueClick("start");
            queueClick("start:AAO_Normal");
            queueWait(2);
            queueClick("start:confirm");
            queueWait(3);
            queueCall([this] {
                int differing = 0, fromStart = 0;
                for (int i = 0; i < B::Count; ++i) {
                    differing += !(current[size_t(i)] == (*reference)[size_t(i)]);
                    fromStart += changedFromDefault(EntryId(i));
                }
                expect("start: My Keeper is a complete copy of the supplied AAO - Normal", differing == 0 && !dirty,
                       std::to_string(differing) + " differ; " + message);
                expect("start: compared with its starting point it shows no change", fromStart == 0 && start.profile != fromOriginal);
                set(B::ArmyMusterPercent, explicitValue(61));
                expect("start: an edit is one change, and a reset returns to the starting point", changedFromDefault(B::ArmyMusterPercent));
                restoreDefault(B::ArmyMusterPercent);
                expect("start: reset", current[B::ArmyMusterPercent] == (*reference)[B::ArmyMusterPercent] && !dirty);
            });
            queuePicture(L"10-my-keeper-normal.png");
            queueClick("start");
            queueClick("start:ORIGINAL");
            queueWait(2);
            queueClick("start:confirm");
            queueWait(3);
            queueCall([this, kept] {
                int fromOriginalValues = 0;
                for (int i = 0; i < B::Count; ++i) fromOriginalValues += differsOriginal(EntryId(i));
                expect("start: from Original it is the original Master Keeper again", fromOriginalValues == 0 && start.profile == fromOriginal);
                std::string error;
                expect("My Keeper's file put back", writeProfileFile(*install, profile, kept->file, error), error);
                profile = kept->profile;
                load();
            });
            queueWait(2);
        }

        // AAO - Hard: the description in place of its settings, in the window.
        void fixedProfileScenario() {
            const int hard = aao::profiles::fromName("AAO_Hard");
            if (hard < 0 || !fs::exists(profileFiles(*install, unsigned(hard)).defaults)) return;
            struct Kept {
                unsigned profile = 0;
                std::string file, supplied;
            };
            const auto kept = std::make_shared<Kept>();
            const auto rows = [this] {
                int shown = 0;
                for (const auto &[name, area] : marks) shown += name.starts_with("row:") || name.starts_with("switch:");
                return shown;
            };
            queueCall([this, kept, hard] {
                std::string error;
                kept->profile = profile;
                readFile(profileFiles(*install, unsigned(hard)).active, kept->file, error);
                readFile(profileFiles(*install, unsigned(hard)).defaults, kept->supplied, error);
                expect("overview: AAO - Hard's supplied file in place", writeProfileFile(*install, unsigned(hard), kept->supplied, error), error);
                std::snprintf(search, sizeof(search), "tile");
                profile = unsigned(hard);
                load();
                goTo(Page::Rooms);
            });
            queueWait(3);
            queuePicture(L"10-hard.png");
            queueCall([this, rows] {
                expect("overview: no setting, no search and no save for AAO - Hard",
                       rows() == 0 && !marks.contains("search") && !marks.contains("save") && !marks.contains("filter"), std::to_string(rows()));
                expect("overview: only its page, the launch page and the cheats", marks.contains("page:general") && !marks.contains("page:rooms") &&
                                                                                      marks.contains("page:launch") && marks.contains("page:cheats"));
                expect("overview: the official configuration", marks.contains("fixed:official") && !marks.contains("fixed:restore"));
                set(B::ArmyMusterPercent, explicitValue(61));
                expect("overview: no way of the program changes a setting", !dirty && !importFrom(files.defaults) && !save());
            });
            queueCall([this] {
                int boxes = 0;
                for (const auto &[name, area] : marks) boxes += name.starts_with("strategy:");
                expect("overview: the eight strategies", boxes == 8, std::to_string(boxes));
                int locks = 0;
                for (const auto &[name, area] : marks) locks += name.starts_with("lock:");
                expect("overview: each with a lock", locks == 8, std::to_string(locks));
            });
            queueClick("strategy:hand");
            queueWait(2);
            queueCall([this, kept] {
                expect("overview: a click on a strategy changes nothing",
                       !dirty && document.toBytes() == kept->supplied && official().official() && marks.contains("strategy:hand"));
                expect("overview: the mouse over a strategy meets no control", ImGui::GetHoveredID() == 0 && ImGui::GetActiveID() == 0 &&
                                                                                    !ImGui::IsAnyItemFocused());
            });
            queueClick("more");
            queueWait(2);
            queueCall([this] {
                expect("overview: the menu has no import from a file", !marks.contains("more:import_file") && marks.contains("more:export"));
                ImGui::ClosePopupsOverWindow(nullptr, false);
            });
            queueWait(2);
            queueClick("page:launch");
            queueWait(2);
            queueCall([this] { expect("overview: the launch page is as ever", page == Page::Launch && !marks.contains("fixed:official")); });
            queueCall([this, kept, hard] { // the file, changed by hand
                ConfigDocument changed = ConfigDocument::fromBytes(kept->supplied);
                std::string error;
                expect("overview: a changed file", changed.setValueText(B::HsRooms, "false") &&
                                                       writeProfileFile(*install, unsigned(hard), changed.toBytes(), error), error);
                load();
                goTo(Page::General);
            });
            queueWait(3);
            queuePicture(L"10-hard-modified.png");
            queueCall([this] { expect("overview: marked as modified", marks.contains("fixed:modified") && !marks.contains("fixed:official")); });
            queueClick("fixed:restore");
            queueWait(2);
            queueClick("official:cancel");
            queueWait(2);
            queueCall([this] { expect("overview: cancelled, the changed file stays", !official().official()); });
            queueClick("fixed:restore");
            queueWait(2);
            queueClick("official:confirm");
            queueWait(3);
            queueCall([this, kept, hard] {
                expect("overview: restored on the player's word", official().official() && loadedBytes == kept->supplied && marks.contains("fixed:official"),
                       message);
                std::string error;
                expect("overview: AAO - Hard's file put back", writeProfileFile(*install, unsigned(hard), kept->file, error), error);
                profile = kept->profile;
                load();
            });
            queueWait(2);
        }

        void buildTest() {
            if (!loaded) {
                expect("configuration loaded", false, loadError);
                return;
            }
            // The filter (0.9.0): chosen in the sidebar's dropdown, it shows on every page exactly the settings that
            // differ from Original, or from the profile defaults; the two comparisons are independent.
            const auto checkFilter = [this](Filter wanted, const char *name) {
                queueClick("filter");
                queueClick("filter:" + std::to_string(int(wanted)));
                queueCall([this, wanted, name] {
                    expect(std::string("filter: ") + name + " chosen in the dropdown", filter == wanted);
                });
                // With all settings shown, the pages keep their pictures and boards; nothing to compare row by row.
                if (wanted == Filter::All) return;
                for (const auto &pageEntry : pages()) {
                    if (pageEntry.page == Page::Advanced || launcherPage(pageEntry.page)) continue;
                    const Page shown = pageEntry.page;
                    queueCall([this, shown] { goTo(shown); });
                    queueWait(3);
                    queueCall([this, shown, name] {
                        int expected = 0, drawn = 0, wrong = 0;
                        std::string detail;
                        for (const auto &group : groups()) {
                            if (group.page != shown || group.layout == Layout::Overview) continue;
                            for (const auto *info : settingsOf(group, Tier::Everyday)) {
                                const bool want = visible(*info);
                                const bool there = marks.contains("row:" + std::string(B::descriptors[info->id].section) +
                                                                  "." + B::descriptors[info->id].key);
                                expected += want;
                                drawn += there;
                                if (want != there && wrong++ < 3) detail += " " + entryName(info->id) + (want ? " missing" : " shown");
                            }
                        }
                        expect(std::string("filter: ") + name + " on " + pageKey(shown), wrong == 0,
                               std::to_string(drawn) + " of " + std::to_string(expected) + detail);
                    });
                }
            };
            // A reset to the profile's defaults (0.9.0): every value becomes the supplied default, and the settings whose
            // default differs from the original Master Keeper stay marked as such.
            queueCall([this] {
                set(B::ArmyMusterPercent, explicitValue(current[B::ArmyMusterPercent].number == 55 ? 56 : 55));
                setNative(B::ExpGuardedMinCreatures);
                restoreAllDefaults();
                int different = 0, expected = 0;
                bool all = true;
                for (int i = 0; i < B::Count; ++i) {
                    const EntryId id = EntryId(i);
                    all &= current[id] == supplied[id];
                    different += differsOriginal(id);
                    expected += differsFromOriginal(id, supplied[id], nativeValue(id));
                }
                expect("reset: every setting has the profile's supplied default", all && hasDefaults);
                expect("reset: the differences from Original of the defaults stay marked", different == expected,
                       std::to_string(different) + " of " + std::to_string(expected));
                for (int i = 0; i < B::Count; ++i) undo(EntryId(i));
                bool back = true;
                for (int i = 0; i < B::Count; ++i) back &= current[size_t(i)] == saved[size_t(i)];
                expect("reset: undone, the file's values are back", back);
            });
            queueWait(2);
            auto differing = std::make_shared<int>(0);
            queueCall([this, differing] {
                for (int i = 0; i < B::Count; ++i) *differing += differsOriginal(EntryId(i));
            });
            checkFilter(Filter::Original, "different from Original");
            checkFilter(Filter::Defaults, "different from profile defaults");
            checkFilter(Filter::All, "all settings");
            queueCall([this, differing] {
                expect("filter: choosing a filter changes no value", [&] {
                    int now = 0;
                    for (int i = 0; i < B::Count; ++i) now += differsOriginal(EntryId(i));
                    return now == *differing && !dirty;
                }());
            });
            // Rooms: drag the first room of the order onto the third.
            queueCall([this] { goTo(Page::Rooms); });
            queueWait(3);
            auto order = std::make_shared<std::vector<int>>();
            queueCall([this, order] { *order = effective(B::PriOrder).items; });
            queueDrag("order:0", "order:2");
            queueCall([this, order] {
                std::vector<int> expected = *order;
                if (expected.size() >= 3) {
                    const int room = expected[0];
                    expected.erase(expected.begin());
                    expected.insert(expected.begin() + 2, room);
                }
                expect("room order: the first room dragged to the third place", effective(B::PriOrder).items == expected,
                       listText(B::PriOrder));
            });
            // Room sizes: typed, clamped, stepped, Original.
            queue([this] {
                if (current[B::AreaLibrary].native) queueClick("size:library:original");
            });
            queueClick("size:library:number");
            queueType("50");
            queueCall([this] {
                expect("room size: Library typed 50", !current[B::AreaLibrary].native && current[B::AreaLibrary].number == 50,
                       encode(B::AreaLibrary, current[B::AreaLibrary]));
            });
            queueClick("size:library:number");
            queueType("150");
            queueCall([this] {
                expect("room size: 150 kept within the verified 100",
                       current[B::AreaLibrary].number == B::areaSafeMaximum, encode(B::AreaLibrary, current[B::AreaLibrary]));
            });
            queueClick("size:library:minus");
            queueCall([this] {
                expect("room size: the minus button", current[B::AreaLibrary].number == B::areaSafeMaximum - 1,
                       encode(B::AreaLibrary, current[B::AreaLibrary]));
            });
            auto hatchery = std::make_shared<bool>();
            queueCall([this, hatchery] { *hatchery = current[B::AreaHatchery].native; });
            queueClick("size:hatchery:original");
            queueCall([this, hatchery] {
                expect("room size: the Original switch", current[B::AreaHatchery].native != *hatchery,
                       encode(B::AreaHatchery, current[B::AreaHatchery]));
            });

            // Expansion: a goal to another rank, one out and back in.
            queueCall([this] { goTo(Page::Expansion); });
            queueWait(3);
            auto goals = std::make_shared<std::vector<int>>();
            queueCall([this, goals] { *goals = current[B::ExpObjectives].items; });
            queue([this, goals] {
                if (current[B::ExpObjectives].native || goals->size() < 2) {
                    expect("expansion goals shown as ranks", false, "the goals are Original or fewer than two");
                } else {
                    const int first = goals->front(), last = goals->back();
                    queueDrag("goal:" + std::to_string(first), "rank:3");
                    queueCall([this, first] {
                        expect("expansion: a goal dragged to rank 3",
                               !current[objectiveRank[first]].native && current[objectiveRank[first]].number == 3,
                               encode(objectiveRank[first], current[objectiveRank[first]]));
                    });
                    queueDrag("goal:" + std::to_string(last), "rank:" + std::to_string(rankCount + 1));
                    queueCall([this, last] {
                        expect("expansion: a goal dragged to Not pursued", !contains(current[B::ExpObjectives].items, last),
                               listText(B::ExpObjectives));
                    });
                    queueDrag("goal:" + std::to_string(last), "rank:2");
                    queueCall([this, last] {
                        expect("expansion: the goal dragged back to rank 2",
                               contains(current[B::ExpObjectives].items, last) &&
                                   current[objectiveRank[last]].number == 2,
                               listText(B::ExpObjectives));
                    });
                }
            });

            // Prisoners: both boards.
            queueCall([this] { goTo(Page::Prisoners); });
            queueWait(3);
            boardScenario(true);
            boardScenario(false);

            // Developer options and the search.
            auto before = std::make_shared<std::array<Value, B::Count>>();
            queueCall([this, before] {
                *before = current;
                if (developer) setDeveloper(false);
                std::snprintf(search, sizeof(search), "%s", "imprison");
            });
            queueWait(3);
            queueCall([this] {
                expect("search: a Developer setting hidden while Developer options are off",
                       !marks.count("row:profile.imprison_percentage"));
            });
            queueClick("developer");
            queueClick("developer:confirm");
            queueCall([this] {
                const auto stored = readSettings();
                expect("Developer options: shown after the warning, remembered",
                       developer && stored.count("developer") && stored.at("developer") == "1");
            });
            queueWait(2);
            queueCall([this] {
                expect("search: the Developer setting found once they are on", marks.count("row:profile.imprison_percentage") == 1);
            });
            queueClick("developer");
            queueCall([this, before] {
                bool same = true;
                for (int i = 0; i < B::Count; ++i)
                    same &= encode(EntryId(i), current[size_t(i)]) == encode(EntryId(i), (*before)[size_t(i)]);
                expect("Developer options: hiding them changes no value", !developer && same);
                search[0] = 0;
            });
            searchScenario();
            transferScenario();
            myKeeperScenario();
            fixedProfileScenario();

            // Save and read again.
            auto snapshot = std::make_shared<std::vector<std::string>>();
            queueCall([this, snapshot] {
                snapshot->clear();
                for (int i = 0; i < B::Count; ++i) snapshot->push_back(encode(EntryId(i), current[size_t(i)]));
            });
            queueClick("save");
            queueCall([this, snapshot] {
                expect("save: no unsaved change left", !dirty, message);
                load();
                int differing = 0;
                std::string first;
                for (int i = 0; i < B::Count; ++i)
                    if (encode(EntryId(i), current[size_t(i)]) != (*snapshot)[size_t(i)]) {
                        if (!differing++) first = std::string(B::descriptors[i].section) + "." + B::descriptors[i].key;
                        }
                expect("save: every value survives a new reading", loaded && differing == 0,
                       std::to_string(differing) + " differ" + (first.empty() ? "" : ", first " + first));
            });

            // The launcher.
            queueCall([this] {
                setDeveloper(true);
                goTo(Page::Launch);
                if (launch.testing) launch.testing = false;
                launch.display = "GAME";
            });
            queueWait(3);
            queueClick("launch:display:WINDOWED");
            queueCall([this] {
                runLauncher(true);
                expect("launcher, normal mode: a human player, a new random start, no logs",
                       launchExit == 0 && launchOutput.find("Profile: player;") != std::string::npos &&
                           launchOutput.find("Random state: RANDOM") != std::string::npos &&
                           launchOutput.find("Diagnostics: OFF") != std::string::npos,
                       launchOutput.substr(0, 600));
                expect("launcher, normal mode: the window option", launchOutput.find("Display: window") != std::string::npos);
            });
            queueClick("launch:testing");
            queueCall([this] {
                const LaunchOptions first;
                expect("Testing mode: its first settings", launch.testing && launch.aiVsAi == first.aiVsAi &&
                       launch.observer == "FULL_MAP" && launch.seed == "RANDOM" && launch.diagnostics == "STANDARD");
            });
            queueWait(2);
            queueClick("launch:validate");
            queueCall([this] {
                expect("launcher, Testing mode: AI vs AI, Observer Full Map, random start, STANDARD",
                       launchExit == 0 &&
                           launchOutput.find("Profile: player_test;mode=ACTIVE;") != std::string::npos &&
                           launchOutput.find("ai_vs_ai=ON;observer=FULL_MAP;seed=RANDOM;diagnostics=STANDARD;") !=
                               std::string::npos,
                       launchOutput.substr(0, 900));
            });
            queueClick("launch:detail:military");
            queueClick("launch:seed:NATIVE");
            queueClick("launch:validate");
            queueCall([this] {
                expect("launcher, Testing mode: detailed logging and the native random state",
                       launchOutput.find("seed=NATIVE;diagnostics=STANDARD;detail=military;") != std::string::npos,
                       launchOutput.substr(0, 900));
            });
            // The Local Keeper profile, below AI vs AI; only with AI vs AI, and remembered.
            queueCall([this] {
                const auto folder = marks.find("title:folder"), panel = marks.find("title:profile");
                expect("the title band: the game folder ends before the Keeper profile panel",
                       folder != marks.end() && panel != marks.end() && folder->second.Max.x < panel->second.Min.x - px(20));
            });
            queueCall([this] {
                expect("the Local Keeper profile: AAO - Normal at first", launch.localProfile == "NORMAL" &&
                       launchOutput.find("aao_profile=NORMAL;") != std::string::npos &&
                       launchOutput.find("AAO profile of the AAO keeper: AAO - Normal [AAO_Behavior_Normal.toml") != std::string::npos,
                       launchOutput.substr(0, 900));
                const auto aiVsAi = marks.find("launch:ai_vs_ai"), profile = marks.find("launch:local_profile");
                expect("the Local Keeper profile is drawn immediately below AI vs AI",
                       aiVsAi != marks.end() && profile != marks.end() && profile->second.Min.y > aiVsAi->second.Max.y &&
                           profile->second.Min.y - aiVsAi->second.Max.y < px(40));
            });
            queueClick("launch:local_profile");
            queueWait(2);
            queueClick("launch:local_profile:EASY");
            queueClick("launch:validate");
            queueCall([this] {
                expect("the Local Keeper profile: AAO - Easy plays the local keeper",
                       launch.localProfile == "EASY" &&
                           launchOutput.find("keeper=observer;arrangement=AAO_LOCAL;aao_keeper=3;aao_profile=EASY;") !=
                               std::string::npos &&
                           launchOutput.find("AAO profile of the AAO keeper: AAO - Easy [AAO_Behavior_Easy.toml") !=
                               std::string::npos,
                       launchOutput.substr(0, 900));
                expect("the Local Keeper profile is remembered", launchOptionsFrom(readSettings()).localProfile == "EASY");
                expect("the Local Keeper profile is independent of the edited profile", profile == 0);
            });
            queueClick("launch:local_profile");
            queueWait(2);
            queueClick("launch:local_profile:ORIGINAL");
            queueClick("launch:validate");
            queueCall([this] {
                expect("the Local Keeper profile: the original Master Keeper (STOCK_LOCAL)",
                       launchOutput.find("arrangement=STOCK_LOCAL;aao_keeper=4;") != std::string::npos,
                       launchOutput.substr(0, 900));
            });
            queueClick("launch:ai_vs_ai");
            queueClick("launch:validate");
            queueCall([this] {
                expect("without AI vs AI the Local Keeper profile is not applied",
                       !launch.aiVsAi && launch.localProfile == "ORIGINAL" &&
                           launchOutput.find(";keeper=human;") != std::string::npos &&
                           launchOutput.find("aao_profile") == std::string::npos &&
                           launchOutput.find("AAO profile of the AAO keeper") == std::string::npos,
                       launchOutput.substr(0, 900));
            });
            queueClick("launch:ai_vs_ai");
            queueCall([this] { launch.localProfile = "EASY"; });
            queueWait(2);
            queueClick("launch:testing");
            queueCall([this] {
                runLauncher(true);
                const LaunchOptions remembered = launchOptionsFrom(readSettings());
                expect("Testing mode off: its settings remembered, not applied",
                       !launch.testing && launch.seed == "NATIVE" && remembered.seed == "NATIVE" && !remembered.testing &&
                           remembered.localProfile == "EASY" &&
                           launchOutput.find("Profile: player;") != std::string::npos &&
                           launchOutput.find("Random state: RANDOM") != std::string::npos &&
                           launchOutput.find("AAO profile of the AAO keeper") == std::string::npos,
                       launchOutput.substr(0, 600));
                runLauncher(false);
                expect("the interaction test starts no game", launchOutput == "not started: interaction test");
            });
            queueCall([this] { testFinished = true; });
        }

        void beforeFrame() {
            if (!recordMarks || testFinished) return;
            if (steps.empty() && checks == 0 && !testBuilt) {
                testBuilt = true;
                buildTest();
            }
            if (steps.empty()) {
                testFinished = true;
                return;
            }
            auto step = std::move(steps.front());
            steps.pop_front();
            std::deque<std::function<void()>> inserted;
            queueInto = &inserted;
            step();
            queueInto = &steps;
            steps.insert(steps.begin(), inserted.begin(), inserted.end());
        }

        int writeReport() {
            // Every text the frames asked for has a source (0.9.0): no key shown as itself, no language file refused.
            for (const auto &key : lang::missingKeys()) expect("a text for the key " + key, false);
            for (const auto &problem : lang::problems()) expect("the language files: " + problem, false);
            expect("the texts of every frame drawn had a source", lang::missingKeys().empty() && lang::problems().empty());
            std::ofstream file(command.uiTest, std::ios::binary | std::ios::trunc);
            for (const auto &line : report) file << line << "\n";
            file << checks << " checks, " << failures << " failed\n";
            return failures == 0 && checks > 0 && file ? 0 : 1;
        }

        // ---------------------------------------------------------------------------------------------------------
        // No installation, or no file.

        // Where the local original pictures are looked for (local_art.h): --local-art, the AAO folder's Icons, the DK2
        // World Editor in or beside the game folder.
        std::vector<fs::path> localFolders() const {
            if (install) return localArtFolders(command.localArt, install->dir, install->game, install->resources);
            return localArtFolders(command.localArt, {}, executableDir(), {});
        }

        void rememberProfile() { writeSettings({{"profile", toUtf8(aao::profiles::table[profile].file)}}); }

        // "Import settings...": the keeper settings and the launcher's preferences of another AAO
        // installation, carried by key into this version's files (import.h). Every replaced file is backed up first.
        void importFromFolder() {
            if (dirty) {
                say(lang::text("ui.status.import_unsaved"), theme::orange);
                return;
            }
            const fs::path chosen = chooseFolder(window, toWide(lang::text("ui.import.choose_folder")).c_str());
            if (chosen.empty()) return;
            std::vector<std::string> lines;
            std::string error;
            if (!importSettings(*install, chosen, lines, error)) {
                say(error, theme::red);
                return;
            }
            importTitle = lang::format("ui.import.done", {toUtf8(chosen.wstring())});
            importLines = std::move(lines);
            openImportResult = true;
            const auto remembered = readSettings();
            launch = launchOptionsFrom(remembered);
            developer = remembered.count("developer") && remembered.at("developer") == "1";
            writeModuleStart(*install, launch, developer);
            load();
        }

        // "Import settings from a file...": one settings file, such as an exported one, into the editor. Save makes it
        // active, with its backup and the game's checker; until then nothing is written.
        void importFromFile() {
            if (fixedProfile()) return;
            if (dirty) {
                say(lang::text("ui.status.import_unsaved"), theme::orange);
                return;
            }
            const fs::path chosen = chooseSettingsFile(window, toWide(lang::text("ui.import.choose_file")).c_str());
            if (!chosen.empty()) importFrom(chosen);
        }
        bool importFrom(const fs::path &file) {
            if (fixedProfile()) return false;
            std::string bytes, error;
            CarryReport carried;
            const std::string name = toUtf8(file.filename().wstring());
            if (!importFile(file, hasDefaults ? defaults.toBytes() : std::string(), bytes, carried, error,
                            offersAdvancedAi(profile))) {
                say(lang::format("ui.status.not_imported", {name, error}), theme::red);
                return false;
            }
            document = ConfigDocument::fromBytes(bytes);
            refreshAll();
            pendingNumbers.clear();
            say(lang::format(dirty ? "ui.status.imported_file" : "ui.status.imported_same", {name, profileLabel(profile)}),
                dirty ? theme::orange : theme::textDim);
            importLines = carried.notes;
            if (carried.sacrificesKeptOff)
                importLines.push_back(lang::format("message.import.sacrifices_kept_off", {profileLabel(profile)}));
            importTitle = lang::format("ui.import.file_left_out", {name});
            openImportResult = !importLines.empty();
            return true;
        }

        // Export and copying take the settings as the editor shows them, unsaved changes included; not a configuration
        // the game would reject.
        bool transferable() {
            if (problems.empty()) return true;
            say(lang::text("ui.status.transfer_rejected"), theme::red);
            openProblems = true;
            return false;
        }
        void transferFailed(const TransferResult &result, const char *status) {
            if (result.rejected) {
                checkerOutput = result.error;
                openCheckFailed = true;
            }
            say(lang::format(status, {result.rejected ? std::string(lang::text("ui.status.transfer_checker")) : result.error}),
                theme::red);
        }

        // "Export settings...": the edited profile's settings into a new file of the user's choice.
        void exportToFile() {
            if (!transferable()) return;
            const std::wstring name = toWide(lang::format("ui.export.file_name", {profileLabel(profile)})) + L".toml";
            const fs::path chosen = chooseExportFile(window, toWide(lang::text("ui.export.choose_file")).c_str(), name);
            if (!chosen.empty()) exportTo(chosen);
        }
        bool exportTo(const fs::path &file) {
            const TransferResult result =
                exportSettings(*install, document, hasDefaults ? defaults.toBytes() : std::string(), file);
            if (result.ok)
                say(lang::format("ui.status.exported", {profileLabel(profile), toUtf8(file.wstring())}), theme::green);
            else transferFailed(result, "ui.status.not_exported");
            return result.ok;
        }

        // "Copy settings to profile": the edited profile's settings into another profile's file, after the question.
        void copyToProfile(unsigned target) {
            const TransferResult result = copySettings(*install, document, target, profile);
            if (result.ok)
                say(lang::format(result.backup ? "ui.status.copied_backup" : "ui.status.copied",
                                 {profileLabel(profile), profileLabel(target)}) +
                        (result.leftOut ? " " + lang::format("message.import.advanced_left_out", {std::to_string(result.leftOut)})
                                        : std::string()),
                    result.leftOut ? theme::orange : theme::green);
            else transferFailed(result, "ui.status.not_copied");
        }

        void chooseInstall() {
            const fs::path chosen = chooseFolder(window, toWide(lang::text("ui.install.choose_folder")).c_str());
            if (chosen.empty()) return;
            if (!looksLikeInstall(chosen)) {
                say(lang::text("ui.status.not_an_install"), theme::red);
                return;
            }
            rememberInstall(chosen);
            install = describeInstall(chosen, command.resources);
            textures().init(device, install->resources, localFolders());
            load();
        }

        void drawWelcome() {
            ImGui::Spacing();
            ui::beginCard("welcome");
            if (!install) {
                ui::heading(lang::text("ui.welcome.where_title"), theme::headingSize, theme::gold);
                ui::wrapped(lang::text("ui.welcome.where_text"), theme::text);
                ImGui::Spacing();
                if (ImGui::Button(lang::text("ui.welcome.choose_folder"))) chooseInstall();
            } else if (missing) {
                ui::heading(lang::text("ui.welcome.missing_title"), theme::headingSize, theme::gold);
                ui::wrapped(lang::format("ui.welcome.missing_text", {toUtf8(files.active.wstring())}), theme::text);
                ImGui::Spacing();
                if (hasDefaults) {
                    if (ImGui::Button(lang::text("ui.welcome.create"))) {
                        std::string error;
                        std::string bytes = defaults.toBytes();
                        if (writeProfileFile(*install, profile, bytes, error)) load();
                        else say(lang::format("ui.status.cannot_create", {error}), theme::red);
                    }
                } else {
                    ui::wrapped(lang::text("ui.welcome.no_default"), theme::red);
                }
                ImGui::SameLine();
                if (ImGui::Button(lang::text("ui.welcome.choose_another"))) chooseInstall();
            } else {
                ui::heading(lang::text("ui.welcome.unreadable_title"), theme::headingSize, theme::gold);
                ui::wrapped(loadError, theme::red);
                if (ImGui::Button(lang::text("ui.welcome.try_again"))) load();
                ImGui::SameLine();
                if (ImGui::Button(lang::text("ui.welcome.choose_another"))) chooseInstall();
            }
            ui::endCard();
        }

        // ---------------------------------------------------------------------------------------------------------

        void frame() {
            if (recordMarks) marks.clear();
            const ImGuiViewport *viewport = ImGui::GetMainViewport();
            ImGui::SetNextWindowPos(viewport->WorkPos);
            ImGui::SetNextWindowSize(viewport->WorkSize);
            ImGui::Begin("root", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoBringToFrontOnFocus);
            checkDisk();
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S) && dirty && problems.empty()) save();

            drawTopBar(px(58));
            ImGui::Dummy(ImVec2(0, px(6)));
            if (!install || !loaded) {
                drawWelcome();
                drawStatusBarAtBottom();
            } else {
                drawBanners();
                const float statusHeight = ImGui::GetFrameHeightWithSpacing() + px(6);
                const float height = ImGui::GetContentRegionAvail().y - statusHeight;
                ImGui::BeginChild("body", ImVec2(0, height));
                drawNavigation(px(290));
                ImGui::SameLine();
                ImGui::BeginChild("content", ImVec2(0, 0), ImGuiChildFlags_None);
                if (scrollTop) {
                    ImGui::SetScrollY(0);
                    scrollTop = false;
                }
                if (testScroll >= 0) ImGui::SetScrollY(testScroll);
                drawContent();
                ImGui::Dummy(ImVec2(0, px(20)));
                ImGui::EndChild();
                ImGui::EndChild();
                drawStatusBar();
            }
            drawDialogs();
            ImGui::End();
        }

        void drawStatusBarAtBottom() {
            ImGui::SetCursorPosY(ImGui::GetWindowHeight() - ImGui::GetFrameHeightWithSpacing() - px(8));
            ImGui::Separator();
            ui::text(message, messageColor);
        }
    };

    App::App(CommandLine command) : s_(std::make_unique<State>()) {
        s_->command = std::move(command);
        const auto remembered = readSettings();
        s_->developer = remembered.count("developer") && remembered.at("developer") == "1";
        s_->launch = launchOptionsFrom(remembered);
        s_->recordMarks = !s_->command.uiTest.empty();
        s_->findAndLoad();
        if (s_->install) writeModuleStart(*s_->install, s_->launch, s_->developer);
        if (s_->moduleMode()) s_->page = Page::General;
        if (!s_->command.page.empty())
            for (const auto &info : pages())
                if (lower(s_->command.page) == pageKey(info.page) ||
                    lower(info.title).starts_with(lower(s_->command.page)))
                    s_->page = info.page;
        if (!s_->command.search.empty())
            std::snprintf(s_->search, sizeof(s_->search), "%s", s_->command.search.c_str());
        // Test options: change entries as the controls do.
        if (s_->loaded)
            for (const auto &assignment : s_->command.sets) {
                const size_t equals = assignment.find('=');
                const size_t dot = assignment.rfind('.', equals);
                bool found = false;
                if (equals != std::string::npos && dot != std::string::npos)
                    for (const auto &d : B::descriptors)
                        if (assignment.compare(0, dot, d.section) == 0 && std::strlen(d.section) == dot &&
                            assignment.compare(dot + 1, equals - dot - 1, d.key) == 0 &&
                            std::strlen(d.key) == equals - dot - 1) {
                            s_->setText(d.id, assignment.substr(equals + 1));
                            found = true;
                        }
                if (!found) s_->setFailed = true;
            }
    }

    App::~App() = default;

    void App::attach(void *window, IDirect3DDevice9 *device) {
        s_->window = static_cast<HWND>(window);
        s_->device = device;
        textures().init(device, s_->install ? s_->install->resources : executableDir(), s_->localFolders());
    }

    void App::frame() { s_->frame(); }

    void App::requestClose() {
        if (s_->dirty) s_->openClose = true;
        else s_->quit = true;
    }

    bool App::quit() const { return s_->quit; }

    bool App::unsavedChanges() const { return s_->dirty; }

    const char *App::title() const { return lang::text(s_->moduleMode() ? "ui.window.title_module" : "ui.window.title"); }

    void App::beforeFrame() { s_->beforeFrame(); }

    bool App::testFinished() const { return s_->testFinished; }

    int App::writeTestReport() { return s_->writeReport(); }

    std::filesystem::path App::takeTestPicture() { return std::exchange(s_->testPicture, {}); }

    int App::writeLaunchPlan() {
        std::string text;
        int result = 2;
        if (s_->install) {
            const auto &install = *s_->install;
            if (install.module()) {
                std::ofstream out(s_->command.launchPlan, std::ios::binary);
                out << "Installation: " << toUtf8(install.dir.wstring()) << "\nGame: " << toUtf8(install.game.wstring())
                    << "\nThe Flame Mod Manager starts the game, not this program.\n";
                return out ? 0 : 1;
            }
            const LaunchPlan plan = launchPlan(install, s_->launch, s_->developer);
            text += "Installation: " + toUtf8(install.dir.wstring()) + "\nGame: " + toUtf8(install.game.wstring()) +
                    "\nLayout: " + (install.release() ? "release" : "development") + "\n";
            for (const auto &line : plan.summary) text += line + "\n";
            text += "Environment:\n";
            for (const auto &[name, value] : plan.environment) text += "  " + name + "=" + value + "\n";
            const std::string missing = missingForLaunch(install, s_->launch, s_->developer);
            text += missing.empty() ? std::string("Missing: none\n") : "Missing:\n" + missing + "\n";
            result = missing.empty() ? 0 : 2;
        } else {
            text = "No installation found.\n";
        }
        std::ofstream out(s_->command.launchPlan, std::ios::binary);
        out << text;
        return out ? result : 1;
    }

    int App::selfCheck() {
        if (!s_->install) return 2;
        if (!s_->loaded) return 2;
        if (s_->setFailed) return 3;
        if (s_->command.save) return s_->save() ? 0 : 1;
        if (!s_->problems.empty()) return 1;
        const CheckResult check = runChecker(*s_->install, s_->document.toBytes());
        return check.ran && check.exitCode != 0 ? 1 : 0;
    }
}

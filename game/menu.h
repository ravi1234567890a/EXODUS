#pragma once
// The title screen's and pause menu's state: which entry is chosen, which page shows, and the player's options. No
// window or drawing code; Hud draws it and the game acts on what is chosen.
#include "core/config.h"
#include "core/types.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <string>
#include <vector>

namespace exo::game {

enum class MenuAction { None, Resume, Continue, NewGame, Log, Controls, Settings, Save, Load, Quit, Back };

struct MenuEntry {
    const char* label;
    MenuAction action;
};

inline constexpr MenuEntry kPauseEntries[] = {{"Resume", MenuAction::Resume},       {"Radio log", MenuAction::Log},
                                              {"Controls", MenuAction::Controls},   {"Settings", MenuAction::Settings},
                                              {"Save game", MenuAction::Save},      {"Load last save", MenuAction::Load},
                                              {"Quit", MenuAction::Quit}};
// Without a saved game there is nothing to continue, and the first entry is left out.
inline constexpr MenuEntry kTitleEntries[] = {{"Continue", MenuAction::Continue},
                                              {"New game", MenuAction::NewGame},
                                              {"Settings", MenuAction::Settings},
                                              {"Controls", MenuAction::Controls},
                                              {"Quit", MenuAction::Quit}};
// Starting again with a saved game is asked about first. The safe answer comes first.
inline constexpr MenuEntry kConfirmEntries[] = {{"Keep my game", MenuAction::Back},
                                                {"Start again", MenuAction::NewGame}};

// What the player can set, kept in options.ini beside the saves.
struct Options {
    f64 volume = 0.8;      // 0..1
    f64 mouseSpeed = 1.0;  // times the usual
    f64 fieldOfView = 60.0; // degrees, up and down
    bool invertLook = false;
    f64 cameraMotion = 1.0; // 0..1: dips, shakes and moves of the view; 0 keeps it still

    f64 music = 0.6;        // 0..1, of the volume

    static constexpr size_t kCount = 6;

    // One step up or down of the option in row `row` of the settings page.
    void change(size_t row, int steps) {
        const auto nudge = [steps](f64 value, f64 step, f64 low, f64 high) {
            return std::clamp(std::round((value + steps * step) / step) * step, low, high);
        };
        if (row == 0) volume = nudge(volume, 0.1, 0.0, 1.0);
        if (row == 1) mouseSpeed = nudge(mouseSpeed, 0.25, 0.25, 3.0);
        if (row == 2) fieldOfView = nudge(fieldOfView, 5.0, 45.0, 80.0);
        if (row == 3 && steps != 0) invertLook = !invertLook;
        if (row == 4) cameraMotion = nudge(cameraMotion, 0.25, 0.0, 1.0);
        if (row == 5) music = nudge(music, 0.1, 0.0, 1.0);
    }
    void read(const Config& c) {
        volume = std::clamp(c.getFloat("audio.volume", volume), 0.0, 1.0);
        music = std::clamp(c.getFloat("audio.music", music), 0.0, 1.0);
        mouseSpeed = std::clamp(c.getFloat("input.mouse_speed", mouseSpeed), 0.25, 3.0);
        fieldOfView = std::clamp(c.getFloat("graphics.field_of_view", fieldOfView), 45.0, 80.0);
        invertLook = c.getBool("input.invert_look", invertLook);
        cameraMotion = std::clamp(c.getFloat("graphics.camera_motion", cameraMotion), 0.0, 1.0);
    }
    void write(Config& c) const {
        c.set("audio.volume", std::to_string(volume));
        c.set("audio.music", std::to_string(music));
        c.set("input.mouse_speed", std::to_string(mouseSpeed));
        c.set("graphics.field_of_view", std::to_string(fieldOfView));
        c.set("input.invert_look", invertLook ? "true" : "false");
        c.set("graphics.camera_motion", std::to_string(cameraMotion));
    }
};

class PauseMenu {
public:
    enum class Page { Main, Controls, Log, Settings, Confirm };

    Options options;

    // The title screen, up before play begins. It cannot be closed, only answered.
    void openTitle(bool hasSave) {
        m_open = m_title = true;
        m_hasSave = hasSave;
        m_page = Page::Main;
        m_selected = 0;
    }
    [[nodiscard]] bool open() const { return m_open; }
    [[nodiscard]] bool title() const { return m_title; }
    [[nodiscard]] Page page() const { return m_page; }
    [[nodiscard]] size_t selected() const { return m_selected; }
    // The entries to choose from on this page; none on the pages that are only read or adjusted.
    [[nodiscard]] std::span<const MenuEntry> entries() const {
        if (m_page == Page::Confirm) return kConfirmEntries;
        if (m_page != Page::Main) return {};
        if (!m_title) return kPauseEntries;
        return std::span<const MenuEntry>(kTitleEntries).subspan(m_hasSave ? 0 : 1);
    }

    // The menu key: opens the menu, goes back from a page, closes the menu.
    void back() {
        if (m_page != Page::Main)
            toMain();
        else if (!m_title)
            m_open = !m_open, m_selected = 0;
    }
    void move(int steps) {
        const int count = static_cast<int>(m_page == Page::Settings ? Options::kCount : entries().size());
        if (count > 0) m_selected = static_cast<size_t>(((static_cast<int>(m_selected) + steps) % count + count) % count);
    }
    // Left and right on the settings page.
    void change(int steps) {
        if (m_page == Page::Settings) options.change(m_selected, steps);
    }
    void select(size_t entry) {
        const size_t count = m_page == Page::Settings ? Options::kCount : entries().size();
        if (entry < count) m_selected = entry;
    }
    // Takes the chosen entry. Turning pages is handled here; everything else closes the menu and is returned for the
    // game to do.
    MenuAction accept() {
        if (!m_open) return MenuAction::None;
        if (m_page == Page::Settings) {
            options.change(m_selected, 1);
            return MenuAction::None;
        }
        if (m_page == Page::Controls || m_page == Page::Log) {
            toMain();
            return MenuAction::None;
        }
        const MenuAction action = entries()[m_selected].action;
        if (action == MenuAction::Controls) return turn(Page::Controls);
        if (action == MenuAction::Log) return turn(Page::Log);
        if (action == MenuAction::Settings) return turn(Page::Settings);
        if (action == MenuAction::Back) {
            toMain();
            return MenuAction::None;
        }
        if (action == MenuAction::NewGame && m_hasSave && m_page == Page::Main) return turn(Page::Confirm);
        m_open = m_title = false;
        m_page = Page::Main;
        return action;
    }

private:
    MenuAction turn(Page page) {
        m_page = page;
        m_selected = 0;
        return MenuAction::None;
    }
    void toMain() { turn(Page::Main); }

    bool m_open = false, m_title = false, m_hasSave = false;
    Page m_page = Page::Main;
    size_t m_selected = 0;
};

} // namespace exo::game

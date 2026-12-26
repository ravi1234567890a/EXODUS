#pragma once
// The pause menu's state: which entry is chosen and which page shows. No window or drawing code; Hud draws it and
// the game acts on what is chosen.
#include "core/types.h"

#include <array>

namespace exo::game {

enum class MenuAction { None, Resume, Controls, Save, Load, Quit };

struct MenuEntry {
    const char* label;
    MenuAction action;
};

inline constexpr std::array<MenuEntry, 5> kMenuEntries = {{{"Resume", MenuAction::Resume},
                                                           {"Controls", MenuAction::Controls},
                                                           {"Save game", MenuAction::Save},
                                                           {"Load last save", MenuAction::Load},
                                                           {"Quit", MenuAction::Quit}}};

class PauseMenu {
public:
    [[nodiscard]] bool open() const { return m_open; }
    [[nodiscard]] bool showingControls() const { return m_controls; }
    [[nodiscard]] size_t selected() const { return m_selected; }

    // The menu key: opens the menu, goes back from the controls page, closes it.
    void back() {
        if (m_controls)
            m_controls = false;
        else
            m_open = !m_open, m_selected = 0;
    }
    void move(int steps) {
        if (m_controls) return;
        const int count = static_cast<int>(kMenuEntries.size());
        m_selected = static_cast<size_t>(((static_cast<int>(m_selected) + steps) % count + count) % count);
    }
    void select(size_t entry) {
        if (!m_controls && entry < kMenuEntries.size()) m_selected = entry;
    }
    // Takes the chosen entry. The controls page is handled here; everything else closes the menu and is returned for
    // the game to do.
    MenuAction accept() {
        if (!m_open) return MenuAction::None;
        if (m_controls) {
            m_controls = false;
            return MenuAction::None;
        }
        const MenuAction action = kMenuEntries[m_selected].action;
        if (action == MenuAction::Controls) {
            m_controls = true;
            return MenuAction::None;
        }
        m_open = false;
        return action;
    }

private:
    bool m_open = false, m_controls = false;
    size_t m_selected = 0;
};

} // namespace exo::game

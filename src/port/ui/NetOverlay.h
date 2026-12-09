#pragma once

// In-game HUD overlay for LAN play (drawn over gameplay, not a menu window):
//   * top-left: live rank list of the whole field - rank number, character
//     (badge + name), and the driver's player name, or "CPU" for AI fillers;
//   * top-center: transient join/leave/character banners from NetFeed.
// Both read state already present on every machine (the replicated roster for
// names/characters, the local gPlayers[].currentRank for ordering), so this
// adds no network traffic. Registered as a Ship::GuiWindow so it draws in the
// ImGui pass that runs on top of the game framebuffer.

#include <libultraship/libultraship.h>

namespace SK::Net {

class NetOverlayWindow : public Ship::GuiWindow {
public:
    NetOverlayWindow() : Ship::GuiWindow("gMultiplayer.Overlay", true, "Net Overlay") {
    }

    void Draw() override; // fully custom: two independently anchored regions

protected:
    void InitElement() override {
    }
    void DrawElement() override {
    }
    void UpdateElement() override {
    }
};

} // namespace SK::Net

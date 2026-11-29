#pragma once

// What the menus share inside Kompoz: the popup a menu opens in (overlays.cpp), and an exposed
// dropdown menu's items as its anchor's keyboard moves through them (exposed_dropdown.cpp).

#include <kompoz/material.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace kompoz::detail {

// A menu's popup: its look (MenuDefaults' unless given) and how it takes input.
struct MenuPopupOptions {
    std::optional<Shape> shape;
    std::optional<Color> containerColor;
    float tonalElevation = 0, shadowElevation = 3;
    std::optional<BorderStroke> border;
    bool focusable = true;                    // false: the field under it keeps the keyboard (an editable anchor's)
    std::function<bool(Offset)> keepsOpenAt;  // a press there doesn't dismiss it (its anchor)
    std::function<std::optional<Rect>()> anchor;  // where it hangs from, in the window (else the node it is composed in)
};
// Under its anchor (above it near the window's bottom), on a card or (expressive: card false) bare.
void menuPopup(bool expanded, std::function<void()> onDismissRequest, const Content& content, const Modifier& modifier, bool card,
               const MenuPopupOptions& options = {});

// An exposed dropdown menu's item, as its box's keyboard knows it: what a click on it does, and
// how to scroll the menu to it.
struct ExposedMenuItemSlot {
    std::function<void()> onClick;
    std::function<void()> bringIntoView;
    float top = 0;  // where it was last placed, in the window: the items' order
};
// The box's own: its anchor, its menu's items in their order, the one the keyboard marks.
struct ExposedDropdownBoxData {
    bool expanded = false;
    std::function<void(bool)> onExpandedChange;
    bool anchored = false;  // a menuAnchor in it: the anchor opens it, not a click anywhere in the box
    ExposedDropdownMenuAnchorType type = ExposedDropdownMenuAnchorType::PrimaryNotEditable;  // the primary anchor's
    std::optional<Rect> anchorBounds;  // the primary anchor, in the window (dp)
    std::optional<Rect> secondaryBounds;  // a SecondaryEditable anchor (an icon in the field)
    MutableState<float> anchorWidth = mutableStateOf(0.f);
    std::vector<std::shared_ptr<ExposedMenuItemSlot>> items;  // the open menu's enabled items
    MutableState<const ExposedMenuItemSlot*> marked = mutableStateOf<const ExposedMenuItemSlot*>(nullptr);

    void setExpanded(bool open) const {
        if (onExpandedChange && open != expanded) onExpandedChange(open);
    }
    // The keyboard on the anchor: Down/Up through the items (Down opening the menu), Enter
    // picking the marked one, Escape closing it. True: the key was the menu's.
    bool key(const KeyEvent& event);
};
// The box an item is in, while its menu is composed (null elsewhere).
extern const KompozitionLocal<std::shared_ptr<ExposedDropdownBoxData>> LocalExposedDropdownMenu;
// In an exposed dropdown menu: the item listed for the keyboard while it is composed and enabled
// (in the order the menu places them), and a background while the keyboard marks it. Elsewhere:
// the modifier as it is.
Modifier exposedMenuItem(const Modifier& modifier, std::function<void()> onClick, bool enabled);

} // namespace kompoz::detail

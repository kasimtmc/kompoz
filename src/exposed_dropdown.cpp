// Material 3 exposed dropdown menu: a menu belonging to a text field (or a button), opened by its
// anchor (Modifier.menuAnchor), and an autocomplete's keyboard: Down and Up through its items.

#include <kompoz/animation.hpp>
#include <kompoz/coroutines.hpp>
#include <kompoz/draw.hpp>
#include <kompoz/gestures.hpp>
#include <kompoz/icons.hpp>
#include <kompoz/material.hpp>
#include <kompoz/state.hpp>

#include "menu_internal.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace kompoz {

using detail::ExposedDropdownBoxData;
using detail::ExposedMenuItemSlot;

const KompozitionLocal<std::shared_ptr<ExposedDropdownBoxData>> detail::LocalExposedDropdownMenu{nullptr};

namespace {

// The box around its content (its anchor's modifiers and its menu read it).
const KompozitionLocal<std::shared_ptr<ExposedDropdownBoxData>> LocalExposedDropdownBox{nullptr};

std::shared_ptr<ExposedDropdownBoxData> boxFor(const char* what) {
    std::shared_ptr<ExposedDropdownBoxData> data = LocalExposedDropdownBox.current();
    if (!data) {
        std::fprintf(stderr, "kompoz: %s outside an ExposedDropdownMenuBox's content\n", what);
        std::abort();
    }
    return data;
}

Rect boundsOf(const LayoutCoordinates& c) {
    Offset at = c.positionInWindow();
    Size size = c.size();
    return {at.x, at.y, size.width, size.height};
}

} // namespace

bool ExposedDropdownBoxData::key(const KeyEvent& event) {
    if (event.type != KeyEventType::KeyDown) return false;
    bool editable = type != ExposedDropdownMenuAnchorType::PrimaryNotEditable;
    auto move = [this](int by) {
        if (items.empty()) return;
        // In the order the menu shows them (where each was placed, top to bottom).
        std::vector<std::shared_ptr<ExposedMenuItemSlot>> order = items;
        std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a->top < b->top; });
        int n = int(order.size()), at = -1;
        for (int i = 0; i < n; ++i)
            if (order[size_t(i)].get() == marked.peek()) at = i;
        int next = at < 0 ? (by > 0 ? 0 : n - 1) : (at + by + n) % n;
        std::shared_ptr<ExposedMenuItemSlot> slot = order[size_t(next)];
        marked.set(slot.get());
        if (slot->bringIntoView) slot->bringIntoView();
    };
    switch (event.key) {
    case Key::Down:
        if (!expanded) setExpanded(true);
        else move(1);
        return true;
    case Key::Up:
        if (!expanded) return false;
        move(-1);
        return true;
    case Key::Enter:
    case Key::Space:
        if (event.key == Key::Space && editable) return false;  // (typed)
        if (expanded) {
            for (const auto& slot : items)
                if (slot.get() == marked.peek()) {
                    std::function<void()> pick = slot->onClick;  // (it may close the menu, and the slots go)
                    if (pick) pick();
                    return true;
                }
            return !editable;  // (nothing marked: an editable field's own Enter, its ImeAction)
        }
        if (editable) return false;
        setExpanded(true);
        return true;
    case Key::Escape:
        if (!expanded) return false;
        setExpanded(false);
        return true;
    default: return false;
    }
}

Modifier detail::exposedMenuItem(const Modifier& modifier, std::function<void()> onClick, bool enabled) {
    std::shared_ptr<ExposedDropdownBoxData> data = LocalExposedDropdownMenu.current();
    if (!data) return modifier;
    auto& slot = remember([] { return std::make_shared<ExposedMenuItemSlot>(); });
    auto& requester = remember([] { return BringIntoViewRequester(); });
    CoroutineScope scope = rememberCoroutineScope();
    slot->onClick = std::move(onClick);
    slot->bringIntoView = [scope, requester] { scope.launch([requester]() -> Task { co_await requester.bringIntoView(); }); };
    // Listed while composed and enabled; ordered by where each is placed.
    auto& items = data->items;
    auto listed = std::find(items.begin(), items.end(), slot);
    if (enabled && listed == items.end()) items.push_back(slot);
    if (!enabled && listed != items.end()) items.erase(listed);
    DisposableEffect(data.get(), [data, slot]() -> std::function<void()> {
        return [data, slot] {
            std::erase(data->items, slot);
            if (data->marked.peek() == slot.get()) data->marked.set(nullptr);
        };
    });
    // Marked: the focus state layer (onSurface at 10%), read as it is drawn.
    MutableState<const ExposedMenuItemSlot*> marked = data->marked;
    const ExposedMenuItemSlot* me = slot.get();
    Color layer = colorScheme().onSurface.copy(0.1f);
    std::shared_ptr<ExposedMenuItemSlot> placed = slot;
    return modifier.onGloballyPositioned([placed](const LayoutCoordinates& c) { placed->top = c.positionInWindow().y; })
        .bringIntoViewRequester(requester)
        .drawBehind([marked, me, layer](DrawScope& d) {
        if (marked.get() == me) d.drawRect(layer);
    });
}

void detail::ExposedDropdownMenuBox(bool expanded, std::function<void(bool)> onExpandedChange, const Modifier& modifier,
                                    const Content& content, CallSite site) {
    KompozableScope scope(site);
    auto& data = remember([] { return std::make_shared<ExposedDropdownBoxData>(); });
    data->expanded = expanded;
    data->onExpandedChange = std::move(onExpandedChange);
    data->anchored = false;  // (its anchor's menuAnchor says so again as the content composes)
    SideEffect([data = data, expanded] {
        if (!expanded && data->marked.peek()) data->marked.set(nullptr);  // (opened again: nothing marked)
    });
    // Without an anchor (Kompoz before menuAnchor): a tap anywhere in the box opens or closes the
    // menu (not one an icon button in it took), which is as wide as the box. The field still
    // takes the focus as usual.
    std::shared_ptr<ExposedDropdownBoxData> box = data;
    detail::Box(modifier
                    .onSizeChanged([box](Size s) {
                        if (!box->anchored && box->anchorWidth.peek() != s.width) box->anchorWidth.set(s.width);
                    })
                    .pointerInput(0, [box](PointerInputScope& s) -> Task {
                        co_await detectTapGestures(s, {.onTap = [box](Offset) {
                                                           if (!box->anchored) box->setExpanded(!box->expanded);
                                                       }});
                    }),
                [&] { KompozitionLocalProvider({LocalExposedDropdownBox.provides(box)}, content); });
}

Modifier Modifier::menuAnchor(ExposedDropdownMenuAnchorType type, bool enabled) const {
    std::shared_ptr<ExposedDropdownBoxData> data = boxFor("Modifier.menuAnchor");
    bool secondary = type == ExposedDropdownMenuAnchorType::SecondaryEditable;
    if (!secondary) {
        data->anchored = true;
        data->type = type;
    }
    Modifier m = onGloballyPositioned([data, secondary](const LayoutCoordinates& c) {
        Rect r = boundsOf(c);
        if (secondary) {
            data->secondaryBounds = {r};
            return;
        }
        data->anchorBounds = r;
        if (data->anchorWidth.peek() != r.width) data->anchorWidth.set(r.width);
    });
    if (!enabled) return m;  // (no clicks, no keys, no menu semantics: Compose's)
    const Strings& strings = LocalStrings.current();
    SemanticsProperties semantics{.stateDescription = data->expanded ? strings.expanded : strings.collapsed};
    if (!secondary) semantics.role = SemanticsRole::DropdownList;
    semantics.customActions.push_back({data->expanded ? strings.collapse : strings.expand, [data] {
                                           data->setExpanded(!data->expanded);
                                           return true;
                                       }});
    return m.semantics(semantics)
        .pointerInput(0, [data](PointerInputScope& s) -> Task {
            co_await detectTapGestures(s, {.onTap = [data](Offset) { data->setExpanded(!data->expanded); }});
        })
        .onPreviewKeyEvent([data](const KeyEvent& e) { return data->key(e); });
}

Modifier Modifier::menuAnchor() const { return menuAnchor(ExposedDropdownMenuAnchorType::PrimaryNotEditable); }

Modifier Modifier::exposedDropdownSize(bool matchAnchorWidth) const {
    std::shared_ptr<ExposedDropdownBoxData> data = boxFor("Modifier.exposedDropdownSize");
    // As tall as the room under the anchor or above it (whichever the menu opens into: the
    // larger), less the menu's margins; half the window before the anchor is placed.
    Size window = LocalWindowSize.current();
    PaddingValues insets = WindowInsets::safeDrawing().asPaddingValues();
    float room = std::max(160.f, window.height / 2 - 64);
    if (data->anchorBounds) {
        const Rect& a = *data->anchorBounds;
        float below = window.height - insets.bottom - 8 - a.bottom(), above = a.y - insets.top - 8;
        room = std::max(48.f, std::max(below, above));
    }
    Modifier m = heightIn(0, room);
    return matchAnchorWidth ? m.width(data->anchorWidth.get()) : m;
}

void detail::ExposedDropdownMenu(bool expanded, std::function<void()> onDismissRequest, const Content& content, const Modifier& modifier,
                                 const ExposedDropdownMenuStyle& style, CallSite site) {
    KompozableScope scope(site);
    std::shared_ptr<ExposedDropdownBoxData> data = boxFor("ExposedDropdownMenu");
    ScrollState fallback = rememberScrollState();
    ScrollState scroll = style.scrollState.value_or(fallback);
    bool editable = data->anchored && data->type != ExposedDropdownMenuAnchorType::PrimaryNotEditable;
    MenuPopupOptions options{.shape = style.shape,
                             .containerColor = style.containerColor,
                             .tonalElevation = style.tonalElevation,
                             .shadowElevation = style.shadowElevation,
                             .border = style.border,
                             // An editable anchor keeps the keyboard, and its own clicks: the menu lets them through.
                             .focusable = !editable};
    if (data->anchored) {
        // Hanging from the anchor; a press on it (or on an icon anchor) is the anchor's to open and close.
        options.anchor = [data]() { return data->anchorBounds; };
        options.keepsOpenAt = [data](Offset p) {
            if (data->anchorBounds && data->anchorBounds->contains(p)) return true;
            return data->secondaryBounds && data->secondaryBounds->contains(p);
        };
    }
    detail::menuPopup(expanded, std::move(onDismissRequest),
                      [&] { KompozitionLocalProvider({LocalExposedDropdownMenu.provides(data)}, content); },
                      Modifier().exposedDropdownSize(style.matchAnchorWidth).verticalScroll(scroll).then(modifier), true, options);
}

void detail::ExposedDropdownTrailingIcon(bool expanded, const Modifier& modifier, CallSite site) {
    KompozableScope scope(site);
    auto turn = animateFloatAsState(expanded ? 180.f : 0.f, tween(150));  // (read as it is drawn)
    detail::Icon(Icons::Filled::ArrowDropDown, expanded ? LocalStrings.current().close : LocalStrings.current().open,
                 modifier.graphicsLayer([turn](GraphicsLayerScope& l) { l.rotationZ = turn.value(); }));
}

} // namespace kompoz

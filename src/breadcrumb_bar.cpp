// Breadcrumb bars (breadcrumb_bar.hpp: compose-fluent-ui's BreadcrumbBar and its OverflowRow).

#include <kompoz/breadcrumb_bar.hpp>
#include <kompoz/icons.hpp>
#include <kompoz/lazy.hpp>
#include <kompoz/strings.hpp>

#include <algorithm>

namespace kompoz {

VisualState collectVisualState(const MutableInteractionSource& source, bool disabled) {
    bool pressed = source.collectIsPressedAsState(), hovered = source.collectIsHoveredAsState(), focused = source.collectIsFocusedAsState();
    if (disabled) return VisualState::Disabled;
    if (pressed) return VisualState::Pressed;
    if (hovered) return VisualState::Hovered;
    if (focused) return VisualState::Focused;
    return VisualState::Default;
}

// ---- The scope ------------------------------------------------------------------------------

void OverflowRowScope::item(std::function<void(const OverflowRowItemScope&)> content) {
    items_.push_back({std::nullopt, [content](const OverflowRowItemScope& s, int) { content(s); }, 0});
}

void OverflowRowScope::items(int count, ItemContent itemContent) {
    for (int i = 0; i < count; ++i) items_.push_back({std::nullopt, itemContent, i});
}

void OverflowRowScope::items(int count, std::function<size_t(int)> key, ItemContent itemContent) {
    for (int i = 0; i < count; ++i) items_.push_back({key(i), itemContent, i});
}

struct OverflowActionScope::Data {
    std::vector<OverflowRowScope::Item> items;
    MutableState<std::pair<int, int>> range{{0, 0}};  // the folded items: [first, end)
};

int OverflowActionScope::overflowItemCount() const {
    auto [first, end] = data_->range.get();
    return std::max(0, end - first);
}

size_t OverflowActionScope::overflowItemKey(int index) const {
    int at = data_->range.get().first + index;
    const auto& item = data_->items[size_t(at)];
    return item.key ? *item.key : std::hash<int>{}(at);
}

void OverflowActionScope::overflowItem(int index) const {
    int at = data_->range.get().first + index;
    if (at < 0 || size_t(at) >= data_->items.size()) return;
    const auto& item = data_->items[size_t(at)];
    key(overflowItemKey(index), [content = item.content, i = item.index] { content(OverflowRowItemScope::OnOverflow, i); });
}

namespace {

// The action in a box, the folded items in a Material menu under it (compose-fluent-ui's
// flyout); its scope remembered, so that what the action's callbacks keep of it lasts.
void flyoutContainer(const OverflowActionScope& self, std::function<void(const FlyoutContainerScope&)> actionButton, bool lazy, CallSite site) {
    KompozableScope scope(site);
    auto& visible = remember([] { return mutableStateOf(false); });
    auto& container = remember([visible] { return std::make_shared<FlyoutContainerScope>(visible); });
    OverflowActionScope action = self;
    std::shared_ptr<FlyoutContainerScope> c = container;
    Box([=] {
        actionButton(*c);
        detail::DropdownMenu(visible.get(), [visible] { visible.set(false); }, [=] {
            int count = action.overflowItemCount();
            if (!lazy) {
                for (int i = 0; i < count; ++i) action.overflowItem(i);
                return;
            }
            LazyColumn(Modifier().widthIn(0, 120), [=] {
                items(count, [action](int i) { return action.overflowItemKey(i); }, [action](int i) { action.overflowItem(i); });
            });
        });
    });
}

} // namespace

void OverflowActionScope::OverflowFlyoutContainer(std::function<void(const FlyoutContainerScope&)> actionButton, CallSite site) const {
    flyoutContainer(*this, std::move(actionButton), false, site);
}

void OverflowActionScope::LazyOverflowFlyoutContainer(std::function<void(const FlyoutContainerScope&)> actionButton, CallSite site) const {
    flyoutContainer(*this, std::move(actionButton), true, site);
}

// ---- Colors ---------------------------------------------------------------------------------

namespace BreadcrumbBarDefaults {

namespace {
VisualStateScheme<Color> scheme(Color base, Color hover, std::optional<Color> d, std::optional<Color> h, std::optional<Color> p,
                                std::optional<Color> x) {
    const ColorScheme& cs = LocalColorScheme.current();
    return {d.value_or(base), h.value_or(hover), p.value_or(cs.onSurfaceVariant.copy(0.7f)), x.value_or(cs.onSurface.copy(0.38f))};
}
} // namespace

VisualStateScheme<Color> breadcrumbItemColors(std::optional<Color> d, std::optional<Color> h, std::optional<Color> p, std::optional<Color> x) {
    const ColorScheme& cs = LocalColorScheme.current();
    return scheme(cs.onSurface, cs.onSurfaceVariant, d, h, p, x);
}
VisualStateScheme<Color> breadcrumbItemInactiveColors(std::optional<Color> d, std::optional<Color> h, std::optional<Color> p, std::optional<Color> x) {
    const ColorScheme& cs = LocalColorScheme.current();
    return scheme(cs.onSurface, cs.onSurfaceVariant, d, h, p, x);
}
VisualStateScheme<Color> largeBreadcrumbItemColors(std::optional<Color> d, std::optional<Color> h, std::optional<Color> p, std::optional<Color> x) {
    const ColorScheme& cs = LocalColorScheme.current();
    return scheme(cs.onSurface, cs.onSurfaceVariant, d, h, p, x);
}
VisualStateScheme<Color> largeBreadcrumbItemInactiveColors(std::optional<Color> d, std::optional<Color> h, std::optional<Color> p,
                                                           std::optional<Color> x) {
    const ColorScheme& cs = LocalColorScheme.current();
    return scheme(cs.onSurfaceVariant, cs.onSurface, d, h, p, x);
}
VisualStateScheme<Color> overflowTagColors(std::optional<Color> d, std::optional<Color> h, std::optional<Color> p, std::optional<Color> x) {
    const ColorScheme& cs = LocalColorScheme.current();
    return scheme(cs.onSurfaceVariant, cs.onSurface, d, h, p, x);
}

} // namespace BreadcrumbBarDefaults

// ---- Items ----------------------------------------------------------------------------------

namespace detail {

namespace {
// compose-fluent-ui's FontIconSize: small and standard glyphs.
constexpr float kSmallIcon = 12, kStandardIcon = 16;
} // namespace

void BreadcrumbBarItem(bool large, std::function<void()> onClick, const Modifier& modifier, const BreadcrumbBarItemOptions& o, const Content& content,
                       CallSite site) {
    KompozableScope scope(site);
    auto& own = remember([] { return MutableInteractionSource(); });
    MutableInteractionSource source = o.interaction.value_or(own);
    VisualStateScheme<Color> colors = o.colorScheme ? *o.colorScheme
                                      : large      ? (o.inactive ? BreadcrumbBarDefaults::largeBreadcrumbItemInactiveColors()
                                                                 : BreadcrumbBarDefaults::largeBreadcrumbItemColors())
                                                   : (o.inactive ? BreadcrumbBarDefaults::breadcrumbItemInactiveColors()
                                                                 : BreadcrumbBarDefaults::breadcrumbItemColors());
    VisualStateScheme<Color> chevrons = o.chevronColors.value_or(BreadcrumbBarDefaults::overflowTagColors());
    Color color = colors.schemeFor(collectVisualState(source, !o.enabled));
    Color chevron = chevrons.schemeFor(o.enabled ? VisualState::Default : VisualState::Disabled);
    const Typography& type = LocalTypography.current();
    Font text = large ? type.headlineMedium : type.bodyMedium;
    bool showChevron = o.chevronVisible, enabled = o.enabled;
    float chevronSize = large ? kStandardIcon : kSmallIcon;
    Row(modifier, RowStyle{.verticalAlignment = Alignment::CenterVertically}, [=] {
        Box(Modifier().clickable(onClick, ClickableOptions{.enabled = enabled, .interactionSource = source, .indication = Indication(false)}), [=] {
            KompozitionLocalProvider({LocalContentColor.provides(color), LocalTextStyle.provides(text)}, content);
        });
        if (showChevron)
            Icon(Icons::AutoMirrored::Filled::KeyboardArrowRight, "", Modifier().padding(4, 0).size(chevronSize), chevron);
    });
}

void OverflowTag(bool large, const Modifier& modifier, std::optional<VisualStateScheme<Color>> colorScheme, bool chevronVisible, bool enabled,
                 std::function<void()> onClick, CallSite site) {
    KompozableScope scope(site);
    BreadcrumbBarItemOptions o{.chevronVisible = chevronVisible, .enabled = enabled,
                               .colorScheme = colorScheme.value_or(BreadcrumbBarDefaults::overflowTagColors())};
    float size = large ? kStandardIcon : kSmallIcon;
    std::string description = LocalStrings.current().moreOptions;  // (read out: the tag is an icon alone)
    BreadcrumbBarItem(large, std::move(onClick), modifier, o, [size, description] { Icon(Icons::Filled::MoreHoriz, description, Modifier().size(size)); });
}

void OverflowBreadcrumbBarItem(std::function<void()> onClick, const Modifier& modifier, bool enabled, const Content& content, CallSite site) {
    KompozableScope scope(site);
    Box(modifier, [=] { DropdownMenuItem(content, onClick, MenuItemOptions{.enabled = enabled}); });
}

void defaultOverflowAction(const OverflowActionScope& scope) {
    scope.OverflowFlyoutContainer([](const FlyoutContainerScope& flyout) {
        BreadcrumbBarDefaults::OverflowTag(arg::onClick = [&flyout] { flyout.setIsFlyoutVisible(true); });
    });
}

// ---- The bar --------------------------------------------------------------------------------

void BreadcrumbBar(const Modifier& modifier, OverflowPosition overflow, Arrangement arrangement, VerticalAlignment verticalAlignment,
                   std::function<void(const OverflowActionScope&)> overflowAction, std::function<void(OverflowRowScope&)> items, CallSite site) {
    KompozableScope scope(site);
    OverflowRowScope row;
    if (items) items(row);
    auto& action = remember([] { return OverflowActionScope{std::make_shared<OverflowActionScope::Data>()}; });
    action.data_->items = row.entries();
    OverflowActionScope a = action;
    // (compose-fluent-ui's OverflowRow: its items measured one by one from the side they are kept at
    // until the room runs out, then some taken back for the action; those left out folded)
    SubkompozLayout(modifier, [a, overflow, arrangement, verticalAlignment, overflowAction](SubkompozMeasureScope& s, const Constraints& c) -> Size {
        const auto& list = a.data_->items;
        int count = int(list.size());
        if (count == 0 || c.maxWidth >= kInfinity) return {0, 0};
        Constraints itemConstraints{0, c.maxWidth, 0, c.maxHeight};
        auto measureItem = [&](int i) {
            const auto& item = list[size_t(i)];
            size_t id = item.key ? *item.key : std::hash<int>{}(i) ^ 0x5bd1e995u;
            auto measurables = s.subkompoz(id, [content = item.content, index = item.index] { content(OverflowRowItemScope::OnContent, index); });
            return measurables.empty() ? Placeable{nullptr, 0, 0} : measurables[0].measure(itemConstraints);
        };
        // The action, composed only when something is folded (not left in the tree unplaced).
        Placeable actionPlaceable{nullptr, 0, 0};
        float spacing = arrangement.spacing, actionWidth = 0, width = c.maxWidth, height = 0;
        auto needAction = [&] {
            if (actionPlaceable.node) return;
            auto m = s.subkompoz(std::string("_overflow_action"), [a, overflowAction] { overflowAction(a); });
            if (m.empty()) return;
            actionPlaceable = m[0].measure(itemConstraints);
            actionWidth = actionPlaceable.width;
            height = std::max(height, actionPlaceable.height);
        };
        std::vector<std::pair<int, Placeable>> start, end;  // the items shown at the start and at the end, in order
        int first = 0, last = count;                         // the folded ones: [first, last)
        auto keep = [&](std::vector<std::pair<int, Placeable>>& side, bool front, int i) {
            Placeable p = measureItem(i);
            height = std::max(height, p.height);
            if (front) side.insert(side.begin(), {i, p});
            else side.push_back({i, p});
            return p.width;
        };
        if (overflow == OverflowPosition::Start) {
            int remaining = count;
            do {
                --remaining;
                width -= keep(end, true, remaining) + (remaining == 0 ? 0 : spacing);
            } while (remaining > 0 && width > 0);
            if (width < 0) needAction();
            if (width < 0)
                do {
                    if (end.empty()) break;
                    float w = end.front().second.width;
                    end.erase(end.begin());
                    ++remaining;
                    width += w + (remaining == 1 ? 0 : spacing);
                } while (width < actionWidth + spacing);
            first = 0, last = remaining;
        } else if (overflow == OverflowPosition::End) {
            int remaining = -1;
            do {
                ++remaining;
                width -= keep(start, false, remaining) + (remaining == count - 1 ? 0 : spacing);
            } while (remaining < count - 1 && width > 0);
            if (width < 0) needAction();
            if (width < 0)
                do {
                    if (start.empty()) break;
                    float w = start.back().second.width;
                    start.pop_back();
                    --remaining;
                    width += w + (remaining == count - 2 ? 0 : spacing);
                } while (width < actionWidth + spacing);
            first = remaining + 1, last = count;
        } else {
            int startIndex = -1, endIndex = count;
            width += spacing;
            do {
                if (start.size() == end.size()) {
                    ++startIndex;
                    width -= keep(start, false, startIndex) + spacing;
                } else {
                    --endIndex;
                    width -= keep(end, true, endIndex) + spacing;
                }
            } while (endIndex - startIndex > 1 && width > 0);
            if (width < 0) needAction();
            if (width < 0)
                do {
                    if (start.size() > end.size()) {
                        if (start.empty()) break;
                        width += start.back().second.width + spacing;
                        start.pop_back();
                        --startIndex;
                    } else {
                        if (end.empty()) break;
                        width += end.front().second.width + spacing;
                        end.erase(end.begin());
                        ++endIndex;
                    }
                } while (width < actionWidth + spacing);
            first = startIndex + 1, last = endIndex;
        }
        if (a.data_->range.peek() != std::pair{first, last}) a.data_->range.set({first, last});
        bool hasOverflow = last > first;
        if (hasOverflow) needAction();
        float contentWidth = c.maxWidth - width + (hasOverflow ? actionWidth + spacing : 0);
        float layoutWidth = std::max(c.minWidth, contentWidth);
        // Their places by the arrangement: the start ones, the action, the end ones.
        std::vector<float> sizes, positions;
        for (auto& [i, p] : start) sizes.push_back(p.width);
        if (hasOverflow) sizes.push_back(actionWidth);
        for (auto& [i, p] : end) sizes.push_back(p.width);
        positions.resize(sizes.size());
        arrangement.arrange(layoutWidth, sizes, positions);
        auto y = [&](float h) { return (height - h) / 2 * (1 + verticalAlignment.bias); };
        size_t k = 0;
        for (auto& [i, p] : start) p.place(positions[k++], y(p.height));
        if (hasOverflow && actionPlaceable.node) actionPlaceable.place(positions[k++], y(actionPlaceable.height));  // (else not placed: not shown)
        for (auto& [i, p] : end) p.place(positions[k++], y(p.height));
        return {layoutWidth, height};
    }, CallSite::current());
}

} // namespace detail

} // namespace kompoz

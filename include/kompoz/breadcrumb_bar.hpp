#pragma once

// A breadcrumb bar: the path to where the user is (Home › Documents › Design), each crumb a
// link back up (compose-fluent-ui's BreadcrumbBar, the one Compose library that has one; Material
// has none). It keeps the crumbs at the end and folds those that don't fit into a "…" tag at the
// start, which opens them in a menu:
//
//   BreadcrumbBar {
//       items(path.size) { index ->
//           if (isOverflow) OverflowBreadcrumbBarItem(onClick = { open(index) }) { Text(path[index]) }
//           else BreadcrumbBarItem(onClick = { open(index) }, chevronVisible = index < path.lastIndex) { Text(path[index]) }
//       }
//   }
//
// Its look is Material's here: the theme's text colors for its states, its body (large: headline)
// text, Material's chevron and more icons, Material's menu for the folded crumbs.

#include "graphics.hpp"
#include "interaction.hpp"
#include "layout.hpp"
#include "material.hpp"
#include "named.hpp"
#include "runtime.hpp"
#include "widgets.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace kompoz {

// Where the items that don't fit go (compose-fluent-ui's OverflowPosition): folded at the start,
// in the middle or at the end.
enum class OverflowPosition { Start, Center, End };

// What a component's look follows (compose-fluent-ui's VisualState).
enum class VisualState { Default, Hovered, Pressed, Disabled, Focused };
// A value for each state (compose-fluent-ui's PentaVisualScheme; focused: as default).
template <class T>
struct VisualStateScheme {
    T default_, hovered, pressed, disabled;
    T schemeFor(VisualState state) const {
        switch (state) {
        case VisualState::Hovered: return hovered;
        case VisualState::Pressed: return pressed;
        case VisualState::Disabled: return disabled;
        default: return default_;
        }
    }
    friend bool operator==(const VisualStateScheme&, const VisualStateScheme&) = default;
};
template <class T>
using PentaVisualScheme = VisualStateScheme<T>;
// The state of a component from its interactions (compose-fluent-ui's collectVisualState):
// disabled, pressed, hovered, focused, else default. Observed.
VisualState collectVisualState(const MutableInteractionSource& source, bool disabled);

// Where an item of an OverflowRow is composed (compose-fluent-ui's OverflowRowItemScope): in the
// row, or in the overflow's menu (isOverflow).
struct OverflowRowItemScope {
    bool isOverflow = false;
    static const OverflowRowItemScope OnContent, OnOverflow;
};
inline const OverflowRowItemScope OverflowRowItemScope::OnContent{false}, OverflowRowItemScope::OnOverflow{true};

// The items of a BreadcrumbBar (compose-fluent-ui's OverflowRowScope): one at a time or by count,
// each with a key (an index's when none) and a content type.
class OverflowRowScope {
public:
    using ItemContent = std::function<void(const OverflowRowItemScope&, int index)>;
    void item(std::function<void(const OverflowRowItemScope&)> content);
    void items(int count, ItemContent itemContent);
    void items(int count, std::function<size_t(int)> key, ItemContent itemContent);
    // item(key = …, contentType = …) { … }, items(count, key = { … }, contentType = { … }) { index -> … }.
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void item(A&&... args);
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void items(A&&... args);

    struct Item {
        std::optional<size_t> key;
        ItemContent content;
        int index = 0;  // within its items(…)
    };
    const std::vector<Item>& entries() const { return items_; }

private:
    std::vector<Item> items_;
};

// The folded items, for the overflow action (compose-fluent-ui's OverflowActionScope): how many,
// each one's key and content type, and each composed (as OnOverflow).
class FlyoutContainerScope;
class OverflowActionScope {
public:
    int overflowItemCount() const;
    size_t overflowItemKey(int index) const;
    void overflowItem(int index) const;
    // The action in a box with the folded items' menu, which it opens by setting the scope's
    // isFlyoutVisible (compose-fluent-ui's OverflowFlyoutContainer; Lazy: a lazy column, at most
    // 120 dp wide).
    void OverflowFlyoutContainer(std::function<void(const FlyoutContainerScope&)> actionButton, CallSite site = CallSite::current()) const;
    void LazyOverflowFlyoutContainer(std::function<void(const FlyoutContainerScope&)> actionButton, CallSite site = CallSite::current()) const;

    struct Data;
    std::shared_ptr<Data> data_;
};
// Whether a flyout container's menu is open (compose-fluent-ui's FlyoutContainerScope).
class FlyoutContainerScope {
public:
    bool isFlyoutVisible() const { return visible_.get(); }
    void setIsFlyoutVisible(bool visible) const { visible_.set(visible); }
    explicit FlyoutContainerScope(MutableState<bool> visible) : visible_(std::move(visible)) {}

private:
    MutableState<bool> visible_;
};

namespace BreadcrumbBarDefaults {
// The text colors of an item by its state: Material's text on its surface (default), its
// variant (hovered), that at 70% (pressed), at 38% (disabled); a large inactive item's start
// from the variant, the overflow tag's too.
VisualStateScheme<Color> breadcrumbItemColors(std::optional<Color> default_ = {}, std::optional<Color> hovered = {},
                                              std::optional<Color> pressed = {}, std::optional<Color> disabled = {});
VisualStateScheme<Color> breadcrumbItemInactiveColors(std::optional<Color> default_ = {}, std::optional<Color> hovered = {},
                                                      std::optional<Color> pressed = {}, std::optional<Color> disabled = {});
VisualStateScheme<Color> largeBreadcrumbItemColors(std::optional<Color> default_ = {}, std::optional<Color> hovered = {},
                                                   std::optional<Color> pressed = {}, std::optional<Color> disabled = {});
VisualStateScheme<Color> largeBreadcrumbItemInactiveColors(std::optional<Color> default_ = {}, std::optional<Color> hovered = {},
                                                           std::optional<Color> pressed = {}, std::optional<Color> disabled = {});
VisualStateScheme<Color> overflowTagColors(std::optional<Color> default_ = {}, std::optional<Color> hovered = {},
                                           std::optional<Color> pressed = {}, std::optional<Color> disabled = {});
// By name: breadcrumbItemColors(default = …, hovered = …, pressed = …, disabled = …) and the others.
#define KOMPOZ_BREADCRUMB_COLORS(name)                                                                                              \
    template <class... A>                                                                                                           \
        requires(::kompoz::detail::anyNamedArgument<A...>)                                                                           \
    VisualStateScheme<Color> name(A&&... args) {                                                                                    \
        namespace n = ::kompoz::detail::names;                                                                                      \
        using P = ::kompoz::detail::Params<n::Default_, n::Hovered, n::Pressed, n::Disabled>;                                       \
        static_assert(P::check<A...>());                                                                                            \
        std::optional<Color> d, h, p, x;                                                                                            \
        P::set<n::Default_>(d, args...);                                                                                            \
        P::set<n::Hovered>(h, args...);                                                                                             \
        P::set<n::Pressed>(p, args...);                                                                                             \
        P::set<n::Disabled>(x, args...);                                                                                            \
        return name(d, h, p, x);                                                                                                    \
    }
KOMPOZ_BREADCRUMB_COLORS(breadcrumbItemColors)
KOMPOZ_BREADCRUMB_COLORS(breadcrumbItemInactiveColors)
KOMPOZ_BREADCRUMB_COLORS(largeBreadcrumbItemColors)
KOMPOZ_BREADCRUMB_COLORS(largeBreadcrumbItemInactiveColors)
KOMPOZ_BREADCRUMB_COLORS(overflowTagColors)
#undef KOMPOZ_BREADCRUMB_COLORS
} // namespace BreadcrumbBarDefaults

// A breadcrumb item's (BreadcrumbBarItem's, LargeBreadcrumbBarItem's): a chevron after it unless
// it is the last; inactive: the parent crumbs' colors.
struct BreadcrumbBarItemOptions {
    bool chevronVisible = true, enabled = true, inactive = false;
    std::optional<VisualStateScheme<Color>> colorScheme;  // unset: by inactive, the defaults
    std::optional<VisualStateScheme<Color>> chevronColors;  // unset: overflowTagColors()
    std::optional<MutableInteractionSource> interaction;
};

namespace detail {
void BreadcrumbBar(const Modifier& modifier, OverflowPosition overflow, Arrangement horizontalArrangement, VerticalAlignment verticalAlignment,
                   std::function<void(const OverflowActionScope&)> overflowAction, std::function<void(OverflowRowScope&)> items,
                   CallSite site = CallSite::current());
void BreadcrumbBarItem(bool large, std::function<void()> onClick, const Modifier& modifier, const BreadcrumbBarItemOptions& options,
                       const Content& content, CallSite site = CallSite::current());
void OverflowBreadcrumbBarItem(std::function<void()> onClick, const Modifier& modifier, bool enabled, const Content& content,
                               CallSite site = CallSite::current());
void OverflowTag(bool large, const Modifier& modifier, std::optional<VisualStateScheme<Color>> colorScheme, bool chevronVisible, bool enabled,
                 std::function<void()> onClick, CallSite site = CallSite::current());
// The default action: the overflow tag opening the folded items' menu.
void defaultOverflowAction(const OverflowActionScope& scope);

// An item's content: by its name, or as the block (one of them).
template <class P, class... A>
Content contentOf(A&&... args) {
    static_assert(P::template given<names::Content, A...>() != P::template blockGiven<A...>(), "its content, by its name or as the block");
    if constexpr (P::template blockGiven<A...>()) return Content(std::get<sizeof...(A) - 1>(std::forward_as_tuple(std::forward<A>(args)...)));
    else return Content(P::template arg<names::Content>(args...));
}
struct BreadcrumbBarImpl {
    using P = Params<names::Modifier, names::Overflow, names::HorizontalArrangement, names::VerticalAlignment, names::OverflowAction,
                     BlockWith<OverflowRowScope&>>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        static_assert(P::template blockGiven<A...>(), "BreadcrumbBar: its items, as the block");
        std::function<void(const OverflowActionScope&)> action = defaultOverflowAction;
        P::set<names::OverflowAction>(action, args...);
        BreadcrumbBar(P::get<names::Modifier>(Modifier{}, args...), P::get<names::Overflow>(OverflowPosition::Start, args...),
                      P::get<names::HorizontalArrangement>(Arrangement::Start, args...),
                      P::get<names::VerticalAlignment>(VerticalAlignment(Alignment::CenterVertically), args...), std::move(action),
                      std::function<void(OverflowRowScope&)>(std::get<sizeof...(A) - 1>(std::forward_as_tuple(std::forward<A>(args)...))), site);
    }
};
template <bool Large>
struct BreadcrumbBarItemImpl {
    using P = Params<names::OnClick, names::Modifier, names::ChevronVisible, names::Enabled, names::Inactive, names::ColorScheme,
                     names::ChevronColors, names::Interaction, names::Content, Block>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        BreadcrumbBarItemOptions o;
        P::set<names::ChevronVisible>(o.chevronVisible, args...);
        P::set<names::Enabled>(o.enabled, args...);
        P::set<names::Inactive>(o.inactive, args...);
        if constexpr (P::template given<names::ColorScheme, A...>()) o.colorScheme = P::arg<names::ColorScheme>(args...);
        if constexpr (P::template given<names::ChevronColors, A...>()) o.chevronColors = P::arg<names::ChevronColors>(args...);
        if constexpr (P::template given<names::Interaction, A...>()) {
            auto&& s = P::arg<names::Interaction>(args...);
            if constexpr (!requires { std::remove_cvref_t<decltype(s)>::kompozNull; }) o.interaction = MutableInteractionSource(s);
        }
        BreadcrumbBarItem(Large, P::arg<names::OnClick>(args...), P::get<names::Modifier>(Modifier{}, args...), o, contentOf<P>(args...), site);
    }
};
struct OverflowBreadcrumbBarItemImpl {
    using P = Params<names::OnClick, names::Modifier, names::Enabled, names::Content, Block>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        OverflowBreadcrumbBarItem(P::arg<names::OnClick>(args...), P::get<names::Modifier>(Modifier{}, args...), P::get<names::Enabled>(true, args...),
                                  contentOf<P>(args...), site);
    }
};
template <bool Large>
struct OverflowTagImpl {
    using P = Params<names::Modifier, names::ColorScheme, names::ChevronVisible, names::Enabled, names::OnClick, Block>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        std::optional<VisualStateScheme<Color>> scheme;
        if constexpr (P::template given<names::ColorScheme, A...>()) scheme = P::arg<names::ColorScheme>(args...);
        std::function<void()> onClick;
        if constexpr (P::template given<names::OnClick, A...>()) onClick = P::arg<names::OnClick>(args...);
        else {
            static_assert(P::template blockGiven<A...>(), "OverflowTag: onClick, by its name or as the block");
            onClick = std::get<sizeof...(A) - 1>(std::forward_as_tuple(std::forward<A>(args)...));
        }
        OverflowTag(Large, P::get<names::Modifier>(Modifier{}, args...), scheme, P::get<names::ChevronVisible>(true, args...),
                    P::get<names::Enabled>(true, args...), std::move(onClick), site);
    }
};
} // namespace detail

inline constexpr Composable<detail::BreadcrumbBarImpl> BreadcrumbBar;
// A crumb: its content (a Text) in the state's color, a chevron after it (Large: headline text).
inline constexpr Composable<detail::BreadcrumbBarItemImpl<false>> BreadcrumbBarItem;
inline constexpr Composable<detail::BreadcrumbBarItemImpl<true>> LargeBreadcrumbBarItem;
// A folded crumb, in the overflow's menu: a Material menu item (its colors and interactions the
// menu item's: compose-fluent-ui's interaction and colors aren't taken).
inline constexpr Composable<detail::OverflowBreadcrumbBarItemImpl> OverflowBreadcrumbBarItem;
namespace BreadcrumbBarDefaults {
// The "…" tag that opens the folded crumbs (its chevron after it, as a crumb's).
inline constexpr Composable<detail::OverflowTagImpl<false>> OverflowTag;
inline constexpr Composable<detail::OverflowTagImpl<true>> LargeOverflowTag;
} // namespace BreadcrumbBarDefaults

// ---- by name ----

template <class... A>
    requires(detail::anyNamedArgument<A...>)
void OverflowRowScope::item(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::Key, n::ContentType, detail::BlockWith<const OverflowRowItemScope&>>;
    static_assert(P::check<A...>());
    static_assert(P::template blockGiven<A...>(), "item: its content, as the block");
    std::function<void(const OverflowRowItemScope&)> content = std::get<sizeof...(A) - 1>(std::forward_as_tuple(std::forward<A>(args)...));
    Item it{std::nullopt, [content](const OverflowRowItemScope& s, int) { content(s); }, 0};
    if constexpr (P::template given<n::Key, A...>()) {
        auto&& k = P::arg<n::Key>(args...);
        if constexpr (!requires { std::remove_cvref_t<decltype(k)>::kompozNull; }) it.key = std::hash<std::remove_cvref_t<decltype(k)>>{}(k);
    }
    items_.push_back(std::move(it));
}
template <class... A>
    requires(detail::anyNamedArgument<A...>)
void OverflowRowScope::items(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::Count, n::Key, n::ContentType, n::ItemContent, detail::BlockWith<const OverflowRowItemScope&, int>>;
    static_assert(P::check<A...>());
    static_assert(P::template given<n::ItemContent, A...>() != P::template blockGiven<A...>(), "items: its itemContent, by its name or as the block");
    int count = int(P::arg<n::Count>(args...));
    std::function<size_t(int)> key;
    if constexpr (P::template given<n::Key, A...>()) {
        auto&& k = P::arg<n::Key>(args...);
        if constexpr (!requires { std::remove_cvref_t<decltype(k)>::kompozNull; })
            key = [k](int i) { return std::hash<std::remove_cvref_t<decltype(k(i))>>{}(k(i)); };
    }
    ItemContent content;
    if constexpr (P::template given<n::ItemContent, A...>()) content = P::arg<n::ItemContent>(args...);
    else content = std::get<sizeof...(A) - 1>(std::forward_as_tuple(std::forward<A>(args)...));
    if (key) items(count, std::move(key), std::move(content));
    else items(count, std::move(content));
}

} // namespace kompoz

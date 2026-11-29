#pragma once

// Toasts: short messages stacked at the window's edge that go by themselves (Sonner's, the web's
// best known). Compose has none (a Snackbar is one at a time, in a Scaffold); this is dokar3's
// compose-sonner, its port to Compose:
//
//   val toaster = rememberToasterState()
//   Button(onClick = { toaster.show("Kaydedildi", type = ToastType.Success) }) { Text("Kaydet") }
//   Toaster(state = toaster, richColors = true, alignment = Alignment.BottomCenter)
//
// Each toast stays for its duration (4 s; ToasterDefaults' short 2 s and long 8 s), the newest in
// front, the ones behind it smaller and peeking out (`expanded`: one under another), up to
// maxVisibleToasts; it is swiped away (swipeDirections), closed by its × (showCloseButton) or
// dismissed from code. A toast of the same id updates the one shown. Its type gives it an icon and,
// with richColors, colors of its own; an action is a button in it (TextToastAction).

#include "graphics.hpp"
#include "layout.hpp"
#include "named.hpp"
#include "runtime.hpp"
#include "widgets.hpp"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace kompoz {

// A toast's id (compose-sonner's Any): a number or a text; by default the time it was made.
struct ToastId {
    bool isText = false;
    int64_t number = 0;
    std::string text;
    ToastId();  // (a new one: the time now, in ns)
    template <class N>
        requires std::is_integral_v<N>
    ToastId(N n) : number(int64_t(n)) {}
    ToastId(std::string t) : isText(true), text(std::move(t)) {}
    ToastId(const char* t) : isText(true), text(t) {}
    friend bool operator==(const ToastId&, const ToastId&) = default;
    std::string toString() const { return isText ? text : std::to_string(number); }
};

enum class ToastType { Normal, Success, Info, Warning, Error };

class Toast;
// A button in a toast (compose-sonner's TextToastAction): TextToastAction("Geri al") { toast -> … }.
struct TextToastAction {
    std::string text;
    std::function<void(const Toast&)> onClick;
    TextToastAction(std::string text, std::function<void(const Toast&)> onClick) : text(std::move(text)), onClick(std::move(onClick)) {}
};

namespace detail {
template <class D>
std::chrono::milliseconds toastMillis(const D& d) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::nanoseconds(d));
}
} // namespace detail

namespace ToasterDefaults {
inline const std::chrono::milliseconds DurationShort{2000}, DurationDefault{4000}, DurationLong{8000};
} // namespace ToasterDefaults

class Toast {
public:
    std::string message;
    ToastId id;
    std::optional<ImageVector> icon;  // (not the type's: a slot of one's own shows it)
    std::optional<TextToastAction> action;
    ToastType type = ToastType::Normal;
    std::chrono::milliseconds duration = ToasterDefaults::DurationDefault;

    Toast(std::string message, ToastId id = {}, std::optional<ImageVector> icon = {}, std::optional<TextToastAction> action = {},
          ToastType type = ToastType::Normal, std::chrono::milliseconds duration = ToasterDefaults::DurationDefault)
        : message(std::move(message)), id(std::move(id)), icon(std::move(icon)), action(std::move(action)), type(type), duration(duration) {}
    friend bool operator==(const Toast& a, const Toast& b) {
        return a.id == b.id && a.message == b.message && a.type == b.type && a.duration == b.duration && a.icon.has_value() == b.icon.has_value() &&
               (a.action ? a.action->text : std::string()) == (b.action ? b.action->text : std::string());
    }
};

// How wide a toast is (compose-sonner's ToastWidthPolicy): between min and max (dp), as wide as it
// may be within them (fillMaxWidth).
struct ToastWidthPolicy {
    float min = 0, max = 380;
    bool fillMaxWidth = true;
};

// The ways a toast is swiped away (compose-sonner's ToastSwipeDirections): Down + Horizontal.
struct ToastSwipeDirections {
    int mask = 0;
    friend constexpr ToastSwipeDirections operator+(ToastSwipeDirections a, ToastSwipeDirections b) { return {a.mask | b.mask}; }
    friend constexpr ToastSwipeDirections operator-(ToastSwipeDirections a, ToastSwipeDirections b) { return {a.mask & ~b.mask}; }
    constexpr bool contains(ToastSwipeDirections other) const { return other.mask != 0 && (mask & other.mask) == other.mask; }
    constexpr bool isEmpty() const { return mask == 0; }
    friend constexpr bool operator==(ToastSwipeDirections, ToastSwipeDirections) = default;
    static const ToastSwipeDirections None, Up, Down, Left, Right, Vertical, Horizontal, All;
};
inline constexpr ToastSwipeDirections ToastSwipeDirections::None{0}, ToastSwipeDirections::Up{1}, ToastSwipeDirections::Down{2},
    ToastSwipeDirections::Left{4}, ToastSwipeDirections::Right{8}, ToastSwipeDirections::Vertical{3}, ToastSwipeDirections::Horizontal{12},
    ToastSwipeDirections::All{15};

// When a toast's time stops running (compose-sonner's ToastDismissPause): never, while it isn't in
// front, or while it isn't among those shown (the default).
enum class ToastDismissPause { Never, OnNotFront, OnInvisible };

// The toasts shown (compose-sonner's ToasterState): shown, updated (the same id) and dismissed from
// anywhere; observable.
class ToasterState {
public:
    // show(message, id, icon, action, type, duration), or by name: show("Kaydedildi", type = ToastType.Success).
    Toast show(std::string message, ToastId id = {}, std::optional<ImageVector> icon = {}, std::optional<TextToastAction> action = {},
               ToastType type = ToastType::Normal, std::chrono::milliseconds duration = ToasterDefaults::DurationDefault) const;
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    Toast show(A&&... args) const {
        namespace n = detail::names;
        using P = detail::Params<n::Message, n::Id, n::Icon, n::Action, n::Type, n::Duration>;
        static_assert(P::check<A...>());
        ToastId id;
        P::set<n::Id>(id, args...);
        std::optional<ImageVector> icon;
        P::set<n::Icon>(icon, args...);
        std::optional<TextToastAction> action;
        if constexpr (P::given<n::Action, A...>()) action.emplace(P::arg<n::Action>(args...));
        ToastType type = P::get<n::Type>(ToastType::Normal, args...);
        std::chrono::milliseconds duration = ToasterDefaults::DurationDefault;
        if constexpr (P::given<n::Duration, A...>()) duration = detail::toastMillis(P::arg<n::Duration>(args...));
        return show(std::string(P::arg<n::Message>(args...)), std::move(id), std::move(icon), std::move(action), type, duration);
    }
    void show(const Toast& toast) const;
    void dismiss(const Toast& toast) const;
    void dismiss(const ToastId& id) const;
    void dismissAll() const;
    friend bool operator==(const ToasterState& a, const ToasterState& b) { return a.data_ == b.data_; }

    struct Data;
    std::shared_ptr<Data> data_;
};
ToasterState rememberToasterState(std::function<void(const Toast&)> onToastDismissed = {}, CallSite site = CallSite::current());
template <class... A>
    requires(detail::anyNamedArgument<A...>)
ToasterState rememberToasterState(A&&... args) {  // rememberToasterState(onToastDismissed = { … })
    using P = detail::Params<detail::names::OnToastDismissed>;
    static_assert(P::check<A...>());
    return rememberToasterState(std::function<void(const Toast&)>(P::arg<detail::names::OnToastDismissed>(args...)));
}

// What a toast is drawn with, given to its slots (compose-sonner's locals).
extern const KompozitionLocal<Color> LocalToastContentColor;
extern const KompozitionLocal<BorderStroke> LocalToastBorderStroke;
extern const KompozitionLocal<Brush> LocalToastBackground;

namespace ToasterDefaults {
inline const kompoz::Shape Shape = RoundedCornerShape(8);
inline constexpr float Elevation = 12;
// The slots' defaults: the type's icon (none for Normal), the message, a TextToastAction's button.
void iconSlot(const Toast& toast, CallSite site = CallSite::current());
void messageSlot(const Toast& toast, CallSite site = CallSite::current());
void actionSlot(const Toast& toast, CallSite site = CallSite::current());
} // namespace ToasterDefaults

// The × of a toast (compose-sonner's ToastCloseButton), at its top start corner.
void ToastCloseButton(std::function<void()> onClick, const Modifier& modifier = {}, CallSite site = CallSite::current());

struct ToasterOptions {
    int maxVisibleToasts = 3;
    bool expanded = false, swipeable = true, richColors = false, darkTheme = false, showCloseButton = false;
    // Each toast's (unset: compose-sonner's, Sonner's colors by type with richColors, light or dark).
    std::function<Color(const Toast&)> contentColor;
    std::function<BorderStroke(const Toast&)> border;
    std::function<Brush(const Toast&)> background;
    std::function<Shape(const Toast&)> shape;
    float elevation = ToasterDefaults::Elevation;
    std::optional<Color> shadowAmbientColor, shadowSpotColor;
    PaddingValues containerPadding;
    std::function<PaddingValues(const Toast&)> contentPadding;  // 16 dp
    std::function<ToastWidthPolicy(const Toast&)> widthPolicy;
    Alignment alignment = Alignment::BottomCenter;
    IntOffset offset;
    int enterTransitionDuration = 300, exitTransitionDuration = 255;
    ToastDismissPause dismissPause = ToastDismissPause::OnInvisible;
    ToastSwipeDirections swipeDirections = ToastSwipeDirections::Down;
    std::function<void(const Toast&)> iconSlot, messageSlot, actionSlot;
    std::optional<std::function<void(const Toast&)>> closeButton;  // unset: ToastCloseButton if showCloseButton
    std::function<void(const Toast&, const Content&)> toastBox;     // around each toast
};

namespace detail {
void Toaster(const ToasterState& state, const Modifier& modifier, ToasterOptions options, CallSite site = CallSite::current());
struct ToasterImpl {
    using P = Params<names::State, names::Modifier, names::MaxVisibleToasts, names::Expanded, names::Swipeable, names::RichColors, names::DarkTheme,
                     names::ShowCloseButton, names::ContentColor, names::Border, names::Background, names::Shape, names::Elevation,
                     names::ShadowAmbientColor, names::ShadowSpotColor, names::ContainerPadding, names::ContentPadding, names::WidthPolicy,
                     names::Alignment, names::Offset, names::EnterTransitionDuration, names::ExitTransitionDuration, names::DismissPause,
                     names::SwipeDirections, names::IconSlot, names::MessageSlot, names::ActionSlot, names::CloseButton, names::ToastBox>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        ToasterOptions o;
        P::set<names::MaxVisibleToasts>(o.maxVisibleToasts, args...);
        P::set<names::Expanded>(o.expanded, args...);
        P::set<names::Swipeable>(o.swipeable, args...);
        P::set<names::RichColors>(o.richColors, args...);
        P::set<names::DarkTheme>(o.darkTheme, args...);
        P::set<names::ShowCloseButton>(o.showCloseButton, args...);
        P::set<names::ContentColor>(o.contentColor, args...);
        P::set<names::Border>(o.border, args...);
        P::set<names::Background>(o.background, args...);
        P::set<names::Shape>(o.shape, args...);
        if constexpr (P::given<names::Elevation, A...>()) o.elevation = float(P::arg<names::Elevation>(args...));
        P::set<names::ShadowAmbientColor>(o.shadowAmbientColor, args...);
        P::set<names::ShadowSpotColor>(o.shadowSpotColor, args...);
        P::set<names::ContainerPadding>(o.containerPadding, args...);
        P::set<names::ContentPadding>(o.contentPadding, args...);
        P::set<names::WidthPolicy>(o.widthPolicy, args...);
        P::set<names::Alignment>(o.alignment, args...);
        P::set<names::Offset>(o.offset, args...);
        P::set<names::EnterTransitionDuration>(o.enterTransitionDuration, args...);
        P::set<names::ExitTransitionDuration>(o.exitTransitionDuration, args...);
        P::set<names::DismissPause>(o.dismissPause, args...);
        P::set<names::SwipeDirections>(o.swipeDirections, args...);
        P::set<names::IconSlot>(o.iconSlot, args...);
        P::set<names::MessageSlot>(o.messageSlot, args...);
        P::set<names::ActionSlot>(o.actionSlot, args...);
        if constexpr (P::given<names::CloseButton, A...>()) {
            auto&& given = P::arg<names::CloseButton>(args...);
            if constexpr (requires { std::remove_cvref_t<decltype(given)>::kompozNull; }) o.closeButton = std::function<void(const Toast&)>();
            else o.closeButton = std::function<void(const Toast&)>(given);
        }
        P::set<names::ToastBox>(o.toastBox, args...);
        Toaster(P::arg<names::State>(args...), P::get<names::Modifier>(Modifier{}, args...), std::move(o), site);
    }
};
} // namespace detail
inline constexpr Composable<detail::ToasterImpl> Toaster;

} // namespace kompoz

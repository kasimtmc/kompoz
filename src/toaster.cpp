// Toasts (toaster.hpp): compose-sonner's ToasterState and Toaster.

#include <kompoz/animated.hpp>
#include <kompoz/coroutines.hpp>
#include <kompoz/gestures.hpp>
#include <kompoz/host.hpp>
#include <kompoz/icons.hpp>
#include <kompoz/state.hpp>
#include <kompoz/toaster.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace kompoz {

ToastId::ToastId()
    : number(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()) {
    static int64_t last = 0;  // (two made in one tick: still two)
    if (number <= last) number = last + 1;
    last = number;
}

// ---- ToasterState ----------------------------------------------------------------------------

struct ToasterState::Data : std::enable_shared_from_this<ToasterState::Data> {
    enum class Phase { Visible, Dismissing, Dismissed };
    struct Item {
        Toast toast;
        Phase phase = Phase::Visible;
        int64_t displayedNs = 0;                                        // how long it has been shown, its timer paused
        ToastSwipeDirections swipedAway = ToastSwipeDirections::None;  // the way it goes (swiped)
    };
    MutableState<std::vector<Item>> toasts = mutableStateOf(std::vector<Item>());
    std::function<void(const Toast&)> onDismissed;
    std::optional<CoroutineScope> scope;
    KompozHost* host = nullptr;
    struct Timer {
        ToastId id;
        Job job;
        int64_t startNs = 0;
    };
    std::vector<Timer> timers;

    int64_t now() const { return host ? host->frameTime() : 0; }
    int indexOf(const ToastId& id) const {
        const auto& all = toasts.peek();
        for (size_t i = 0; i < all.size(); ++i)
            if (all[i].toast.id == id) return int(i);
        return -1;
    }
    template <class F>
    void update(const ToastId& id, F&& change) {
        std::vector<Item> all = toasts.peek();
        for (Item& item : all)
            if (item.toast.id == id) change(item);
        toasts.set(std::move(all));
    }
    Timer* timerOf(const ToastId& id) {
        for (Timer& t : timers)
            if (t.id == id) return &t;
        return nullptr;
    }
    // Its time from where it was: dismissing it once its duration is over.
    void start(const Toast& toast, int64_t displayedNs) {
        stop(toast.id, false);
        if (!scope) return;
        int64_t left = std::max<int64_t>(0, int64_t(toast.duration.count()) * 1000000 - displayedNs);
        std::weak_ptr<Data> self = weak_from_this();
        ToastId id = toast.id;
        Job job = scope->launch([self, id, left]() -> Task {
            co_await delay(std::chrono::nanoseconds(left));
            if (auto d = self.lock()) {
                d->timers.erase(std::remove_if(d->timers.begin(), d->timers.end(), [&](const Timer& t) { return t.id == id; }), d->timers.end());
                d->update(id, [](Item& item) {
                    if (item.phase == Phase::Visible) item.phase = Phase::Dismissing;
                });
            }
        });
        timers.push_back({id, job, now()});
    }
    // Its time stopped, what has run of it kept (keep: false, forgotten).
    void stop(const ToastId& id, bool keep) {
        Timer* t = timerOf(id);
        if (!t) return;
        t->job.cancel();
        if (keep) {
            int64_t ran = now() - t->startNs;
            update(id, [ran](Item& item) { item.displayedNs += std::max<int64_t>(0, ran); });
        }
        timers.erase(timers.begin() + (t - timers.data()));
    }
    void pause(const ToastId& id) { stop(id, true); }
    void resume(const ToastId& id) {
        if (timerOf(id)) return;
        int i = indexOf(id);
        if (i < 0) return;
        const Item& item = toasts.peek()[size_t(i)];
        if (item.phase != Phase::Visible || item.displayedNs >= int64_t(item.toast.duration.count()) * 1000000) return;
        start(item.toast, item.displayedNs);
    }
    void dismiss(const ToastId& id) {
        update(id, [](Item& item) {
            if (item.phase == Phase::Visible) item.phase = Phase::Dismissing;
        });
        stop(id, false);
    }
    // Gone from the screen: told, and the list emptied once all are.
    void markDismissed(const ToastId& id) {
        int i = indexOf(id);
        if (i < 0 || toasts.peek()[size_t(i)].phase == Phase::Dismissed) return;
        Toast toast = toasts.peek()[size_t(i)].toast;
        update(id, [](Item& item) { item.phase = Phase::Dismissed; });
        stop(id, false);
        if (onDismissed) onDismissed(toast);
        const auto& all = toasts.peek();
        if (std::all_of(all.begin(), all.end(), [](const Item& item) { return item.phase == Phase::Dismissed; })) toasts.set({});
    }
};

Toast ToasterState::show(std::string message, ToastId id, std::optional<ImageVector> icon, std::optional<TextToastAction> action, ToastType type,
                         std::chrono::milliseconds duration) const {
    Toast toast(std::move(message), std::move(id), std::move(icon), std::move(action), type, duration);
    show(toast);
    return toast;
}

void ToasterState::show(const Toast& toast) const {
    Data& d = *data_;
    int i = d.indexOf(toast.id);
    if (i >= 0) {  // the same id: that one updated, shown again, its time going on from where it was
        int64_t shown = d.toasts.peek()[size_t(i)].displayedNs;
        d.update(toast.id, [&](Data::Item& item) {
            item.toast = toast;
            item.phase = Data::Phase::Visible;
        });
        d.start(toast, shown);
        return;
    }
    std::vector<Data::Item> all = d.toasts.peek();
    all.push_back({toast});
    d.toasts.set(std::move(all));
    d.start(toast, 0);
}

void ToasterState::dismiss(const Toast& toast) const { data_->dismiss(toast.id); }
void ToasterState::dismiss(const ToastId& id) const { data_->dismiss(id); }
void ToasterState::dismissAll() const {
    for (const Data::Item& item : std::vector<Data::Item>(data_->toasts.peek())) data_->dismiss(item.toast.id);
}

ToasterState rememberToasterState(std::function<void(const Toast&)> onToastDismissed, CallSite site) {
    KompozableScope scope(site);
    CoroutineScope coroutines = rememberCoroutineScope();
    auto& data = remember([] { return std::make_shared<ToasterState::Data>(); });
    data->scope = coroutines;
    data->host = &detail::Kompozer::require().host();
    data->onDismissed = std::move(onToastDismissed);
    return ToasterState{data};
}

// ---- Defaults ------------------------------------------------------------------------------

const KompozitionLocal<Color> LocalToastContentColor{colors::Black};
const KompozitionLocal<BorderStroke> LocalToastBorderStroke{BorderStroke{1, colors::LightGray}};
const KompozitionLocal<Brush> LocalToastBackground{[] { return Brush::solid(colors::White); }};

namespace {

// Sonner's colors (its styles.css), light and dark: background, content, border.
struct ToastColors {
    Color background, content, border;
};
ToastColors colorsOf(ToastType type, bool dark) {
    auto c = [](uint32_t rgb) { return Color::hex(rgb); };
    if (!dark) switch (type) {
        case ToastType::Normal: return {colors::White, c(0x171717), c(0xededed)};
        case ToastType::Success: return {c(0xecfdf3), c(0x008a2e), c(0xd3fde5)};
        case ToastType::Info: return {c(0xf0f8ff), c(0x0973dc), c(0xd3e0fd)};
        case ToastType::Warning: return {c(0xfffcf0), c(0xdc7609), c(0xfdf5d3)};
        case ToastType::Error: return {c(0xfff0f0), c(0xe60000), c(0xffe0e1)};
        }
    switch (type) {
    case ToastType::Normal: return {colors::Black, c(0xfcfcfc), c(0x333333)};
    case ToastType::Success: return {c(0x001f0f), c(0x59f3a6), c(0x003d1c)};
    case ToastType::Info: return {c(0x000d1f), c(0x5896f3), c(0x00113d)};
    case ToastType::Warning: return {c(0x1d1f00), c(0xf3cf58), c(0x3d3d00)};
    case ToastType::Error: return {c(0x2d0607), c(0xff9ea1), c(0x4d0408)};
    }
    return {colors::White, c(0x171717), c(0xededed)};
}

} // namespace

void ToasterDefaults::iconSlot(const Toast& toast, CallSite site) {
    KompozableScope scope(site);
    const Strings& s = LocalStrings.current();
    const ImageVector* icon = nullptr;
    std::string description;
    switch (toast.type) {
    case ToastType::Normal: return;
    case ToastType::Success: icon = &Icons::Filled::CheckCircle, description = s.success; break;
    case ToastType::Info: icon = &Icons::Filled::Info, description = s.information; break;
    case ToastType::Warning: icon = &Icons::Filled::Warning, description = s.warning; break;
    case ToastType::Error: icon = &Icons::Filled::Info, description = s.error; break;
    }
    Color tint = LocalToastContentColor.current();
    detail::Box(Modifier().padding(0, 0, 16, 0), [&] { detail::Icon(*icon, description, Modifier().size(20), tint); });
}

void ToasterDefaults::messageSlot(const Toast& toast, CallSite site) {
    KompozableScope scope(site);
    detail::Text(toast.message, Modifier(), TextStyle{.font = typography().bodyMedium, .color = LocalToastContentColor.current()});
}

void ToasterDefaults::actionSlot(const Toast& toast, CallSite site) {
    KompozableScope scope(site);
    if (!toast.action) return;
    TextToastAction action = *toast.action;
    Toast of = toast;
    detail::Row(Modifier()
                    .widthIn(64, kInfinity)
                    .background(colors::Black, RoundedCornerShape(4))
                    .clickable([action, of] { if (action.onClick) action.onClick(of); })
                    .padding(8, 4),
                {.horizontalArrangement = Arrangement::Center, .verticalAlignment = Alignment::CenterVertically},
                [&] { detail::Text(action.text, Modifier(), TextStyle{.font = typography().labelLarge, .color = colors::White}); });
}

void ToastCloseButton(std::function<void()> onClick, const Modifier& modifier, CallSite site) {
    KompozableScope scope(site);
    BorderStroke border = LocalToastBorderStroke.current();
    detail::Box(modifier.size(20)
                    .offset(-8, -8)
                    .clip(CircleShape)
                    .background(LocalToastBackground.current(), CircleShape)
                    .border(border, CircleShape)
                    .clickable(std::move(onClick))
                    .padding(4),
                Alignment::Center,
                [&] { detail::Icon(Icons::Filled::Close, LocalStrings.current().close, Modifier(), LocalToastContentColor.current()); });
}

// ---- Toaster -------------------------------------------------------------------------------

namespace {

using Data = ToasterState::Data;
using Phase = Data::Phase;

// Each toast's height by its place from the front (0: the front one), as last laid out.
using Heights = MutableState<std::vector<float>>;

float heightAt(const std::vector<float>& heights, int index) { return index >= 0 && index < int(heights.size()) ? heights[size_t(index)] : 0.f; }

// compose-sonner's ToastTransformHelper: those behind the front one smaller, and peeking out
// 12 dp each (expanded: one under another, 16 dp overlapping).
float scaleAt(int layoutIndex, int maxVisible) { return 1.f - 0.4f * (float(std::clamp(layoutIndex, 0, maxVisible)) / float(maxVisible)); }
float translationAt(const std::vector<float>& heights, bool bottom, bool expanded, int layoutIndex, int maxVisible) {
    int index = std::clamp(layoutIndex, 0, maxVisible);
    if (index == 0) return 0;
    float factor = bottom ? -1.f : 1.f;
    if (expanded) return float(index) * (heightAt(heights, 0) - 16) * factor;
    float scale = 1.f - 0.3f * (float(index) / float(maxVisible));
    float diff = heightAt(heights, 0) > 0 ? heightAt(heights, 0) - heightAt(heights, index) : 0.f;
    return (12.f * float(index) + diff) * scale * factor;
}

// compose-sonner's: swiped away when far enough, faster the shorter way it takes (dp, dp/s).
ToastSwipeDirections swipedAway(bool horizontal, float offset, float velocity, Size size, ToastSwipeDirections allowed) {
    ToastSwipeDirections way = horizontal ? (offset > 0 ? ToastSwipeDirections::Right : offset < 0 ? ToastSwipeDirections::Left : ToastSwipeDirections::None)
                                          : (offset > 0 ? ToastSwipeDirections::Down : offset < 0 ? ToastSwipeDirections::Up : ToastSwipeDirections::None);
    if (way.isEmpty() || !allowed.contains(way)) return ToastSwipeDirections::None;
    float distance = std::abs(offset);
    float v = (way == ToastSwipeDirections::Right || way == ToastSwipeDirections::Down) ? velocity : -velocity;
    bool gone;
    if (horizontal) {
        float w = size.width;
        gone = w > 0 && ((v > 600 && distance >= w * 0.15f) || (v > 300 && distance >= w * 0.25f) || (v > 100 && distance >= w * 0.35f) ||
                         distance > w * 0.5f);
    } else {
        float h = size.height;
        gone = h > 0 && ((v > 600 && distance >= h / 5) || (v > 300 && distance >= h / 3) || (v > 100 && distance >= h / 2) || distance > h * 0.8f);
    }
    return gone ? way : ToastSwipeDirections::None;
}

struct ToastLook {
    Color content;
    BorderStroke border;
    Brush background;
    Shape shape;
    PaddingValues padding;
    ToastWidthPolicy width;
};

void toastItem(const std::shared_ptr<Data>& d, const Data::Item& item, int layoutIndex, const ToasterOptions& o, bool bottom,
               const Heights& heights, const ToastLook& look) {
    int maxVisible = std::max(1, o.maxVisibleToasts);
    ToastId id = item.toast.id;
    Toast toast = item.toast;
    // In as it comes, out as it is dismissed; gone from the list once out.
    auto& shown = remember([] {
        MutableTransitionState<bool> s(false);
        s.setTargetState(true);
        return s;
    });
    bool dismissing = item.phase == Phase::Dismissing;
    if (dismissing && shown.targetState()) shown.setTargetState(false);
    bool out = !shown.targetState() && shown.isIdle();
    SideEffect([d, id, out] {
        if (out) d->markDismissed(id);
    });
    auto scale = animateFloatAsState(!o.expanded ? scaleAt(layoutIndex, maxVisible) : 1.f, tween(float(o.exitTransitionDuration)));
    auto alpha = animateFloatAsState(layoutIndex < maxVisible ? 1.f : 0.f, tween(float(o.exitTransitionDuration)));
    auto shift = animateFloatAsState(translationAt(heights.get(), bottom, o.expanded, layoutIndex, maxVisible), tween(float(o.exitTransitionDuration)));
    // Swiped: following the finger along the first way it moves (among those allowed).
    auto& dragX = remember([] { return Animatable<float>(0.f); });
    auto& dragY = remember([] { return Animatable<float>(0.f); });
    auto& size = remember([] { return std::make_shared<Size>(); });
    CoroutineScope scope = rememberCoroutineScope();
    ToastSwipeDirections ways = o.swipeable ? o.swipeDirections : ToastSwipeDirections::None;
    bool hasHorizontal = (ways.mask & ToastSwipeDirections::Horizontal.mask) != 0, hasVertical = (ways.mask & ToastSwipeDirections::Vertical.mask) != 0;
    Modifier swipe;
    if (!ways.isEmpty()) {
        Animatable<float> x = dragX, y = dragY;
        std::shared_ptr<Size> sz = size;
        int exitMillis = o.exitTransitionDuration;
        swipe = Modifier().pointerInput(ways.mask, [=](PointerInputScope& s) -> Task {
            auto axis = std::make_shared<int>(-1);  // -1 not yet, 0 horizontal, 1 vertical
            auto moved = std::make_shared<Offset>();
            VelocityTracker tracker;
            co_await detectDragGestures(
                s, {.onDragStart = [=](Offset) {
                        *axis = -1;
                        *moved = {};
                        tracker.resetTracking();
                    },
                    .onDrag =
                        [=](PointerInputChange& change, Offset amount) {
                            moved->x += amount.x, moved->y += amount.y;
                            if (*axis < 0) *axis = std::abs(moved->x) > std::abs(moved->y) ? (hasHorizontal ? 0 : 1) : (hasVertical ? 1 : 0);
                            tracker.addPosition(change.uptimeMillis, *moved);
                            auto clamp = [&](float now, float delta, ToastSwipeDirections less, ToastSwipeDirections more) {
                                float next = now + delta;
                                float lo = ways.contains(less) ? -kInfinity : 0.f, hi = ways.contains(more) ? kInfinity : 0.f;
                                return std::clamp(next, lo, hi);
                            };
                            if (*axis == 0) x.snapTo(clamp(x.peek(), amount.x, ToastSwipeDirections::Left, ToastSwipeDirections::Right));
                            else y.snapTo(clamp(y.peek(), amount.y, ToastSwipeDirections::Up, ToastSwipeDirections::Down));
                        },
                    .onDragEnd =
                        [=] {
                            Offset v = tracker.calculateVelocity();
                            bool horizontal = *axis == 0;
                            ToastSwipeDirections way = swipedAway(horizontal, horizontal ? x.peek() : y.peek(), horizontal ? v.x : v.y, *sz, ways);
                            if (!way.isEmpty()) {
                                d->update(id, [way](Data::Item& i) { i.swipedAway = way; });
                                d->dismiss(id);
                            } else {
                                scope.launch([x, y, exitMillis]() -> Task {
                                    co_await x.animateTo(0.f, tween(float(exitMillis)));
                                    co_await y.animateTo(0.f, tween(float(exitMillis)));
                                });
                            }
                        },
                    .onDragCancel =
                        [=] {
                            scope.launch([x, y, exitMillis]() -> Task {
                                co_await x.animateTo(0.f, tween(float(exitMillis)));
                                co_await y.animateTo(0.f, tween(float(exitMillis)));
                            });
                        }});
        });
    }
    // Out the way it was swiped, else back the way it came.
    AnimationSpec exitSpec = tween(float(o.exitTransitionDuration)), enterSpec = tween(float(o.enterTransitionDuration));
    ToastSwipeDirections away = item.swipedAway;
    ExitTransition exit = away == ToastSwipeDirections::Left    ? slideOutHorizontally(-1.f, exitSpec)
                          : away == ToastSwipeDirections::Right ? slideOutHorizontally(1.f, exitSpec)
                          : away == ToastSwipeDirections::Up    ? slideOutVertically(-1.f, exitSpec)
                          : away == ToastSwipeDirections::Down  ? slideOutVertically(1.f, exitSpec)
                                                                : slideOutVertically(bottom ? 1.f : -1.f, exitSpec);
    exit = exit + fadeOut(0, exitSpec);
    EnterTransition enter = slideInVertically(bottom ? 1.f : -1.f, enterSpec) + fadeIn(0, enterSpec);
    Animatable<float> x = dragX, y = dragY;
    std::shared_ptr<Size> sz = size;
    Modifier m = Modifier()
                     .onSizeChanged([sz](Size s) { *sz = s; })
                     .graphicsLayer([alpha, scale, shift, x, y, bottom](GraphicsLayerScope& l) {
                         l.alpha = alpha.value();
                         l.transformOrigin = {0.5f, bottom ? 0.f : 1.f};
                         l.scaleX = l.scaleY = scale.value();
                         l.translationX = x.value();
                         l.translationY = shift.value() + y.value();
                     })
                     .then(swipe);
    detail::AnimatedVisibility(shown, m, enter, exit, [&] {
        KompozitionLocalProvider({LocalToastBorderStroke.provides(look.border), LocalToastBackground.provides(look.background),
                                  LocalToastContentColor.provides(look.content)},
                                 [&] {
                                     auto body = [&] {
                                         detail::Box(Modifier().padding(std::max(o.elevation * 1.5f, 10.f)), [&] {
                                             Modifier row = Modifier().widthIn(look.width.min, look.width.max);
                                             if (look.width.fillMaxWidth) row = row.fillMaxWidth();
                                             Color ambient = o.shadowAmbientColor.value_or(o.darkTheme ? colors::Black : colors::Gray);
                                             Color spot = o.shadowSpotColor.value_or(o.darkTheme ? colors::Black : colors::Gray);
                                             row = row.shadow(o.elevation, look.shape, std::nullopt, ambient, spot)
                                                       .border(look.border, look.shape)
                                                       .background(look.background, look.shape)
                                                       .padding(look.padding)
                                                       .semantics({.liveRegion = LiveRegionMode::Polite});  // (read out as it comes)
                                             detail::Row(row, {.horizontalArrangement = Arrangement::SpaceBetween, .verticalAlignment = Alignment::CenterVertically},
                                                         [&] {
                                                             detail::Row(Modifier().weight(1, false), {.verticalAlignment = Alignment::CenterVertically}, [&] {
                                                                 if (o.iconSlot) o.iconSlot(toast);
                                                                 else ToasterDefaults::iconSlot(toast);
                                                                 if (o.messageSlot) o.messageSlot(toast);
                                                                 else ToasterDefaults::messageSlot(toast);
                                                             });
                                                             if (o.actionSlot) o.actionSlot(toast);
                                                             else ToasterDefaults::actionSlot(toast);
                                                         });
                                             if (o.closeButton) {
                                                 if (*o.closeButton) (*o.closeButton)(toast);
                                             } else if (o.showCloseButton) {
                                                 ToastCloseButton([d, id] { d->dismiss(id); });
                                             }
                                         });
                                     };
                                     if (o.toastBox) o.toastBox(toast, body);
                                     else body();
                                 });
    });
}

} // namespace

void detail::Toaster(const ToasterState& state, const Modifier& modifier, ToasterOptions o, CallSite site) {
    KompozableScope scope(site);
    std::shared_ptr<Data> d = state.data_;
    std::vector<Data::Item> items = d->toasts.get();
    auto& heights = remember([] { return Heights(mutableStateOf(std::vector<float>())); });
    if (items.empty()) return;
    int maxVisible = std::max(1, o.maxVisibleToasts);
    bool bottom = o.alignment.vertical > 0;
    // Those composed: the newest maxVisibleToasts and one more (going out of sight), not gone.
    std::vector<size_t> composed;
    for (size_t i = items.size(); i-- > 0 && int(composed.size()) <= maxVisible;)
        if (items[i].phase != Phase::Dismissed) composed.insert(composed.begin(), i);
    // Their timers as dismissPause says; dismissed ones out of sight gone at once.
    std::vector<ToastId> composedIds, runningIds;
    for (size_t i : composed) composedIds.push_back(items[i].toast.id);
    size_t from = composed.size() > size_t(maxVisible) ? composed.size() - size_t(maxVisible) : 0;
    if (o.dismissPause == ToastDismissPause::OnInvisible) {
        for (size_t k = from; k < composed.size(); ++k) runningIds.push_back(items[composed[k]].toast.id);
    } else if (o.dismissPause == ToastDismissPause::OnNotFront) {
        runningIds.push_back(items[composed.back()].toast.id);
    }
    bool never = o.dismissPause == ToastDismissPause::Never;
    std::vector<ToastId> allIds, dismissedUnseen;
    for (const Data::Item& item : items) {
        allIds.push_back(item.toast.id);
        if (item.phase == Phase::Dismissing && std::find(composedIds.begin(), composedIds.end(), item.toast.id) == composedIds.end())
            dismissedUnseen.push_back(item.toast.id);
    }
    SideEffect([d, allIds, runningIds, never, dismissedUnseen] {
        for (const ToastId& id : allIds) {
            if (never || std::find(runningIds.begin(), runningIds.end(), id) != runningIds.end()) d->resume(id);
            else d->pause(id);
        }
        for (const ToastId& id : dismissedUnseen) d->markDismissed(id);
    });
    // Each toast's look (compose-sonner's: Sonner's colors by type with richColors).
    auto lookOf = [&](const Toast& t) {
        ToastColors c = colorsOf(o.richColors ? t.type : ToastType::Normal, o.darkTheme);
        return ToastLook{o.contentColor ? o.contentColor(t) : c.content,
                         o.border ? o.border(t) : BorderStroke{0.8f, c.border},
                         o.background ? o.background(t) : Brush::solid(c.background),
                         o.shape ? o.shape(t) : ToasterDefaults::Shape,
                         o.contentPadding ? o.contentPadding(t) : PaddingValues{16, 16, 16, 16},
                         o.widthPolicy ? o.widthPolicy(t) : ToastWidthPolicy{}};
    };
    // In a popup at the window's `alignment`, over everything, letting presses elsewhere through.
    OverlaySpec spec;
    Alignment alignment = o.alignment;
    IntOffset offset = o.offset;
    spec.position = [alignment, offset](const Rect&, Size size, Size viewport) {
        Offset at = alignment.align(size, viewport);
        return Offset{at.x + float(offset.x), at.y + float(offset.y)};
    };
    spec.focusable = false;
    spec.touchable = true;
    spec.dismissOnOutsideClick = false;
    Heights shared = heights;
    Popup(std::move(spec), [&] {
        detail::Layout(
            modifier.padding(o.containerPadding),
            [&] {
                // The front one is the newest; one that is going out leaves its place to those behind it.
                for (size_t k = 0; k < composed.size(); ++k) {
                    const Data::Item& item = items[composed[k]];
                    int layoutIndex = 0;
                    for (size_t j = k + 1; j < composed.size(); ++j) layoutIndex += items[composed[j]].phase != Phase::Dismissing;
                    key(item.toast.id.toString(), [&] { toastItem(d, item, layoutIndex, o, bottom, shared, lookOf(item.toast)); });
                }
            },
            [shared, bottom, maxVisible, expanded = o.expanded](const std::vector<Measurable>& children, const Constraints& c) {
                std::vector<Placeable> placed;
                float width = 0;
                for (const Measurable& m : children) {
                    placed.push_back(m.measure({0, c.maxWidth, 0, c.maxHeight}));
                    width = std::max(width, placed.back().width);
                }
                if (placed.empty()) return Size{0, 0};
                // Their heights from the front, for where those behind it go.
                std::vector<float> byPlace(placed.size());
                for (size_t i = 0; i < placed.size(); ++i) byPlace[placed.size() - 1 - i] = placed[i].height;
                if (!detail::isProbeMeasure() && shared.peek() != byPlace) shared.set(byPlace);
                float last = std::abs(translationAt(byPlace, bottom, expanded, int(placed.size()) - 1, maxVisible));
                float height = std::min(c.hasBoundedHeight() ? c.maxHeight : kInfinity, placed.back().height + last);
                for (Placeable& p : placed) p.place((width - p.width) / 2, bottom ? height - p.height : 0);
                return Size{width, height};
            },
            CallSite::current());
    });
}

} // namespace kompoz

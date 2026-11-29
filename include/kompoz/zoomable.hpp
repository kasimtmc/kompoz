#pragma once

// Zooming and panning content (photos, maps, documents): saket's telephoto (its zoomable
// module), the Compose library for it. Compose's own Modifier.transformable only reports the
// fingers; this keeps the content within its bounds, zooms within limits (rubber banding past
// them), and has the gestures a photo viewer has:
//
//   val zoomableState = rememberZoomableState(zoomSpec = ZoomSpec(maxZoomFactor = 4f))
//   Image(painter, contentDescription = null, contentScale = ContentScale.Inside,
//         modifier = Modifier.fillMaxSize().zoomable(zoomableState))
//   zoomableState.setContentLocation(ZoomableContentLocation.scaledInsideAndCenterAligned(painter.intrinsicSize))
//
// Pinch to zoom (and pan with two fingers), pan with one once zoomed in (else the drag is left to
// what is around it: a pager), fling, double-tap to zoom in and out (DoubleClickToZoomListener),
// double-tap and drag up or down to zoom with one finger (quick zoom), haptic feedback at the
// limits; onClick and onLongClick in place of clickable (which zoomable's gestures leave no room
// for); the keyboard (Ctrl and =/+/-, the arrows) and the mouse (Alt and the wheel; Ctrl and the
// wheel and a touchpad's pinch, as transformable here) while focused; the zoom and pan saved with
// rememberSaveable's state.
//
// The content is drawn scaled and moved (ZoomableState::contentTransformation), unless
// autoApplyTransformations is turned off for content that does it itself. Sizes and offsets are
// in dp, as everything here. telephoto's experimental coordinate system (coordinateSystem,
// SpatialOffset, ZoomFocalPoint) is not part of it.

#include "animation.hpp"
#include "coroutines.hpp"
#include "gestures.hpp"
#include "graphics.hpp"
#include "interaction.hpp"
#include "layout.hpp"
#include "named.hpp"
#include "runtime.hpp"
#include "saved_value.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>

namespace kompoz {

class ZoomableState;

// What zooming past a limit does (telephoto's OverzoomEffect): stretches a little and springs back
// (RubberBanding), goes on until the gesture ends and springs back then (NoLimits), or stops there
// (Disabled).
struct OverzoomEffect {
    int value = 1;
    static const OverzoomEffect RubberBanding, NoLimits, Disabled;
    std::string toString() const;
    friend constexpr bool operator==(OverzoomEffect, OverzoomEffect) = default;
};
inline constexpr OverzoomEffect OverzoomEffect::RubberBanding{1}, OverzoomEffect::NoLimits{2}, OverzoomEffect::Disabled{3};

// A zoom limit (telephoto's ZoomLimit): the factor, and what zooming past it does.
struct ZoomLimit {
    float factor = 1;
    OverzoomEffect overzoomEffect = OverzoomEffect::RubberBanding;
    friend bool operator==(const ZoomLimit&, const ZoomLimit&) = default;
};

// How far the content zooms (telephoto's ZoomSpec): `maximum` as a share of its own size (2: twice
// its size; of the size it is first shown at when that is already bigger), `minimum` of the size
// it is first shown at (its content scale's).
class ZoomSpec {
public:
    ZoomLimit maximum{2}, minimum{1};

    ZoomSpec() = default;
    ZoomSpec(ZoomLimit maximum, ZoomLimit minimum = ZoomLimit{1}) : maximum(maximum), minimum(minimum) {}
    ZoomSpec(float maxZoomFactor, float minZoomFactor = 1, OverzoomEffect overzoomEffect = OverzoomEffect::RubberBanding)
        : maximum{maxZoomFactor, overzoomEffect}, minimum{minZoomFactor, overzoomEffect} {}
    // ZoomSpec(maxZoomFactor = …, minZoomFactor = …, overzoomEffect = …) or (maximum = …, minimum = …).
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    explicit ZoomSpec(A&&... args);

    friend bool operator==(const ZoomSpec&, const ZoomSpec&) = default;
};

// What a dynamic zoom spec is computed from (telephoto's DynamicZoomSpecInputs, dp): the content's
// own size, its bounds at its content scale, and the viewport's less its content padding.
struct DynamicZoomSpecInputs {
    Size unscaledContentSize;
    Rect scaledContentBounds;
    Rect paddedViewportBounds;
};

// A zoom spec computed from the content's size (telephoto's DynamicZoomSpec): recommend(spec), the
// default, raises the maximum for content first shown bigger than its own size (so it still
// zooms); fixed(spec) is the spec as it is; or a function of one's own.
class DynamicZoomSpec {
public:
    static DynamicZoomSpec recommend(ZoomSpec zoomSpec);
    static DynamicZoomSpec fixed(ZoomSpec zoomSpec);
    template <class F>
        requires(std::is_invocable_r_v<ZoomSpec, F&, const DynamicZoomSpecInputs&>)
    DynamicZoomSpec(F compute) : compute_(std::move(compute)) {}

    ZoomSpec compute(const DynamicZoomSpecInputs& inputs) const { return compute_(inputs); }
    // Equal when both are recommend's or fixed's of one spec; one's own only to itself.
    friend bool operator==(const DynamicZoomSpec& a, const DynamicZoomSpec& b) {
        return a.kind_ == b.kind_ && (a.kind_ == 0 ? a.compute_.target_type() == b.compute_.target_type() && a.own_ == b.own_ : a.spec_ == b.spec_);
    }

private:
    DynamicZoomSpec() = default;
    std::function<ZoomSpec(const DynamicZoomSpecInputs&)> compute_;
    int kind_ = 0;  // 0: its own, 1: recommend, 2: fixed
    ZoomSpec spec_;
    std::shared_ptr<int> own_ = std::make_shared<int>();
};

// The gestures zoomable answers (telephoto's EnabledZoomGestures): zoom (pinch and quick zoom)
// and pan (with one finger: with two it pans as it zooms either way).
class EnabledZoomGestures {
public:
    static const EnabledZoomGestures ZoomAndPan, ZoomOnly, PanOnly, None;
    constexpr EnabledZoomGestures(bool zoom = true, bool pan = true) : flags_((zoom ? PinchToZoom | QuickZoom : 0) | (pan ? Pan : 0)) {}
    // EnabledZoomGestures(zoom = …, pan = …).
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    explicit EnabledZoomGestures(A&&... args);

    constexpr bool zoom() const { return pinchToZoom() || quickZoom(); }
    constexpr bool pan() const { return flags_ & Pan; }
    constexpr bool pinchToZoom() const { return flags_ & PinchToZoom; }
    constexpr bool quickZoom() const { return flags_ & QuickZoom; }
    constexpr EnabledZoomGestures copy(std::optional<bool> zoom = {}, std::optional<bool> pan = {}) const {
        return EnabledZoomGestures(zoom.value_or(this->zoom()), pan.value_or(this->pan()));
    }
    std::string toString() const;
    friend constexpr bool operator==(EnabledZoomGestures, EnabledZoomGestures) = default;

private:
    enum : int { PinchToZoom = 1, QuickZoom = 2, Pan = 4 };
    struct Flags {};
    constexpr EnabledZoomGestures(Flags, int flags) : flags_(flags) {}
    int flags_;
};
inline constexpr EnabledZoomGestures EnabledZoomGestures::ZoomAndPan{true, true}, EnabledZoomGestures::ZoomOnly{true, false},
    EnabledZoomGestures::PanOnly{false, true}, EnabledZoomGestures::None{false, false};

// What a double-click (a double-tap) on zoomable's content does (telephoto's
// DoubleClickToZoomListener): cycle(), the default, zooms in to maxZoomFactor (the spec's maximum
// unless given) around where it was clicked, and back out when it is (nearly) there; or a
// coroutine of one's own, given the state and where it was clicked (in the viewport).
class DoubleClickToZoomListener {
public:
    using OnDoubleClick = std::function<Task(const ZoomableState& state, Offset centroid)>;
    static DoubleClickToZoomListener cycle(std::optional<float> maxZoomFactor = {});
    // cycle(maxZoomFactor = …).
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    static DoubleClickToZoomListener cycle(A&&... args);
    template <class F>
        requires(std::is_invocable_r_v<Task, F&, const ZoomableState&, Offset>)
    DoubleClickToZoomListener(F onDoubleClick) : onDoubleClick_(std::move(onDoubleClick)) {}

    Task onDoubleClick(const ZoomableState& state, Offset centroid) const;
    // Equal when both are cycle()'s of one factor; one's own only to itself.
    friend bool operator==(const DoubleClickToZoomListener& a, const DoubleClickToZoomListener& b) {
        return a.cycle_ && b.cycle_ ? *a.cycle_ == *b.cycle_ : a.own_ == b.own_;
    }

private:
    DoubleClickToZoomListener() = default;
    OnDoubleClick onDoubleClick_;
    std::optional<std::optional<float>> cycle_;  // cycle()'s maxZoomFactor
    std::shared_ptr<int> own_ = std::make_shared<int>();
};

// Keys and the mouse wheel as zoom and pan (telephoto's HardwareShortcutDetector): Default's, or
// one's own detectKey and detectScroll.
struct HardwareShortcutDetector {
    struct ShortcutEvent {
        enum class ZoomDirection { In, Out };
        enum class PanDirection { Up, Down, Left, Right };
        static constexpr float DefaultZoomFactor = 0.2f;
        static constexpr float DefaultPanOffset = 50;  // dp
        // Zoom in or out by 1 ± zoomFactor, around `centroid` (unspecified: the viewport's center).
        struct Zoom {
            ZoomDirection direction = ZoomDirection::In;
            float zoomFactor = DefaultZoomFactor;
            Offset centroid = Offset::Unspecified;
            friend bool operator==(const Zoom&, const Zoom&) = default;
        };
        // Pan by panOffset (dp) that way.
        struct Pan {
            PanDirection direction = PanDirection::Up;
            float panOffset = DefaultPanOffset;
            friend bool operator==(const Pan&, const Pan&) = default;
        };
        std::variant<Zoom, Pan> event;
        ShortcutEvent(Zoom zoom) : event(zoom) {}
        ShortcutEvent(Pan pan) : event(pan) {}
        friend bool operator==(const ShortcutEvent&, const ShortcutEvent&) = default;
    };
    std::function<std::optional<ShortcutEvent>(const KeyEvent&)> detectKey;
    std::function<std::optional<ShortcutEvent>(const PointerEvent&)> detectScroll;

    // Ctrl (Command on macOS) and = or + zooms in, and - out (the zoom keys too); the arrows pan
    // (50 dp, ten times that with Alt); Alt and the wheel zooms around the pointer.
    static const HardwareShortcutDetector Default;
    friend bool operator==(const HardwareShortcutDetector& a, const HardwareShortcutDetector& b) {
        return a.detectKey.target_type() == b.detectKey.target_type() && a.detectScroll.target_type() == b.detectScroll.target_type() &&
               a.id_ == b.id_;
    }
    std::shared_ptr<int> id_ = std::make_shared<int>();
};

// Whether zoomable takes keys and the wheel (telephoto's HardwareShortcutsSpec): enabled, it is
// focusable, and takes them while it has the focus.
struct HardwareShortcutsSpec {
    bool enabled = true;
    HardwareShortcutDetector shortcutDetector = HardwareShortcutDetector::Default;
    static const HardwareShortcutsSpec Disabled;
    friend bool operator==(const HardwareShortcutsSpec&, const HardwareShortcutsSpec&) = default;
};

// Where the content is in zoomable's layout, unscaled (telephoto's ZoomableContentLocation): what
// is zoomed and kept within the bounds. SameAsLayoutBounds (the default): all of the layout;
// Unspecified: not known yet (the content is hidden until it is). An image: drawn by an Image
// with contentScale = ContentScale.Inside (and Alignment.Center), its location
// scaledInsideAndCenterAligned(painter.intrinsicSize); the state's contentScale scales it up.
class ZoomableContentLocation {
public:
    static const ZoomableContentLocation Unspecified, SameAsLayoutBounds;
    // Of content of that size scaled as Inside (Fit for unscaledAndTopLeftAligned: None) and
    // aligned. No size: Unspecified; one without width or height (a painter without an intrinsic
    // size: Size.Zero here): SameAsLayoutBounds.
    static ZoomableContentLocation scaledInsideAndCenterAligned(std::optional<Size> size);
    static ZoomableContentLocation unscaledAndTopLeftAligned(std::optional<Size> size);
    // One of one's own: where it is in a layout of that size.
    template <class F>
        requires(std::is_invocable_r_v<Rect, F&, Size, LayoutDirection>)
    ZoomableContentLocation(F location) : kind_(Kind::Custom), location_(std::move(location)) {}

    bool isUnspecified() const { return kind_ == Kind::Unspecified; }
    Rect location(Size layoutSize, LayoutDirection direction) const;
    friend bool operator==(const ZoomableContentLocation& a, const ZoomableContentLocation& b) {
        if (a.kind_ != b.kind_) return false;
        if (a.kind_ == Kind::Custom) return a.own_ == b.own_;
        return a.size_ == b.size_ && a.scale_ == b.scale_;
    }

private:
    enum class Kind { Unspecified, SameAsLayoutBounds, Relative, Custom };
    explicit ZoomableContentLocation(Kind kind) : kind_(kind) {}
    Kind kind_ = Kind::Unspecified;
    Size size_;
    ContentScale scale_ = ContentScale::Inside;
    std::function<Rect(Size, LayoutDirection)> location_;
    std::shared_ptr<int> own_ = std::make_shared<int>();
};

// How the content is drawn, zoomed and panned (telephoto's ZoomableContentTransformation): scaled
// by `scale` about transformOrigin (its top left) and moved by `offset`; unspecified (scale 0,
// hidden) until the content's size and location are known.
struct ZoomableContentTransformation {
    // The scale the content was first shown at (its content scale's), and the user's zoom over it.
    struct ScaleMetadata {
        ScaleFactor initialScale{0, 0};
        float userZoom = 0;
        friend bool operator==(const ScaleMetadata&, const ScaleMetadata&) = default;
    };
    bool isSpecified = false;
    ScaleFactor scale{0, 0};
    ScaleMetadata scaleMetadata;
    float rotationZ = 0;
    Offset offset;
    Offset transformOrigin{0, 0};  // (fraction of the size)
    std::optional<Offset> centroid;  // the last gesture's, in the viewport
    bool isUnspecified() const { return !isSpecified; }
    friend bool operator==(const ZoomableContentTransformation&, const ZoomableContentTransformation&) = default;
};

// rememberZoomableState's (telephoto's ZoomableState). Copies share it. Read while composing (or
// drawing), what it gives is observed.
class ZoomableState {
public:
    // The defaults of its animations: zooms and pans spring (StiffnessMediumLow), settling springs.
    static AnimationSpec DefaultZoomAnimationSpec();
    static AnimationSpec DefaultPanAnimationSpec();
    static AnimationSpec DefaultSettleAnimationSpec();

    ZoomableContentTransformation contentTransformation() const;
    bool autoApplyTransformations() const;
    void setAutoApplyTransformations(bool apply) const;
    // How the content is scaled to the viewport (Fit), and where it goes in it (Center): the
    // zoom's base (the single source of it: an Image within draws Inside and centered).
    ContentScale contentScale() const;
    void setContentScale(ContentScale scale) const;
    Alignment contentAlignment() const;
    void setContentAlignment(Alignment alignment) const;
    // Room around the content within the viewport (clipped there; Modifier.padding would move the
    // viewport instead).
    PaddingValues contentPadding() const;
    void setContentPadding(PaddingValues padding) const;
    // How far in it is zoomed, from its minimum (0) to its maximum (1); nothing until it is known.
    std::optional<float> zoomFraction() const;
    ZoomSpec zoomSpec() const;  // (the dynamic spec's, as computed for the content)
    bool isAnimationRunning() const;
    void setContentLocation(ZoomableContentLocation location) const;

    // Coroutines that end when the animation does (snap(): at once); a gesture, or another of
    // them, cancels them. zoomBy multiplies the zoom by zoomFactor, zoomTo sets it (as a share of
    // the content's own size), both within the spec's limits, around `centroid` in the viewport
    // (unspecified: its center); panBy pans by `offset`; resetZoom zooms out to the minimum.
    Task resetZoom(AnimationSpec animationSpec = DefaultZoomAnimationSpec()) const;
    Task zoomBy(float zoomFactor, Offset centroid = Offset::Unspecified, AnimationSpec animationSpec = DefaultZoomAnimationSpec()) const;
    Task zoomTo(float zoomFactor, Offset centroid = Offset::Unspecified, AnimationSpec animationSpec = DefaultZoomAnimationSpec()) const;
    Task panBy(Offset offset, AnimationSpec animationSpec = DefaultPanAnimationSpec()) const;
    // By name: zoomBy(zoomFactor = …, centroid = …, animationSpec = …), zoomTo(…), panBy(offset = …, animationSpec = …),
    // resetZoom(animationSpec = …).
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    Task zoomBy(A&&... args) const;
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    Task zoomTo(A&&... args) const;
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    Task panBy(A&&... args) const;
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    Task resetZoom(A&&... args) const;

    friend bool operator==(const ZoomableState& a, const ZoomableState& b) { return a.data_ == b.data_; }
    struct Data;
    std::shared_ptr<Data> data_;
};

template <>
struct Saver<ZoomableState> {
    static SavedValue save(const ZoomableState& state);
    static std::optional<ZoomableState> restore(const SavedValue& saved);
};

// A zoomable state, saved with rememberSaveable's (its zoom and pan, and whether it applies them).
ZoomableState rememberZoomableState(ZoomSpec zoomSpec = ZoomSpec(2.f), bool autoApplyTransformations = true,
                                    HardwareShortcutsSpec hardwareShortcutsSpec = {}, CallSite site = CallSite::current());
ZoomableState rememberZoomableState(DynamicZoomSpec zoomSpec, bool autoApplyTransformations = true,
                                    HardwareShortcutsSpec hardwareShortcutsSpec = {}, CallSite site = CallSite::current());
// rememberZoomableState(zoomSpec = …, autoApplyTransformations = …, hardwareShortcutsSpec = …).
template <class... A>
    requires(detail::anyNamedArgument<A...>)
ZoomableState rememberZoomableState(A&&... args);

// Modifier::zoomable's.
struct ZoomableOptions {
    EnabledZoomGestures gestures = EnabledZoomGestures::ZoomAndPan;
    std::function<void(Offset clickedAt)> onClick, onLongClick;  // (in the viewport)
    std::optional<DoubleClickToZoomListener> onDoubleClick = DoubleClickToZoomListener::cycle();
    bool clipToBounds = true;
    std::optional<MutableInteractionSource> interactionSource;
};

// ---- by name ----

template <class... A>
    requires(detail::anyNamedArgument<A...>)
ZoomSpec::ZoomSpec(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::MaxZoomFactor, n::MinZoomFactor, n::OverzoomEffect, n::Maximum, n::Minimum>;
    static_assert(P::check<A...>());
    static_assert(!(P::template given<n::Maximum, A...>() || P::template given<n::Minimum, A...>()) ||
                      !(P::template given<n::MaxZoomFactor, A...>() || P::template given<n::MinZoomFactor, A...>() ||
                        P::template given<n::OverzoomEffect, A...>()),
                  "ZoomSpec takes maximum and minimum, or the factors and an overzoomEffect");
    OverzoomEffect effect = P::get<n::OverzoomEffect>(OverzoomEffect::RubberBanding, args...);
    maximum = P::get<n::Maximum>(ZoomLimit{float(P::get<n::MaxZoomFactor>(2.f, args...)), effect}, args...);
    minimum = P::get<n::Minimum>(ZoomLimit{float(P::get<n::MinZoomFactor>(1.f, args...)), effect}, args...);
}

template <class... A>
    requires(detail::anyNamedArgument<A...>)
EnabledZoomGestures::EnabledZoomGestures(A&&... args) : EnabledZoomGestures() {
    namespace n = detail::names;
    using P = detail::Params<n::Zoom, n::Pan>;
    static_assert(P::check<A...>());
    *this = EnabledZoomGestures(bool(P::get<n::Zoom>(true, args...)), bool(P::get<n::Pan>(true, args...)));
}

template <class... A>
    requires(detail::anyNamedArgument<A...>)
DoubleClickToZoomListener DoubleClickToZoomListener::cycle(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::MaxZoomFactor>;
    static_assert(P::check<A...>());
    std::optional<float> factor;
    if constexpr (P::given<n::MaxZoomFactor, A...>()) {
        auto&& f = P::arg<n::MaxZoomFactor>(args...);
        if constexpr (!requires { std::remove_cvref_t<decltype(f)>::kompozNull; }) factor = float(f);
    }
    return cycle(factor);
}

template <class... A>
    requires(detail::anyNamedArgument<A...>)
Task ZoomableState::zoomBy(A&&... args) const {
    namespace n = detail::names;
    using P = detail::Params<n::ZoomFactor, n::Centroid, n::AnimationSpec>;
    static_assert(P::check<A...>());
    return zoomBy(float(P::arg<n::ZoomFactor>(args...)), Offset(P::get<n::Centroid>(Offset::Unspecified, args...)),
                  P::get<n::AnimationSpec>(DefaultZoomAnimationSpec(), args...));
}
template <class... A>
    requires(detail::anyNamedArgument<A...>)
Task ZoomableState::zoomTo(A&&... args) const {
    namespace n = detail::names;
    using P = detail::Params<n::ZoomFactor, n::Centroid, n::AnimationSpec>;
    static_assert(P::check<A...>());
    return zoomTo(float(P::arg<n::ZoomFactor>(args...)), Offset(P::get<n::Centroid>(Offset::Unspecified, args...)),
                  P::get<n::AnimationSpec>(DefaultZoomAnimationSpec(), args...));
}
template <class... A>
    requires(detail::anyNamedArgument<A...>)
Task ZoomableState::panBy(A&&... args) const {
    namespace n = detail::names;
    using P = detail::Params<n::Offset, n::AnimationSpec>;
    static_assert(P::check<A...>());
    return panBy(Offset(P::arg<n::Offset>(args...)), P::get<n::AnimationSpec>(DefaultPanAnimationSpec(), args...));
}
template <class... A>
    requires(detail::anyNamedArgument<A...>)
Task ZoomableState::resetZoom(A&&... args) const {
    namespace n = detail::names;
    using P = detail::Params<n::AnimationSpec>;
    static_assert(P::check<A...>());
    return resetZoom(P::get<n::AnimationSpec>(DefaultZoomAnimationSpec(), args...));
}

template <class... A>
    requires(detail::anyNamedArgument<A...>)
ZoomableState rememberZoomableState(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::ZoomSpec, n::AutoApplyTransformations, n::HardwareShortcutsSpec>;
    static_assert(P::check<A...>());
    bool apply = P::get<n::AutoApplyTransformations>(true, args...);
    HardwareShortcutsSpec shortcuts = P::get<n::HardwareShortcutsSpec>(HardwareShortcutsSpec{}, args...);
    if constexpr (P::given<n::ZoomSpec, A...>()) return rememberZoomableState(P::arg<n::ZoomSpec>(args...), apply, shortcuts);
    else return rememberZoomableState(ZoomSpec(2.f), apply, shortcuts);
}

template <class... A>
    requires(detail::anyNamedArgument<A...>)
Modifier Modifier::zoomable(A&&... args) const {
    namespace n = detail::names;
    using P = detail::Params<n::State, n::Gestures, n::OnClick, n::OnLongClick, n::OnDoubleClick, n::ClipToBounds, n::InteractionSource, n::Enabled>;
    static_assert(P::check<A...>());
    ZoomableOptions o;
    if constexpr (P::given<n::Enabled, A...>())  // (telephoto's deprecated enabled = …)
        o.gestures = P::arg<n::Enabled>(args...) ? EnabledZoomGestures::ZoomAndPan : EnabledZoomGestures::None;
    P::set<n::Gestures>(o.gestures, args...);
    auto optionalCallback = [](auto&& f, std::function<void(Offset)>& to) {
        if constexpr (!requires { std::remove_cvref_t<decltype(f)>::kompozNull; }) to = f;
    };
    if constexpr (P::given<n::OnClick, A...>()) optionalCallback(P::arg<n::OnClick>(args...), o.onClick);
    if constexpr (P::given<n::OnLongClick, A...>()) optionalCallback(P::arg<n::OnLongClick>(args...), o.onLongClick);
    if constexpr (P::given<n::OnDoubleClick, A...>()) {
        auto&& d = P::arg<n::OnDoubleClick>(args...);
        if constexpr (requires { std::remove_cvref_t<decltype(d)>::kompozNull; }) o.onDoubleClick.reset();
        else o.onDoubleClick = DoubleClickToZoomListener(d);
    }
    P::set<n::ClipToBounds>(o.clipToBounds, args...);
    if constexpr (P::given<n::InteractionSource, A...>()) {
        auto&& s = P::arg<n::InteractionSource>(args...);
        if constexpr (!requires { std::remove_cvref_t<decltype(s)>::kompozNull; }) o.interactionSource = MutableInteractionSource(s);
    }
    return zoomable(ZoomableState(P::arg<n::State>(args...)), o);
}

} // namespace kompoz

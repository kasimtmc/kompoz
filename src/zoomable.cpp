// Zooming and panning content: telephoto's Modifier.zoomable (zoomable.hpp).

#include <kompoz/platform.hpp>
#include <kompoz/zoomable.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kompoz {

// ---- Specs ---------------------------------------------------------------------------------

std::string OverzoomEffect::toString() const {
    switch (value) {
    case 1: return "OverzoomEffect.RubberBanding";
    case 2: return "OverzoomEffect.NoLimits";
    case 3: return "OverzoomEffect.Disabled";
    }
    return "OverzoomEffect(" + std::to_string(value) + ")";
}

std::string EnabledZoomGestures::toString() const {
    return std::string("EnabledZoomGestures(zoom=") + (zoom() ? "true" : "false") + ", pan=" + (pan() ? "true" : "false") + ")";
}

namespace {

float maxScale(ScaleFactor s) { return std::max(s.scaleX, s.scaleY); }
ScaleFactor times(ScaleFactor s, float k) { return {s.scaleX * k, s.scaleY * k}; }
Offset times(Offset o, ScaleFactor s) { return {o.x * s.scaleX, o.y * s.scaleY}; }
Offset div(Offset o, ScaleFactor s) { return {o.x / s.scaleX, o.y / s.scaleY}; }
Size times(Size z, ScaleFactor s) { return {z.width * s.scaleX, z.height * s.scaleY}; }
bool finite(Offset o) { return std::isfinite(o.x) && std::isfinite(o.y); }

// An alignment's offset for content in a space, the start side mirrored right to left (Compose's
// BiasAlignment.align); `absolute`: left stays left (AbsoluteAlignment).
Offset aligned(Alignment a, Size content, Size space, LayoutDirection direction, bool absolute = false) {
    if (direction == LayoutDirection::Rtl && !absolute) a.horizontal = -a.horizontal;
    return a.align(content, space);
}

} // namespace

DynamicZoomSpec DynamicZoomSpec::recommend(ZoomSpec zoomSpec) {
    DynamicZoomSpec d;
    d.kind_ = 1;
    d.spec_ = zoomSpec;
    // Content first shown bigger than its own size (its content scale's) would already be past
    // the maximum: the maximum is moved up by as much, the viewport its new base (telephoto #45).
    d.compute_ = [zoomSpec](const DynamicZoomSpecInputs& inputs) {
        float initialScale = std::max(inputs.scaledContentBounds.width, inputs.scaledContentBounds.height) /
                             std::max(inputs.unscaledContentSize.width, inputs.unscaledContentSize.height);
        if (!(initialScale > 1)) return zoomSpec;
        ZoomSpec spec = zoomSpec;
        spec.maximum.factor *= initialScale;
        return spec;
    };
    return d;
}

DynamicZoomSpec DynamicZoomSpec::fixed(ZoomSpec zoomSpec) {
    DynamicZoomSpec d;
    d.kind_ = 2;
    d.spec_ = zoomSpec;
    d.compute_ = [zoomSpec](const DynamicZoomSpecInputs&) { return zoomSpec; };
    return d;
}

const HardwareShortcutDetector HardwareShortcutDetector::Default = [] {
    using E = ShortcutEvent;
    HardwareShortcutDetector d;
    // (Kompoz's Ctrl is Command on macOS: telephoto's Meta on the desktop, Ctrl on phones. Its =
    // is Android's key of = and +; here keys come by what they type, so + is taken too.)
    d.detectKey = [](const KeyEvent& event) -> std::optional<E> {
        bool ctrl = event.isCtrlPressed();
        if (event.key == Key::ZoomIn || (ctrl && (event.key == Key::Equals || event.key == Key::Plus))) return E(E::Zoom{E::ZoomDirection::In});
        if (event.key == Key::ZoomOut || (ctrl && event.key == Key::Minus)) return E(E::Zoom{E::ZoomDirection::Out});
        std::optional<E::PanDirection> direction;
        switch (event.key) {
        case Key::Up: direction = E::PanDirection::Up; break;
        case Key::Down: direction = E::PanDirection::Down; break;
        case Key::Left: direction = E::PanDirection::Left; break;
        case Key::Right: direction = E::PanDirection::Right; break;
        default: return std::nullopt;
        }
        return E(E::Pan{*direction, E::DefaultPanOffset * (event.isAltPressed() ? 10.f : 1.f)});
    };
    // Alt and the wheel (telephoto leaves the wheel alone without it, for scrolling).
    d.detectScroll = [](const PointerEvent& event) -> std::optional<E> {
        if (!event.keyboardModifiers.isAltPressed()) return std::nullopt;
        float scrollY = 0;
        Offset centroid;
        float weight = 0;
        for (const PointerInputChange& c : event.changes) {
            scrollY += c.scrollDelta.y;
            centroid = centroid + c.position;
            ++weight;
        }
        if (scrollY == 0) return std::nullopt;
        return E(E::Zoom{scrollY < 0 ? E::ZoomDirection::In : E::ZoomDirection::Out, E::DefaultZoomFactor / 2 * std::abs(scrollY),
                         weight > 0 ? centroid / weight : Offset::Unspecified});
    };
    return d;
}();
const HardwareShortcutsSpec HardwareShortcutsSpec::Disabled{.enabled = false};

// ---- Content location ----------------------------------------------------------------------

const ZoomableContentLocation ZoomableContentLocation::Unspecified{Kind::Unspecified};
const ZoomableContentLocation ZoomableContentLocation::SameAsLayoutBounds{Kind::SameAsLayoutBounds};

namespace {
bool hasArea(Size s) { return std::isfinite(s.width) && std::isfinite(s.height) && s.width > 0 && s.height > 0; }
} // namespace

ZoomableContentLocation ZoomableContentLocation::scaledInsideAndCenterAligned(std::optional<Size> size) {
    if (!size) return Unspecified;
    if (!hasArea(*size)) return SameAsLayoutBounds;
    ZoomableContentLocation l(Kind::Relative);
    l.size_ = *size;
    l.scale_ = ContentScale::Inside;
    return l;
}

ZoomableContentLocation ZoomableContentLocation::unscaledAndTopLeftAligned(std::optional<Size> size) {
    if (!size) return Unspecified;
    if (!hasArea(*size)) return SameAsLayoutBounds;
    ZoomableContentLocation l(Kind::Relative);
    l.size_ = *size;
    l.scale_ = ContentScale::None;
    return l;
}

Rect ZoomableContentLocation::location(Size layoutSize, LayoutDirection direction) const {
    switch (kind_) {
    case Kind::Unspecified: return {0, 0, 0, 0};
    case Kind::SameAsLayoutBounds: return {0, 0, layoutSize.width, layoutSize.height};
    case Kind::Custom: return location_(layoutSize, direction);
    case Kind::Relative: break;
    }
    Size scaled = times(size_, computeScaleFactor(scale_, size_, layoutSize));
    bool topLeft = scale_ == ContentScale::None;
    Offset at = aligned(topLeft ? Alignment::TopStart : Alignment::Center, scaled, layoutSize, direction, topLeft);
    return {at.x, at.y, scaled.width, scaled.height};
}

// ---- The state -----------------------------------------------------------------------------

namespace {

constexpr float ZoomDeltaEpsilon = 0.001f;
enum Priority { NoMutation = -1, DefaultPriority = 0, UserInput = 1 };  // (Compose's MutatePriority, as telephoto uses them)

// The user's zoom and pan (telephoto's GestureState): over the base the content scale and
// alignment give, the offset in the content's space (drawn at -offset * zoom).
struct GestureState {
    Offset userOffset;
    float userZoom = 1;
    Offset lastCentroid;  // in the viewport
};

// What the gesture state is applied to (telephoto's GestureStateInputs).
struct Inputs {
    Size viewportSize;
    Rect paddedViewportBounds;
    ScaleFactor baseZoom;
    Offset baseOffset;
    Rect unscaledContentBounds;
    Alignment contentAlignment;
    LayoutDirection layoutDirection = LayoutDirection::Ltr;
    ZoomSpec zoomSpec;
};

// The gesture state as a function of the inputs, so that it follows them (a new viewport size, a
// new content location) as telephoto's GestureStateCalculator does. Equal only to itself.
struct GestureCalculator {
    std::function<GestureState(const Inputs&)> calculate;
    uint64_t serial = 0;
    friend bool operator==(const GestureCalculator& a, const GestureCalculator& b) { return a.serial == b.serial; }
};

// A user zoom's limits (telephoto's ZoomRange and AbsoluteZoomFactor).
float minUserZoom(const ZoomSpec& spec) { return spec.minimum.factor; }
float maxUserZoom(const ZoomSpec& spec, ScaleFactor base) {
    float b = maxScale(base);
    return std::max(spec.maximum.factor, spec.minimum.factor * b) / b;
}
float coerceUserZoom(float userZoom, const ZoomSpec& spec, ScaleFactor base, float leewayMin = 0, float leewayMax = 0) {
    float lo = minUserZoom(spec) * (1 - leewayMin), hi = maxUserZoom(spec, base) * (1 + leewayMax);
    return std::clamp(userZoom, lo, std::max(lo, hi));
}
bool isAtMinZoom(float userZoom, const ZoomSpec& spec, ScaleFactor base) { return maxScale(base) * (userZoom - minUserZoom(spec)) < ZoomDeltaEpsilon; }
bool isAtMaxZoom(float userZoom, const ZoomSpec& spec, ScaleFactor base) {
    return maxScale(base) * (maxUserZoom(spec, base) - userZoom) < ZoomDeltaEpsilon;
}

// A rect's top left moved so that it stays over the viewport: panned within it when bigger, at the
// alignment when smaller (telephoto's calculateTopLeftToOverlapWith).
Offset topLeftToOverlapWith(Rect r, Rect viewport, Alignment alignment, LayoutDirection direction) {
    Offset a = aligned(alignment, {r.width, r.height}, {viewport.width, viewport.height}, direction);
    return {r.width > viewport.width ? std::clamp(r.x, viewport.right() - r.width, viewport.x) : viewport.x + a.x,
            r.height > viewport.height ? std::clamp(r.y, viewport.bottom() - r.height, viewport.y) : viewport.y + a.y};
}

// The final offset (base + user's) kept so that the content at that zoom covers the viewport.
Offset coerceWithinContentBounds(Offset finalOffset, ScaleFactor zoom, const Inputs& in) {
    const Rect& content = in.unscaledContentBounds;
    Offset scaledTopLeft = times(Offset{content.x, content.y}, zoom);
    ScaleFactor negative{-zoom.scaleX, -zoom.scaleY};
    Offset drawnAt = times(finalOffset, negative) + scaledTopLeft;
    Size drawnSize = times(Size{content.width, content.height}, zoom);
    Offset kept = topLeftToOverlapWith({drawnAt.x, drawnAt.y, drawnSize.width, drawnSize.height}, in.paddedViewportBounds, in.contentAlignment,
                                       in.layoutDirection);
    return div(kept - scaledTopLeft, negative);
}

// The offset moved so that the centroid stays where it is on screen through the zoom, and panned.
Offset retainCentroidPositionAfterZoom(Offset finalOffset, Offset centroid, Offset panDelta, ScaleFactor oldZoom, ScaleFactor newZoom) {
    return (finalOffset + div(centroid, oldZoom)) - (div(centroid, newZoom) + div(panDelta, oldZoom));
}

GestureState initialGestureState(const Inputs& in) {
    float zoom = coerceUserZoom(1, in.zoomSpec, in.baseZoom);
    Offset offset = coerceWithinContentBounds(in.baseOffset, times(in.baseZoom, zoom), in) - in.baseOffset;
    return {offset, zoom, {in.viewportSize.width / 2, in.viewportSize.height / 2}};
}

// What a saved state holds (telephoto's SavedGestureState): the gesture state, and where the
// viewport's center was in the content (to keep it there in a viewport of another size).
struct SavedGesture {
    Offset userOffset, centroid;
    float userZoom = 1;
    std::optional<Size> viewportSize;
    Offset contentOffsetAtViewportCenter;
    ScaleFactor finalZoom;
};

GestureState restoreGesture(const SavedGesture& saved, const Inputs& in) {
    bool wasEmpty = saved.userOffset == Offset{} && saved.userZoom - 1 < ZoomDeltaEpsilon;
    if (wasEmpty || !saved.viewportSize || *saved.viewportSize == in.viewportSize) return {saved.userOffset, saved.userZoom, saved.centroid};
    // Another viewport (a rotation, a resized window): the same zoom, the content point that was at
    // the center back there (telephoto's GestureStateAdjuster).
    float userZoom = maxScale(saved.finalZoom) / maxScale(in.baseZoom);
    ScaleFactor zoom = times(in.baseZoom, userZoom);
    Offset center{in.viewportSize.width / 2, in.viewportSize.height / 2};
    Offset proposed = div(times(saved.contentOffsetAtViewportCenter, zoom) - center, zoom);
    return {coerceWithinContentBounds(proposed, zoom, in) - in.baseOffset, userZoom, center};
}

} // namespace

struct ZoomableState::Data {
    MutableState<bool> autoApplyTransformations{true};
    MutableState<ContentScale> contentScale{ContentScale::Fit};
    MutableState<Alignment> contentAlignment{Alignment::Center};
    MutableState<PaddingValues> contentPadding{PaddingValues{}};
    MutableState<bool> animationRunning{false};
    MutableState<LayoutDirection> layoutDirection{LayoutDirection::Ltr};
    MutableState<ZoomableContentLocation> contentLocation{ZoomableContentLocation::SameAsLayoutBounds};
    MutableState<std::optional<Size>> viewportSize{std::nullopt};
    MutableState<DynamicZoomSpec> dynamicZoomSpec{DynamicZoomSpec::recommend(ZoomSpec())};
    MutableState<HardwareShortcutsSpec> hardwareShortcutsSpec{HardwareShortcutsSpec{}};
    MutableState<GestureCalculator> gesture{GestureCalculator{}};
    uint64_t serial = 0;
    float density = 1;  // (px per dp: quick zoom's speed is telephoto's per px)

    // The running transformation (telephoto's MutatorMutex over TransformableState): a new one
    // of at least its priority takes over, the old one stops at its next step.
    uint64_t generation = 0;
    int running = NoMutation;

    uint64_t begin(int priority) {
        if (running > priority) return 0;  // (refused)
        running = priority;
        animationRunning.set(false);  // (what ran is cancelled)
        return ++generation;
    }
    bool current(uint64_t g) const { return g != 0 && g == generation; }
    void end(uint64_t g) {
        if (!current(g)) return;
        running = NoMutation;
        animationRunning.set(false);
    }
    // Stops what runs at `priority` or lower (telephoto's stopTransformation).
    void stop(int priority) {
        if (running == NoMutation || running > priority) return;
        ++generation;
        running = NoMutation;
        animationRunning.set(false);
    }

    void setGesture(std::function<GestureState(const Inputs&)> f) { gesture.set({std::move(f), ++serial}); }

    // The inputs as they are now (none until the viewport and the content are known).
    std::optional<Inputs> inputs() const {
        std::optional<Size> viewport = viewportSize.get();
        const ZoomableContentLocation& location = contentLocation.get();
        if (!viewport || !hasArea(*viewport) || location.isUnspecified()) return std::nullopt;
        LayoutDirection direction = layoutDirection.get();
        Rect content = location.location(*viewport, direction);
        if (!hasArea({content.width, content.height})) return std::nullopt;
        const PaddingValues& padding = contentPadding.get();
        bool rtl = direction == LayoutDirection::Rtl;
        float left = rtl ? padding.calculateEndPadding() : padding.calculateStartPadding();
        float right = rtl ? padding.calculateStartPadding() : padding.calculateEndPadding();
        float top = padding.calculateTopPadding(), bottom = padding.calculateBottomPadding();
        Rect padded{left, top, viewport->width - left - right, viewport->height - top - bottom};
        Size room{padded.width > 0 ? padded.width : viewport->width, padded.height > 0 ? padded.height : viewport->height};
        ScaleFactor base = computeScaleFactor(contentScale.get(), {content.width, content.height}, room);
        if (!(maxScale(base) > 0) || !std::isfinite(maxScale(base))) return std::nullopt;
        Alignment alignment = contentAlignment.get();
        Offset alignedAt = Offset{padded.x, padded.y} + aligned(alignment, times(Size{content.width, content.height}, base),
                                                                {padded.width, padded.height}, direction);
        Offset baseOffset = Offset{content.x, content.y} + div(-alignedAt, base);
        Rect scaledBounds{content.x * base.scaleX + baseOffset.x, content.y * base.scaleY + baseOffset.y, content.width * base.scaleX,
                          content.height * base.scaleY};
        ZoomSpec spec = dynamicZoomSpec.get().compute({{content.width, content.height}, scaledBounds, padded});
        return Inputs{*viewport, padded, base, baseOffset, content, alignment, direction, spec};
    }

    GestureState gestureOf(const Inputs& in) const {
        const GestureCalculator& c = gesture.get();
        return c.calculate ? c.calculate(in) : initialGestureState(in);
    }
    std::optional<GestureState> gestureNow() const {
        auto in = inputs();
        if (!in) return std::nullopt;
        return gestureOf(*in);
    }

    // A step of a gesture or an animation (telephoto's onTransformation): zoomed around the
    // centroid (past a limit as its overzoom effect says) and panned, kept within the bounds.
    void transformBy(float zoomDelta, Offset panDelta, Offset centroid) {
        if (!std::isfinite(zoomDelta) || !finite(panDelta) || !finite(centroid)) return;
        auto last = gestureNow();
        if (!last) return;
        GestureState previous = *last;
        setGesture([previous, zoomDelta, panDelta, centroid](const Inputs& in) {
            const ZoomSpec& spec = in.zoomSpec;
            float oldZoom = previous.userZoom;
            bool zoomingIn = zoomDelta > 1, zoomingOut = zoomDelta < 1;
            bool atMax = isAtMaxZoom(oldZoom, spec, in.baseZoom), atMin = isAtMinZoom(oldZoom, spec, in.baseZoom);
            float delta = zoomDelta;
            auto adjust = [](OverzoomEffect effect, float d) {
                if (effect == OverzoomEffect::RubberBanding) return d > 1 ? 1 + d / 250 : 1 - d / 250;
                if (effect == OverzoomEffect::Disabled) return 1.f;
                return d;
            };
            if (zoomingIn && atMax) delta = adjust(spec.maximum.overzoomEffect, delta);
            else if (zoomingOut && atMin) delta = adjust(spec.minimum.overzoomEffect, delta);
            float newZoom = oldZoom * delta;
            // Overzooms stop a little past the limit.
            if ((atMax && spec.maximum.overzoomEffect != OverzoomEffect::NoLimits) || (atMin && spec.minimum.overzoomEffect != OverzoomEffect::NoLimits))
                newZoom = coerceUserZoom(newZoom, spec, in.baseZoom, 0.1f, 0.4f);
            if (!(newZoom > 0) || !std::isfinite(newZoom)) return previous;
            ScaleFactor oldFinal = times(in.baseZoom, oldZoom), newFinal = times(in.baseZoom, newZoom);
            Offset offset = retainCentroidPositionAfterZoom(in.baseOffset + previous.userOffset, centroid, panDelta, oldFinal, newFinal);
            offset = coerceWithinContentBounds(offset, newFinal, in);
            return GestureState{offset - in.baseOffset, newZoom, centroid};
        });
    }

    // Whether a pan would move the content (else a pager around it may have the drag).
    bool canConsumePanChange(Offset panDelta) const {
        auto in = inputs();
        if (!in) return false;
        GestureState g = gestureOf(*in);
        ScaleFactor zoom = times(in->baseZoom, g.userZoom);
        Offset panWithZoom = div(panDelta, zoom);
        Offset target = in->baseOffset + g.userOffset - panWithZoom;
        Offset within = coerceWithinContentBounds(target, zoom, *in);
        Offset consumed = panWithZoom - (within - target);
        bool horizontal = std::abs(panWithZoom.x) > std::abs(panWithZoom.y);
        return (horizontal ? std::abs(consumed.x) : std::abs(consumed.y)) > ZoomDeltaEpsilon;
    }

    enum class Boundary { WithinBounds, OverZoomed, UnderZoomed };
    Boundary overzoomBoundary() const {
        auto in = inputs();
        if (!in) return Boundary::WithinBounds;
        float zoom = gestureOf(*in).userZoom, within = coerceUserZoom(zoom, in->zoomSpec, in->baseZoom);
        return zoom > within ? Boundary::OverZoomed : zoom < within ? Boundary::UnderZoomed : Boundary::WithinBounds;
    }

    ZoomableContentTransformation transformation() const {
        auto in = inputs();
        if (!in) return {};
        GestureState g = gestureOf(*in);
        ScaleFactor zoom = times(in->baseZoom, g.userZoom);
        Offset offset = -times(in->baseOffset + g.userOffset, zoom);
        if (offset.x == 0) offset.x = 0;  // (no -0: `offset == Offset.Zero` checks hold)
        if (offset.y == 0) offset.y = 0;
        return {.isSpecified = true, .scale = zoom, .scaleMetadata = {in->baseZoom, g.userZoom}, .offset = offset, .centroid = g.lastCentroid};
    }
};

namespace {

using Data = ZoomableState::Data;

Task untilReady(std::shared_ptr<Data> d) {
    while (!d->inputs()) co_await awaitFrame();
}

// Runs `spec` from `start` to `target`, giving each frame's value, while generation `g` is the
// running one; a spring settles within `threshold` (telephoto's minimal visibility threshold).
Task animateValue(std::shared_ptr<Data> d, uint64_t g, float start, float target, AnimationSpec spec, float threshold,
                  std::function<void(float)> onValue) {
    if (spec.kind == AnimationSpec::Kind::Snap && spec.delayMillis <= 0) {
        if (d->current(g)) onValue(target);
        co_return;
    }
    int64_t t0 = -1;
    while (true) {
        int64_t now = co_await awaitFrame();
        if (!d->current(g)) co_return;
        if (t0 < 0) t0 = now;
        float ms = float(now - t0) / 1e6f;
        bool finished = false;
        float value;
        if (spec.kind == AnimationSpec::Kind::Spring && spec.delayMillis <= 0) {
            float x = 0, v = 0;
            finished = spec.springMotion(ms, start - target, 0, x, v, threshold);
            value = finished ? target : target + x;
        } else {
            value = spec.valueAt(ms, start, target, finished);
        }
        onValue(value);
        if (finished) co_return;
    }
}

// telephoto's zoomTo: the zoom and what the UI sees of the offset (-offset * zoom) interpolated
// together, so the content moves straight to where it ends.
Task zoomToImpl(std::shared_ptr<Data> d, float zoomFactor, Offset centroid, AnimationSpec spec) {
    if (!(zoomFactor > 0)) co_return;
    co_await untilReady(d);
    Inputs in = *d->inputs();
    float targetZoom = coerceUserZoom(zoomFactor / maxScale(in.baseZoom), in.zoomSpec, in.baseZoom);  // (no overzoom)
    Offset at = centroid.isSpecified() ? centroid : Offset{in.viewportSize.width / 2, in.viewportSize.height / 2};
    GestureState start = d->gestureOf(in);
    ScaleFactor startFinal = times(in.baseZoom, start.userZoom), targetFinal = times(in.baseZoom, targetZoom);
    Offset target = retainCentroidPositionAfterZoom(in.baseOffset + start.userOffset, at, {}, startFinal, targetFinal);
    target = coerceWithinContentBounds(target, targetFinal, in);
    Offset targetUser = target - in.baseOffset;
    uint64_t g = d->begin(UserInput);
    if (!g) co_return;
    d->animationRunning.set(true);
    co_await animateValue(d, g, 0, 1, spec, 0.0001f, [d, start, targetZoom, targetUser, at](float f) {
        float zoom = lerp(start.userZoom, targetZoom, f);
        Offset fromUi = -start.userOffset * start.userZoom, toUi = -targetUser * targetZoom;
        Offset user = -lerp(fromUi, toUi, f) / zoom;
        GestureState s{user, zoom, at};
        d->setGesture([s](const Inputs&) { return s; });
    });
    d->end(g);
}

// The overzoom springs back to the limit, around the last gesture's centroid.
Task settle(std::shared_ptr<Data> d) {
    auto in = d->inputs();
    if (!in) co_return;
    GestureState g0 = d->gestureOf(*in);
    float within = coerceUserZoom(g0.userZoom, in->zoomSpec, in->baseZoom);
    uint64_t g = d->begin(DefaultPriority);
    if (!g) co_return;
    d->animationRunning.set(true);
    co_await animateValue(d, g, g0.userZoom, within, ZoomableState::DefaultSettleAnimationSpec(), 0.0001f, [d, g0](float value) {
        auto now = d->gestureNow();
        if (!now) return;
        d->transformBy(now->userZoom == 0 ? 1 : value / now->userZoom, {}, g0.lastCentroid);
    });
    d->end(g);
}

// A fling: the pan goes on, slowing down as the scrollables' flings do, each axis on its own.
Task fling(std::shared_ptr<Data> d, Offset velocity) {
    if (!finite(velocity) || (velocity.x == 0 && velocity.y == 0)) co_return;
    auto g0 = d->gestureNow();
    if (!g0) co_return;
    uint64_t g = d->begin(DefaultPriority);
    if (!g) co_return;
    d->animationRunning.set(true);
    DecayAnimationSpec decay = splineBasedDecay();
    float durationX = decay.durationMillis(velocity.x), durationY = decay.durationMillis(velocity.y);
    Offset previous;
    int64_t t0 = -1;
    while (true) {
        int64_t now = co_await awaitFrame();
        if (!d->current(g)) co_return;
        if (t0 < 0) t0 = now;
        float ms = float(now - t0) / 1e6f;
        Offset value{decay.valueAt(0, velocity.x, std::min(ms, durationX)), decay.valueAt(0, velocity.y, std::min(ms, durationY))};
        d->transformBy(1, value - previous, g0->lastCentroid);
        previous = value;
        if (ms >= std::max(durationX, durationY)) break;
    }
    d->end(g);
}

} // namespace

AnimationSpec ZoomableState::DefaultZoomAnimationSpec() { return spring(Spring::DampingRatioNoBouncy, Spring::StiffnessMediumLow); }
AnimationSpec ZoomableState::DefaultPanAnimationSpec() { return spring(Spring::DampingRatioNoBouncy, Spring::StiffnessMediumLow); }
AnimationSpec ZoomableState::DefaultSettleAnimationSpec() { return spring(); }

ZoomableContentTransformation ZoomableState::contentTransformation() const { return data_->transformation(); }
bool ZoomableState::autoApplyTransformations() const { return data_->autoApplyTransformations.get(); }
void ZoomableState::setAutoApplyTransformations(bool apply) const { data_->autoApplyTransformations.set(apply); }
ContentScale ZoomableState::contentScale() const { return data_->contentScale.get(); }
void ZoomableState::setContentScale(ContentScale scale) const { data_->contentScale.set(scale); }
Alignment ZoomableState::contentAlignment() const { return data_->contentAlignment.get(); }
void ZoomableState::setContentAlignment(Alignment alignment) const { data_->contentAlignment.set(alignment); }
PaddingValues ZoomableState::contentPadding() const { return data_->contentPadding.get(); }
void ZoomableState::setContentPadding(PaddingValues padding) const { data_->contentPadding.set(std::move(padding)); }
bool ZoomableState::isAnimationRunning() const { return data_->animationRunning.get(); }
void ZoomableState::setContentLocation(ZoomableContentLocation location) const { data_->contentLocation.set(std::move(location)); }

ZoomSpec ZoomableState::zoomSpec() const {
    auto in = data_->inputs();
    return in ? in->zoomSpec : ZoomSpec();
}

std::optional<float> ZoomableState::zoomFraction() const {
    auto in = data_->inputs();
    if (!in) return std::nullopt;
    float min = minUserZoom(in->zoomSpec), max = maxUserZoom(in->zoomSpec, in->baseZoom);
    float current = std::clamp(data_->gestureOf(*in).userZoom, min, std::max(min, max));
    if (current == min && min == max) return 1.f;  // (it can't zoom)
    return std::clamp((current - min) / (max - min), 0.f, 1.f);
}

Task ZoomableState::resetZoom(AnimationSpec animationSpec) const {
    auto d = data_;
    co_await untilReady(d);
    Inputs in = *d->inputs();
    co_await zoomToImpl(d, minUserZoom(in.zoomSpec) * maxScale(in.baseZoom), Offset::Unspecified, animationSpec);
}

Task ZoomableState::zoomBy(float zoomFactor, Offset centroid, AnimationSpec animationSpec) const {
    auto d = data_;
    co_await untilReady(d);
    Inputs in = *d->inputs();
    float current = maxScale(times(in.baseZoom, d->gestureOf(in).userZoom));
    co_await zoomToImpl(d, current * zoomFactor, centroid, animationSpec);
}

Task ZoomableState::zoomTo(float zoomFactor, Offset centroid, AnimationSpec animationSpec) const {
    co_await zoomToImpl(data_, zoomFactor, centroid, animationSpec);
}

Task ZoomableState::panBy(Offset offset, AnimationSpec animationSpec) const {
    auto d = data_;
    co_await untilReady(d);
    uint64_t g = d->begin(UserInput);
    if (!g) co_return;
    auto previous = std::make_shared<Offset>();
    co_await animateValue(d, g, 0, 1, animationSpec, 0.001f, [d, offset, previous](float f) {
        Offset value = offset * f;
        d->transformBy(1, value - *previous, {});
        *previous = value;
    });
    d->end(g);
}

// ---- Saving --------------------------------------------------------------------------------

namespace {
SavedValue savedOffset(Offset o) { return SavedValue::List{double(o.x), double(o.y)}; }
std::optional<Offset> restoredOffset(const SavedValue& v) {
    const SavedValue::List* l = v.list();
    if (!l || l->size() != 2) return std::nullopt;
    auto x = (*l)[0].number(), y = (*l)[1].number();
    if (!x || !y) return std::nullopt;
    return Offset{float(*x), float(*y)};
}
} // namespace

SavedValue Saver<ZoomableState>::save(const ZoomableState& state) {
    const Data& d = *state.data_;
    SavedValue::Map map{{"autoApply", d.autoApplyTransformations.peek()}};
    auto in = d.inputs();
    if (!in) return map;
    GestureState g = d.gestureOf(*in);
    g.userZoom = coerceUserZoom(g.userZoom, in->zoomSpec, in->baseZoom);  // (an overzoom snaps back: the gesture is gone)
    map["offset"] = savedOffset(g.userOffset);
    map["zoom"] = double(g.userZoom);
    map["centroid"] = savedOffset(g.lastCentroid);
    ScaleFactor zoom = times(in->baseZoom, g.userZoom);
    Offset offset = -times(in->baseOffset + g.userOffset, zoom);
    Offset center{in->viewportSize.width / 2, in->viewportSize.height / 2};
    map["viewport"] = savedOffset({in->viewportSize.width, in->viewportSize.height});
    map["anchor"] = savedOffset(div(center - offset, zoom));  // (the content's point at the center)
    map["finalZoom"] = savedOffset({zoom.scaleX, zoom.scaleY});
    return map;
}

std::optional<ZoomableState> Saver<ZoomableState>::restore(const SavedValue& saved) {
    auto apply = saved["autoApply"].boolean();
    if (!apply) return std::nullopt;
    ZoomableState state{std::make_shared<Data>()};
    state.data_->autoApplyTransformations.set(*apply);
    auto offset = restoredOffset(saved["offset"]), centroid = restoredOffset(saved["centroid"]);
    auto zoom = saved["zoom"].number();
    if (offset && centroid && zoom) {
        SavedGesture g{*offset, *centroid, float(*zoom)};
        auto viewport = restoredOffset(saved["viewport"]), anchor = restoredOffset(saved["anchor"]), finalZoom = restoredOffset(saved["finalZoom"]);
        if (viewport && anchor && finalZoom) {
            g.viewportSize = Size{viewport->x, viewport->y};
            g.contentOffsetAtViewportCenter = *anchor;
            g.finalZoom = {finalZoom->x, finalZoom->y};
        }
        state.data_->setGesture([g](const Inputs& in) { return restoreGesture(g, in); });
    }
    return state;
}

ZoomableState rememberZoomableState(ZoomSpec zoomSpec, bool autoApplyTransformations, HardwareShortcutsSpec hardwareShortcutsSpec, CallSite site) {
    return rememberZoomableState(DynamicZoomSpec::recommend(zoomSpec), autoApplyTransformations, std::move(hardwareShortcutsSpec), site);
}

ZoomableState rememberZoomableState(DynamicZoomSpec zoomSpec, bool autoApplyTransformations, HardwareShortcutsSpec hardwareShortcutsSpec,
                                    CallSite site) {
    KompozableScope scope(site);
    ZoomableState state = rememberSaveable([autoApplyTransformations] {
        ZoomableState s{std::make_shared<Data>()};
        s.data_->autoApplyTransformations.set(autoApplyTransformations);
        return s;
    });
    Data& d = *state.data_;
    d.dynamicZoomSpec.set(std::move(zoomSpec));
    d.hardwareShortcutsSpec.set(std::move(hardwareShortcutsSpec));
    d.layoutDirection.set(LocalLayoutDirection.current());
    d.density = LocalDensity.current().density;
    return state;
}

// ---- Double clicks -------------------------------------------------------------------------

DoubleClickToZoomListener DoubleClickToZoomListener::cycle(std::optional<float> maxZoomFactor) {
    DoubleClickToZoomListener l;
    l.cycle_ = maxZoomFactor;
    // In to the maximum around the click, or out when (nearly) there (telephoto's CycleZoomOnDoubleClick).
    l.onDoubleClick_ = [maxZoomFactor](const ZoomableState& state, Offset centroid) -> Task {
        ZoomableContentTransformation t = state.contentTransformation();
        std::optional<float> fraction = state.zoomFraction();
        if (!t.isSpecified || !fraction) co_return;  // (not ready)
        bool atMax = maxZoomFactor ? *maxZoomFactor - maxScale(t.scale) < 0.05f : *fraction >= 0.95f;
        if (atMax) co_await state.resetZoom();
        else co_await state.zoomTo(maxZoomFactor.value_or(state.zoomSpec().maximum.factor), centroid);
    };
    return l;
}

Task DoubleClickToZoomListener::onDoubleClick(const ZoomableState& state, Offset centroid) const {
    if (onDoubleClick_) co_await onDoubleClick_(state, centroid);
}

// ---- Modifier.zoomable ---------------------------------------------------------------------

namespace {

// What the gesture handler reads each time (the latest options and the composition's things).
struct Handlers {
    std::shared_ptr<Data> data;
    ZoomableState state;
    ZoomableOptions options;
    std::optional<CoroutineScope> coroutines;
    HapticFeedback haptics{nullptr};
    HardwareShortcutsSpec shortcuts;
};

HapticFeedbackType hapticFor(OverzoomEffect effect) {
    return effect == OverzoomEffect::NoLimits ? HapticFeedbackType::GestureEnd : HapticFeedbackType::Reject;
}

// A gesture's end: a fling within the limits, else a buzz and the zoom springs back.
void onTransformStopped(const std::shared_ptr<Handlers>& h, Offset velocity) {
    auto d = h->data;
    if (!d->inputs()) return;
    Data::Boundary boundary = d->overzoomBoundary();
    if (boundary == Data::Boundary::WithinBounds) {
        h->coroutines->launch([d, velocity]() -> Task { co_await fling(d, velocity); });
        return;
    }
    ZoomSpec spec = d->inputs()->zoomSpec;
    h->haptics.performHapticFeedback(hapticFor(boundary == Data::Boundary::OverZoomed ? spec.maximum.overzoomEffect : spec.minimum.overzoomEffect));
    h->coroutines->launch([d]() -> Task { co_await settle(d); });
}

void onQuickZoomStopped(const std::shared_ptr<Handlers>& h) {
    auto d = h->data;
    if (d->overzoomBoundary() == Data::Boundary::WithinBounds) return;
    h->haptics.performHapticFeedback(HapticFeedbackType::Reject);
    h->coroutines->launch([d]() -> Task { co_await settle(d); });
}

void handleShortcut(const std::shared_ptr<Handlers>& h, const HardwareShortcutDetector::ShortcutEvent& shortcut) {
    using E = HardwareShortcutDetector::ShortcutEvent;
    ZoomableState state = h->state;
    if (auto* zoom = std::get_if<E::Zoom>(&shortcut.event)) {
        float factor = zoom->direction == E::ZoomDirection::In ? 1 + zoom->zoomFactor : 1 - zoom->zoomFactor;
        Offset centroid = zoom->centroid;
        h->coroutines->launch([state, factor, centroid]() -> Task { co_await state.zoomBy(factor, centroid, snap()); });
    } else if (auto* pan = std::get_if<E::Pan>(&shortcut.event)) {
        auto t = state.contentTransformation();
        if (!(t.scaleMetadata.userZoom > 1)) return;  // (nothing to pan to)
        Offset by;
        switch (pan->direction) {
        case E::PanDirection::Up: by = {0, pan->panOffset}; break;
        case E::PanDirection::Down: by = {0, -pan->panOffset}; break;
        case E::PanDirection::Left: by = {pan->panOffset, 0}; break;
        case E::PanDirection::Right: by = {-pan->panOffset, 0}; break;
        }
        h->coroutines->launch([state, by]() -> Task { co_await state.panBy(by, snap()); });
    }
}

bool anyPressed(const PointerEvent& e) {
    return std::any_of(e.changes.begin(), e.changes.end(), [](const PointerInputChange& c) { return c.pressed; });
}
int pressedCount(const PointerEvent& e) {
    return int(std::count_if(e.changes.begin(), e.changes.end(), [](const PointerInputChange& c) { return c.pressed || c.previousPressed; }));
}
const PointerInputChange* changeOf(const PointerEvent& e, int64_t id) {
    for (const PointerInputChange& c : e.changes)
        if (c.id == id) return &c;
    return nullptr;
}
void consumeMoves(PointerEvent& e) {
    for (PointerInputChange& c : e.changes)
        if (c.position != c.previousPosition) c.consume();
}

// One gesture's pinch, pan and rotation (telephoto's fork of Compose's detectZoom): past the touch
// slop (at once with two fingers; a lone finger's pan only where it moves the content), each step
// goes to the state and the moves are consumed; the first finger's velocity for the fling.
struct TransformTracker {
    std::shared_ptr<Handlers> h;
    int64_t trackedId = 0;
    VelocityTracker velocity;
    float zoom = 1, rotation = 0;
    Offset pan;
    bool past = false;
    uint64_t generation = 0;

    bool canPan(Offset delta, int fingers) const {
        (void)fingers;
        return h->options.gestures.pan() && h->data->canConsumePanChange(delta);
    }
    // A step: whether the transformation runs (past the slop).
    bool step(PointerEvent& e, float slop) {
        if (const PointerInputChange* c = changeOf(e, trackedId)) velocity.addPosition(c->uptimeMillis, c->position);
        const EnabledZoomGestures& gestures = h->options.gestures;
        float zoomChange = gestures.pinchToZoom() ? calculateZoom(e) : 1.f;
        float rotationChange = calculateRotation(e);
        Offset panChange = calculatePan(e);
        int fingers = pressedCount(e);
        if (!past) {
            zoom *= zoomChange;
            rotation += rotationChange;
            pan = pan + panChange;
            float size = calculateCentroidSize(e, false);
            float zoomMotion = std::abs(1 - zoom) * size, rotationMotion = std::abs(rotation * std::numbers::pi_v<float> * size / 180);
            float panMotion = std::hypot(pan.x, pan.y);
            bool pinch = gestures.pinchToZoom() && (fingers > 1 || zoomMotion > slop || rotationMotion > slop);
            if (pinch || (panMotion > slop && canPan(panChange, fingers))) {
                past = true;
                generation = h->data->begin(UserInput);
            }
        }
        if (past) {
            if (h->data->current(generation) &&
                (zoomChange != 1 || (gestures.pinchToZoom() && rotationChange != 0) || ((panChange.x != 0 || panChange.y != 0) && canPan(panChange, fingers))))
                h->data->transformBy(zoomChange, panChange, calculateCentroid(e, false));
            consumeMoves(e);
        }
        return past;
    }
    // The gesture's end: the fling (none if it was taken away).
    void stop(bool cancelled, float maxVelocity) {
        if (!past) return;
        h->data->end(generation);
        Offset v = cancelled ? Offset{} : velocity.calculateVelocity();
        if (!std::isfinite(v.x) || !std::isfinite(v.y)) v = {maxVelocity, maxVelocity};
        v = {std::clamp(v.x, -maxVelocity, maxVelocity), std::clamp(v.y, -maxVelocity, maxVelocity)};
        onTransformStopped(h, v);
    }
};

// Taps, long presses, double taps, quick zoom (double tap and drag), pinches and pans, as one
// handler (telephoto's tappableAndQuickZoomable and transformable nodes, whose order on one node
// here would be up to the host).
// What restarts the handler: the state, the gestures, which callbacks there are.
struct GesturesKey {
    ZoomableState state;
    EnabledZoomGestures gestures;
    bool click, longClick, doubleClick;
    friend bool operator==(const GesturesKey&, const GesturesKey&) = default;
};

Task zoomableGestures(PointerInputScope& scope, std::shared_ptr<Handlers> h) {
    while (true) {
        PointerEvent e = co_await scope.awaitPointerEvent();
        ViewConfiguration config = scope.viewConfiguration();
        if (e.type != PointerEventType::Press) continue;

        const ZoomableOptions& o = h->options;
        bool tapsWanted = o.onClick || o.onLongClick || o.onDoubleClick || o.gestures.quickZoom();
        bool transforms = o.gestures.pinchToZoom() || o.gestures.pan();
        float slop = e.mouse ? config.touchSlop * (0.125f / 18) : config.touchSlop;  // (a mouse's: telephoto's pointerSlop)
        float maxVelocity = config.maximumFlingVelocity;
        auto press = [&](Offset at) -> std::optional<Interaction> {
            if (!o.interactionSource) return std::nullopt;
            Interaction i = Interaction::press(at);
            o.interactionSource->tryEmit(i);
            return i;
        };
        auto endPress = [&](const std::optional<Interaction>& i, bool released) {
            if (i && o.interactionSource) o.interactionSource->tryEmit(released ? i->release() : i->cancel());
        };

        PointerInputChange firstDown = e.change;
        if (tapsWanted) e.change.consume();
        h->data->stop(DefaultPriority);  // a press stops a fling (not a double tap's zoom)
        std::optional<Interaction> firstPress = press(firstDown.position);
        TransformTracker transform{h, firstDown.id};
        transform.velocity.addPosition(firstDown.uptimeMillis, firstDown.position);
        bool tapCancelled = !tapsWanted;
        std::optional<PointerInputChange> firstUp;
        int64_t longPressAt = o.onLongClick ? firstDown.uptimeMillis + config.longPressTimeoutMillis() : -1;

        // The first press: a tap, a long press, or a transformation.
        bool longPressed = false, cancelled = false;
        while (true) {
            std::optional<PointerEvent> next;
            if (longPressAt >= 0 && !tapCancelled && !transform.past) {
                int64_t left = longPressAt - scope.nowNanos() / 1'000'000;
                next = co_await scope.awaitPointerEvent(std::chrono::milliseconds(std::max<int64_t>(left, 0)));
                if (!next) {  // held: a long press, and the rest of the gesture is its
                    longPressed = true;
                    o.onLongClick(firstDown.position);
                    break;
                }
            } else {
                next = co_await scope.awaitPointerEvent();
            }
            PointerEvent& ev = *next;
            if (ev.type == PointerEventType::Cancel) {
                cancelled = true;
                break;
            }
            if (ev.type == PointerEventType::Scroll || ev.type == PointerEventType::Enter || ev.type == PointerEventType::Exit) continue;
            bool takenElsewhere = std::any_of(ev.changes.begin(), ev.changes.end(), [](const PointerInputChange& c) { return c.isConsumed(); });
            if (takenElsewhere || ev.change.isOutOfBounds(scope.size(), scope.extendedTouchPadding())) tapCancelled = true;
            if (takenElsewhere && !transform.past) {
                cancelled = true;
                break;
            }
            if (transforms && !takenElsewhere) transform.step(ev, slop);
            if (transform.past) tapCancelled = true;
            if (!anyPressed(ev)) {
                if (!tapCancelled) {
                    firstUp = ev.change;
                    ev.change.consume();
                }
                break;
            }
        }
        if (longPressed) {
            endPress(firstPress, false);
            while (true) {  // (consumed until every finger is up)
                PointerEvent ev = co_await scope.awaitPointerEvent();
                for (PointerInputChange& c : ev.changes) c.consume();
                if (ev.type == PointerEventType::Cancel || !anyPressed(ev)) break;
            }
            continue;
        }
        transform.stop(cancelled, maxVelocity);
        endPress(firstPress, firstUp.has_value());
        if (!firstUp) continue;

        // After a tap: a second one (a double tap, or quick zoom) or the tap alone.
        if (!o.onDoubleClick) {
            if (o.onClick) o.onClick(firstUp->position);
            continue;
        }
        std::optional<PointerEvent> secondDownEvent;
        int64_t waitUntil = firstUp->uptimeMillis + config.doubleTapTimeoutMillis();
        int64_t minUptime = firstUp->uptimeMillis + config.doubleTapMinTimeMillis();
        while (true) {
            int64_t left = waitUntil - scope.nowNanos() / 1'000'000;
            auto ev = co_await scope.awaitPointerEvent(std::chrono::milliseconds(std::max<int64_t>(left, 0)));
            if (!ev) break;
            if (ev->type != PointerEventType::Press || ev->change.isConsumed()) continue;
            if (ev->change.uptimeMillis < minUptime) continue;  // (too soon for a second tap)
            secondDownEvent = *ev;
            break;
        }
        if (!secondDownEvent) {
            if (o.onClick) o.onClick(firstUp->position);
            continue;
        }

        PointerEvent& second = *secondDownEvent;
        PointerInputChange secondDown = second.change;
        int64_t secondDownNanos = scope.nowNanos();
        second.change.consume();
        std::optional<Interaction> secondPress = press(secondDown.position);
        Offset apart = secondDown.position - firstUp->position;
        bool near = std::abs(apart.x) < config.minimumTouchTargetSize.width && std::abs(apart.y) < config.minimumTouchTargetSize.height;
        bool quickZoom = near && o.gestures.quickZoom();
        TransformTracker transform2{h, secondDown.id};
        transform2.velocity.addPosition(secondDown.uptimeMillis, secondDown.position);
        float dragged = 0;  // (the second finger's vertical drag before the slop)
        bool zooming = false, doubleTapped = false, upAfter = false;
        uint64_t zoomGeneration = 0;
        cancelled = false;
        float density = h->data->density;
        while (true) {
            PointerEvent ev = co_await scope.awaitPointerEvent();
            if (ev.type == PointerEventType::Cancel) {
                cancelled = true;
                break;
            }
            if (ev.type == PointerEventType::Scroll || ev.type == PointerEventType::Enter || ev.type == PointerEventType::Exit) continue;
            bool takenElsewhere = std::any_of(ev.changes.begin(), ev.changes.end(), [](const PointerInputChange& c) { return c.isConsumed(); });
            const PointerInputChange* finger = changeOf(ev, secondDown.id);
            if (quickZoom && !transform2.past && finger && !takenElsewhere && pressedCount(ev) <= 1) {
                float dy = finger->position.y - finger->previousPosition.y;
                if (!zooming) {
                    dragged += dy;
                    if (std::abs(dragged) > slop) {
                        zooming = true;
                        zoomGeneration = h->data->begin(UserInput);
                        float over = dragged - std::copysign(slop, dragged);
                        if (h->data->current(zoomGeneration)) h->data->transformBy(std::clamp(1 + over * density * 0.004f, 0.1f, 2.f), {}, secondDown.position);
                        consumeMoves(ev);
                    }
                } else {
                    // (telephoto's speed, from usuiat/Zoomable: per px; coerced so it never turns)
                    if (h->data->current(zoomGeneration)) h->data->transformBy(std::clamp(1 + dy * density * 0.004f, 0.1f, 2.f), {}, secondDown.position);
                    consumeMoves(ev);
                }
            }
            if (!zooming && transforms && !takenElsewhere) transform2.step(ev, slop);
            if (takenElsewhere && !zooming && !transform2.past) {
                cancelled = true;
                break;
            }
            if (!anyPressed(ev)) {
                upAfter = true;
                break;
            }
        }
        if (zooming) {
            h->data->end(zoomGeneration);
            onQuickZoomStopped(h);
        } else if (transform2.past) {
            transform2.stop(cancelled, maxVelocity);
        } else if (quickZoom && upAfter && !cancelled && scope.nowNanos() - secondDownNanos < config.doubleTapTimeoutMillis() * 1'000'000) {
            doubleTapped = true;
        }
        endPress(secondPress, upAfter && !cancelled && !zooming && !transform2.past);
        if (doubleTapped) {
            ZoomableState state = h->state;
            DoubleClickToZoomListener listener = *o.onDoubleClick;
            Offset at = secondDown.position;
            h->coroutines->launch([listener, state, at]() -> Task { co_await listener.onDoubleClick(state, at); });
        }
    }
}

} // namespace

Modifier Modifier::zoomable(const ZoomableState& state, const ZoomableOptions& options, CallSite site) const {
    KompozableScope scope(site);
    auto d = state.data_;
    auto& handlers = remember([] { return std::make_shared<Handlers>(); });
    handlers->data = d;
    handlers->state = state;
    handlers->options = options;
    handlers->coroutines = rememberCoroutineScope();
    handlers->haptics = hapticFeedback();
    handlers->shortcuts = d->hardwareShortcutsSpec.get();
    std::shared_ptr<Handlers> h = handlers;

    Modifier m = *this;
    if (options.clipToBounds) m = m.clipToBounds();
    m = m.onSizeChanged([d](Size size) { d->viewportSize.set(size); });
    // (restarted when the state or which gestures there are change; the callbacks are read anew)
    m = m.pointerInput(GesturesKey{state, options.gestures, bool(options.onClick), bool(options.onLongClick), options.onDoubleClick.has_value()},
                       [h](PointerInputScope& s) -> Task { co_await zoomableGestures(s, h); });
    if (options.gestures.pinchToZoom()) {
        // Ctrl and the wheel, a touchpad's pinch (transformable's, here): zoomed at once, within the limits.
        auto zoom = std::make_shared<ZoomElement>();
        zoom->onZoom = [h](float factor, float, Offset centroid) {
            ZoomableState s = h->state;
            h->coroutines->launch([s, factor, centroid]() -> Task { co_await s.zoomBy(factor, centroid, snap()); });
        };
        m = m.then(std::move(zoom));
    }
    if (handlers->shortcuts.enabled) {
        // The wheel (Alt and the wheel, by default), where nothing inside it took it.
        m = m.onPointerEvent(PointerEventType::Scroll, [h](PointerEvent& e) {
            if (!h->shortcuts.enabled || !h->shortcuts.shortcutDetector.detectScroll || e.change.isConsumed()) return;
            if (auto shortcut = h->shortcuts.shortcutDetector.detectScroll(e)) {
                for (PointerInputChange& c : e.changes) c.consume();
                e.change.consume();
                handleShortcut(h, *shortcut);
            }
        });
        m = m.onKeyEvent([h](const KeyEvent& e) {
                 if (e.type != KeyEventType::KeyDown || !h->shortcuts.shortcutDetector.detectKey) return false;
                 auto shortcut = h->shortcuts.shortcutDetector.detectKey(e);
                 if (shortcut) handleShortcut(h, *shortcut);
                 return shortcut.has_value();
             }).focusable();
    }
    if (d->autoApplyTransformations.get()) {
        m = m.graphicsLayer([d](GraphicsLayerScope& l) {
            ZoomableContentTransformation t = d->transformation();
            l.scaleX = t.scale.scaleX;
            l.scaleY = t.scale.scaleY;
            l.rotationZ = t.rotationZ;
            l.translationX = t.offset.x;
            l.translationY = t.offset.y;
            l.transformOrigin = t.transformOrigin;
        });
    }
    return m;
}

Modifier Modifier::zoomable(const ZoomableState& state, CallSite site) const { return zoomable(state, ZoomableOptions{}, site); }

} // namespace kompoz

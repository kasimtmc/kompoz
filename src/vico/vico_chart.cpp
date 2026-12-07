// Vico's CartesianChart and CartesianChartHost (vico_cartesian.hpp): the layers and axes measured
// into the chart's margins, laid out and drawn; the host sizing the chart and feeding it data.

#include "vico_internal.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace kompoz::vico {

namespace {

double defaultXStep(const CartesianChartModel& model, double minX) {
    double gcd = model.getXDeltaGcd();
    if (model.empty()) return gcd;
    double minXOffset = model.minX() - minX;
    if (minXOffset != 0) {
        gcd = gcdWith(gcd, std::abs(minXOffset));
        if (gcd == 0) throw std::invalid_argument("The x-values are too precise. The maximum precision is four decimal places.");
    }
    return gcd;
}

} // namespace

struct CartesianChart::Data {
    std::vector<CartesianLayer> layers;
    Axis startAxis, topAxis, endAxis, bottomAxis;
    CartesianMarker marker;
    std::optional<CartesianMarkerVisibilityListener> markerVisibilityListener;
    std::function<CartesianLayerPadding(const ExtraStore&)> layerPadding;
    Legend legend;
    std::optional<FadingEdges> fadingEdges;
    std::vector<Decoration> decorations;
    PersistentMarkers persistentMarkers;
    std::function<double(const CartesianChartModel&, double, double)> getXStep;
    CartesianMarkerController markerController;

    CartesianLayerMargins layerMargins;
    Rect layerBounds;
    std::map<AxisPosition, Rect> axisLineBounds{
        {AxisPosition::Start, {}}, {AxisPosition::Top, {}}, {AxisPosition::End, {}}, {AxisPosition::Bottom, {}}};
    std::map<double, CartesianMarker::Targets> markerTargets;  // (the layers' together, by x)
    std::vector<std::pair<double, CartesianMarker>> persistentMarkerMap;
    std::optional<std::vector<std::pair<double, float>>> shownTargets;  // (what the marker last showed, for its listener)

    // The axes there are, in Vico's order (start, top, end, bottom).
    std::vector<Axis::Impl*> axes() const {
        std::vector<Axis::Impl*> r;
        for (const Axis* a : {&startAxis, &topAxis, &endAxis, &bottomAxis})
            if (*a) r.push_back(a->impl());
        return r;
    }
    // Each layer with the index of its model among those of its kind.
    template <class F>
    void forEachWithLayer(F f) const {
        std::map<CartesianLayer::Impl::ModelKind, size_t> taken;
        for (const CartesianLayer& layer : layers)
            if (layer.impl()) f(*layer.impl(), taken[layer.impl()->modelKind()]++);
    }
    // The markers that ask for margins: the chart's own, then the persistent ones.
    std::vector<CartesianMarker::Impl*> markers() const {
        std::vector<CartesianMarker::Impl*> r;
        if (marker) r.push_back(marker.impl());
        for (const auto& [x, m] : persistentMarkerMap)
            if (m) r.push_back(m.impl());
        return r;
    }
    void updatePersistentMarkers(const ExtraStore& extras) {
        persistentMarkerMap.clear();
        if (!persistentMarkers) return;
        PersistentMarkerScope scope([this](const CartesianMarker& m, double x) {
            for (auto& [px, pm] : persistentMarkerMap)
                if (px == x) {  // (one at an x: the last given)
                    pm = m;
                    return;
                }
            persistentMarkerMap.emplace_back(x, m);
        });
        persistentMarkers(scope, extras);
    }
    float measure(CartesianMeasuringContext& context, CartesianLayerDimensions& dimensions) {
        layerMargins.clear();
        updatePersistentMarkers(context.model.extraStore);
        forEachWithLayer([&](CartesianLayer::Impl& layer, size_t i) { layer.updateDimensions(context, dimensions, context.model, i); });
        for (Axis::Impl* a : axes()) a->updateLayerDimensions(context, dimensions);
        forEachWithLayer([&](CartesianLayer::Impl& layer, size_t i) { layer.updateLayerMargins(context, layerMargins, dimensions, context.model, i); });
        for (Axis::Impl* a : axes()) a->updateLayerMargins(context, layerMargins, dimensions);
        for (CartesianMarker::Impl* m : markers()) m->updateLayerMargins(context, layerMargins, dimensions);
        return legend ? legend.impl()->getHeight(context, context.canvasWidth) : 0;
    }
    // The targets at the marker's x (only the one of `seriesIndex` where given); its listener told.
    CartesianMarker::Targets markerTargetsAt(std::optional<double> x, std::optional<int> seriesIndex) {
        if (!marker) return {};
        auto hide = [&] {
            if (shownTargets && markerVisibilityListener && markerVisibilityListener->onHidden) markerVisibilityListener->onHidden(marker);
            shownTargets.reset();
            return CartesianMarker::Targets();
        };
        if (!x || markerTargets.empty()) return hide();
        auto it = markerTargets.find(*x);
        if (it == markerTargets.end()) return {};
        CartesianMarker::Targets targets = it->second;
        if (seriesIndex) {
            if (*seriesIndex < 0 || size_t(*seriesIndex) >= targets.size()) return hide();
            targets = {targets[size_t(*seriesIndex)]};
        }
        std::vector<std::pair<double, float>> now;
        for (const auto& t : targets) now.emplace_back(t->x, t->canvasX);
        if (markerVisibilityListener) {
            if (!shownTargets && markerVisibilityListener->onShown) markerVisibilityListener->onShown(marker, targets);
            else if (shownTargets && *shownTargets != now && markerVisibilityListener->onUpdated) markerVisibilityListener->onUpdated(marker, targets);
        }
        shownTargets = now;
        return targets;
    }
};

CartesianChart::CartesianChart(std::vector<CartesianLayer> layers, Axis startAxis, Axis topAxis, Axis endAxis, Axis bottomAxis, CartesianMarker marker,
                               std::optional<CartesianMarkerVisibilityListener> markerVisibilityListener,
                               std::function<CartesianLayerPadding(const ExtraStore&)> layerPadding, Legend legend,
                               std::optional<FadingEdges> fadingEdges, std::vector<Decoration> decorations, PersistentMarkers persistentMarkers,
                               std::function<double(const CartesianChartModel&, double minX, double maxX)> getXStep,
                               CartesianMarkerController markerController)
    : data_(std::make_shared<Data>()) {
    auto check = [](const Axis& a, bool vertical, const char* what) {
        if (a && isVertical(a.position()) != vertical) throw std::invalid_argument(what);
    };
    check(startAxis, true, "CartesianChart: startAxis is a vertical axis (VerticalAxis.rememberStart).");
    check(endAxis, true, "CartesianChart: endAxis is a vertical axis (VerticalAxis.rememberEnd).");
    check(topAxis, false, "CartesianChart: topAxis is a horizontal axis (HorizontalAxis.rememberTop).");
    check(bottomAxis, false, "CartesianChart: bottomAxis is a horizontal axis (HorizontalAxis.rememberBottom).");
    Data& d = *data_;
    d.layers = std::move(layers);
    d.startAxis = std::move(startAxis), d.topAxis = std::move(topAxis), d.endAxis = std::move(endAxis), d.bottomAxis = std::move(bottomAxis);
    d.marker = std::move(marker), d.markerVisibilityListener = std::move(markerVisibilityListener), d.layerPadding = std::move(layerPadding);
    d.legend = std::move(legend), d.fadingEdges = std::move(fadingEdges), d.decorations = std::move(decorations);
    d.persistentMarkers = std::move(persistentMarkers), d.getXStep = std::move(getXStep), d.markerController = std::move(markerController);
}

const std::vector<CartesianLayer>& CartesianChart::layers() const { return data_->layers; }
Axis CartesianChart::startAxis() const { return data_->startAxis; }
Axis CartesianChart::topAxis() const { return data_->topAxis; }
Axis CartesianChart::endAxis() const { return data_->endAxis; }
Axis CartesianChart::bottomAxis() const { return data_->bottomAxis; }
CartesianMarker CartesianChart::marker() const { return data_->marker; }
CartesianMarkerController CartesianChart::markerController() const { return data_->markerController; }
Rect CartesianChart::layerBounds() const { return data_->layerBounds; }
CartesianLayerPadding CartesianChart::layerPadding(const ExtraStore& extraStore) const {
    return data_->layerPadding ? data_->layerPadding(extraStore) : CartesianLayerPadding{};
}

void CartesianChart::updateRanges(CartesianChartRanges& ranges, const CartesianChartModel& model) const {
    data_->forEachWithLayer([&](CartesianLayer::Impl& layer, size_t i) { layer.updateChartRanges(ranges, model, i); });
    ranges.xStep = data_->getXStep ? data_->getXStep(model, ranges.minX, ranges.maxX) : defaultXStep(model, ranges.minX);
}

float CartesianChart::getVerticalExtras(CartesianMeasuringContext& context, CartesianLayerDimensions& dimensions) const {
    float legendHeight = data_->measure(context, dimensions);
    return data_->layerMargins.vertical() + legendHeight;
}

void CartesianChart::prepare(CartesianMeasuringContext& context, CartesianLayerDimensions& dimensions, Size canvasSize) const {
    Data& d = *data_;
    float legendHeight = d.measure(context, dimensions);
    CartesianLayerMargins& m = d.layerMargins;
    float freeHeight = canvasSize.height - m.vertical() - legendHeight;
    for (Axis::Impl* a : d.axes()) a->updateHorizontalLayerMargins(context, m, freeHeight);
    for (CartesianMarker::Impl* mk : d.markers()) mk->updateHorizontalLayerMargins(context, m, freeHeight);
    bool ltr = context.isLtr();
    d.layerBounds = ltrb(m.getLeft(ltr), m.top, canvasSize.width - m.getRight(ltr), canvasSize.height - m.bottom - legendHeight);
    const Rect& lb = d.layerBounds;
    // (Vico's AxisManager.setAxesBounds)
    if (d.startAxis)
        d.startAxis.impl()->bounds = ltrb(ltr ? 0 : canvasSize.width - m.start, lb.y, ltr ? m.start : canvasSize.width, lb.bottom());
    if (d.topAxis) d.topAxis.impl()->bounds = ltrb(ltr ? m.start : m.end, 0, canvasSize.width - (ltr ? m.end : m.start), m.top);
    if (d.endAxis) d.endAxis.impl()->bounds = ltrb(ltr ? canvasSize.width - m.end : 0, lb.y, ltr ? canvasSize.width : m.end, lb.bottom());
    if (d.bottomAxis)
        d.bottomAxis.impl()->bounds = ltrb(ltr ? m.start : m.end, lb.bottom(), canvasSize.width - (ltr ? m.end : m.start), lb.bottom() + m.bottom);
    auto restrict = [](const Axis& axis, std::initializer_list<const Axis*> others) {
        if (!axis) return;
        axis.impl()->restrictedBounds.clear();
        for (const Axis* o : others)
            if (*o) axis.impl()->restrictedBounds.push_back(o->impl()->bounds);
    };
    restrict(d.startAxis, {&d.topAxis, &d.endAxis, &d.bottomAxis});
    restrict(d.topAxis, {&d.startAxis, &d.endAxis, &d.bottomAxis});
    restrict(d.endAxis, {&d.topAxis, &d.startAxis, &d.bottomAxis});
    restrict(d.bottomAxis, {&d.topAxis, &d.endAxis, &d.startAxis});
    if (d.legend) d.legend.impl()->bounds = ltrb(0, lb.bottom() + m.bottom, canvasSize.width, lb.bottom() + m.bottom + legendHeight);
}

void CartesianChart::draw(CartesianDrawingContext& context) const {
    Data& d = *data_;
    graphics::Canvas& canvas = *context.canvas;
    Rect whole{0, 0, context.canvasSize.width, context.canvasSize.height};
    // (what markers point at, worked out first: their parts under the layers go under them)
    d.markerTargets.clear();
    d.forEachWithLayer([&](CartesianLayer::Impl& layer, size_t i) {
        layer.updateMarkerTargets(context, context.model, i);
        for (const auto& [x, targets] : layer.markerTargets) {
            auto& all = d.markerTargets[x];
            all.insert(all.end(), targets.begin(), targets.end());
        }
    });
    if (d.fadingEdges) canvas.saveLayer(whole, Paint());
    for (const Decoration& decoration : d.decorations)
        if (decoration.impl()) decoration.impl()->drawUnderLayers(context);
    std::vector<Axis::Impl*> axes = d.axes();
    for (Axis::Impl* a : axes) a->updateLineBounds(context, d.axisLineBounds[a->position()]);
    for (Axis::Impl* a : axes) a->drawUnderLayers(context, d.axisLineBounds);
    auto forEachPersistent = [&](auto draw) {
        for (const auto& [x, m] : d.persistentMarkerMap)
            if (auto it = d.markerTargets.find(x); m && it != d.markerTargets.end()) draw(*m.impl(), it->second);
    };
    forEachPersistent([&](CartesianMarker::Impl& m, const CartesianMarker::Targets& t) { m.drawUnderLayers(context, t); });
    CartesianMarker::Targets targets = d.markerTargetsAt(context.markerX, context.markerSeriesIndex);
    if (!targets.empty()) d.marker.impl()->drawUnderLayers(context, targets);
    // (the layers drawn together onto a layer of their own, as onto Vico's layer bitmap)
    canvas.saveLayer(whole, Paint());
    d.forEachWithLayer([&](CartesianLayer::Impl& layer, size_t i) { layer.draw(context, context.model, i); });
    canvas.restore();
    if (d.fadingEdges) {
        d.fadingEdges->draw(context);
        canvas.restore();
    }
    for (Axis::Impl* a : axes) a->drawOverLayers(context, d.axisLineBounds);
    for (const Decoration& decoration : d.decorations)
        if (decoration.impl()) decoration.impl()->drawOverLayers(context);
    forEachPersistent([&](CartesianMarker::Impl& m, const CartesianMarker::Targets& t) { m.drawOverLayers(context, t); });
    if (d.legend) d.legend.impl()->draw(context);
    if (!targets.empty()) d.marker.impl()->drawOverLayers(context, targets);
}

CartesianMarker::Targets CartesianChart::getMarkerTargets(std::optional<double> x, kt::Range<double> visibleXRange) const {
    const auto& all = data_->markerTargets;
    if (!x || *x < visibleXRange.first || *x > visibleXRange.last || all.empty()) return {};
    CartesianMarker::Targets targets;
    double previousDelta = kInfinity;
    for (const auto& [key, keyTargets] : all) {  // (by x: the nearest one's)
        double delta = std::abs(key - *x);
        if (delta > previousDelta) break;
        targets = keyTargets;
        previousDelta = delta;
    }
    return targets;
}

CartesianChart detail::rememberCartesianChart(CartesianChartParts p, CallSite site) {
    KompozableScope scope(site);
    auto& slot = remember([] { return std::optional<CartesianChart>(); });
    // (the same chart while what it is made of is equal and it has no functions of its own: those are
    // new each time, as a Kotlin lambda remembered with them would be)
    bool same = false;
    if (slot) {
        const CartesianChart::Data& o = *slot->data_;
        same = !p.layerPadding && !p.getXStep && !p.persistentMarkers && !p.markerVisibilityListener && !o.layerPadding && !o.getXStep &&
               !o.persistentMarkers && !o.markerVisibilityListener && o.layers == p.layers && o.startAxis == p.startAxis && o.topAxis == p.topAxis &&
               o.endAxis == p.endAxis && o.bottomAxis == p.bottomAxis && o.marker == p.marker && o.legend == p.legend && o.fadingEdges == p.fadingEdges &&
               o.decorations == p.decorations && (!p.markerController || o.markerController == *p.markerController);
    }
    if (!same) {
        // (the default controller kept from one chart to the next: what it remembers, a press, goes on)
        CartesianMarkerController controller =
            p.markerController ? *p.markerController : slot ? slot->data_->markerController : CartesianMarkerController::showOnPress();
        // (and what its marker showed: hidden later, its listener told so, as by the Kotlin chart its lambdas keep the same)
        std::optional<std::vector<std::pair<double, float>>> shown = slot ? slot->data_->shownTargets : std::nullopt;
        slot = CartesianChart(std::move(p.layers), std::move(p.startAxis), std::move(p.topAxis), std::move(p.endAxis), std::move(p.bottomAxis),
                              std::move(p.marker), std::move(p.markerVisibilityListener), std::move(p.layerPadding), std::move(p.legend),
                              std::move(p.fadingEdges), std::move(p.decorations), std::move(p.persistentMarkers), std::move(p.getXStep), controller);
        slot->data_->shownTargets = std::move(shown);
    }
    return *slot;
}

// ---- The host ----

namespace {

// What a host keeps from one composition to the next.
struct HostState {
    CartesianDrawingContext context;  // (its measuring part the measuring context, its drawing part set while drawing)
    std::map<std::string, std::any> cache;
    CartesianLayerDimensions layerDimensions, measureLayerDimensions;
    std::optional<TextLayoutMeasurer> textMeasurer;
};

// Vico's ChartHostBox: the full width, `chartAreaHeight` plus what the chart's margins need tall
// where the height isn't set.
Modifier chartAreaHeight(const Modifier& modifier, float chartAreaHeight, std::function<float(float width)> measureExtras) {
    return modifier.fillMaxWidth().layout([chartAreaHeight, measureExtras](const MeasureNext& measure, const Constraints& c, Offset& placeAt) {
        float extras = measureExtras && c.hasBoundedWidth() ? measureExtras(c.maxWidth) : 0;
        float height = c.hasBoundedHeight() && c.minHeight == c.maxHeight ? c.maxHeight : std::clamp(chartAreaHeight + extras, c.minHeight, c.maxHeight);
        placeAt = {0, 0};
        return measure(Constraints{c.minWidth, c.maxWidth, height, height});
    });
}

// Where the marker shows, and what it last went by (Vico's markerX, markerSeriesIndex, lastAcceptedInteraction).
struct MarkerState {
    MutableState<std::optional<double>> markerX = mutableStateOf(std::optional<double>());
    MutableState<std::optional<int>> markerSeriesIndex = mutableStateOf(std::optional<int>());
    std::optional<Interaction> lastAccepted;
};

// A target of several apart (more than half a pixel): the nearest to the pointer, and its index
// (Vico's narrowMarkerTargets).
std::pair<CartesianMarker::Targets, std::optional<int>> narrowed(const CartesianMarker::Targets& targets, float pointX) {
    if (targets.empty()) return {targets, std::nullopt};
    float minX = kInfinity, maxX = -kInfinity;
    for (const auto& t : targets) minX = std::min(minX, t->canvasX), maxX = std::max(maxX, t->canvasX);
    if (maxX - minX <= 0.5f) return {targets, std::nullopt};
    size_t closest = 0;
    for (size_t i = 1; i < targets.size(); ++i)
        if (std::abs(targets[i]->canvasX - pointX) < std::abs(targets[closest]->canvasX - pointX)) closest = i;
    return {{targets[closest]}, int(closest)};
}

void hostImpl(const CartesianChart& chart, const CartesianChartModel& model, const CartesianChartRanges& ranges, const Modifier& modifier,
              float chartAreaHeightDp) {
    auto& state = remember([] { return std::make_shared<HostState>(); });
    auto& marker = remember([] { return std::make_shared<MarkerState>(); });
    TextLayoutMeasurer measurer = rememberTextMeasurer();
    LayoutDirection direction = LocalLayoutDirection.current();
    // (Vico's rememberCartesianMeasuringContext: the measuring context brought up to date)
    CartesianDrawingContext& context = state->context;
    state->textMeasurer = measurer;
    context.model = model;
    context.ranges = ranges;
    context.extraStore = ExtraStore{};
    context.scrollEnabled = true, context.zoomEnabled = true;  // (Vico's default scroll and zoom states')
    context.layerPadding = chart.layerPadding(model.extraStore);
    context.layoutDirection = direction;
    context.textMeasurer = &*state->textMeasurer;
    context.cache = &state->cache;
    context.markerX = marker->markerX.get(), context.markerSeriesIndex = marker->markerSeriesIndex.get();  // (read: the marker moving redraws)
    std::shared_ptr<HostState> s = state;
    std::shared_ptr<MarkerState> m = marker;
    auto measureExtras = [s, chart, chartAreaHeightDp](float width) {
        CartesianDrawingContext& c = s->context;
        c.canvasWidth = width;
        c.canvasSize = {width, chartAreaHeightDp};
        s->measureLayerDimensions.clear();
        return chart.getVerticalExtras(c, s->measureLayerDimensions);
    };
    // (Vico's onInteraction: the pointer's x as the chart's, the targets nearest it, the controller asked)
    std::function<bool(const Interaction&)> onInteraction;
    if (chart.marker())
        onInteraction = [s, m, chart](const Interaction& interaction) {
            CartesianDrawingContext& c = s->context;
            if (isEmpty(c.layerBounds) || c.layerDimensions.xSpacing == 0) return false;
            float drawingStart = (c.isLtr() ? c.layerBounds.x : c.layerBounds.right()) + c.layoutDirectionMultiplier() * c.layerDimensions.startPadding();
            float pointerX = interaction.point().x - drawingStart + c.scroll;
            double x = c.ranges.minX + pointerX * c.ranges.xStep / c.layerDimensions.xSpacing;
            auto [targets, seriesIndex] = narrowed(chart.getMarkerTargets(x, c.getVisibleXRange()), interaction.point().x);
            CartesianMarkerController::Impl* controller = chart.markerController().impl();
            if (!controller || !controller->shouldAcceptInteraction(interaction, targets)) return false;
            bool show = controller->shouldShowMarker(interaction, targets);
            m->lastAccepted = interaction;
            if (show && !targets.empty()) {
                m->markerX.set(targets.front()->x), m->markerSeriesIndex.set(seriesIndex);
            } else {
                m->markerX.set(std::nullopt), m->markerSeriesIndex.set(std::nullopt);
            }
            return true;
        };
    // (Vico's onViewportChange: where the controller locks the marker's position, the last interaction again)
    LaunchedEffect(model, [m, chart, onInteraction]() -> Task {
        CartesianMarkerController::Impl* controller = chart.markerController().impl();
        if (onInteraction && m->lastAccepted && controller && controller->lock() == CartesianMarkerController::Lock::Position)
            onInteraction(*m->lastAccepted);
        co_return;
    });
    Modifier canvasModifier = Modifier().fillMaxSize();
    if (onInteraction) {
        CartesianMarkerController::Impl* controller = chart.markerController().impl();
        bool consumeMoves = controller && controller->consumeMoveEvents();
        bool longPressEnabled = controller && controller->acceptsLongPress();
        canvasModifier =
            canvasModifier
                .pointerInput(chart, [onInteraction, consumeMoves, s](PointerInputScope& scope) -> Task {
                    while (true) {
                        PointerEvent event = co_await scope.awaitPointerEvent();
                        Point point = event.change.position;
                        bool consume = false;
                        switch (event.type) {
                        case PointerEventType::Scroll: continue;  // (zooming by the wheel: with scrolling, Vico's stage 5)
                        case PointerEventType::Press:
                            if (event.changes.size() <= 1) onInteraction(Interaction::Press{point});
                            else onInteraction(Interaction::Release{point});
                            break;
                        case PointerEventType::Release: onInteraction(Interaction::Release{point}); break;
                        case PointerEventType::Move:
                            onInteraction(Interaction::Move{point});
                            consume = consumeMoves && !s->context.scrollEnabled;
                            break;
                        case PointerEventType::Enter: consume = onInteraction(Interaction::Enter{point}); break;
                        case PointerEventType::Exit: {
                            Size size = scope.size();
                            bool inside = point.x >= 0 && point.x <= size.width && point.y >= 0 && point.y <= size.height;
                            consume = onInteraction(Interaction::Exit{point, inside});
                            break;
                        }
                        default: break;
                        }
                        if (consume)
                            for (PointerInputChange& change : event.changes) change.consume();
                    }
                })
                // (Vico's detectTapGestures: a tap, or a long press where the controller takes them)
                .pointerInput(std::pair(chart, longPressEnabled), [onInteraction, longPressEnabled](PointerInputScope& scope) -> Task {
                    co_await awaitEachGesture(scope, [onInteraction, longPressEnabled](PointerInputScope& s) -> Task {
                        PointerInputChange down = co_await awaitFirstDown(s);
                        ViewConfiguration config = s.viewConfiguration();
                        std::optional<PointerInputChange> up;
                        if (longPressEnabled) {
                            auto deadline = std::chrono::milliseconds(config.longPressTimeoutMillis());
                            while (true) {
                                std::optional<PointerEvent> e = co_await s.awaitPointerEvent(deadline);
                                if (!e) {  // (held: a long press)
                                    if (onInteraction(Interaction::LongPress{down.position})) down.consume();
                                    co_return;
                                }
                                if (e->type == PointerEventType::Cancel) co_return;
                                if (e->type == PointerEventType::Release) {
                                    up = e->change;
                                    break;
                                }
                            }
                        } else {
                            up = co_await waitForUpOrCancellation(s);
                        }
                        if (!up) co_return;
                        bool notLongPress = up->uptimeMillis - down.uptimeMillis < config.longPressTimeoutMillis();
                        float dx = down.position.x - up->position.x, dy = down.position.y - up->position.y;
                        bool notMove = std::sqrt(dx * dx + dy * dy) < config.touchSlop;
                        if (!up->pressed && up->previousPressed && notLongPress && notMove && onInteraction(Interaction::Tap{up->position})) up->consume();
                    });
                });
    }
    Box(chartAreaHeight(modifier, chartAreaHeightDp, measureExtras), [&] {
        Canvas(canvasModifier, [s, chart](DrawScope& scope) {
            Size size = scope.size();
            if (size.width <= 0 || size.height <= 0) return;
            CartesianDrawingContext& c = s->context;
            c.canvasWidth = size.width;
            c.canvasSize = size;
            c.layerDimensions.clear();
            chart.prepare(c, c.layerDimensions, size);
            Rect layerBounds = chart.layerBounds();
            if (isEmpty(layerBounds)) return;
            // (Vico's default zoom: the content at least as wide as the layer area; scrolled to its start)
            float scalableContentWidth = c.layerDimensions.getScalableContentWidth(c);
            float contentZoom = scalableContentWidth == 0 ? 1 : (layerBounds.width - c.layerDimensions.unscalablePadding()) / scalableContentWidth;
            float zoom = std::max(1.f, contentZoom);
            c.layerDimensions.xSpacing *= zoom, c.layerDimensions.scalableStartPadding *= zoom, c.layerDimensions.scalableEndPadding *= zoom;
            c.zoom = zoom, c.scroll = 0;
            c.layerBounds = layerBounds;
            c.canvas = &scope.canvas();
            c.drawScope = &scope;
            chart.draw(c);
            c.canvas = nullptr, c.drawScope = nullptr;
            s->cache.clear();
        });
    });
}

} // namespace

void detail::CartesianChartHost(const CartesianChart& chart, const CartesianChartModelProducer& modelProducer, const Modifier& modifier, float chartAreaHeight,
                        const Content& placeholder, CallSite site) {
    KompozableScope scope(site);
    (void)modelProducer.version().get();  // (read: a transaction recomposes the host)
    std::optional<CartesianChartModel> model = modelProducer.model();
    // (the ranges computed where the model or the chart changes, as Vico's producer does on an update)
    auto& ranges = remember([] { return std::make_shared<std::pair<std::optional<CartesianChartModel>, CartesianChartRanges>>(); });
    auto& rangesChart = remember([] { return std::optional<CartesianChart>(); });
    if (model && (!(ranges->first == model) || !(rangesChart == std::optional<CartesianChart>(chart)))) {
        ranges->second.reset();
        chart.updateRanges(ranges->second, *model);
        ranges->first = model;
        rangesChart = chart;
    }
    {
        KompozableScope content(CallSite::current());  // (the same groups whether there is data or not)
        if (model) hostImpl(chart, *model, ranges->second, modifier, chartAreaHeight);
        else Box(vico::chartAreaHeight(modifier, chartAreaHeight, nullptr), [&] {
                 if (placeholder) placeholder();
             });
    }
}

void detail::CartesianChartHost(const CartesianChart& chart, const CartesianChartModel& model, const Modifier& modifier, float chartAreaHeight, CallSite site) {
    KompozableScope scope(site);
    auto& ranges = remember([] { return std::make_shared<std::pair<std::optional<CartesianChartModel>, CartesianChartRanges>>(); });
    auto& rangesChart = remember([] { return std::optional<CartesianChart>(); });
    if (!(ranges->first == model) || !(rangesChart == std::optional<CartesianChart>(chart))) {
        ranges->second.reset();
        chart.updateRanges(ranges->second, model);
        ranges->first = model;
        rangesChart = chart;
    }
    hostImpl(chart, model, ranges->second, modifier, chartAreaHeight);
}

} // namespace kompoz::vico

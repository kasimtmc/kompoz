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
    std::function<CartesianLayerPadding(const ExtraStore&)> layerPadding;
    std::function<double(const CartesianChartModel&, double, double)> getXStep;
    CartesianLayerMargins layerMargins;
    Rect layerBounds;
    std::map<AxisPosition, Rect> axisLineBounds{
        {AxisPosition::Start, {}}, {AxisPosition::Top, {}}, {AxisPosition::End, {}}, {AxisPosition::Bottom, {}}};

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
    float measure(CartesianMeasuringContext& context, CartesianLayerDimensions& dimensions) {
        layerMargins.clear();
        forEachWithLayer([&](CartesianLayer::Impl& layer, size_t i) { layer.updateDimensions(context, dimensions, context.model, i); });
        for (Axis::Impl* a : axes()) a->updateLayerDimensions(context, dimensions);
        forEachWithLayer([&](CartesianLayer::Impl& layer, size_t i) { layer.updateLayerMargins(context, layerMargins, dimensions, context.model, i); });
        for (Axis::Impl* a : axes()) a->updateLayerMargins(context, layerMargins, dimensions);
        return 0;  // (a legend's height: stage 4)
    }
};

CartesianChart::CartesianChart(std::vector<CartesianLayer> layers, Axis startAxis, Axis topAxis, Axis endAxis, Axis bottomAxis,
                               std::function<CartesianLayerPadding(const ExtraStore&)> layerPadding,
                               std::function<double(const CartesianChartModel&, double minX, double maxX)> getXStep)
    : data_(std::make_shared<Data>()) {
    auto check = [](const Axis& a, bool vertical, const char* what) {
        if (a && isVertical(a.position()) != vertical) throw std::invalid_argument(what);
    };
    check(startAxis, true, "CartesianChart: startAxis is a vertical axis (VerticalAxis.rememberStart).");
    check(endAxis, true, "CartesianChart: endAxis is a vertical axis (VerticalAxis.rememberEnd).");
    check(topAxis, false, "CartesianChart: topAxis is a horizontal axis (HorizontalAxis.rememberTop).");
    check(bottomAxis, false, "CartesianChart: bottomAxis is a horizontal axis (HorizontalAxis.rememberBottom).");
    data_->layers = std::move(layers);
    data_->startAxis = std::move(startAxis), data_->topAxis = std::move(topAxis), data_->endAxis = std::move(endAxis);
    data_->bottomAxis = std::move(bottomAxis);
    data_->layerPadding = std::move(layerPadding), data_->getXStep = std::move(getXStep);
}

const std::vector<CartesianLayer>& CartesianChart::layers() const { return data_->layers; }
Axis CartesianChart::startAxis() const { return data_->startAxis; }
Axis CartesianChart::topAxis() const { return data_->topAxis; }
Axis CartesianChart::endAxis() const { return data_->endAxis; }
Axis CartesianChart::bottomAxis() const { return data_->bottomAxis; }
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
}

void CartesianChart::draw(CartesianDrawingContext& context) const {
    Data& d = *data_;
    std::vector<Axis::Impl*> axes = d.axes();
    for (Axis::Impl* a : axes) a->updateLineBounds(context, d.axisLineBounds[a->position()]);
    for (Axis::Impl* a : axes) a->drawUnderLayers(context, d.axisLineBounds);
    // (the layers drawn together onto a layer of their own, as onto Vico's layer bitmap)
    graphics::Canvas& canvas = *context.canvas;
    canvas.saveLayer({0, 0, context.canvasSize.width, context.canvasSize.height}, Paint());
    d.forEachWithLayer([&](CartesianLayer::Impl& layer, size_t i) { layer.draw(context, context.model, i); });
    canvas.restore();
    for (Axis::Impl* a : axes) a->drawOverLayers(context, d.axisLineBounds);
}

CartesianChart detail::rememberCartesianChart(std::vector<CartesianLayer> layers, Axis startAxis, Axis topAxis, Axis endAxis, Axis bottomAxis,
                                      std::function<CartesianLayerPadding(const ExtraStore&)> layerPadding,
                                      std::function<double(const CartesianChartModel&, double minX, double maxX)> getXStep, CallSite site) {
    KompozableScope scope(site);
    auto& slot = remember([] { return std::optional<CartesianChart>(); });
    // (the same chart while its layers and axes are equal and it has no functions of its own: those
    // are new each time, as a Kotlin lambda remembered with them would be)
    bool same = slot && !layerPadding && !getXStep && !slot->data_->layerPadding && !slot->data_->getXStep && slot->data_->layers == layers &&
                slot->data_->startAxis == startAxis && slot->data_->topAxis == topAxis && slot->data_->endAxis == endAxis &&
                slot->data_->bottomAxis == bottomAxis;
    if (!same)
        slot = CartesianChart(std::move(layers), std::move(startAxis), std::move(topAxis), std::move(endAxis), std::move(bottomAxis), std::move(layerPadding),
                              std::move(getXStep));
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

void hostImpl(const CartesianChart& chart, const CartesianChartModel& model, const CartesianChartRanges& ranges, const Modifier& modifier,
              float chartAreaHeightDp) {
    auto& state = remember([] { return std::make_shared<HostState>(); });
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
    std::shared_ptr<HostState> s = state;
    auto measureExtras = [s, chart, chartAreaHeightDp](float width) {
        CartesianDrawingContext& c = s->context;
        c.canvasWidth = width;
        c.canvasSize = {width, chartAreaHeightDp};
        s->measureLayerDimensions.clear();
        return chart.getVerticalExtras(c, s->measureLayerDimensions);
    };
    Box(chartAreaHeight(modifier, chartAreaHeightDp, measureExtras), [&] {
        Canvas(Modifier().fillMaxSize(), [s, chart](DrawScope& scope) {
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

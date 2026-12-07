// Vico's candlestick layer (vico_cartesian.hpp): CandlestickCartesianLayer, its model, candles and
// the providers choosing them by how a price changed.

#include "vico_internal.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace kompoz::vico {

using Change = CandlestickCartesianLayerModel::Change;
using Candle = CandlestickCartesianLayer::Candle;
using CandleProvider = CandlestickCartesianLayer::CandleProvider;

namespace {

float half(float v) { return v / 2; }

Change changeOf(double old, double now) {  // (Vico's Change.forPrices: compared as Floats)
    float o = float(old), n = float(now);
    return n > o ? Change::Bullish : n < o ? Change::Bearish : Change::Neutral;
}

std::vector<CandlestickCartesianLayerModel::Entry> seriesOf(const std::vector<double>& x, const std::vector<double>& opening,
                                                            const std::vector<double>& closing, const std::vector<double>& low,
                                                            const std::vector<double>& high) {
    std::vector<CandlestickCartesianLayerModel::Entry> series;
    std::optional<double> previousClosing;
    for (size_t i = 0; i < x.size(); ++i) {
        if (i >= opening.size() || i >= closing.size() || i >= low.size() || i >= high.size())
            throw std::out_of_range("candlestickModel: as many opening, closing, low and high prices as x-values");
        series.emplace_back(x[i], opening[i], closing[i], low[i], high[i], changeOf(opening[i], closing[i]), changeOf(previousClosing.value_or(0), closing[i]));
        previousClosing = closing[i];
    }
    return series;
}
std::vector<double> indicesOf(size_t n) {
    std::vector<double> x(n);
    for (size_t i = 0; i < n; ++i) x[i] = double(i);
    return x;
}

// A body's wick (Vico's asWick): its stroke's color where it shows, else its fill's; 1 dp; square.
LineComponent wickOf(const LineComponent& body) {
    return body.copy(body.effectiveStrokeFill(), 1.f, RectangleShape, std::nullopt, std::nullopt, 0.f);
}
// (Vico's copyWithColor: the fill and the stroke that show in `color`)
LineComponent withColor(const LineComponent& c, Color color) {
    return c.copy(c.fill().color().alpha() == 0 ? c.fill() : Fill(color), std::nullopt, std::nullopt, std::nullopt,
                  c.strokeFill().color().alpha() == 0 ? c.strokeFill() : Fill(color));
}
Candle withColor(const Candle& c, Color color) { return Candle(withColor(c.body, color), withColor(c.topWick, color), withColor(c.bottomWick, color)); }

Candle widestOf(const std::vector<Candle>& candles) {
    return *std::max_element(candles.begin(), candles.end(), [](const Candle& a, const Candle& b) { return a.width() < b.width(); });
}

struct CandlestickLayerImpl : CartesianLayer::Impl {
    CandleProvider candleProvider;
    float minCandleBodyHeight = 1, candleSpacing = 4;
    bool scaleCandleWicks = false;
    CartesianLayerRangeProvider rangeProvider;
    std::optional<AxisPosition> verticalAxisPosition;

    ModelKind modelKind() const override { return ModelKind::Candlestick; }

    void updateMarkerTargets(CartesianDrawingContext& context, const CartesianChartModel& chartModel, size_t index) override {
        markerTargets.clear();
        if (index < chartModel.candlestickModels.size()) drawCandles(context, chartModel.candlestickModels[index], false);
    }
    void draw(CartesianDrawingContext& context, const CartesianChartModel& chartModel, size_t index) override {
        if (index >= chartModel.candlestickModels.size()) return;
        const CandlestickCartesianLayerModel& model = chartModel.candlestickModels[index];
        graphics::Canvas& canvas = *context.canvas;
        const Rect& layer = context.layerBounds;
        canvas.save();
        canvas.clipRect(layer);  // (Vico's BaseCartesianLayer: the layer area, this layer asking for no margins)
        drawCandles(context, model, true);
        canvas.restore();
    }

    // (drawing, or only working out what markers point at)
    void drawCandles(CartesianDrawingContext& context, const CandlestickCartesianLayerModel& model, bool drawing) {
        const CartesianChartRanges& ranges = context.ranges;
        const CartesianLayerDimensions& dims = context.layerDimensions;
        const Rect& layer = context.layerBounds;
        float direction = float(context.layoutDirectionMultiplier());
        CartesianChartRanges::YRange yRange = ranges.getYRange(verticalAxisPosition);
        float halfMaxCandleWidth = half(candleProvider.getWidestCandle(model.key(), model.extraStore()).width());
        float drawingStart = (context.isLtr() ? layer.x : layer.right()) + (dims.startPadding() - halfMaxCandleWidth * context.zoom) * direction - context.scroll;
        kt::Range<double> visibleXRange = context.getVisibleXRange();
        const auto& series = model.series();
        // (Vico's getSliceIndices, one candle of padding on each side)
        int size = int(series.size()), firstVisible = size, lastVisibleExclusive = size;
        for (int i = 0; i < size; ++i)
            if (series[size_t(i)].x >= visibleXRange.first) {
                firstVisible = i;
                break;
            }
        for (int i = firstVisible; i < size; ++i)
            if (series[size_t(i)].x > visibleXRange.last) {
                lastVisibleExclusive = i;
                break;
            }
        int from = std::max(firstVisible - 1, 0), toExclusive = std::min(lastVisibleExclusive + 1, size);
        auto yOf = [&](double value) { return layer.bottom() - float((value - yRange.minY) / yRange.length()) * layer.height; };
        for (int i = from; i < toExclusive; ++i) {
            const CandlestickCartesianLayerModel::Entry& entry = series[size_t(i)];
            Candle candle = candleProvider.getCandle(entry, model.key(), model.extraStore());
            float xSpacingMultiplier = float((entry.x - ranges.minX) / ranges.xStep);
            float bodyCenterX = drawingStart + direction * dims.xSpacing * xSpacingMultiplier + halfMaxCandleWidth * context.zoom;
            float bodyBottomY = yOf(std::min(entry.opening, entry.closing)), bodyTopY = yOf(std::max(entry.opening, entry.closing));
            float bottomWickY = yOf(entry.low), topWickY = yOf(entry.high);
            if (bodyBottomY - bodyTopY < minCandleBodyHeight) {
                bodyBottomY = half(bodyBottomY + bodyTopY) + half(minCandleBodyHeight);
                bodyTopY = bodyBottomY - minCandleBodyHeight;
            }
            if (!drawing && bodyCenterX > layer.x - 1 && bodyCenterX < layer.right() + 1) {  // (what a marker points at: the candle, its prices' colors)
                float limitedBottom = std::clamp(bodyBottomY, layer.y, layer.bottom()), limitedTop = std::clamp(bodyTopY, layer.y, layer.bottom());
                bool bullish = entry.absoluteChange == Change::Bullish, bearish = entry.absoluteChange == Change::Bearish;
                Fill bodyFill = candle.body.effectiveStrokeFill();
                float bodyHeight = limitedBottom - limitedTop;
                markerTargets[entry.x] = {std::make_shared<CandlestickCartesianLayerMarkerTarget>(
                    entry.x, bodyCenterX, entry, model.key(), bullish ? limitedBottom : limitedTop, bullish ? limitedTop : limitedBottom,
                    std::clamp(bottomWickY, layer.y, layer.bottom()), std::clamp(topWickY, layer.y, layer.bottom()),
                    extractColor(bodyFill, candle.body.thickness(), bodyHeight, bearish ? 1 : -1),
                    extractColor(bodyFill, candle.body.thickness(), bodyHeight, bearish ? -1 : 1),
                    extractColor(candle.bottomWick.effectiveStrokeFill(), candle.bottomWick.thickness(), bottomWickY - limitedBottom, -1),
                    extractColor(candle.topWick.effectiveStrokeFill(), candle.topWick.thickness(), topWickY - limitedTop))};
            }
            if (!drawing) continue;
            float wickFactor = scaleCandleWicks ? context.zoom : 1;
            candle.body.drawVertical(context, bodyCenterX, bodyTopY, bodyBottomY, context.zoom);
            candle.topWick.drawVertical(context, bodyCenterX, topWickY, bodyTopY, wickFactor);
            candle.bottomWick.drawVertical(context, bodyCenterX, bodyBottomY, bottomWickY, wickFactor);
        }
    }

    void updateChartRanges(CartesianChartRanges& ranges, const CartesianChartModel& chartModel, size_t index) override {
        if (index >= chartModel.candlestickModels.size()) return;
        const CandlestickCartesianLayerModel& m = chartModel.candlestickModels[index];
        const ExtraStore& extras = m.extraStore();
        ranges.tryUpdate(rangeProvider.getMinX(m.minX(), m.maxX(), extras), rangeProvider.getMaxX(m.minX(), m.maxX(), extras),
                         rangeProvider.getMinY(m.minY(), m.maxY(), extras), rangeProvider.getMaxY(m.minY(), m.maxY(), extras), verticalAxisPosition);
    }
    void updateDimensions(CartesianMeasuringContext& context, CartesianLayerDimensions& dimensions, const CartesianChartModel& chartModel,
                          size_t index) override {
        if (index >= chartModel.candlestickModels.size()) return;
        const CandlestickCartesianLayerModel& m = chartModel.candlestickModels[index];
        float candleWidth = candleProvider.getWidestCandle(m.key(), m.extraStore()).width();
        const CartesianLayerPadding& padding = context.layerPadding;
        dimensions.ensureValuesAtLeast(candleWidth + candleSpacing, half(candleWidth) + padding.scalableStart, half(candleWidth) + padding.scalableEnd,
                                       padding.unscalableStart, padding.unscalableEnd);
    }
    void updateLayerMargins(CartesianMeasuringContext&, CartesianLayerMargins&, const CartesianLayerDimensions&, const CartesianChartModel&,
                            size_t) override {}
    bool equals(const CartesianLayer::Impl& other) const override {
        auto* o = dynamic_cast<const CandlestickLayerImpl*>(&other);
        return o && candleProvider == o->candleProvider && minCandleBodyHeight == o->minCandleBodyHeight && candleSpacing == o->candleSpacing &&
               scaleCandleWicks == o->scaleCandleWicks && rangeProvider == o->rangeProvider && verticalAxisPosition == o->verticalAxisPosition;
    }
};

template <class T>
T rememberEqual(const T& made, CallSite site) {
    auto& slot = remember([] { return std::optional<T>(); }, site);
    if (!slot || !(*slot == made)) slot = made;
    return *slot;
}

} // namespace

// ---- The model ----

CandlestickCartesianLayerModel::Entry::Entry(double x, double opening, double closing, double low, double high, Change absoluteChange,
                                             Change relativeChange)
    : x(x), opening(opening), closing(closing), low(low), high(high), absoluteChange(absoluteChange), relativeChange(relativeChange) {
    if (!(low <= opening && low <= closing && low <= high)) throw std::invalid_argument("`low` can’t be greater than `opening`, `closing`, or `high`.");
    if (!(high >= opening && high >= closing)) throw std::invalid_argument("`high` can’t be less than `opening` or `closing`.");
}

CandlestickCartesianLayerModel::CandlestickCartesianLayerModel(std::vector<Entry> series, SeriesKey key, ExtraStore extraStore)
    : key_(std::move(key)), extraStore_(std::move(extraStore)) {
    if (series.empty()) throw std::invalid_argument("Series can’t be empty.");
    std::stable_sort(series.begin(), series.end(), [](const Entry& a, const Entry& b) { return a.x < b.x; });
    minY_ = std::numeric_limits<double>::infinity(), maxY_ = -std::numeric_limits<double>::infinity();
    for (const Entry& e : series) minY_ = std::min(minY_, e.low), maxY_ = std::max(maxY_, e.high);
    minX_ = series.front().x, maxX_ = series.back().x;
    series_ = std::move(series);
}
double CandlestickCartesianLayerModel::getXDeltaGcd() const {
    std::vector<double> xs;
    for (const Entry& e : series_) xs.push_back(e.x);
    return detail::xDeltaGcdOf(xs);
}
CandlestickCartesianLayerModel CandlestickCartesianLayerModel::fromPrices(const std::vector<double>& x, const std::vector<double>& opening,
                                                                          const std::vector<double>& closing, const std::vector<double>& low,
                                                                          const std::vector<double>& high, SeriesKey key) {
    return CandlestickCartesianLayerModel(seriesOf(x, opening, closing, low, high), std::move(key));
}
CandlestickCartesianLayerModel CandlestickCartesianLayerModel::build(const std::vector<double>& x, const std::vector<double>& opening,
                                                                     const std::vector<double>& closing, const std::vector<double>& low,
                                                                     const std::vector<double>& high, SeriesKey key) {
    return fromPrices(x, opening, closing, low, high, std::move(key));
}
CandlestickCartesianLayerModel CandlestickCartesianLayerModel::build(const std::vector<double>& opening, const std::vector<double>& closing,
                                                                     const std::vector<double>& low, const std::vector<double>& high, SeriesKey key) {
    return fromPrices(indicesOf(opening.size()), opening, closing, low, high, std::move(key));
}

void CartesianChartModelProducer::Transaction::candlestickModel(const std::vector<double>& x, const std::vector<double>& opening,
                                                                const std::vector<double>& closing, const std::vector<double>& low,
                                                                const std::vector<double>& high, SeriesKey key) {
    add(CandlestickCartesianLayerModel::build(x, opening, closing, low, high, std::move(key)));
}
void CartesianChartModelProducer::Transaction::candlestickModel(const std::vector<double>& opening, const std::vector<double>& closing,
                                                                const std::vector<double>& low, const std::vector<double>& high, SeriesKey key) {
    add(CandlestickCartesianLayerModel::build(opening, closing, low, high, std::move(key)));
}

// ---- Candles ----

Candle::Candle(LineComponent body) : body(body), topWick(wickOf(body)), bottomWick(topWick) {}
Candle::Candle(LineComponent body, LineComponent topWick) : body(std::move(body)), topWick(topWick), bottomWick(topWick) {}
Candle::Candle(LineComponent body, LineComponent topWick, LineComponent bottomWick)
    : body(std::move(body)), topWick(std::move(topWick)), bottomWick(std::move(bottomWick)) {}

CandleProvider CandleProvider::Absolute(Candle bullish, Candle neutral, Candle bearish) {
    CandleProvider p;
    p.getCandle = [bullish, neutral, bearish](const CandlestickCartesianLayerModel::Entry& entry, const SeriesKey&, const ExtraStore&) {
        return entry.absoluteChange == Change::Bullish ? bullish : entry.absoluteChange == Change::Neutral ? neutral : bearish;
    };
    p.candles = {bullish, neutral, bearish};
    p.getWidestCandle = [candles = p.candles](const SeriesKey&, const ExtraStore&) { return widestOf(candles); };
    return p;
}
CandleProvider CandleProvider::AbsoluteRelative(std::array<Candle, 9> candles) {
    CandleProvider p;
    p.getCandle = [candles](const CandlestickCartesianLayerModel::Entry& entry, const SeriesKey&, const ExtraStore&) {
        auto at = [](Change c) { return c == Change::Bullish ? 0 : c == Change::Neutral ? 1 : 2; };
        return candles[size_t(3 * at(entry.absoluteChange) + at(entry.relativeChange))];
    };
    p.candles.assign(candles.begin(), candles.end());
    p.getWidestCandle = [all = p.candles](const SeriesKey&, const ExtraStore&) { return widestOf(all); };
    return p;
}

CandleProvider detail::rememberAbsoluteCandles(std::optional<Candle> bullish, std::optional<Candle> neutral, std::optional<Candle> bearish,
                                                CallSite site) {
    KompozableScope scope(site);
    VicoTheme::CandlestickCartesianLayerColors colors = vicoTheme().candlestickCartesianLayerColors;
    LineComponent filled = vico::rememberLineComponent(Fill(colors.bullish), 8.f);  // (Vico's sharp filled candle, 8 dp)
    Candle b = bullish.value_or(Candle(filled));
    return CandleProvider::Absolute(b, neutral.value_or(withColor(b, colors.neutral)), bearish.value_or(withColor(b, colors.bearish)));
}

CandleProvider detail::rememberAbsoluteRelativeCandles(std::array<std::optional<Candle>, 9> given, CallSite site) {
    KompozableScope scope(site);
    VicoTheme::CandlestickCartesianLayerColors colors = vicoTheme().candlestickCartesianLayerColors;
    // (Vico's: hollow where the price rose from the opening or held, filled where it fell; colored by its change from
    // the candle before)
    LineComponent hollow = vico::rememberLineComponent(Fill::Transparent, 8.f, RectangleShape, Insets(), Fill(colors.bullish), 1.f);
    LineComponent filled = vico::rememberLineComponent(Fill(colors.bullish), 8.f);
    std::array<Candle, 9> c{Candle(hollow), Candle(hollow), Candle(hollow), Candle(hollow), Candle(hollow),
                            Candle(hollow), Candle(filled), Candle(filled), Candle(filled)};
    c[0] = given[0].value_or(Candle(hollow));
    c[1] = given[1].value_or(withColor(c[0], colors.neutral));
    c[2] = given[2].value_or(withColor(c[0], colors.bearish));
    c[3] = given[3].value_or(c[0]);
    c[4] = given[4].value_or(c[1]);
    c[5] = given[5].value_or(c[2]);
    c[6] = given[6].value_or(Candle(filled));
    c[7] = given[7].value_or(withColor(c[6], colors.neutral));
    c[8] = given[8].value_or(withColor(c[6], colors.bearish));
    return CandleProvider::AbsoluteRelative(c);
}

// ---- The layer ----

CandlestickCartesianLayer::CandlestickCartesianLayer(CandleProvider candleProvider, float minCandleBodyHeight, float candleSpacing, bool scaleCandleWicks,
                                                     CartesianLayerRangeProvider rangeProvider, std::optional<AxisPosition> verticalAxisPosition) {
    auto l = std::make_shared<CandlestickLayerImpl>();
    l->candleProvider = std::move(candleProvider), l->minCandleBodyHeight = minCandleBodyHeight, l->candleSpacing = candleSpacing;
    l->scaleCandleWicks = scaleCandleWicks, l->rangeProvider = std::move(rangeProvider), l->verticalAxisPosition = verticalAxisPosition;
    impl_ = l;
}

CandlestickCartesianLayer detail::rememberCandlestickCartesianLayer(std::optional<CandleProvider> candleProvider, float minCandleBodyHeight,
                                                                    float candleSpacing, bool scaleCandleWicks, CartesianLayerRangeProvider rangeProvider,
                                                                    std::optional<AxisPosition> verticalAxisPosition, CallSite site) {
    KompozableScope scope(site);
    CandleProvider provider = CandleProvider::absolute();  // (Vico's default; remembered either way, the groups the same)
    if (candleProvider) provider = *candleProvider;
    CandlestickCartesianLayer made(provider, minCandleBodyHeight, candleSpacing, scaleCandleWicks, std::move(rangeProvider), verticalAxisPosition);
    return rememberEqual(made, CallSite::current());
}

} // namespace kompoz::vico

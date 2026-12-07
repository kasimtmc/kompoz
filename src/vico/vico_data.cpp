// Vico's cartesian data (vico_cartesian.hpp): the models, the ranges and what provides them, value
// formatting, the model producer, the layer dimensions and margins.

#include "vico_internal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <stdexcept>

namespace kompoz::vico {

namespace {

constexpr int kDoubleGcdDecimals = 4;

double roundToNearest(double v, int decimals) {
    double multiplier = std::pow(10.f, decimals);  // (Vico's: a Float power)
    return roundedToNearest(v * multiplier) / multiplier;
}
double gcdWithImpl(double a, double b, double threshold) {
    while (true) {
        if (a < b) std::swap(a, b);
        if (std::abs(b) < threshold) return a;
        double r = a - std::floor(a / b) * b;
        a = b, b = r;
    }
}

} // namespace

double gcdWith(double a, double b) { return roundToNearest(gcdWithImpl(a, b, std::pow(10.0, -kDoubleGcdDecimals - 1)), kDoubleGcdDecimals); }

double detail::xDeltaGcdOf(const std::vector<double>& xs) {
    if (xs.empty()) return 1;
    std::optional<double> gcd;
    double previous = xs.front();
    for (size_t i = 1; i < xs.size(); ++i) {
        double delta = std::abs(xs[i] - previous);
        previous = xs[i];
        if (delta == 0) continue;
        if (gcd) {
            gcd = gcdWith(*gcd, delta);
            if (*gcd == 0) throw std::invalid_argument("The x-values are too precise. The maximum precision is four decimal places.");
        } else {
            gcd = delta;
        }
    }
    return gcd.value_or(1);
}

// ---- Models ----

ColumnCartesianLayerModel::ColumnCartesianLayerModel(std::vector<std::vector<ColumnCartesianLayerEntry>> series, std::vector<SeriesKey> seriesKeys,
                                                     ExtraStore extraStore)
    : SeriesLayerModel(std::move(series), std::move(seriesKeys), std::move(extraStore)) {
    // (each x's negative and positive values summed: the stacked columns' reach, as Vico's getAggregateYRange)
    std::map<double, std::pair<double, double>> sums;
    for (const auto& s : series_)
        for (const auto& e : s) {
            auto& [negative, positive] = sums[e.x];
            (e.y < 0 ? negative : positive) += e.y;
        }
    minAggregateY_ = std::numeric_limits<double>::infinity(), maxAggregateY_ = -std::numeric_limits<double>::infinity();
    for (const auto& [x, sum] : sums) minAggregateY_ = std::min(minAggregateY_, sum.first), maxAggregateY_ = std::max(maxAggregateY_, sum.second);
}

namespace {

template <class F>
void forEachModel(const CartesianChartModel& model, F f) {
    for (const auto& m : model.lineModels) f(m.minX(), m.maxX(), m.getXDeltaGcd());
    for (const auto& m : model.columnModels) f(m.minX(), m.maxX(), m.getXDeltaGcd());
    for (const auto& m : model.candlestickModels) f(m.minX(), m.maxX(), m.getXDeltaGcd());
}

} // namespace

double CartesianChartModel::minX() const {
    double r = std::numeric_limits<double>::infinity();
    forEachModel(*this, [&](double minX, double, double) { r = std::min(r, minX); });
    return empty() ? 0 : r;
}
double CartesianChartModel::maxX() const {
    double r = -std::numeric_limits<double>::infinity();
    forEachModel(*this, [&](double, double maxX, double) { r = std::max(r, maxX); });
    return empty() ? 0 : r;
}
double CartesianChartModel::getXDeltaGcd() const {
    std::optional<double> gcd;
    forEachModel(*this, [&](double, double, double g) { gcd = gcd ? gcdWith(*gcd, g) : g; });
    return gcd.value_or(1);
}

// ---- Ranges ----

CartesianChartRanges::YRange CartesianChartRanges::getYRange(std::optional<AxisPosition> axisPosition) const {
    auto it = yRanges_.find(axisPosition);
    if (it == yRanges_.end()) it = yRanges_.find(std::nullopt);
    return it == yRanges_.end() ? YRange{} : it->second;
}
void CartesianChartRanges::tryUpdate(double minX, double maxX, double minY, double maxY, std::optional<AxisPosition> axisPosition) {
    this->minX = hasX_ ? std::min(this->minX, minX) : minX;
    this->maxX = hasX_ ? std::max(this->maxX, maxX) : maxX;
    hasX_ = true;
    auto update = [&](std::optional<AxisPosition> key) {
        auto it = yRanges_.find(key);
        if (it == yRanges_.end()) yRanges_[key] = {minY, maxY};
        else it->second = {std::min(it->second.minY, minY), std::max(it->second.maxY, maxY)};
    };
    update(std::nullopt);
    if (axisPosition) update(axisPosition);
}
void CartesianChartRanges::reset() {
    minX = maxX = 0, xStep = 1, hasX_ = false;
    yRanges_.clear();
}

namespace {

double defaultMinY(double minY, double) { return std::min(minY, 0.0); }
double defaultMaxY(double minY, double maxY) { return minY == 0 && maxY == 0 ? 1 : std::max(maxY, 0.0); }

// (Vico's Auto: the value rounded away from zero at a tenth of the larger's magnitude)
double roundAuto(double v, double other) {
    double a = std::abs(v);
    double base = std::pow(10.0, std::floor(std::log10(std::max(a, std::abs(other)))) - 1);
    return (v > 0 ? 1 : v < 0 ? -1 : 0) * std::ceil(a / base) * base;
}

} // namespace

CartesianLayerRangeProvider CartesianLayerRangeProvider::auto_() {
    CartesianLayerRangeProvider p;
    p.getMinX = [](double minX, double, const ExtraStore&) { return minX; };
    p.getMaxX = [](double, double maxX, const ExtraStore&) { return maxX; };
    p.getMinY = [](double minY, double maxY, const ExtraStore&) { return (minY == 0 && maxY == 0) || minY >= 0 ? 0.0 : roundAuto(minY, maxY); };
    p.getMaxY = [](double minY, double maxY, const ExtraStore&) {
        return minY == 0 && maxY == 0 ? 1.0 : maxY <= 0 ? 0.0 : roundAuto(maxY, minY);
    };
    p.key = "auto";
    return p;
}
CartesianLayerRangeProvider CartesianLayerRangeProvider::fixed(std::optional<double> minX, std::optional<double> maxX, std::optional<double> minY,
                                                               std::optional<double> maxY) {
    CartesianLayerRangeProvider p;
    p.getMinX = [minX](double x, double, const ExtraStore&) { return minX.value_or(x); };
    p.getMaxX = [maxX](double, double x, const ExtraStore&) { return maxX.value_or(x); };
    p.getMinY = [minY](double a, double b, const ExtraStore&) { return minY ? *minY : defaultMinY(a, b); };
    p.getMaxY = [maxY](double a, double b, const ExtraStore&) { return maxY ? *maxY : defaultMaxY(a, b); };
    auto part = [](const std::optional<double>& v) { return v ? std::to_string(*v) : std::string("-"); };
    p.key = "fixed:" + part(minX) + "," + part(maxX) + "," + part(minY) + "," + part(maxY);
    return p;
}
CartesianLayerRangeProvider CartesianLayerRangeProvider::Intrinsic() {
    CartesianLayerRangeProvider p;
    p.getMinX = [](double minX, double, const ExtraStore&) { return minX; };
    p.getMaxX = [](double, double maxX, const ExtraStore&) { return maxX; };
    p.getMinY = [](double minY, double, const ExtraStore&) { return minY; };
    p.getMaxY = [](double, double maxY, const ExtraStore&) { return maxY; };
    p.key = "intrinsic";
    return p;
}

// ---- Value formatting ----

CartesianValueFormatter CartesianValueFormatter::decimal(int decimalCount, std::string decimalSeparator, std::string thousandsSeparator,
                                                         std::string prefix, std::string suffix) {
    std::string key = "decimal:" + std::to_string(decimalCount) + '\x1f' + decimalSeparator + '\x1f' + thousandsSeparator + '\x1f' + prefix + '\x1f' + suffix;
    return CartesianValueFormatter(
        [=](const CartesianMeasuringContext&, double value, std::optional<AxisPosition>) {
            return formatVicoValue(value, decimalCount, decimalSeparator, thousandsSeparator, prefix, suffix);
        },
        key);
}
CartesianValueFormatter CartesianValueFormatter::yPercent(int decimalCount) {
    return CartesianValueFormatter(
        [=](const CartesianMeasuringContext& context, double value, std::optional<AxisPosition> verticalAxisPosition) {
            return formatVicoValue(100 * value / context.ranges.getYRange(verticalAxisPosition).maxY, decimalCount, ".", "", "", "%");
        },
        "yPercent:" + std::to_string(decimalCount));
}

// (an axis label's: never blank, as Vico checks)
std::string formatForAxis(const CartesianValueFormatter& formatter, const CartesianMeasuringContext& context, double value,
                          std::optional<AxisPosition> verticalAxisPosition) {
    std::string s = formatter.format(context, value, verticalAxisPosition);
    if (s.find_first_not_of(" \t\n") == std::string::npos)
        throw std::logic_error("`CartesianValueFormatter.format` returned a blank string. Use `HorizontalAxis.ItemPlacer` and "
                               "`VerticalAxis.ItemPlacer`, not blank strings, to control which x- and y-values are labeled.");
    return s;
}

// ---- Dimensions and margins ----

float CartesianLayerDimensions::getScalableContentWidth(const CartesianMeasuringContext& context) const {
    return xSpacing * float(context.ranges.xLength() / context.ranges.xStep) + scalablePadding();
}
float CartesianLayerDimensions::getContentWidth(const CartesianMeasuringContext& context) const {
    return getScalableContentWidth(context) + unscalablePadding();
}
void CartesianLayerDimensions::ensureValuesAtLeast(float xSpacing, float scalableStartPadding, float scalableEndPadding, float unscalableStartPadding,
                                                   float unscalableEndPadding) {
    this->xSpacing = std::max(this->xSpacing, xSpacing);
    this->scalableStartPadding = std::max(this->scalableStartPadding, scalableStartPadding);
    this->scalableEndPadding = std::max(this->scalableEndPadding, scalableEndPadding);
    this->unscalableStartPadding = std::max(this->unscalableStartPadding, unscalableStartPadding);
    this->unscalableEndPadding = std::max(this->unscalableEndPadding, unscalableEndPadding);
}

void CartesianLayerMargins::ensureValuesAtLeast(float start, float top, float end, float bottom) {
    this->start = std::max(this->start, start), this->top = std::max(this->top, top);
    this->end = std::max(this->end, end), this->bottom = std::max(this->bottom, bottom);
}
void CartesianLayerMargins::ensureHorizontalAtLeast(float start, float end) {
    this->start = std::max(this->start, start), this->end = std::max(this->end, end);
}

kt::Range<double> CartesianMeasuringContext::getFullXRange(const CartesianLayerDimensions& d) const {
    return {ranges.minX - d.startPadding() / d.xSpacing * ranges.xStep, ranges.maxX + d.endPadding() / d.xSpacing * ranges.xStep};
}
kt::Range<double> CartesianDrawingContext::getVisibleXRange() const {
    kt::Range<double> full = getFullXRange(layerDimensions);
    double start = full.first + layoutDirectionMultiplier() * scroll / layerDimensions.xSpacing * ranges.xStep;
    return {start, start + layerBounds.width / layerDimensions.xSpacing * ranges.xStep};
}

// ---- The producer ----

struct CartesianChartModelProducer::Data {
    std::mutex mutex;
    std::optional<CartesianChartModel> model;
    bool committed = false;
    MutableState<uint64_t> version = mutableStateOf<uint64_t>(0);
};

CartesianChartModelProducer::CartesianChartModelProducer() : data_(std::make_shared<Data>()) {}

void CartesianChartModelProducer::Transaction::lineModel(const std::function<void(LineCartesianLayerModel::BuilderScope&)>& block) {
    LineCartesianLayerModel::BuilderScope scope;
    block(scope);
    model_.lineModels.emplace_back(std::move(scope.built), std::move(scope.keys));
}
void CartesianChartModelProducer::Transaction::columnModel(const std::function<void(ColumnCartesianLayerModel::BuilderScope&)>& block) {
    ColumnCartesianLayerModel::BuilderScope scope;
    block(scope);
    model_.columnModels.emplace_back(std::move(scope.built), std::move(scope.keys));
}
void CartesianChartModelProducer::Transaction::extras(const std::function<void(ExtraStore&)>& block) { block(model_.extraStore); }

Task CartesianChartModelProducer::runTransaction(std::function<void(Transaction&)> block) const {
    auto data = data_;
    Transaction transaction;
    block(transaction);
    // (the layers' models carry the transaction's extras, as Vico's completed partials)
    const ExtraStore& extras = transaction.model_.extraStore;
    for (auto& m : transaction.model_.lineModels) m = LineCartesianLayerModel(m.series(), m.seriesKeys(), extras);
    for (auto& m : transaction.model_.columnModels) m = ColumnCartesianLayerModel(m.series(), m.seriesKeys(), extras);
    for (auto& m : transaction.model_.candlestickModels) m = CandlestickCartesianLayerModel(m.series(), m.key(), extras);
    std::optional<CartesianChartModel> model;
    if (!transaction.model_.empty()) model = std::move(transaction.model_);
    {
        std::lock_guard lock(data->mutex);
        if (data->committed && data->model == model) co_return;  // (the same as the last: nothing to update)
        data->model = std::move(model);
        data->committed = true;
    }
    data->version.set(data->version.get() + 1);
    co_return;
}

std::optional<CartesianChartModel> CartesianChartModelProducer::model() const {
    std::lock_guard lock(data_->mutex);
    return data_->model;
}
MutableState<uint64_t> CartesianChartModelProducer::version() const { return data_->version; }

} // namespace kompoz::vico

#pragma once

// Vico's cartesian charts (vico.hpp): the model, its producer, layers, axes, the chart and its host.

#include "vico.hpp"

namespace kompoz::vico {

// ---- Data ----

// Where an axis is (Vico's Axis.Position): a vertical one at the start or the end, a horizontal one
// at the top or the bottom. A layer's y-values follow a vertical one (none: the shared range).
enum class AxisPosition { Start, Top, End, Bottom };
inline bool isVertical(AxisPosition p) { return p == AxisPosition::Start || p == AxisPosition::End; }

namespace detail {  // (the remembered axes' and lines' constants' implementations: vico_named.hpp)
template <AxisPosition P>
struct RememberVerticalAxis;
template <AxisPosition P>
struct RememberHorizontalAxis;
struct RememberLine;
struct RememberAbsoluteCandles;
struct RememberAbsoluteRelativeCandles;
} // namespace detail

// A series' key (Vico's Any): a number, a text or Unit; by default the series' index. A column
// layer's StackKeyProvider stacks the series by theirs.
class SeriesKey {
public:
    SeriesKey() = default;
    template <class N>
        requires(std::is_integral_v<N> && !std::is_same_v<N, bool>)
    SeriesKey(N n) : value_((long long)n) {}
    template <class N>
        requires std::is_floating_point_v<N>
    SeriesKey(N n) : value_(double(n)) {}
    SeriesKey(std::string s) : value_(std::move(s)) {}
    SeriesKey(const char* s) : value_(std::string(s)) {}
    SeriesKey(kt::UnitValue) {}
    bool isUnit() const { return std::holds_alternative<std::monostate>(value_); }
    friend bool operator==(const SeriesKey&, const SeriesKey&) = default;
    friend auto operator<=>(const SeriesKey&, const SeriesKey&) = default;

private:
    std::variant<std::monostate, long long, double, std::string> value_;
};

// One series' point (Vico's LineCartesianLayerModel.Entry): its key and index the series'.
struct LineCartesianLayerEntry {
    double x = 0, y = 0;
    SeriesKey seriesKey;
    int seriesIndex = 0;
    friend bool operator==(const LineCartesianLayerEntry&, const LineCartesianLayerEntry&) = default;
};
// One column's value (Vico's ColumnCartesianLayerModel.Entry).
struct ColumnCartesianLayerEntry {
    double x = 0, y = 0;
    SeriesKey seriesKey;
    int seriesIndex = 0;
    friend bool operator==(const ColumnCartesianLayerEntry&, const ColumnCartesianLayerEntry&) = default;
};

namespace detail {
double xDeltaGcdOf(const std::vector<double>& xs);  // (the entries' x-values, one series after another)
template <class C>
concept NumberCollection = requires(const C& c) {
    std::begin(c);
    requires std::is_arithmetic_v<std::remove_cvref_t<decltype(*std::begin(c))>>;
};
} // namespace detail

// A layer's data in series (what Vico's line and column models share): each series sorted by x, its
// entries given its key and index; the ranges of x and y.
template <class E>
class SeriesLayerModel {
public:
    explicit SeriesLayerModel(std::vector<std::vector<E>> series, std::vector<SeriesKey> seriesKeys = {}, ExtraStore extraStore = {})
        : extraStore_(std::move(extraStore)) {
        if (series.empty()) throw std::invalid_argument("At least one series should be added.");
        if (seriesKeys.empty())
            for (size_t i = 0; i < series.size(); ++i) seriesKeys.push_back(SeriesKey(int(i)));
        if (seriesKeys.size() != series.size()) throw std::invalid_argument("`series` and `seriesKeys` must have the same size.");
        for (size_t i = 0; i < seriesKeys.size(); ++i)
            for (size_t j = i + 1; j < seriesKeys.size(); ++j)
                if (seriesKeys[i] == seriesKeys[j]) throw std::invalid_argument("Series keys must be unique.");
        minX_ = minY_ = std::numeric_limits<double>::infinity();
        maxX_ = maxY_ = -std::numeric_limits<double>::infinity();
        for (size_t i = 0; i < series.size(); ++i) {
            auto& entries = series[i];
            if (entries.empty()) throw std::invalid_argument("Series can’t be empty.");
            std::stable_sort(entries.begin(), entries.end(), [](const E& a, const E& b) { return a.x < b.x; });
            for (E& e : entries) {
                e.seriesKey = seriesKeys[i], e.seriesIndex = int(i);
                minY_ = std::min(minY_, e.y), maxY_ = std::max(maxY_, e.y);
            }
            minX_ = std::min(minX_, entries.front().x), maxX_ = std::max(maxX_, entries.back().x);
        }
        series_ = std::move(series), seriesKeys_ = std::move(seriesKeys);
    }
    const std::vector<std::vector<E>>& series() const { return series_; }
    const std::vector<SeriesKey>& seriesKeys() const { return seriesKeys_; }
    double minX() const { return minX_; }
    double maxX() const { return maxX_; }
    double minY() const { return minY_; }
    double maxY() const { return maxY_; }
    const ExtraStore& extraStore() const { return extraStore_; }
    double getXDeltaGcd() const {
        std::vector<double> xs;
        for (const auto& s : series_)
            for (const E& e : s) xs.push_back(e.x);
        return detail::xDeltaGcdOf(xs);
    }
    friend bool operator==(const SeriesLayerModel&, const SeriesLayerModel&) = default;

    // lineModel { series(13, 8, 7); series(x = listOf(…), y = listOf(…), key = "b") }: each a series,
    // its key by its place or by name (none: its index).
    class BuilderScope {
    public:
        void series(const std::vector<double>& x, const std::vector<double>& y, std::optional<SeriesKey> key = std::nullopt) {
            std::vector<E> entries;
            for (size_t i = 0; i < std::min(x.size(), y.size()); ++i) entries.push_back(E{x[i], y[i]});
            keys.push_back(key ? *key : SeriesKey(int(built.size())));
            built.push_back(std::move(entries));
        }
        template <detail::NumberCollection C>
        void series(const C& y, std::optional<SeriesKey> key = std::nullopt) {
            std::vector<double> xs, ys(std::begin(y), std::end(y));
            for (size_t i = 0; i < ys.size(); ++i) xs.push_back(double(i));
            series(xs, ys, std::move(key));
        }
        template <detail::NumberCollection C1, detail::NumberCollection C2>
        void series(const C1& x, const C2& y, std::optional<SeriesKey> key = std::nullopt) {
            series(std::vector<double>(std::begin(x), std::end(x)), std::vector<double>(std::begin(y), std::end(y)), std::move(key));
        }
        template <class... N>
            requires(sizeof...(N) > 0 && (std::is_arithmetic_v<std::decay_t<N>> && ...))
        void series(N... y) {
            series(std::vector<double>{double(y)...});
        }
        // (key = … by name, last)
        template <class... A>
            requires(sizeof...(A) > 1 && ::kompoz::detail::anyNamedArgument<A...>)
        void series(A&&... args) {
            auto all = std::forward_as_tuple(std::forward<A>(args)...);
            SeriesKey key(std::get<sizeof...(A) - 1>(all).value);
            [&]<size_t... I>(std::index_sequence<I...>) {
                if constexpr (sizeof...(I) == 1 && (detail::NumberCollection<std::remove_cvref_t<std::tuple_element_t<I, std::tuple<A...>>>> && ...))
                    series(std::get<I>(all)..., std::optional<SeriesKey>(key));
                else if constexpr (sizeof...(I) == 2 &&
                                   (detail::NumberCollection<std::remove_cvref_t<std::tuple_element_t<I, std::tuple<A...>>>> && ...))
                    series(std::get<I>(all)..., std::optional<SeriesKey>(key));
                else
                    series(std::vector<double>{double(std::get<I>(all))...}, std::optional<SeriesKey>(key));
            }(std::make_index_sequence<sizeof...(A) - 1>{});
        }
        std::vector<std::vector<E>> built;
        std::vector<SeriesKey> keys;
    };

protected:
    std::vector<std::vector<E>> series_;
    std::vector<SeriesKey> seriesKeys_;
    double minX_ = 0, maxX_ = 0, minY_ = 0, maxY_ = 0;
    ExtraStore extraStore_;
};

// A line layer's data (Vico's LineCartesianLayerModel): series of points.
class LineCartesianLayerModel : public SeriesLayerModel<LineCartesianLayerEntry> {
public:
    using SeriesLayerModel::SeriesLayerModel;
    // LineCartesianLayerModel.build { series(…) }
    static LineCartesianLayerModel build(const std::function<void(BuilderScope&)>& block) {
        BuilderScope scope;
        block(scope);
        return LineCartesianLayerModel(std::move(scope.built), std::move(scope.keys));
    }
    friend bool operator==(const LineCartesianLayerModel&, const LineCartesianLayerModel&) = default;
};

// A column layer's data (Vico's ColumnCartesianLayerModel): series of columns; the sums of each x's
// negative and positive values give the stacked range (minAggregateY, maxAggregateY).
class ColumnCartesianLayerModel : public SeriesLayerModel<ColumnCartesianLayerEntry> {
public:
    explicit ColumnCartesianLayerModel(std::vector<std::vector<ColumnCartesianLayerEntry>> series, std::vector<SeriesKey> seriesKeys = {},
                                       ExtraStore extraStore = {});
    double minAggregateY() const { return minAggregateY_; }
    double maxAggregateY() const { return maxAggregateY_; }
    // ColumnCartesianLayerModel.build { series(…) }
    static ColumnCartesianLayerModel build(const std::function<void(BuilderScope&)>& block) {
        BuilderScope scope;
        block(scope);
        return ColumnCartesianLayerModel(std::move(scope.built), std::move(scope.keys));
    }
    friend bool operator==(const ColumnCartesianLayerModel&, const ColumnCartesianLayerModel&) = default;

private:
    double minAggregateY_ = 0, maxAggregateY_ = 0;
};

// A candlestick layer's data (Vico's CandlestickCartesianLayerModel): one series of candles, each an
// x's opening, closing, low and high prices, and how it changed: from its opening (absoluteChange)
// and from the candle before's closing (relativeChange).
class CandlestickCartesianLayerModel {
public:
    enum class Change { Bullish, Bearish, Neutral };
    struct Entry {
        double x = 0, opening = 0, closing = 0, low = 0, high = 0;
        Change absoluteChange = Change::Neutral, relativeChange = Change::Neutral;
        Entry(double x, double opening, double closing, double low, double high, Change absoluteChange, Change relativeChange);
        friend bool operator==(const Entry&, const Entry&) = default;
    };
    explicit CandlestickCartesianLayerModel(std::vector<Entry> series, SeriesKey key = SeriesKey(0), ExtraStore extraStore = {});
    const std::vector<Entry>& series() const { return series_; }
    const SeriesKey& key() const { return key_; }
    double minX() const { return minX_; }
    double maxX() const { return maxX_; }
    double minY() const { return minY_; }
    double maxY() const { return maxY_; }
    const ExtraStore& extraStore() const { return extraStore_; }
    double getXDeltaGcd() const;
    friend bool operator==(const CandlestickCartesianLayerModel&, const CandlestickCartesianLayerModel&) = default;
    // CandlestickCartesianLayerModel.build(x, opening, closing, low, high, key) (no x: 0, 1, 2…), the
    // changes worked out from the prices.
    static CandlestickCartesianLayerModel build(const std::vector<double>& x, const std::vector<double>& opening, const std::vector<double>& closing,
                                                const std::vector<double>& low, const std::vector<double>& high, SeriesKey key = SeriesKey(0));
    static CandlestickCartesianLayerModel build(const std::vector<double>& opening, const std::vector<double>& closing, const std::vector<double>& low,
                                                const std::vector<double>& high, SeriesKey key = SeriesKey(0));
    template <class... A>
        requires(sizeof...(A) >= 4)
    static CandlestickCartesianLayerModel build(A&&... args);  // (any collections of numbers; key by name: vico_named.hpp)

private:
    // (what the build overloads all come to: x given)
    static CandlestickCartesianLayerModel fromPrices(const std::vector<double>& x, const std::vector<double>& opening, const std::vector<double>& closing,
                                                     const std::vector<double>& low, const std::vector<double>& high, SeriesKey key);
    std::vector<Entry> series_;
    SeriesKey key_;
    double minX_ = 0, maxX_ = 0, minY_ = 0, maxY_ = 0;
    ExtraStore extraStore_;
};

// A chart's data (Vico's CartesianChartModel): its layers' models, each kind in the order of its
// layers, and the extras. CartesianChartModel(lineModel, columnModel, …) as Vico's.
class CartesianChartModel {
public:
    std::vector<LineCartesianLayerModel> lineModels;
    std::vector<ColumnCartesianLayerModel> columnModels;
    std::vector<CandlestickCartesianLayerModel> candlestickModels;
    ExtraStore extraStore;
    CartesianChartModel() = default;
    template <class... M>
        requires(sizeof...(M) > 0 && ((std::is_same_v<std::remove_cvref_t<M>, LineCartesianLayerModel> ||
                                       std::is_same_v<std::remove_cvref_t<M>, ColumnCartesianLayerModel> ||
                                       std::is_same_v<std::remove_cvref_t<M>, CandlestickCartesianLayerModel>) && ...))
    explicit CartesianChartModel(M&&... models) {
        (add(std::forward<M>(models)), ...);
    }
    void add(LineCartesianLayerModel m) { lineModels.push_back(std::move(m)); }
    void add(ColumnCartesianLayerModel m) { columnModels.push_back(std::move(m)); }
    void add(CandlestickCartesianLayerModel m) { candlestickModels.push_back(std::move(m)); }
    double minX() const;
    double maxX() const;
    double width() const { return maxX() - minX(); }
    double getXDeltaGcd() const;
    bool empty() const { return lineModels.empty() && columnModels.empty() && candlestickModels.empty(); }
    friend bool operator==(const CartesianChartModel&, const CartesianChartModel&) = default;
};

// The ranges a chart draws (Vico's CartesianChartRanges): x from min to max a step apart, y per
// vertical axis (none: the shared range).
class CartesianChartRanges {
public:
    struct YRange {
        double minY = 0, maxY = 0;
        double length() const { return maxY - minY; }
    };
    double minX = 0, maxX = 0, xStep = 1;
    double xLength() const { return maxX - minX; }
    YRange getYRange(std::optional<AxisPosition> axisPosition) const;
    void tryUpdate(double minX, double maxX, double minY, double maxY, std::optional<AxisPosition> axisPosition);
    void reset();

private:
    bool hasX_ = false;
    std::map<std::optional<AxisPosition>, YRange> yRanges_;
};
using MutableCartesianChartRanges = CartesianChartRanges;

// How a layer's ranges come from its data (Vico's CartesianLayerRangeProvider): auto (rounded,
// including 0), fixed values, or its data's own (Intrinsic).
class CartesianLayerRangeProvider {
public:
    std::function<double(double minX, double maxX, const ExtraStore&)> getMinX, getMaxX;
    std::function<double(double minY, double maxY, const ExtraStore&)> getMinY, getMaxY;
    std::string key;
    static CartesianLayerRangeProvider auto_();
    static CartesianLayerRangeProvider fixed(std::optional<double> minX = {}, std::optional<double> maxX = {}, std::optional<double> minY = {},
                                             std::optional<double> maxY = {});
    static CartesianLayerRangeProvider Intrinsic();
    template <class... A>
        requires(::kompoz::detail::anyNamedArgument<A...>)
    static CartesianLayerRangeProvider fixed(A&&... args);  // (fixed(minY = 0.0, maxY = 10.0): vico_named.hpp)
    friend bool operator==(const CartesianLayerRangeProvider& a, const CartesianLayerRangeProvider& b) { return !a.key.empty() && a.key == b.key; }
};

class CartesianMeasuringContext;
class CartesianDrawingContext;

// How values become labels (Vico's CartesianValueFormatter): decimal (its decimals, separators,
// prefix and suffix) or a percentage of the y-range's top.
class CartesianValueFormatter {
public:
    using Format = std::function<std::string(const CartesianMeasuringContext&, double value, std::optional<AxisPosition> verticalAxisPosition)>;
    CartesianValueFormatter(Format format, std::string key = {}) : format_(std::move(format)), key_(std::move(key)) {}
    std::string format(const CartesianMeasuringContext& context, double value, std::optional<AxisPosition> verticalAxisPosition) const {
        return format_(context, value, verticalAxisPosition);
    }
    static CartesianValueFormatter decimal(int decimalCount = 2, std::string decimalSeparator = ".", std::string thousandsSeparator = "",
                                           std::string prefix = "", std::string suffix = "");
    static CartesianValueFormatter yPercent(int decimalCount = 2);
    template <class... A>
        requires(::kompoz::detail::anyNamedArgument<A...>)
    static CartesianValueFormatter decimal(A&&... args);  // (decimal(decimalCount = 0, suffix = " °C"): vico_named.hpp)
    template <class... A>
        requires(::kompoz::detail::anyNamedArgument<A...>)
    static CartesianValueFormatter yPercent(A&&... args);
    friend bool operator==(const CartesianValueFormatter& a, const CartesianValueFormatter& b) {
        return !a.key_.empty() && a.key_ == b.key_;
    }

private:
    Format format_;
    std::string key_;
};

// ---- Layout ----

// Padding added at a layer's ends (Vico's CartesianLayerPadding), scaled with zoom or not.
struct CartesianLayerPadding {
    float scalableStart = 0, scalableEnd = 0, unscalableStart = 0, unscalableEnd = 0;
    friend bool operator==(const CartesianLayerPadding&, const CartesianLayerPadding&) = default;
};

// The x spacing and end paddings a chart's layers need (Vico's CartesianLayerDimensions).
struct CartesianLayerDimensions {
    float xSpacing = 0, scalableStartPadding = 0, scalableEndPadding = 0, unscalableStartPadding = 0, unscalableEndPadding = 0;
    float startPadding() const { return scalableStartPadding + unscalableStartPadding; }
    float endPadding() const { return scalableEndPadding + unscalableEndPadding; }
    float scalablePadding() const { return scalableStartPadding + scalableEndPadding; }
    float unscalablePadding() const { return unscalableStartPadding + unscalableEndPadding; }
    float padding() const { return startPadding() + endPadding(); }
    float getScalableContentWidth(const CartesianMeasuringContext& context) const;
    float getContentWidth(const CartesianMeasuringContext& context) const;
    void ensureValuesAtLeast(float xSpacing = 0, float scalableStartPadding = 0, float scalableEndPadding = 0, float unscalableStartPadding = 0,
                             float unscalableEndPadding = 0);
    void clear() { *this = {}; }
};
using MutableCartesianLayerDimensions = CartesianLayerDimensions;

// Room around the layer area (Vico's CartesianLayerMargins): what axes, labels and lines need.
struct CartesianLayerMargins {
    float start = 0, top = 0, end = 0, bottom = 0;
    float vertical() const { return top + bottom; }
    float horizontal() const { return start + end; }
    float getLeft(bool ltr) const { return ltr ? start : end; }
    float getRight(bool ltr) const { return ltr ? end : start; }
    void ensureValuesAtLeast(float start, float top, float end, float bottom);
    void ensureHorizontalAtLeast(float start, float end);
    void clear() { *this = {}; }
};

// What measuring a cartesian chart has (Vico's CartesianMeasuringContext).
class CartesianMeasuringContext : public virtual MeasuringContext {
public:
    CartesianChartModel model;
    CartesianChartRanges ranges;
    bool scrollEnabled = false, zoomEnabled = false;
    CartesianLayerPadding layerPadding;
    std::optional<double> markerX;
    // The x-values the layers span, their paddings added.
    kt::Range<double> getFullXRange(const CartesianLayerDimensions& layerDimensions) const;
};

// What drawing one has (Vico's CartesianDrawingContext): the layer area, its dimensions, the
// scroll and zoom.
class CartesianDrawingContext : public CartesianMeasuringContext, public DrawingContext {
public:
    Rect layerBounds;
    CartesianLayerDimensions layerDimensions;
    float scroll = 0, zoom = 1;
    // The x-values in view (the layer area's ends).
    kt::Range<double> getVisibleXRange() const;
};

// ---- Axes ----

// An axis's size (Vico's BaseAxis.Size): what its labels need (between min and max), fixed, or a
// text's.
struct AxisSize {
    enum class Kind { Auto, Fixed, Text } kind = Kind::Auto;
    float min = 0, max = kInfinity, value = 0;
    std::string text;
    static AxisSize Auto(float min = 0, float max = kInfinity) { return {Kind::Auto, min, max, 0, {}}; }
    static AxisSize Fixed(float value) { return {Kind::Fixed, 0, kInfinity, value, {}}; }
    static AxisSize Text(std::string text) { return {Kind::Text, 0, kInfinity, 0, std::move(text)}; }
    template <class... A>
        requires(::kompoz::detail::anyNamedArgument<A...>)
    static AxisSize Auto(A&&... args);  // (Auto(min = 24): vico_named.hpp)
    template <class... A>
        requires(::kompoz::detail::anyNamedArgument<A...>)
    static AxisSize Fixed(A&&... args);
    template <class... A>
        requires(::kompoz::detail::anyNamedArgument<A...>)
    static AxisSize Text(A&&... args);
    friend bool operator==(const AxisSize&, const AxisSize&) = default;
};
enum class AxisTickPosition { Outside, Inside, Cross };
enum class AxisLineDrawingOrder { UnderLayers, OverLayers };
enum class AxisTitlePosition { Side, End };

// What both axes' parameters are (Vico's BaseAxis.Size, .TickPosition, .LineDrawingOrder,
// .TitlePosition): BaseAxis.Size.Fixed(48.dp), BaseAxis.TickPosition.Inside.
struct BaseAxis {
    using Size = AxisSize;
    using TickPosition = AxisTickPosition;
    using LineDrawingOrder = AxisLineDrawingOrder;
    using TitlePosition = AxisTitlePosition;
};

// An axis (Vico's Axis): measured into the chart's margins, drawn under and over the layers.
class Axis {
public:
    struct Impl {
        virtual ~Impl() = default;
        virtual AxisPosition position() const = 0;
        Rect bounds;
        std::vector<Rect> restrictedBounds;
        virtual void drawUnderLayers(CartesianDrawingContext& context, const std::map<AxisPosition, Rect>& axisLineBounds) = 0;
        virtual void drawOverLayers(CartesianDrawingContext& context, const std::map<AxisPosition, Rect>& axisLineBounds) = 0;
        virtual void updateLayerDimensions(CartesianMeasuringContext& context, CartesianLayerDimensions& layerDimensions) = 0;
        virtual void updateLineBounds(CartesianDrawingContext& context, Rect& lineBounds) = 0;
        virtual void updateLayerMargins(CartesianMeasuringContext& context, CartesianLayerMargins& margins, const CartesianLayerDimensions& dimensions) = 0;
        virtual void updateHorizontalLayerMargins(CartesianMeasuringContext& context, CartesianLayerMargins& margins, float layerHeight) = 0;
        virtual bool equals(const Impl& other) const { return this == &other; }
        bool isNotInRestrictedBounds(const Rect& r) const;
    };
    Axis() = default;
    explicit Axis(std::shared_ptr<Impl> impl) : impl_(std::move(impl)) {}
    explicit operator bool() const { return impl_ != nullptr; }
    Impl* impl() const { return impl_.get(); }
    AxisPosition position() const { return impl_->position(); }
    // Vico's Axis.Position.Vertical.Start and the others (a layer's verticalAxisPosition).
    struct Position {
        struct Vertical {
            static constexpr AxisPosition Start = AxisPosition::Start, End = AxisPosition::End;
        };
        struct Horizontal {
            static constexpr AxisPosition Top = AxisPosition::Top, Bottom = AxisPosition::Bottom;
        };
    };
    friend bool operator==(const Axis& a, const Axis& b) { return a.impl_ == b.impl_ || (a.impl_ && b.impl_ && a.impl_->equals(*b.impl_)); }

protected:
    std::shared_ptr<Impl> impl_;
};

// A vertical axis at the start or the end (Vico's VerticalAxis): its labels inside or outside,
// placed by its ItemPlacer (a step apart, or so many).
class VerticalAxis : public Axis {
public:
    enum class HorizontalLabelPosition { Outside, Inside };
    // Which y-values are labeled and lined (Vico's VerticalAxis.ItemPlacer).
    class ItemPlacer {
    public:
        struct Impl {
            virtual ~Impl() = default;
            virtual bool getShiftTopLines(const CartesianDrawingContext&) const { return true; }
            virtual std::vector<double> getLabelValues(const CartesianDrawingContext& context, float axisHeight, float maxLabelHeight,
                                                       AxisPosition position) const = 0;
            virtual std::vector<double> getWidthMeasurementLabelValues(const CartesianMeasuringContext& context, float axisHeight, float maxLabelHeight,
                                                                       AxisPosition position) const = 0;
            virtual std::vector<double> getHeightMeasurementLabelValues(const CartesianMeasuringContext& context, AxisPosition position) const = 0;
            virtual std::optional<std::vector<double>> getLineValues(const CartesianDrawingContext&, float, float, AxisPosition) const {
                return std::nullopt;
            }
            virtual float getTopLayerMargin(const CartesianMeasuringContext& context, vico::Position::Vertical verticalLabelPosition, float maxLabelHeight,
                                            float maxLineThickness) const = 0;
            virtual float getBottomLayerMargin(const CartesianMeasuringContext& context, vico::Position::Vertical verticalLabelPosition, float maxLabelHeight,
                                               float maxLineThickness) const = 0;
            std::string key;  // (what it is: placers with the same key are equal; none: only itself)
        };
        explicit ItemPlacer(std::shared_ptr<const Impl> impl) : impl_(std::move(impl)) {}
        const Impl& impl() const { return *impl_; }
        static ItemPlacer step(std::function<std::optional<double>(const ExtraStore&)> step = nullptr, bool shiftTopLines = true);
        static ItemPlacer count(std::function<std::optional<int>(const ExtraStore&)> count = nullptr, bool shiftTopLines = true);
        template <class... A>
            requires(::kompoz::detail::anyNamedArgument<A...>)
        static ItemPlacer step(A&&... args);  // (step(step = { 5.0 }): vico_named.hpp)
        template <class... A>
            requires(::kompoz::detail::anyNamedArgument<A...>)
        static ItemPlacer count(A&&... args);
        friend bool operator==(const ItemPlacer& a, const ItemPlacer& b) {
            return a.impl_ == b.impl_ || (!a.impl_->key.empty() && a.impl_->key == b.impl_->key);
        }

    private:
        std::shared_ptr<const Impl> impl_;
    };
    VerticalAxis(AxisPosition position, std::optional<LineComponent> line, std::optional<TextComponent> label, float labelRotationDegrees,
                 HorizontalLabelPosition horizontalLabelPosition, vico::Position::Vertical verticalLabelPosition, CartesianValueFormatter valueFormatter,
                 std::optional<LineComponent> tick, float tickLength, std::optional<LineComponent> guideline, ItemPlacer itemPlacer, AxisSize size,
                 std::optional<TextComponent> titleComponent, std::function<std::optional<std::string>(const ExtraStore&)> title,
                 AxisTickPosition tickPosition, AxisLineDrawingOrder lineDrawingOrder, AxisTitlePosition titlePosition);
    // VerticalAxis.rememberStart(line = …, label = …, …), rememberEnd(…): remembered, the theme's
    // components where none are given (vico_named.hpp).
    static constexpr Composable<detail::RememberVerticalAxis<AxisPosition::Start>> rememberStart{};
    static constexpr Composable<detail::RememberVerticalAxis<AxisPosition::End>> rememberEnd{};
    // (the defaults' markers: the theme's axis line, label and dashed guideline, made where remembered)
    static const std::optional<LineComponent> Default, DefaultGuideline;
    static const std::optional<TextComponent> DefaultLabel;
};

// A horizontal axis at the top or the bottom (Vico's HorizontalAxis): its labels placed by its
// ItemPlacer (aligned to the x-values, between them, or at the ends).
class HorizontalAxis : public Axis {
public:
    class ItemPlacer {
    public:
        struct Impl {
            virtual ~Impl() = default;
            virtual bool getShiftExtremeLines(const CartesianDrawingContext&) const { return true; }
            virtual std::optional<double> getFirstLabelValue(const CartesianMeasuringContext&, float /*maxLabelWidth*/) const { return std::nullopt; }
            virtual std::optional<double> getLastLabelValue(const CartesianMeasuringContext&, float /*maxLabelWidth*/) const { return std::nullopt; }
            virtual std::vector<double> getLabelValues(const CartesianDrawingContext& context, kt::Range<double> visibleXRange, kt::Range<double> fullXRange,
                                                       float maxLabelWidth) const = 0;
            virtual std::vector<double> getWidthMeasurementLabelValues(const CartesianMeasuringContext& context,
                                                                       const CartesianLayerDimensions& layerDimensions,
                                                                       kt::Range<double> fullXRange) const = 0;
            virtual std::vector<double> getHeightMeasurementLabelValues(const CartesianMeasuringContext& context,
                                                                        const CartesianLayerDimensions& layerDimensions, kt::Range<double> fullXRange,
                                                                        float maxLabelWidth) const = 0;
            virtual std::optional<std::vector<double>> getLineValues(const CartesianDrawingContext&, kt::Range<double> /*visibleXRange*/,
                                                                     kt::Range<double> /*fullXRange*/, float /*maxLabelWidth*/) const {
                return std::nullopt;
            }
            virtual bool getShiftExtremeLabels(const CartesianMeasuringContext&) const { return false; }
            virtual float getStartLayerMargin(const CartesianMeasuringContext& context, const CartesianLayerDimensions& layerDimensions,
                                              float tickThickness, float maxLabelWidth) const = 0;
            virtual float getEndLayerMargin(const CartesianMeasuringContext& context, const CartesianLayerDimensions& layerDimensions,
                                            float tickThickness, float maxLabelWidth) const = 0;
            std::string key;  // (what it is: placers with the same key are equal; none: only itself)
        };
        explicit ItemPlacer(std::shared_ptr<const Impl> impl) : impl_(std::move(impl)) {}
        const Impl& impl() const { return *impl_; }
        static ItemPlacer aligned(std::function<int(const ExtraStore&)> spacing = nullptr, std::function<int(const ExtraStore&)> offset = nullptr,
                                  bool shiftExtremeLines = true, bool addExtremeLabelPadding = true, bool shiftExtremeLabels = false);
        static ItemPlacer segmented(bool shiftExtremeLines = true);
        static ItemPlacer extremes(bool shiftExtremeLines = true);
        template <class... A>
            requires(::kompoz::detail::anyNamedArgument<A...>)
        static ItemPlacer aligned(A&&... args);  // (aligned(spacing = { 2 }): vico_named.hpp)
        template <class... A>
            requires(::kompoz::detail::anyNamedArgument<A...>)
        static ItemPlacer segmented(A&&... args);
        template <class... A>
            requires(::kompoz::detail::anyNamedArgument<A...>)
        static ItemPlacer extremes(A&&... args);
        friend bool operator==(const ItemPlacer& a, const ItemPlacer& b) {
            return a.impl_ == b.impl_ || (!a.impl_->key.empty() && a.impl_->key == b.impl_->key);
        }

    private:
        std::shared_ptr<const Impl> impl_;
    };
    HorizontalAxis(AxisPosition position, std::optional<LineComponent> line, std::optional<TextComponent> label, float labelRotationDegrees,
                   CartesianValueFormatter valueFormatter, std::optional<LineComponent> tick, float tickLength, std::optional<LineComponent> guideline,
                   ItemPlacer itemPlacer, AxisSize size, std::optional<TextComponent> titleComponent,
                   std::function<std::optional<std::string>(const ExtraStore&)> title, AxisTickPosition tickPosition,
                   AxisLineDrawingOrder lineDrawingOrder, AxisTitlePosition titlePosition);
    // HorizontalAxis.rememberTop(…), rememberBottom(…) (vico_named.hpp).
    static constexpr Composable<detail::RememberHorizontalAxis<AxisPosition::Top>> rememberTop{};
    static constexpr Composable<detail::RememberHorizontalAxis<AxisPosition::Bottom>> rememberBottom{};
};

// Remembered axis components, by default in the theme's colors (Vico's rememberAxisLabelComponent
// and the others; vico_named.hpp): `style` none is the theme's text color at 12 sp, `fill` none its
// line color, the guideline's `shape` none a DashedShape().
namespace detail {
TextComponent rememberAxisLabelComponent(std::optional<TextStyle> style, int lineCount, TextOverflow overflow, Insets margins, Insets padding,
                                         Component background, TextComponent::MinWidth minWidth, CallSite site);
LineComponent rememberAxisLineComponent(std::optional<Fill> fill, float thickness, Shape shape, Insets margins, Fill strokeFill, float strokeThickness,
                                        std::vector<Shadow> shadows, CallSite site);
LineComponent rememberAxisTickComponent(std::optional<Fill> fill, float thickness, Shape shape, Insets margins, Fill strokeFill, float strokeThickness,
                                        std::vector<Shadow> shadows, CallSite site);
LineComponent rememberAxisGuidelineComponent(std::optional<Fill> fill, float thickness, std::optional<Shape> shape, Insets margins, Fill strokeFill,
                                             float strokeThickness, std::vector<Shadow> shadows, CallSite site);
} // namespace detail

// ---- Layers ----

// A layer of the chart (Vico's CartesianLayer): measured, ranged and drawn with its model.
class CartesianLayer {
public:
    struct Impl {
        virtual ~Impl() = default;
        virtual void draw(CartesianDrawingContext& context, const CartesianChartModel& model, size_t index) = 0;
        virtual void updateDimensions(CartesianMeasuringContext& context, CartesianLayerDimensions& dimensions, const CartesianChartModel& model,
                                      size_t index) = 0;
        virtual void updateChartRanges(CartesianChartRanges& ranges, const CartesianChartModel& model, size_t index) = 0;
        virtual void updateLayerMargins(CartesianMeasuringContext& context, CartesianLayerMargins& margins, const CartesianLayerDimensions& dimensions,
                                        const CartesianChartModel& model, size_t index) = 0;
        virtual bool equals(const Impl& other) const { return this == &other; }
        // Which of the model's lists its model is in: the chart hands each layer the next one of its
        // kind (`index`), as Vico's gives each the first model of its type not yet taken.
        enum class ModelKind { Line, Column, Candlestick };
        virtual ModelKind modelKind() const = 0;
    };
    CartesianLayer() = default;
    explicit CartesianLayer(std::shared_ptr<Impl> impl) : impl_(std::move(impl)) {}
    Impl* impl() const { return impl_.get(); }
    friend bool operator==(const CartesianLayer& a, const CartesianLayer& b) {
        return a.impl_ == b.impl_ || (a.impl_ && b.impl_ && a.impl_->equals(*b.impl_));
    }

protected:
    std::shared_ptr<Impl> impl_;
};

// Lines (Vico's LineCartesianLayer): each series a Line (its fill, stroke, area, points, curve,
// data labels), spaced `pointSpacing` apart.
class LineCartesianLayer : public CartesianLayer {
public:
    // How a line is painted (Vico's LineFill): one fill; a top and a bottom one split at a y. An
    // app's own derives from Impl.
    struct LineFill {
        struct Impl {
            virtual ~Impl() = default;
            virtual void draw(CartesianDrawingContext& context, float halfLineThickness, std::optional<AxisPosition> verticalAxisPosition) const = 0;
            virtual bool equals(const Impl& other) const { return this == &other; }
            virtual std::optional<Color> singleColor() const { return std::nullopt; }  // (single(Fill(color)): the line drawn in it directly)
        };
        std::shared_ptr<const Impl> impl;
        void draw(CartesianDrawingContext& context, float halfLineThickness, std::optional<AxisPosition> verticalAxisPosition) const {
            impl->draw(context, halfLineThickness, verticalAxisPosition);
        }
        static LineFill single(Fill fill);
        static LineFill double_(Fill topFill, Fill bottomFill, std::function<double(const ExtraStore&)> splitY = nullptr);
        template <class... A>
            requires(::kompoz::detail::anyNamedArgument<A...>)
        static LineFill double_(A&&... args);  // (vico_named.hpp)
        friend bool operator==(const LineFill& a, const LineFill& b) { return a.impl == b.impl || (a.impl && b.impl && a.impl->equals(*b.impl)); }
    };
    // What fills the area under a line (Vico's AreaFill): one fill; a top and a bottom one, split at
    // a y (0 where none is given). An app's own derives from Impl.
    struct AreaFill {
        struct Impl {
            virtual ~Impl() = default;
            virtual void draw(CartesianDrawingContext& context, const Path& linePath, float halfLineThickness,
                              std::optional<AxisPosition> verticalAxisPosition) const = 0;
            virtual bool equals(const Impl& other) const { return this == &other; }
        };
        std::shared_ptr<const Impl> impl;
        void draw(CartesianDrawingContext& context, const Path& linePath, float halfLineThickness, std::optional<AxisPosition> verticalAxisPosition) const {
            impl->draw(context, linePath, halfLineThickness, verticalAxisPosition);
        }
        static AreaFill single(Fill fill, std::function<double(const ExtraStore&)> splitY = nullptr);
        static AreaFill double_(Fill topFill, Fill bottomFill, std::function<double(const ExtraStore&)> splitY = nullptr);
        template <class... A>
            requires(::kompoz::detail::anyNamedArgument<A...>)
        static AreaFill single(A&&... args);  // (vico_named.hpp)
        template <class... A>
            requires(::kompoz::detail::anyNamedArgument<A...>)
        static AreaFill double_(A&&... args);
        friend bool operator==(const AreaFill& a, const AreaFill& b) { return a.impl == b.impl || (a.impl && b.impl && a.impl->equals(*b.impl)); }
    };
    // How a line is stroked (Vico's LineStroke): continuous or dashed, `thickness` dp.
    struct LineStroke {
        float thickness = 2;
        StrokeCap cap = StrokeCap::Butt;
        bool dashed = false;
        float dashLength = 8, gapLength = 4;
        static LineStroke Continuous(float thickness = 2, StrokeCap cap = StrokeCap::Butt) { return {thickness, cap, false, 8, 4}; }
        static LineStroke Dashed(float thickness = 2, StrokeCap cap = StrokeCap::Butt, float dashLength = 8, float gapLength = 4) {
            return {thickness, cap, true, dashLength, gapLength};
        }
        template <class... A>
            requires(::kompoz::detail::anyNamedArgument<A...>)
        static LineStroke Continuous(A&&... args);  // (Continuous(thickness = 3): vico_named.hpp)
        template <class... A>
            requires(::kompoz::detail::anyNamedArgument<A...>)
        static LineStroke Dashed(A&&... args);
        friend bool operator==(const LineStroke&, const LineStroke&) = default;
    };
    // How points are joined (Vico's Interpolator): straight, a cubic curve, Catmull-Rom.
    struct Interpolator {
        std::function<void(CartesianDrawingContext&, Path&, const std::vector<Offset>& points, kt::Range<int> visibleIndexRange)> interpolate;
        std::function<kt::Range<double>(const std::vector<double>& y)> getYRange;  // (none: min..max)
        std::optional<int> visiblePadding = 0;  // (points drawn beyond those in view; none: all)
        std::string key;
        static Interpolator Sharp();
        static Interpolator cubic(float curvature = 0.5f);
        static Interpolator catmullRom(float alpha = 0);
        template <class... A>
            requires(::kompoz::detail::anyNamedArgument<A...>)
        static Interpolator cubic(A&&... args);  // (cubic(curvature = 0.3f): vico_named.hpp)
        template <class... A>
            requires(::kompoz::detail::anyNamedArgument<A...>)
        static Interpolator catmullRom(A&&... args);
        friend bool operator==(const Interpolator& a, const Interpolator& b) { return !a.key.empty() && a.key == b.key; }
    };
    // A point drawn on a line (Vico's Point): a component `size` dp across.
    struct Point {
        Component component;
        float size = 8;
        Point(Component component, float size = 8) : component(std::move(component)), size(size) {}
        template <class... A>
            requires(::kompoz::detail::anyNamedArgument<A...>)
        explicit Point(A&&... args);  // (Point(component, size = 6): vico_named.hpp)
        void draw(CartesianDrawingContext& context, float x, float y) const;
        friend bool operator==(const Point&, const Point&) = default;
    };
    // Which point an entry gets (Vico's PointProvider).
    struct PointProvider {
        std::function<std::optional<Point>(const LineCartesianLayerEntry&, const ExtraStore&)> getPoint;
        std::function<std::optional<Point>(const ExtraStore&)> getLargestPoint;
        std::string key;
        static PointProvider single(Point point);
        friend bool operator==(const PointProvider& a, const PointProvider& b) { return !a.key.empty() && a.key == b.key; }
    };
    struct Line {
        LineFill fill;
        LineStroke stroke;
        std::optional<AreaFill> areaFill;
        std::optional<PointProvider> pointProvider;
        Interpolator interpolator = Interpolator::Sharp();
        std::optional<TextComponent> dataLabel;
        Position::Vertical dataLabelPosition = Position::Vertical::Top;
        CartesianValueFormatter dataLabelValueFormatter = CartesianValueFormatter::decimal();
        float dataLabelRotationDegrees = 0;
        friend bool operator==(const Line&, const Line&) = default;
    };
    // Which line a series gets (Vico's LineProvider): series(lines) repeats them.
    struct LineProvider {
        std::function<Line(const SeriesKey& seriesKey, int seriesIndex, const ExtraStore&)> getLine;
        std::vector<Line> lines;  // (series(): what it repeats)
        static LineProvider series(std::vector<Line> lines);
        template <class... L>
            requires(sizeof...(L) > 0 && (std::is_convertible_v<L, Line> && ...))
        static LineProvider series(L... lines) {
            return series(std::vector<Line>{Line(lines)...});
        }
        friend bool operator==(const LineProvider& a, const LineProvider& b) { return !a.lines.empty() && a.lines == b.lines; }
    };
    LineCartesianLayer(LineProvider lineProvider, float pointSpacing = 32,
                       CartesianLayerRangeProvider rangeProvider = CartesianLayerRangeProvider::auto_(),
                       std::optional<AxisPosition> verticalAxisPosition = std::nullopt);
    template <class... A>
        requires(::kompoz::detail::anyNamedArgument<A...>)
    explicit LineCartesianLayer(A&&... args);  // (vico_named.hpp)
    // LineCartesianLayer.rememberLine(fill = …, stroke = …, areaFill = …, …) (vico_named.hpp).
    static constexpr Composable<detail::RememberLine> rememberLine{};
};

namespace detail {
LineCartesianLayer rememberLineCartesianLayer(std::optional<LineCartesianLayer::LineProvider> lineProvider, float pointSpacing,
                                              CartesianLayerRangeProvider rangeProvider, std::optional<AxisPosition> verticalAxisPosition, CallSite site);
LineCartesianLayer::Line rememberLine(std::optional<LineCartesianLayer::LineFill> fill, LineCartesianLayer::LineStroke stroke,
                                      std::optional<LineCartesianLayer::AreaFill> areaFill, std::optional<LineCartesianLayer::PointProvider> pointProvider,
                                      LineCartesianLayer::Interpolator interpolator, std::optional<TextComponent> dataLabel,
                                      Position::Vertical dataLabelPosition, CartesianValueFormatter dataLabelValueFormatter, float dataLabelRotationDegrees,
                                      CallSite site);
} // namespace detail

// Columns (Vico's ColumnCartesianLayer): each x's columns side by side in stacks (StackKeyProvider:
// Grouped puts each series in a stack of its own, Stacked all in one), the stacks `stackSpacing`
// apart, the groups of them `groupSpacing` apart; a stack's total written over it (`dataLabel`).
class ColumnCartesianLayer : public CartesianLayer {
public:
    // Which column an entry gets (Vico's ColumnProvider): series(columns) repeats them. An app's own
    // sets both functions.
    struct ColumnProvider {
        std::function<LineComponent(const ColumnCartesianLayerEntry& entry, const ExtraStore&)> getColumn;
        std::function<LineComponent(const SeriesKey& seriesKey, int seriesIndex, const ExtraStore&)> getWidestSeriesColumn;
        std::vector<LineComponent> columns;  // (series(): what it repeats)
        static ColumnProvider series(std::vector<LineComponent> columns);
        template <class... L>
            requires(sizeof...(L) > 0 && (std::is_convertible_v<L, LineComponent> && ...))
        static ColumnProvider series(L... columns) {
            return series(std::vector<LineComponent>{LineComponent(columns)...});
        }
        friend bool operator==(const ColumnProvider& a, const ColumnProvider& b) { return !a.columns.empty() && a.columns == b.columns; }
    };
    // Which stack a series goes in (Vico's StackKeyProvider): series with the same key are stacked.
    // StackKeyProvider { seriesKey, seriesIndex, extraStore -> … } makes one.
    struct StackKeyProvider {
        std::function<SeriesKey(const SeriesKey& seriesKey, int seriesIndex, const ExtraStore&)> getStackKey;
        std::string key;  // (Grouped's and Stacked's: equal ones are the same; an app's own is only itself)
        StackKeyProvider() = default;
        template <class F>
            requires std::is_invocable_v<F&, const SeriesKey&, int, const ExtraStore&>
        StackKeyProvider(F f) : getStackKey([f](const SeriesKey& k, int i, const ExtraStore& e) { return SeriesKey(f(k, i, e)); }) {}
        static StackKeyProvider Grouped();
        static StackKeyProvider Stacked();
        friend bool operator==(const StackKeyProvider& a, const StackKeyProvider& b) { return !a.key.empty() && a.key == b.key; }
    };
    ColumnCartesianLayer(ColumnProvider columnProvider, float groupSpacing = 16, StackKeyProvider stackKeyProvider = StackKeyProvider::Grouped(),
                         float stackSpacing = 8, std::optional<TextComponent> dataLabel = std::nullopt,
                         Position::Vertical dataLabelPosition = Position::Vertical::Top,
                         CartesianValueFormatter dataLabelValueFormatter = CartesianValueFormatter::decimal(), float dataLabelRotationDegrees = 0,
                         CartesianLayerRangeProvider rangeProvider = CartesianLayerRangeProvider::auto_(),
                         std::optional<AxisPosition> verticalAxisPosition = std::nullopt);
    template <class... A>
        requires(::kompoz::detail::anyNamedArgument<A...>)
    explicit ColumnCartesianLayer(A&&... args);  // (vico_named.hpp)
};

namespace detail {
ColumnCartesianLayer rememberColumnCartesianLayer(std::optional<ColumnCartesianLayer::ColumnProvider> columnProvider, float groupSpacing,
                                                  ColumnCartesianLayer::StackKeyProvider stackKeyProvider, float stackSpacing,
                                                  std::optional<TextComponent> dataLabel, Position::Vertical dataLabelPosition,
                                                  CartesianValueFormatter dataLabelValueFormatter, float dataLabelRotationDegrees,
                                                  CartesianLayerRangeProvider rangeProvider, std::optional<AxisPosition> verticalAxisPosition, CallSite site);
} // namespace detail

// Candles (Vico's CandlestickCartesianLayer): each x's body from its opening to its closing price,
// its wicks to its low and its high; the candle a CandleProvider gives for how it changed.
class CandlestickCartesianLayer : public CartesianLayer {
public:
    // A candle (Vico's Candle): its body and wicks, LineComponents; the wicks by default the body's
    // color, 1 dp, square.
    struct Candle {
        LineComponent body, topWick, bottomWick;
        explicit Candle(LineComponent body);
        Candle(LineComponent body, LineComponent topWick);
        Candle(LineComponent body, LineComponent topWick, LineComponent bottomWick);
        template <class... A>
            requires(::kompoz::detail::anyNamedArgument<A...>)
        explicit Candle(A&&... args);  // (Candle(body = …, topWick = …): vico_named.hpp)
        float width() const { return std::max({body.thickness(), topWick.thickness(), bottomWick.thickness()}); }
        friend bool operator==(const Candle&, const Candle&) = default;
    };
    // Which candle an entry gets (Vico's CandleProvider): absolute() by its change from its opening,
    // absoluteRelative() by that and its change from the candle before (remembered: vico_named.hpp).
    // An app's own sets both functions.
    struct CandleProvider {
        std::function<Candle(const CandlestickCartesianLayerModel::Entry& entry, const SeriesKey& key, const ExtraStore&)> getCandle;
        std::function<Candle(const SeriesKey& key, const ExtraStore&)> getWidestCandle;
        std::vector<Candle> candles;  // (absolute's and absoluteRelative's: equal ones are the same)
        static CandleProvider Absolute(Candle bullish, Candle neutral, Candle bearish);
        static CandleProvider AbsoluteRelative(std::array<Candle, 9> candles);  // (absolutely bullish, neutral, bearish; each relatively the same)
        static constexpr Composable<detail::RememberAbsoluteCandles> absolute{};
        static constexpr Composable<detail::RememberAbsoluteRelativeCandles> absoluteRelative{};
        friend bool operator==(const CandleProvider& a, const CandleProvider& b) { return !a.candles.empty() && a.candles == b.candles; }
    };
    CandlestickCartesianLayer(CandleProvider candleProvider, float minCandleBodyHeight = 1, float candleSpacing = 4, bool scaleCandleWicks = false,
                              CartesianLayerRangeProvider rangeProvider = CartesianLayerRangeProvider::auto_(),
                              std::optional<AxisPosition> verticalAxisPosition = std::nullopt);
    template <class... A>
        requires(::kompoz::detail::anyNamedArgument<A...>)
    explicit CandlestickCartesianLayer(A&&... args);  // (vico_named.hpp)
};

namespace detail {
CandlestickCartesianLayer rememberCandlestickCartesianLayer(std::optional<CandlestickCartesianLayer::CandleProvider> candleProvider,
                                                            float minCandleBodyHeight, float candleSpacing, bool scaleCandleWicks,
                                                            CartesianLayerRangeProvider rangeProvider, std::optional<AxisPosition> verticalAxisPosition,
                                                            CallSite site);
CandlestickCartesianLayer::CandleProvider rememberAbsoluteCandles(std::optional<CandlestickCartesianLayer::Candle> bullish,
                                                                  std::optional<CandlestickCartesianLayer::Candle> neutral,
                                                                  std::optional<CandlestickCartesianLayer::Candle> bearish, CallSite site);
CandlestickCartesianLayer::CandleProvider rememberAbsoluteRelativeCandles(std::array<std::optional<CandlestickCartesianLayer::Candle>, 9> candles,
                                                                          CallSite site);
} // namespace detail

// ---- The chart ----

// Layers between axes (Vico's CartesianChart).
class CartesianChart {
public:
    CartesianChart(std::vector<CartesianLayer> layers, Axis startAxis = {}, Axis topAxis = {}, Axis endAxis = {}, Axis bottomAxis = {},
                   std::function<CartesianLayerPadding(const ExtraStore&)> layerPadding = nullptr,
                   std::function<double(const CartesianChartModel&, double minX, double maxX)> getXStep = nullptr);
    const std::vector<CartesianLayer>& layers() const;
    Axis startAxis() const;
    Axis topAxis() const;
    Axis endAxis() const;
    Axis bottomAxis() const;
    friend bool operator==(const CartesianChart& a, const CartesianChart& b) { return a.data_ == b.data_; }

    // (the host's: measuring, ranging and drawing)
    void updateRanges(CartesianChartRanges& ranges, const CartesianChartModel& model) const;
    float getVerticalExtras(CartesianMeasuringContext& context, CartesianLayerDimensions& dimensions) const;
    void prepare(CartesianMeasuringContext& context, CartesianLayerDimensions& dimensions, Size canvasSize) const;
    Rect layerBounds() const;
    void draw(CartesianDrawingContext& context) const;
    CartesianLayerPadding layerPadding(const ExtraStore& extraStore) const;

    struct Data;
    std::shared_ptr<Data> data_;
};

// rememberCartesianChart(rememberLineCartesianLayer(), startAxis = VerticalAxis.rememberStart(), …):
// the chart remembered while what it is made of stays the same.
namespace detail {
CartesianChart rememberCartesianChart(std::vector<CartesianLayer> layers, Axis startAxis, Axis topAxis, Axis endAxis, Axis bottomAxis,
                                      std::function<CartesianLayerPadding(const ExtraStore&)> layerPadding,
                                      std::function<double(const CartesianChartModel&, double minX, double maxX)> getXStep, CallSite site);
} // namespace detail

// ---- The producer ----

// Where a chart's data comes from (Vico's CartesianChartModelProducer): runTransaction sets it,
// every host showing it follows.
class CartesianChartModelProducer {
public:
    CartesianChartModelProducer();
    // What a transaction sets: its layers' models (lineModel { series(…) }) and extras.
    class Transaction {
    public:
        void lineModel(const std::function<void(LineCartesianLayerModel::BuilderScope&)>& block);
        void columnModel(const std::function<void(ColumnCartesianLayerModel::BuilderScope&)>& block);
        // candlestickModel(x, opening, closing, low, high, key) or without x (0, 1, 2…): the prices'
        // collections, the key by its place or by name.
        void candlestickModel(const std::vector<double>& x, const std::vector<double>& opening, const std::vector<double>& closing,
                              const std::vector<double>& low, const std::vector<double>& high, SeriesKey key = SeriesKey(0));
        void candlestickModel(const std::vector<double>& opening, const std::vector<double>& closing, const std::vector<double>& low,
                              const std::vector<double>& high, SeriesKey key = SeriesKey(0));
        template <class... A>
            requires(sizeof...(A) >= 4)
        void candlestickModel(A&&... args) {
            add(CandlestickCartesianLayerModel::build(std::forward<A>(args)...));
        }
        void add(CandlestickCartesianLayerModel model) { model_.candlestickModels.push_back(std::move(model)); }
        void extras(const std::function<void(ExtraStore&)>& block);

    private:
        friend class CartesianChartModelProducer;
        CartesianChartModel model_;
    };
    Task runTransaction(std::function<void(Transaction&)> block) const;
    // (the hosts': the latest model, and its version)
    std::optional<CartesianChartModel> model() const;
    MutableState<uint64_t> version() const;
    friend bool operator==(const CartesianChartModelProducer& a, const CartesianChartModelProducer& b) { return a.data_ == b.data_; }

    struct Data;
    std::shared_ptr<Data> data_;
};

// The chart shown, fed by the producer (Vico's CartesianChartHost): `chartAreaHeight` dp tall
// where its height isn't set, the axes' room added; `placeholder` until there is data.
namespace detail {
void CartesianChartHost(const CartesianChart& chart, const CartesianChartModelProducer& modelProducer, const Modifier& modifier, float chartAreaHeight,
                        const Content& placeholder, CallSite site);
void CartesianChartHost(const CartesianChart& chart, const CartesianChartModel& model, const Modifier& modifier, float chartAreaHeight, CallSite site);
} // namespace detail

} // namespace kompoz::vico

// Vico's column layer (vico_cartesian.hpp): ColumnCartesianLayer, its columns grouped and stacked.

#include "vico_internal.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace kompoz::vico {

namespace {

float half(float v) { return v / 2; }

// Which stack each series is in, and the series of each stack in order (Vico's ColumnStackLayout).
struct StackLayout {
    std::vector<int> stackIndices;  // by series
    std::vector<std::vector<int>> stacks;  // each stack's series
    int stackCount() const { return int(stacks.size()); }
};

StackLayout layoutOf(const ColumnCartesianLayer::StackKeyProvider& provider, const std::vector<SeriesKey>& seriesKeys, const ExtraStore& extraStore) {
    StackLayout layout;
    std::vector<SeriesKey> keys;  // (the stacks' keys, in the order they first come)
    for (size_t i = 0; i < seriesKeys.size(); ++i) {
        SeriesKey key = provider.getStackKey(seriesKeys[i], int(i), extraStore);
        auto it = std::find(keys.begin(), keys.end(), key);
        int stack = int(it - keys.begin());
        if (it == keys.end()) keys.push_back(key), layout.stacks.emplace_back();
        layout.stackIndices.push_back(stack);
        layout.stacks[size_t(stack)].push_back(int(i));
    }
    return layout;
}

// The y-range the columns reach: each series' own where its stack has it alone, the sums of a stack's
// negative and positive values elsewhere (Vico's ColumnCartesianLayerModel.getYRange).
std::pair<double, double> yRangeOf(const ColumnCartesianLayerModel& model, const StackLayout& layout) {
    if (layout.stackCount() == int(model.series().size())) return {model.minY(), model.maxY()};
    if (layout.stackCount() == 1) return {model.minAggregateY(), model.maxAggregateY()};
    double minY = std::numeric_limits<double>::infinity(), maxY = -std::numeric_limits<double>::infinity();
    for (const auto& stack : layout.stacks) {
        if (stack.size() == 1) {
            for (const auto& e : model.series()[size_t(stack[0])]) minY = std::min(minY, e.y), maxY = std::max(maxY, e.y);
            continue;
        }
        std::map<double, std::pair<double, double>> sums;
        for (int series : stack)
            for (const auto& e : model.series()[size_t(series)]) (e.y < 0 ? sums[e.x].first : sums[e.x].second) += e.y;
        for (const auto& [x, sum] : sums) minY = std::min(minY, sum.first), maxY = std::max(maxY, sum.second);
    }
    return {minY, maxY};
}

// The stacks' widths (their widest columns'), where each starts and the group's width (Vico's
// ColumnStackGeometry).
struct StackGeometry {
    StackLayout layout;
    std::vector<float> thicknesses, offsets;
    float width = 0;
};

// What has been drawn at an x in a stack: its values and heights above and below zero (Vico's StackInfo).
struct StackInfo {
    double topY = 0, bottomY = 0;
    float topHeight = 0, bottomHeight = 0;
    void update(double y, float height) {
        if (y >= 0) topY += y, topHeight += height;
        else bottomY += y, bottomHeight += height;
    }
};

kt::Range<int> visibleIndicesOf(const std::vector<ColumnCartesianLayerEntry>& series, double start, double end) {
    // (Vico's getSliceIndices with one entry of padding on each side)
    int size = int(series.size()), firstVisible = size, lastVisibleExclusive = size;
    for (int i = 0; i < size; ++i)
        if (series[size_t(i)].x >= start) {
            firstVisible = i;
            break;
        }
    for (int i = firstVisible; i < size; ++i)
        if (series[size_t(i)].x > end) {
            lastVisibleExclusive = i;
            break;
        }
    int from = std::max(firstVisible - 1, 0), toExclusive = std::min(lastVisibleExclusive + 1, size);
    return toExclusive <= from ? kt::Range<int>{0, -1} : kt::Range<int>{from, toExclusive - 1};
}

Position::Vertical flipped(Position::Vertical p) {  // (Vico's -position: a negative value's label goes the other way)
    return p == Position::Vertical::Top ? Position::Vertical::Bottom : p == Position::Vertical::Bottom ? Position::Vertical::Top : p;
}
Position::Vertical inBounds(Position::Vertical p, const Rect& bounds, float componentHeight, float referenceY) {
    bool topFits = referenceY - componentHeight >= bounds.y;
    bool centerFits = referenceY - half(componentHeight) >= bounds.y && referenceY + half(componentHeight) <= bounds.bottom();
    bool bottomFits = referenceY + componentHeight <= bounds.bottom();
    switch (p) {
    case Position::Vertical::Top: return topFits ? p : Position::Vertical::Bottom;
    case Position::Vertical::Bottom: return bottomFits ? p : Position::Vertical::Top;
    case Position::Vertical::Center: return centerFits ? p : topFits ? Position::Vertical::Top : Position::Vertical::Bottom;
    }
    return p;
}

struct ColumnLayerImpl : CartesianLayer::Impl {
    ColumnCartesianLayer::ColumnProvider columnProvider;
    float groupSpacing = 16;
    ColumnCartesianLayer::StackKeyProvider stackKeyProvider;
    float stackSpacing = 8;
    std::optional<TextComponent> dataLabel;
    Position::Vertical dataLabelPosition = Position::Vertical::Top;
    CartesianValueFormatter dataLabelValueFormatter = CartesianValueFormatter::decimal();
    float dataLabelRotationDegrees = 0;
    CartesianLayerRangeProvider rangeProvider;
    std::optional<AxisPosition> verticalAxisPosition;

    ModelKind modelKind() const override { return ModelKind::Column; }

    StackGeometry geometryOf(const ColumnCartesianLayerModel& model) const {
        StackGeometry g;
        g.layout = layoutOf(stackKeyProvider, model.seriesKeys(), model.extraStore());
        g.thicknesses.assign(size_t(g.layout.stackCount()), 0.f);
        for (size_t i = 0; i < model.seriesKeys().size(); ++i) {
            float thickness = columnProvider.getWidestSeriesColumn(model.seriesKeys()[i], int(i), model.extraStore()).thickness();
            float& t = g.thicknesses[size_t(g.layout.stackIndices[i])];
            t = std::max(t, thickness);
        }
        for (size_t stack = 0; stack < g.thicknesses.size(); ++stack) {
            if (stack > 0) g.width += stackSpacing;
            g.offsets.push_back(g.width);
            g.width += g.thicknesses[stack];
        }
        return g;
    }

    void updateMarkerTargets(CartesianDrawingContext& context, const CartesianChartModel& chartModel, size_t index) override {
        markerTargets.clear();
        if (index < chartModel.columnModels.size()) drawColumns(context, chartModel.columnModels[index], false);
    }
    void draw(CartesianDrawingContext& context, const CartesianChartModel& chartModel, size_t index) override {
        if (index >= chartModel.columnModels.size()) return;
        const ColumnCartesianLayerModel& model = chartModel.columnModels[index];
        graphics::Canvas& canvas = *context.canvas;
        const Rect& layer = context.layerBounds;
        canvas.save();
        canvas.clipRect(layer);  // (Vico's BaseCartesianLayer: the layer area, the margins this layer asks for none)
        drawColumns(context, model, true);
        canvas.restore();
    }

    // (drawing, or only working out what markers point at)
    void drawColumns(CartesianDrawingContext& context, const ColumnCartesianLayerModel& model, bool drawing) {
        const CartesianChartRanges& ranges = context.ranges;
        const CartesianLayerDimensions& dims = context.layerDimensions;
        const Rect& layer = context.layerBounds;
        bool ltr = context.isLtr();
        float direction = float(context.layoutDirectionMultiplier());
        CartesianChartRanges::YRange yRange = ranges.getYRange(verticalAxisPosition);
        float zeroLinePosition = layer.bottom() + float(yRange.minY / yRange.length()) * layer.height;
        kt::Range<double> visibleXRange = context.getVisibleXRange();
        StackGeometry g = geometryOf(model);
        float drawingStart = 0;
        std::map<double, StackInfo> stackInfo;
        if (drawing) context.canvas->save();
        for (int stack = 0; stack < g.layout.stackCount(); ++stack) {
            std::map<double, std::shared_ptr<ColumnCartesianLayerMarkerTarget>> stackTargets;  // (this stack's, by x)
            float columnThickness = g.thicknesses[size_t(stack)];
            float halfColumnThickness = half(columnThickness);
            for (int series : g.layout.stacks[size_t(stack)]) {
                const auto& entries = model.series()[size_t(series)];
                drawingStart = (ltr ? layer.x : layer.right()) +
                               (dims.startPadding() + (g.offsets[size_t(g.layout.stackIndices[size_t(series)])] - half(g.width)) * context.zoom) * direction -
                               context.scroll;
                kt::Range<int> visible = visibleIndicesOf(entries, visibleXRange.first, visibleXRange.last);
                if (visible.isEmpty()) continue;
                for (int i = visible.first; i <= visible.last; ++i) {
                    const ColumnCartesianLayerEntry& entry = entries[size_t(i)];
                    float height = float(std::abs(entry.y) / yRange.length()) * layer.height;
                    float xSpacingMultiplier = float((entry.x - ranges.minX) / ranges.xStep);
                    LineComponent column = columnProvider.getColumn(entry, model.extraStore());
                    float centerX = drawingStart + (dims.xSpacing * xSpacingMultiplier + halfColumnThickness * context.zoom) * direction;
                    StackInfo& info = stackInfo[entry.x];
                    float bottom = entry.y >= 0 ? zeroLinePosition - info.topHeight : zeroLinePosition + info.bottomHeight + height;
                    float top = std::min(bottom - height, bottom);
                    info.update(entry.y, height);
                    if (!drawing && centerX > layer.x - 1 && centerX < layer.right() + 1) {  // (what a marker points at: each column, its color)
                        float significantY = std::clamp(entry.y < 0 ? bottom : top, layer.y, layer.bottom());
                        Color color = extractColor(column.effectiveStrokeFill(), column.thickness(), bottom - top, entry.y < 0 ? -1 : 1);
                        auto& target = stackTargets[entry.x];
                        if (!target) {
                            target = std::make_shared<ColumnCartesianLayerMarkerTarget>();
                            target->x = entry.x, target->canvasX = centerX;
                            markerTargets[entry.x].push_back(target);
                        }
                        target->columns.push_back({entry, significantY, color});
                    }
                    if (drawing) column.drawVertical(context, centerX, top, bottom, context.zoom);
                }
            }
            for (const auto& [x, info] : drawing ? stackInfo : std::map<double, StackInfo>{}) {
                float labelX = drawingStart + (dims.xSpacing * float((x - ranges.minX) / ranges.xStep) + halfColumnThickness * context.zoom) * direction;
                bool isFirst = stack == 0 && x == ranges.minX, isLast = stack == g.layout.stackCount() - 1 && x == ranges.maxX;
                if (info.topY > 0 || info.bottomY == 0)
                    drawDataLabel(context, g.layout.stackCount(), columnThickness, info.topY, labelX, zeroLinePosition - info.topHeight, isFirst, isLast);
                if (info.bottomY < 0)
                    drawDataLabel(context, g.layout.stackCount(), columnThickness, info.bottomY, labelX, zeroLinePosition + info.bottomHeight, isFirst,
                                  isLast);
            }
            stackInfo.clear();
        }
        if (drawing) context.canvas->restore();
    }

    void drawDataLabel(CartesianDrawingContext& context, int stackCount, float columnThickness, double value, float x, float y, bool isFirst,
                       bool isLast) const {
        if (!dataLabel) return;
        const CartesianLayerDimensions& dims = context.layerDimensions;
        float maxWidth = stackCount == 1 ? dims.xSpacing : (columnThickness + half(std::min(groupSpacing, stackSpacing))) * context.zoom;
        if (isFirst) maxWidth = std::min(maxWidth, 2 * dims.startPadding());
        if (isLast) maxWidth = std::min(maxWidth, 2 * dims.endPadding());
        std::string text = dataLabelValueFormatter.format(context, value, verticalAxisPosition);
        float width = std::min(dataLabel->getWidth(context, text, TextComponent::kDefaultLayoutSize, TextComponent::kDefaultLayoutSize,
                                                   dataLabelRotationDegrees),
                               maxWidth);
        const Rect& layer = context.layerBounds;
        if (x - half(width) > layer.right() || x + half(width) < layer.x) return;
        Position::Vertical position = value < 0 ? flipped(dataLabelPosition) : dataLabelPosition;
        position = inBounds(position, layer,
                            dataLabel->getHeight(context, text, int(maxWidth), TextComponent::kDefaultLayoutSize, dataLabelRotationDegrees), y);
        dataLabel->draw(context, text, x, y, Position::Horizontal::Center, position, int(maxWidth), TextComponent::kDefaultLayoutSize,
                        dataLabelRotationDegrees);
    }

    void updateChartRanges(CartesianChartRanges& ranges, const CartesianChartModel& chartModel, size_t index) override {
        if (index >= chartModel.columnModels.size()) return;
        const ColumnCartesianLayerModel& model = chartModel.columnModels[index];
        auto [minY, maxY] = yRangeOf(model, layoutOf(stackKeyProvider, model.seriesKeys(), model.extraStore()));
        const ExtraStore& extras = model.extraStore();
        ranges.tryUpdate(rangeProvider.getMinX(model.minX(), model.maxX(), extras), rangeProvider.getMaxX(model.minX(), model.maxX(), extras),
                         rangeProvider.getMinY(minY, maxY, extras), rangeProvider.getMaxY(minY, maxY, extras), verticalAxisPosition);
    }
    void updateDimensions(CartesianMeasuringContext& context, CartesianLayerDimensions& dimensions, const CartesianChartModel& chartModel,
                          size_t index) override {
        if (index >= chartModel.columnModels.size()) return;
        float groupWidth = geometryOf(chartModel.columnModels[index]).width;
        const CartesianLayerPadding& padding = context.layerPadding;
        dimensions.ensureValuesAtLeast(groupWidth + groupSpacing, half(groupWidth) + padding.scalableStart, half(groupWidth) + padding.scalableEnd,
                                       padding.unscalableStart, padding.unscalableEnd);
    }
    void updateLayerMargins(CartesianMeasuringContext&, CartesianLayerMargins&, const CartesianLayerDimensions&, const CartesianChartModel&,
                            size_t) override {}
    bool equals(const CartesianLayer::Impl& other) const override {
        auto* o = dynamic_cast<const ColumnLayerImpl*>(&other);
        return o && columnProvider == o->columnProvider && groupSpacing == o->groupSpacing && stackKeyProvider == o->stackKeyProvider &&
               stackSpacing == o->stackSpacing && dataLabel == o->dataLabel && dataLabelPosition == o->dataLabelPosition &&
               dataLabelValueFormatter == o->dataLabelValueFormatter && dataLabelRotationDegrees == o->dataLabelRotationDegrees &&
               rangeProvider == o->rangeProvider && verticalAxisPosition == o->verticalAxisPosition;
    }
};

template <class T>
T rememberEqual(const T& made, CallSite site) {
    auto& slot = remember([] { return std::optional<T>(); }, site);
    if (!slot || !(*slot == made)) slot = made;
    return *slot;
}

} // namespace

ColumnCartesianLayer::ColumnProvider ColumnCartesianLayer::ColumnProvider::series(std::vector<LineComponent> columns) {
    if (columns.empty()) throw std::invalid_argument("ColumnProvider.series: at least one column.");
    ColumnProvider p;
    p.getColumn = [columns](const ColumnCartesianLayerEntry& entry, const ExtraStore&) { return columns[size_t(entry.seriesIndex) % columns.size()]; };
    p.getWidestSeriesColumn = [columns](const SeriesKey&, int seriesIndex, const ExtraStore&) { return columns[size_t(seriesIndex) % columns.size()]; };
    p.columns = std::move(columns);
    return p;
}

ColumnCartesianLayer::StackKeyProvider ColumnCartesianLayer::StackKeyProvider::Grouped() {
    StackKeyProvider p([](const SeriesKey&, int seriesIndex, const ExtraStore&) { return SeriesKey(seriesIndex); });
    p.key = "grouped";
    return p;
}
ColumnCartesianLayer::StackKeyProvider ColumnCartesianLayer::StackKeyProvider::Stacked() {
    StackKeyProvider p([](const SeriesKey&, int, const ExtraStore&) { return SeriesKey(kt::Unit); });
    p.key = "stacked";
    return p;
}

ColumnCartesianLayer::ColumnCartesianLayer(ColumnProvider columnProvider, float groupSpacing, StackKeyProvider stackKeyProvider, float stackSpacing,
                                           std::optional<TextComponent> dataLabel, Position::Vertical dataLabelPosition,
                                           CartesianValueFormatter dataLabelValueFormatter, float dataLabelRotationDegrees,
                                           CartesianLayerRangeProvider rangeProvider, std::optional<AxisPosition> verticalAxisPosition) {
    auto l = std::make_shared<ColumnLayerImpl>();
    l->columnProvider = std::move(columnProvider), l->groupSpacing = groupSpacing, l->stackKeyProvider = std::move(stackKeyProvider);
    l->stackSpacing = stackSpacing, l->dataLabel = std::move(dataLabel), l->dataLabelPosition = dataLabelPosition;
    l->dataLabelValueFormatter = std::move(dataLabelValueFormatter), l->dataLabelRotationDegrees = dataLabelRotationDegrees;
    l->rangeProvider = std::move(rangeProvider), l->verticalAxisPosition = verticalAxisPosition;
    impl_ = l;
}

ColumnCartesianLayer detail::rememberColumnCartesianLayer(std::optional<ColumnCartesianLayer::ColumnProvider> columnProvider, float groupSpacing,
                                                          ColumnCartesianLayer::StackKeyProvider stackKeyProvider, float stackSpacing,
                                                          std::optional<TextComponent> dataLabel, Position::Vertical dataLabelPosition,
                                                          CartesianValueFormatter dataLabelValueFormatter, float dataLabelRotationDegrees,
                                                          CartesianLayerRangeProvider rangeProvider, std::optional<AxisPosition> verticalAxisPosition,
                                                          CallSite site) {
    KompozableScope scope(site);
    {
        KompozableScope defaults(CallSite::current());  // (the same groups whether the columns are given or not)
        if (!columnProvider) {
            // (the theme's colors, 16 dp wide: Vico's default)
            std::vector<LineComponent> columns;
            std::vector<Color> colors = vicoTheme().columnCartesianLayerColors;
            for (size_t i = 0; i < colors.size(); ++i) key(i, [&] { columns.push_back(vico::rememberLineComponent(Fill(colors[i]), 16.f)); });
            columnProvider = ColumnCartesianLayer::ColumnProvider::series(std::move(columns));
        }
    }
    ColumnCartesianLayer made(*columnProvider, groupSpacing, std::move(stackKeyProvider), stackSpacing, std::move(dataLabel), dataLabelPosition,
                              std::move(dataLabelValueFormatter), dataLabelRotationDegrees, std::move(rangeProvider), verticalAxisPosition);
    return rememberEqual(made, CallSite::current());
}

} // namespace kompoz::vico

// Vico's axes (vico_cartesian.hpp): VerticalAxis and HorizontalAxis, their item placers, the
// remembered axis components.

#include "vico_internal.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace kompoz::vico {

bool Axis::Impl::isNotInRestrictedBounds(const Rect& r) const {
    return std::none_of(restrictedBounds.begin(), restrictedBounds.end(), [&](const Rect& b) { return overlaps(b, r); });
}

namespace {

constexpr float kTitleAbsRotationDegrees = 90;
constexpr float kMaxAutoHeight = 64;  // (a horizontal axis's, sized Auto)
constexpr int kLabelOverflowSize = 2;
constexpr int kSegmentedTickOverflowSize = 1;

float half(float v) { return v / 2; }
float coerceIn(float v, float min, float max) {
    if (min > max) throw std::invalid_argument("AxisSize: its min is above its max.");
    return std::clamp(v, min, max);
}
bool isLeft(AxisPosition p, const MeasuringContext& context) { return p == AxisPosition::Start ? context.isLtr() : !context.isLtr(); }

// What both axes have (Vico's BaseAxis).
struct BaseAxisImpl : Axis::Impl {
    AxisPosition position_;
    std::optional<LineComponent> line;
    std::optional<TextComponent> label;
    float labelRotationDegrees = 0;
    CartesianValueFormatter valueFormatter = CartesianValueFormatter::decimal();
    std::optional<LineComponent> tick;
    float tickLength_ = 4;
    std::optional<LineComponent> guideline;
    AxisSize size;
    std::optional<TextComponent> titleComponent;
    std::function<std::optional<std::string>(const ExtraStore&)> title;
    AxisTickPosition tickPosition = AxisTickPosition::Outside;
    AxisLineDrawingOrder lineDrawingOrder = AxisLineDrawingOrder::UnderLayers;
    AxisTitlePosition titlePosition = AxisTitlePosition::Side;

    AxisPosition position() const override { return position_; }
    float lineThickness() const { return line ? line->thickness() : 0; }
    float tickThickness() const { return tick ? tick->thickness() : 0; }
    float guidelineThickness() const { return guideline ? guideline->thickness() : 0; }
    float tickLength() const { return tick ? tickLength_ : 0; }
    float outwardTickLength() const {
        switch (tickPosition) {
        case AxisTickPosition::Outside: return tickLength();
        case AxisTickPosition::Inside: return 0;
        case AxisTickPosition::Cross: return tickLength() / 2;
        }
        return 0;
    }
    std::optional<std::string> titleOf(const ExtraStore& extraStore) const { return title ? title(extraStore) : std::nullopt; }
    std::string format(CartesianMeasuringContext& context, double value, std::optional<AxisPosition> verticalAxisPosition) const {
        return formatForAxis(valueFormatter, context, value, verticalAxisPosition);
    }
    bool baseEquals(const BaseAxisImpl& o) const {
        // (titles: equal when neither has one, a function being only itself)
        return position_ == o.position_ && line == o.line && label == o.label && labelRotationDegrees == o.labelRotationDegrees &&
               valueFormatter == o.valueFormatter && tick == o.tick && tickLength_ == o.tickLength_ && guideline == o.guideline && size == o.size &&
               titleComponent == o.titleComponent && !title && !o.title && tickPosition == o.tickPosition &&
               lineDrawingOrder == o.lineDrawingOrder && titlePosition == o.titlePosition;
    }
    // A title's bounds drawn at x, y in those positions.
    Rect titleBounds(CartesianDrawingContext& context, const std::string& text, float x, float y, Position::Horizontal horizontalPosition,
                     Position::Vertical verticalPosition, int maxWidth, int maxHeight, float rotationDegrees = 0) const {
        Rect b = titleComponent->getBounds(context, text, maxWidth, maxHeight, rotationDegrees);
        bool ltr = context.isLtr();
        float dx = horizontalPosition == Position::Horizontal::Start ? (ltr ? x - b.width : x)
                   : horizontalPosition == Position::Horizontal::Center ? x - half(b.width)
                                                                          : (ltr ? x : x - b.width);
        float dy = verticalPosition == Position::Vertical::Top ? y - b.height : verticalPosition == Position::Vertical::Center ? y - half(b.height) : y;
        return translated(b, dx, dy);
    }
};

// ---- Vertical ----

struct VerticalAxisImpl : BaseAxisImpl {
    VerticalAxis::HorizontalLabelPosition horizontalLabelPosition = VerticalAxis::HorizontalLabelPosition::Outside;
    Position::Vertical verticalLabelPosition = Position::Vertical::Center;
    VerticalAxis::ItemPlacer itemPlacer;
    std::optional<float> maxLabelWidth;
    float maxLabelHeight = 0;

    explicit VerticalAxisImpl(VerticalAxis::ItemPlacer placer) : itemPlacer(std::move(placer)) {}

    bool areLabelsOutsideAtStartOrInsideAtEnd() const {
        using H = VerticalAxis::HorizontalLabelPosition;
        return (position_ == AxisPosition::Start && horizontalLabelPosition == H::Outside) ||
               (position_ == AxisPosition::End && horizontalLabelPosition == H::Inside);
    }
    Position::Horizontal textHorizontalPosition() const {
        return areLabelsOutsideAtStartOrInsideAtEnd() ? Position::Horizontal::Start : Position::Horizontal::End;
    }
    const VerticalAxis::ItemPlacer::Impl& placer() const { return itemPlacer.impl(); }

    void updateLineBounds(CartesianDrawingContext& context, Rect& lineBounds) override {
        float topExtension = placer().getShiftTopLines(context) ? tickThickness() : 0, bottomExtension = tickThickness();
        bool left = isLeft(position_, context);
        lineBounds = ltrb(left ? bounds.right() - lineThickness() : bounds.x, bounds.y - topExtension, left ? bounds.right() : bounds.x + lineThickness(),
                          bounds.bottom() + bottomExtension);
    }
    float lineCanvasYCorrection(CartesianDrawingContext& context, float thickness, double y) const {
        return y == context.ranges.getYRange(position_).maxY && placer().getShiftTopLines(context) ? -half(thickness) : half(thickness);
    }
    float yOf(CartesianDrawingContext& context, double value) const {
        CartesianChartRanges::YRange yRange = context.ranges.getYRange(position_);
        return bounds.bottom() - bounds.height * float((value - yRange.minY) / yRange.length());
    }
    void drawUnderLayers(CartesianDrawingContext& context, const std::map<AxisPosition, Rect>&) override {
        std::vector<double> lineValues = placer().getLineValues(context, bounds.height, maxLabelHeight, position_)
                                             .value_or(placer().getLabelValues(context, bounds.height, maxLabelHeight, position_));
        const Rect& layer = context.layerBounds;
        for (double value : lineValues) {
            float centerY = yOf(context, value) + lineCanvasYCorrection(context, guidelineThickness(), value);
            if (guideline &&
                isNotInRestrictedBounds(ltrb(layer.x, centerY - half(guidelineThickness()), layer.right(), centerY + half(guidelineThickness()))))
                guideline->drawHorizontal(context, layer.x, layer.right(), centerY);
        }
        if (lineDrawingOrder == AxisLineDrawingOrder::UnderLayers) drawLineAndTicks(context);
    }
    void drawOverLayers(CartesianDrawingContext& context, const std::map<AxisPosition, Rect>&) override {
        if (lineDrawingOrder == AxisLineDrawingOrder::OverLayers) drawLineAndTicks(context);
        std::vector<double> labelValues = placer().getLabelValues(context, bounds.height, maxLabelHeight, position_);
        float tickLeftX = getTickLeftX(context), tickRightX = tickLeftX + lineThickness() + tickLength();
        float labelX = areLabelsOutsideAtStartOrInsideAtEnd() == context.isLtr() ? tickLeftX : tickRightX;
        for (double value : labelValues) {
            float tickCenterY = yOf(context, value) + lineCanvasYCorrection(context, tickThickness(), value);
            if (!label) continue;
            drawLabel(context, format(context, value, position_), labelX, tickCenterY);
        }
        if (auto t = titleOf(context.model.extraStore); t && titleComponent) drawTitle(context, *t);
    }
    void drawTitle(CartesianDrawingContext& context, const std::string& text) const {
        if (titlePosition == AxisTitlePosition::Side) {
            float x = isLeft(position_, context) ? bounds.x : bounds.right();
            auto h = position_ == AxisPosition::Start ? Position::Horizontal::End : Position::Horizontal::Start;
            float rotation = position_ == AxisPosition::Start ? -kTitleAbsRotationDegrees : kTitleAbsRotationDegrees;
            float y = bounds.center().y;
            if (isNotInRestrictedBounds(
                    titleBounds(context, text, x, y, h, Position::Vertical::Center, int(context.canvasSize.width), int(bounds.height), rotation)))
                titleComponent->draw(context, text, x, y, h, Position::Vertical::Center, TextComponent::kDefaultLayoutSize, int(bounds.height), rotation);
        } else {
            float y = bounds.y - topLayerMargin(context);
            float x = axisLineCenterX(context);
            if (isNotInRestrictedBounds(titleBounds(context, text, x, y, Position::Horizontal::Center, Position::Vertical::Top,
                                                    int(context.canvasSize.width), int(context.canvasSize.height))))
                titleComponent->draw(context, text, x, y, Position::Horizontal::Center, Position::Vertical::Top, int(context.canvasSize.width));
        }
    }
    float topLayerMargin(CartesianMeasuringContext& context) const {
        return placer().getTopLayerMargin(context, verticalLabelPosition, maxLabelHeight, std::max(lineThickness(), tickThickness()));
    }
    float axisLineCenterX(const MeasuringContext& context) const {
        return isLeft(position_, context) ? bounds.right() - half(lineThickness()) : bounds.x + half(lineThickness());
    }
    void drawLineAndTicks(CartesianDrawingContext& context) const {
        float topExtension = placer().getShiftTopLines(context) ? tickThickness() : 0, bottomExtension = tickThickness();
        if (line) line->drawVertical(context, axisLineCenterX(context), bounds.y - topExtension, bounds.bottom() + bottomExtension);
        std::vector<double> labelValues = placer().getLabelValues(context, bounds.height, maxLabelHeight, position_);
        float tickLeftX = getTickLeftX(context), tickRightX = tickLeftX + lineThickness() + tickLength();
        for (double value : labelValues) {
            float tickCenterY = yOf(context, value) + lineCanvasYCorrection(context, tickThickness(), value);
            if (tick) tick->drawHorizontal(context, tickLeftX, tickRightX, tickCenterY);
        }
    }
    float offsetFromTickCenterY() const {
        return verticalLabelPosition == Position::Vertical::Top      ? -half(tickThickness())
               : verticalLabelPosition == Position::Vertical::Center ? 0
                                                                       : half(tickThickness());
    }
    void drawLabel(CartesianDrawingContext& context, const std::string& text, float labelX, float tickCenterY) const {
        float offset = offsetFromTickCenterY();
        bool shouldDraw = horizontalLabelPosition == VerticalAxis::HorizontalLabelPosition::Outside;
        if (!shouldDraw) {
            Rect b = label->getBounds(context, text, TextComponent::kDefaultLayoutSize, TextComponent::kDefaultLayoutSize, labelRotationDegrees);
            float dy = verticalLabelPosition == Position::Vertical::Top ? b.height : verticalLabelPosition == Position::Vertical::Center ? half(b.height) : 0;
            shouldDraw = isNotInRestrictedBounds(translated(b, labelX - (areLabelsOutsideAtStartOrInsideAtEnd() ? b.width : 0), tickCenterY + offset - dy));
        }
        if (shouldDraw)
            label->draw(context, text, labelX, tickCenterY + offset, textHorizontalPosition(), verticalLabelPosition,
                        int(maxLabelWidth.value_or(half(context.layerBounds.width) - tickLength())), TextComponent::kDefaultLayoutSize,
                        labelRotationDegrees);
    }
    float getTickLeftX(const MeasuringContext& context) const {
        bool onLeft = isLeft(position_, context);
        float base = onLeft ? bounds.right() : bounds.x;
        switch (tickPosition) {
        case AxisTickPosition::Outside: return onLeft ? base - lineThickness() - tickLength() : base;
        case AxisTickPosition::Inside: return onLeft ? base - lineThickness() : base - tickLength();
        case AxisTickPosition::Cross: return onLeft ? base - lineThickness() - tickLength() / 2 : base - tickLength() / 2;
        }
        return base;
    }
    void updateLayerDimensions(CartesianMeasuringContext&, CartesianLayerDimensions&) override {}
    void updateHorizontalLayerMargins(CartesianMeasuringContext& context, CartesianLayerMargins& margins, float layerHeight) override {
        float titleInset = 0;
        if (auto t = titleOf(context.model.extraStore); t && titlePosition == AxisTitlePosition::End && titleComponent)
            titleInset = half(titleComponent->getWidth(context, *t, int(context.canvasWidth))) + half(lineThickness());
        float margin = std::max(getWidth(context, layerHeight), titleInset);
        if (position_ == AxisPosition::Start) margins.ensureHorizontalAtLeast(margin, 0);
        else margins.ensureHorizontalAtLeast(0, margin);
    }
    void updateLayerMargins(CartesianMeasuringContext& context, CartesianLayerMargins& margins, const CartesianLayerDimensions&) override {
        maxLabelHeight = getMaxLabelHeight(context);
        float maxLineThickness = std::max(lineThickness(), tickThickness());
        float titleHeight = 0;
        if (auto t = titleOf(context.model.extraStore); t && titlePosition == AxisTitlePosition::End && titleComponent)
            titleHeight = titleComponent->getHeight(context, *t, int(context.canvasWidth));
        margins.ensureValuesAtLeast(0, placer().getTopLayerMargin(context, verticalLabelPosition, maxLabelHeight, maxLineThickness) + titleHeight, 0,
                                    placer().getBottomLayerMargin(context, verticalLabelPosition, maxLabelHeight, maxLineThickness));
    }
    float getWidth(CartesianMeasuringContext& context, float freeHeight) {
        switch (size.kind) {
        case AxisSize::Kind::Auto: {
            float titleWidth = 0;
            if (auto t = titleOf(context.model.extraStore); t && titlePosition == AxisTitlePosition::Side && titleComponent)
                titleWidth = titleComponent->getWidth(context, *t, TextComponent::kDefaultLayoutSize, int(bounds.height), kTitleAbsRotationDegrees);
            float labelSpace = 0;
            if (horizontalLabelPosition == VerticalAxis::HorizontalLabelPosition::Outside) {
                maxLabelWidth = std::ceil(getMaxLabelWidth(context, freeHeight));
                labelSpace = *maxLabelWidth + outwardTickLength();
            }
            return coerceIn(labelSpace + titleWidth + lineThickness(), size.min, size.max);
        }
        case AxisSize::Kind::Fixed: return size.value;
        case AxisSize::Kind::Text:
            return (label ? label->getWidth(context, size.text, TextComponent::kDefaultLayoutSize, TextComponent::kDefaultLayoutSize, labelRotationDegrees) : 0) +
                   outwardTickLength() + half(lineThickness());
        }
        return 0;
    }
    float getMaxLabelHeight(CartesianMeasuringContext& context) const {
        if (!label) return 0;
        float r = 0;
        for (double v : placer().getHeightMeasurementLabelValues(context, position_))
            r = std::max(r, label->getHeight(context, format(context, v, position_), TextComponent::kDefaultLayoutSize, TextComponent::kDefaultLayoutSize,
                                             labelRotationDegrees));
        return r;
    }
    float getMaxLabelWidth(CartesianMeasuringContext& context, float axisHeight) const {
        if (!label) return 0;
        float r = 0;
        for (double v : placer().getWidthMeasurementLabelValues(context, axisHeight, maxLabelHeight, position_))
            r = std::max(r, label->getWidth(context, format(context, v, position_), TextComponent::kDefaultLayoutSize, TextComponent::kDefaultLayoutSize,
                                            labelRotationDegrees));
        return r;
    }
    bool equals(const Axis::Impl& other) const override {
        auto* o = dynamic_cast<const VerticalAxisImpl*>(&other);
        return o && baseEquals(*o) && horizontalLabelPosition == o->horizontalLabelPosition && verticalLabelPosition == o->verticalLabelPosition &&
               itemPlacer == o->itemPlacer;
    }
};

// Vico's step and count placers' shared margins.
float topMargin(bool shiftTopLines, Position::Vertical position, float maxLabelHeight, float maxLineThickness) {
    if (position == Position::Vertical::Top) return maxLabelHeight + half(shiftTopLines ? maxLineThickness : -maxLineThickness);
    if (position == Position::Vertical::Center) return half(std::max(maxLabelHeight, maxLineThickness) + (shiftTopLines ? maxLineThickness : -maxLineThickness));
    return shiftTopLines ? maxLineThickness : 0;
}
float bottomMargin(Position::Vertical position, float maxLabelHeight, float maxLineThickness) {
    if (position == Position::Vertical::Top) return maxLineThickness;
    if (position == Position::Vertical::Center) return half(std::max(maxLabelHeight, maxLineThickness) + maxLineThickness);
    return maxLabelHeight + half(maxLineThickness);
}
std::vector<double> heightMeasurementValues(const CartesianMeasuringContext& context, AxisPosition position) {
    CartesianChartRanges::YRange r = context.ranges.getYRange(position);
    return {r.minY, (r.minY + r.maxY) / 2, r.maxY};
}
std::vector<int> divisorsOf(int n, bool includeDividend) {
    std::vector<int> r{1};
    for (int i = 2; i <= int(std::sqrt(float(n))); ++i)
        if (n % i == 0) {
            r.push_back(i);
            if (n / i != i) r.push_back(n / i);
        }
    if (includeDividend) r.push_back(n);
    std::sort(r.begin(), r.end());
    return r;
}

struct StepPlacer : VerticalAxis::ItemPlacer::Impl {
    std::function<std::optional<double>(const ExtraStore&)> step;
    bool shiftTopLines = true;

    bool getShiftTopLines(const CartesianDrawingContext&) const override { return shiftTopLines; }
    std::vector<double> getLabelValues(const CartesianDrawingContext& context, float axisHeight, float maxLabelHeight, AxisPosition position) const override {
        return getWidthMeasurementLabelValues(context, axisHeight, maxLabelHeight, position);
    }
    std::vector<double> getWidthMeasurementLabelValues(const CartesianMeasuringContext& context, float axisHeight, float maxLabelHeight,
                                                       AxisPosition position) const override {
        CartesianChartRanges::YRange r = context.ranges.getYRange(position);
        if (r.minY * r.maxY >= 0) {
            if (r.maxY > 0) {
                auto v = partial(context, r.minY, r.maxY, axisHeight, maxLabelHeight, 1);
                v.push_back(r.minY);
                return v;
            }
            auto v = partial(context, std::abs(r.maxY), std::abs(r.minY), axisHeight, maxLabelHeight, -1);
            v.push_back(r.maxY);
            return v;
        }
        auto top = partial(context, 0, r.maxY, float(r.maxY / r.length()) * axisHeight, maxLabelHeight, 1);
        auto bottom = partial(context, 0, std::abs(r.minY), float(-r.minY / r.length()) * axisHeight, maxLabelHeight, -1);
        top.insert(top.end(), bottom.begin(), bottom.end());
        top.push_back(0);
        return top;
    }
    std::vector<double> getHeightMeasurementLabelValues(const CartesianMeasuringContext& context, AxisPosition position) const override {
        return heightMeasurementValues(context, position);
    }
    float getTopLayerMargin(const CartesianMeasuringContext&, Position::Vertical p, float maxLabelHeight, float maxLineThickness) const override {
        return topMargin(shiftTopLines, p, maxLabelHeight, maxLineThickness);
    }
    float getBottomLayerMargin(const CartesianMeasuringContext&, Position::Vertical p, float maxLabelHeight, float maxLineThickness) const override {
        return bottomMargin(p, maxLabelHeight, maxLineThickness);
    }
    std::vector<double> partial(const CartesianMeasuringContext& context, double minY, double maxY, float freeHeight, float maxLabelHeight,
                                int multiplier) const {
        std::optional<double> requested = step ? step(context.model.extraStore) : std::nullopt;
        if (requested && !(*requested > 0)) throw std::invalid_argument("`step` must return a positive value.");
        double base = requested.value_or(std::pow(10.0, std::floor(std::log10(maxY)) - 1));
        double s = base;
        if (maxLabelHeight != 0) {
            double minStep = (maxY - minY) / std::floor(freeHeight / maxLabelHeight);
            double count = (maxY - minY) / base;
            std::optional<double> found;
            if (count == std::floor(count))
                for (int d : divisorsOf(int(count), false))
                    if (d * base >= minStep) {
                        found = d * base;
                        break;
                    }
            s = found.value_or(std::ceil(minStep / base) * base);
        }
        std::vector<double> values;
        int n = int((maxY - minY) / s);
        for (int i = 0; i < n; ++i) values.push_back(multiplier * (minY + (i + 1) * s));
        return values;
    }
};

struct CountPlacer : VerticalAxis::ItemPlacer::Impl {
    std::function<std::optional<int>(const ExtraStore&)> count;
    bool shiftTopLines = true;

    std::optional<int> countOf(const CartesianMeasuringContext& context) const {
        std::optional<int> c = count ? count(context.model.extraStore) : std::nullopt;
        if (c && *c < 0) throw std::invalid_argument("`count` must return a nonnegative value.");
        return c;
    }
    bool insetsRequired(const CartesianMeasuringContext& context) const { return countOf(context) != 0; }
    bool getShiftTopLines(const CartesianDrawingContext&) const override { return shiftTopLines; }
    std::vector<double> getLabelValues(const CartesianDrawingContext& context, float axisHeight, float maxLabelHeight, AxisPosition position) const override {
        return getWidthMeasurementLabelValues(context, axisHeight, maxLabelHeight, position);
    }
    std::vector<double> getWidthMeasurementLabelValues(const CartesianMeasuringContext& context, float axisHeight, float maxLabelHeight,
                                                       AxisPosition position) const override {
        CartesianChartRanges::YRange r = context.ranges.getYRange(position);
        return r.minY * r.maxY >= 0 ? simple(context, axisHeight, maxLabelHeight, r) : mixed(context, axisHeight, maxLabelHeight, r);
    }
    std::vector<double> getHeightMeasurementLabelValues(const CartesianMeasuringContext& context, AxisPosition position) const override {
        return heightMeasurementValues(context, position);
    }
    float getTopLayerMargin(const CartesianMeasuringContext& context, Position::Vertical p, float maxLabelHeight, float maxLineThickness) const override {
        return insetsRequired(context) ? topMargin(shiftTopLines, p, maxLabelHeight, maxLineThickness) : 0;
    }
    float getBottomLayerMargin(const CartesianMeasuringContext& context, Position::Vertical p, float maxLabelHeight, float maxLineThickness) const override {
        return insetsRequired(context) ? bottomMargin(p, maxLabelHeight, maxLineThickness) : 0;
    }
    std::vector<double> simple(const CartesianMeasuringContext& context, float axisHeight, float maxLabelHeight, CartesianChartRanges::YRange r) const {
        std::vector<double> values;
        std::optional<int> requested = countOf(context);
        if (requested == 0) return values;
        values.push_back(r.minY);
        if (requested == 1) return values;
        if (maxLabelHeight == 0) {
            values.push_back(r.maxY);
            return values;
        }
        int extra = int(axisHeight / maxLabelHeight);
        if (requested) extra = std::min(extra, *requested - 1);
        double step = r.length() / extra;
        for (int i = 0; i < extra; ++i) values.push_back(r.minY + (i + 1) * step);
        return values;
    }
    std::vector<double> mixed(const CartesianMeasuringContext& context, float axisHeight, float maxLabelHeight, CartesianChartRanges::YRange r) const {
        std::vector<double> values;
        std::optional<int> requested = countOf(context);
        if (requested == 0) return values;
        values.push_back(0);
        if (requested == 1) return values;
        if (maxLabelHeight == 0) {
            values.push_back(r.minY);
            values.push_back(r.maxY);
            return values;
        }
        double topHeight = r.maxY / r.length() * axisHeight, bottomHeight = -r.minY / r.length() * axisHeight;
        double topByHeight = topHeight / maxLabelHeight, bottomByHeight = bottomHeight / maxLabelHeight;
        double topCapped = topByHeight, bottomCapped = bottomByHeight;
        if (requested) {
            topCapped = std::min(topCapped, (*requested - 1) * topHeight / axisHeight);
            bottomCapped = std::min(bottomCapped, (*requested - 1) * bottomHeight / axisHeight);
        }
        int topCount = int(topCapped), bottomCount = int(bottomCapped);
        if (!requested || topCount + bottomCount + 1 < *requested) {
            bool topNotDenser = topCount / topHeight <= bottomCount / bottomHeight;
            bool topFillable = topByHeight - topCount >= 1, bottomFillable = bottomByHeight - bottomCount >= 1;
            if (topFillable && (topNotDenser || !bottomFillable)) ++topCount;
            else if (bottomFillable) ++bottomCount;
        }
        if (topCount != 0)
            for (int i = 0; i < topCount; ++i) values.push_back((i + 1) * (r.maxY / topCount));
        if (bottomCount != 0)
            for (int i = 0; i < bottomCount; ++i) values.push_back((i + 1) * (r.minY / bottomCount));
        return values;
    }
};

// ---- Horizontal ----

struct HorizontalAxisImpl : BaseAxisImpl {
    HorizontalAxis::ItemPlacer itemPlacer;

    explicit HorizontalAxisImpl(HorizontalAxis::ItemPlacer placer) : itemPlacer(std::move(placer)) {}
    const HorizontalAxis::ItemPlacer::Impl& placer() const { return itemPlacer.impl(); }
    bool isTop() const { return position_ == AxisPosition::Top; }

    void updateLineBounds(CartesianDrawingContext& context, Rect& lineBounds) override {
        float extension = placer().getShiftExtremeLines(context) ? tickThickness() : half(tickThickness());
        const Rect& layer = context.layerBounds;
        lineBounds = ltrb(layer.x - extension, isTop() ? bounds.bottom() - lineThickness() : bounds.y, layer.right() + extension,
                          isTop() ? bounds.bottom() : bounds.y + lineThickness());
    }
    float canvasXOf(CartesianDrawingContext& context, float baseCanvasX, double x) const {
        return baseCanvasX + float((x - context.ranges.minX) / context.ranges.xStep) * context.layerDimensions.xSpacing * context.layoutDirectionMultiplier();
    }
    float baseCanvasX(CartesianDrawingContext& context) const {
        return (context.isLtr() ? bounds.x : bounds.right()) - context.scroll + context.layerDimensions.startPadding() * context.layoutDirectionMultiplier();
    }
    std::optional<float> lineStartOf(CartesianDrawingContext& context, const std::map<AxisPosition, Rect>& axisLineBounds, AxisPosition p) const {
        auto it = axisLineBounds.find(p);
        if (it == axisLineBounds.end() || isEmpty(it->second)) return std::nullopt;
        return context.isLtr() ? it->second.x : it->second.right();
    }
    float lineLeft(CartesianDrawingContext& context, float maxLabelWidth, const std::map<AxisPosition, Rect>& axisLineBounds) const {
        std::optional<float> l = lineStartOf(context, axisLineBounds, context.isLtr() ? AxisPosition::Start : AxisPosition::End);
        float defaultLeft = bounds.x - placer().getStartLayerMargin(context, context.layerDimensions, tickThickness(), maxLabelWidth);
        return l ? std::min(*l, defaultLeft) : defaultLeft;
    }
    float lineRight(CartesianDrawingContext& context, float maxLabelWidth, const std::map<AxisPosition, Rect>& axisLineBounds) const {
        std::optional<float> r = lineStartOf(context, axisLineBounds, context.isLtr() ? AxisPosition::End : AxisPosition::Start);
        float defaultRight = bounds.right() + placer().getEndLayerMargin(context, context.layerDimensions, tickThickness(), maxLabelWidth);
        return r ? std::max(*r, defaultRight) : defaultRight;
    }
    void clipToLine(CartesianDrawingContext& context, float left, float right) const {
        const Rect& layer = context.layerBounds;
        context.canvas->clipRect(left, std::min(bounds.y, layer.y), right, std::max(bounds.bottom(), layer.bottom()));
    }
    void drawUnderLayers(CartesianDrawingContext& context, const std::map<AxisPosition, Rect>& axisLineBounds) override {
        graphics::Canvas& canvas = *context.canvas;
        canvas.save();
        float textY = isTop() ? bounds.bottom() - lineThickness() - outwardTickLength() : bounds.y + lineThickness() + outwardTickLength();
        kt::Range<double> fullXRange = context.getFullXRange(context.layerDimensions);
        float maxLabelWidth = getMaxLabelWidth(context, context.layerDimensions, fullXRange);
        float left = lineLeft(context, maxLabelWidth, axisLineBounds), right = lineRight(context, maxLabelWidth, axisLineBounds);
        clipToLine(context, left, right);
        float base = baseCanvasX(context);
        kt::Range<double> visibleXRange = context.getVisibleXRange();
        std::vector<double> labelValues = placer().getLabelValues(context, visibleXRange, fullXRange, maxLabelWidth);
        std::optional<std::vector<double>> lineValues = placer().getLineValues(context, visibleXRange, fullXRange, maxLabelWidth);
        bool shiftExtremeLabels = placer().getShiftExtremeLabels(context);
        const CartesianChartRanges& ranges = context.ranges;
        float xSpacing = context.layerDimensions.xSpacing;
        for (size_t i = 0; i < labelValues.size(); ++i) {
            double x = labelValues[i];
            double previousX = i > 0 ? labelValues[i - 1] : 2 * fullXRange.first - x;
            double nextX = i + 1 < labelValues.size() ? labelValues[i + 1] : 2 * fullXRange.last - x;
            Position::Horizontal h = shiftExtremeLabels && i == 0                       ? Position::Horizontal::End
                                     : shiftExtremeLabels && i + 1 == labelValues.size() ? Position::Horizontal::Start
                                                                                          : Position::Horizontal::Center;
            int maxWidth = h == Position::Horizontal::End     ? int(std::ceil((nextX - x) / ranges.xStep * xSpacing))
                           : h == Position::Horizontal::Start ? int(std::ceil((x - previousX) / ranges.xStep * xSpacing))
                                                              : int(std::ceil(std::min(x - previousX, nextX - x) / ranges.xStep * xSpacing));
            if (label)
                label->draw(context, format(context, x, std::nullopt), canvasXOf(context, base, x), textY, h,
                            isTop() ? Position::Vertical::Top : Position::Vertical::Bottom, maxWidth,
                            int(bounds.height - outwardTickLength() - half(lineThickness())), labelRotationDegrees);
        }
        if (lineDrawingOrder == AxisLineDrawingOrder::UnderLayers) drawLineAndTicks(context, axisLineBounds);
        std::optional<std::string> titleText = titleOf(context.model.extraStore);
        if (titlePosition == AxisTitlePosition::Side && titleText && titleComponent) drawTitle(context, *titleText, left, right);
        canvas.restore();
        if (titlePosition == AxisTitlePosition::End && titleText && titleComponent) drawTitle(context, *titleText, left, right);
        drawGuidelines(context, base, fullXRange, labelValues, lineValues);
    }
    void drawTitle(CartesianDrawingContext& context, const std::string& text, float left, float right) const {
        if (titlePosition == AxisTitlePosition::Side) {
            float y = isTop() ? bounds.y : bounds.bottom();
            auto v = isTop() ? Position::Vertical::Bottom : Position::Vertical::Top;
            float x = bounds.center().x;
            if (isNotInRestrictedBounds(titleBounds(context, text, x, y, Position::Horizontal::Center, v, int(bounds.width), int(context.canvasSize.height))))
                titleComponent->draw(context, text, x, y, Position::Horizontal::Center, v, int(bounds.width));
        } else {
            float x = context.isLtr() ? right : left;
            float y = isTop() ? bounds.bottom() - half(lineThickness()) : bounds.y + half(lineThickness());
            int maxWidth = std::max(1, int(context.isLtr() ? context.canvasSize.width - right : left));
            if (isNotInRestrictedBounds(
                    titleBounds(context, text, x, y, Position::Horizontal::End, Position::Vertical::Center, maxWidth, int(context.canvasSize.height))))
                titleComponent->draw(context, text, x, y, Position::Horizontal::End, Position::Vertical::Center, maxWidth);
        }
    }
    void drawLineAndTicks(CartesianDrawingContext& context, const std::map<AxisPosition, Rect>& axisLineBounds) const {
        float tickTop = 0;
        switch (tickPosition) {
        case AxisTickPosition::Outside: tickTop = isTop() ? bounds.bottom() - lineThickness() - tickLength() : bounds.y; break;
        case AxisTickPosition::Inside: tickTop = isTop() ? bounds.bottom() - lineThickness() : bounds.y - tickLength(); break;
        case AxisTickPosition::Cross:
            tickTop = isTop() ? bounds.bottom() - lineThickness() - tickLength() / 2 : bounds.y - tickLength() / 2;
            break;
        }
        float tickBottom = tickTop + lineThickness() + tickLength();
        kt::Range<double> fullXRange = context.getFullXRange(context.layerDimensions);
        float maxLabelWidth = getMaxLabelWidth(context, context.layerDimensions, fullXRange);
        float left = lineLeft(context, maxLabelWidth, axisLineBounds), right = lineRight(context, maxLabelWidth, axisLineBounds);
        graphics::Canvas& canvas = *context.canvas;
        canvas.save();
        clipToLine(context, left, right);
        if (line) line->drawHorizontal(context, left, right, isTop() ? bounds.bottom() - half(lineThickness()) : bounds.y + half(lineThickness()));
        float base = baseCanvasX(context);
        kt::Range<double> visibleXRange = context.getVisibleXRange();
        std::vector<double> tickValues = placer()
                                             .getLineValues(context, visibleXRange, fullXRange, maxLabelWidth)
                                             .value_or(placer().getLabelValues(context, visibleXRange, fullXRange, maxLabelWidth));
        for (double x : tickValues)
            if (tick) tick->drawVertical(context, canvasXOf(context, base, x) + linesCorrectionX(context, x, fullXRange), tickTop, tickBottom);
        canvas.restore();
    }
    float linesCorrectionX(CartesianDrawingContext& context, double x, kt::Range<double> fullXRange) const {
        float c = !placer().getShiftExtremeLines(context) ? 0
                  : x == fullXRange.first                 ? -half(tickThickness())
                  : x == fullXRange.last                  ? half(tickThickness())
                                                          : 0;
        return c * context.layoutDirectionMultiplier();
    }
    void drawGuidelines(CartesianDrawingContext& context, float base, kt::Range<double> fullXRange, const std::vector<double>& labelValues,
                        const std::optional<std::vector<double>>& lineValues) const {
        if (!guideline) return;
        graphics::Canvas& canvas = *context.canvas;
        const Rect& layer = context.layerBounds;
        canvas.save();
        canvas.clipRect(layer);
        auto isBound = [&](double x) { return x == fullXRange.first || x == fullXRange.last; };
        if (!lineValues) {
            for (double x : labelValues)
                if (!isBound(x)) guideline->drawVertical(context, canvasXOf(context, base, x), layer.y, layer.bottom());
        } else {
            for (double x : *lineValues)
                if (!isBound(x))
                    guideline->drawVertical(context, canvasXOf(context, base, x) + linesCorrectionX(context, x, fullXRange), layer.y, layer.bottom());
        }
        canvas.restore();
    }
    void drawOverLayers(CartesianDrawingContext& context, const std::map<AxisPosition, Rect>& axisLineBounds) override {
        if (lineDrawingOrder == AxisLineDrawingOrder::OverLayers) drawLineAndTicks(context, axisLineBounds);
    }
    void updateLayerDimensions(CartesianMeasuringContext& context, CartesianLayerDimensions& layerDimensions) override {
        if (!label || placer().getShiftExtremeLabels(context)) return;
        const CartesianChartRanges& ranges = context.ranges;
        float maxLabelWidth = getMaxLabelWidth(context, layerDimensions, context.getFullXRange(layerDimensions));
        std::optional<double> first = placer().getFirstLabelValue(context, maxLabelWidth), last = placer().getLastLabelValue(context, maxLabelWidth);
        auto widthOf = [&](double v) {
            return label->getWidth(context, format(context, v, std::nullopt), TextComponent::kDefaultLayoutSize, TextComponent::kDefaultLayoutSize,
                                   labelRotationDegrees, true);
        };
        if (first) {
            float padding = half(widthOf(*first));
            if (!context.zoomEnabled) padding -= float(*first - ranges.minX) * layerDimensions.xSpacing;
            layerDimensions.ensureValuesAtLeast(0, 0, 0, padding, 0);
        }
        if (last) {
            float padding = half(widthOf(*last));
            if (!context.zoomEnabled) padding -= float((ranges.maxX - *last) * layerDimensions.xSpacing);
            layerDimensions.ensureValuesAtLeast(0, 0, 0, 0, padding);
        }
    }
    void updateLayerMargins(CartesianMeasuringContext& context, CartesianLayerMargins& margins, const CartesianLayerDimensions& layerDimensions) override {
        float maxLabelWidth = getMaxLabelWidth(context, layerDimensions, context.getFullXRange(layerDimensions));
        float height = getHeight(context, layerDimensions, maxLabelWidth);
        float startMargin = placer().getStartLayerMargin(context, layerDimensions, tickThickness(), maxLabelWidth);
        float endMargin = placer().getEndLayerMargin(context, layerDimensions, tickThickness(), maxLabelWidth);
        if (titlePosition == AxisTitlePosition::End) {
            float titleWidth = 0;
            if (auto t = titleOf(context.model.extraStore); t && titleComponent) titleWidth = titleComponent->getWidth(context, *t, int(context.canvasWidth));
            (context.isLtr() ? endMargin : startMargin) += titleWidth;
        }
        margins.ensureHorizontalAtLeast(startMargin, endMargin);
        if (isTop()) margins.ensureValuesAtLeast(0, height, 0, 0);
        else margins.ensureValuesAtLeast(0, 0, 0, height);
    }
    void updateHorizontalLayerMargins(CartesianMeasuringContext&, CartesianLayerMargins&, float) override {}
    float getHeight(CartesianMeasuringContext& context, const CartesianLayerDimensions& layerDimensions, float maxLabelWidth) const {
        kt::Range<double> fullXRange = context.getFullXRange(layerDimensions);
        switch (size.kind) {
        case AxisSize::Kind::Auto: {
            float baseHeight = getMaxLabelHeight(context, layerDimensions, fullXRange, maxLabelWidth) + lineThickness() + outwardTickLength();
            std::optional<std::string> t = titleOf(context.model.extraStore);
            float h;
            if (titlePosition == AxisTitlePosition::Side)
                h = baseHeight + (t && titleComponent ? titleComponent->getHeight(context, *t, int(bounds.width)) : 0);
            else
                h = std::max(baseHeight, t && titleComponent ? titleComponent->getHeight(context, *t, int(context.canvasWidth)) : 0.f);
            return coerceIn(std::min(h, kMaxAutoHeight), size.min, size.max);
        }
        case AxisSize::Kind::Fixed: return size.value;
        case AxisSize::Kind::Text:
            return label ? label->getHeight(context, size.text, TextComponent::kDefaultLayoutSize, TextComponent::kDefaultLayoutSize, labelRotationDegrees) : 0;
        }
        return 0;
    }
    float getMaxLabelWidth(CartesianMeasuringContext& context, const CartesianLayerDimensions& layerDimensions, kt::Range<double> fullXRange) const {
        if (!label) return 0;
        float r = 0;
        for (double v : placer().getWidthMeasurementLabelValues(context, layerDimensions, fullXRange))
            r = std::max(r, label->getWidth(context, format(context, v, std::nullopt), TextComponent::kDefaultLayoutSize, TextComponent::kDefaultLayoutSize,
                                            labelRotationDegrees, true));
        return r;
    }
    float getMaxLabelHeight(CartesianMeasuringContext& context, const CartesianLayerDimensions& layerDimensions, kt::Range<double> fullXRange,
                            float maxLabelWidth) const {
        if (!label) return 0;
        float r = 0;
        for (double v : placer().getHeightMeasurementLabelValues(context, layerDimensions, fullXRange, maxLabelWidth))
            r = std::max(r, label->getHeight(context, format(context, v, std::nullopt), TextComponent::kDefaultLayoutSize, TextComponent::kDefaultLayoutSize,
                                             labelRotationDegrees, true));
        return r;
    }
    bool equals(const Axis::Impl& other) const override {
        auto* o = dynamic_cast<const HorizontalAxisImpl*>(&other);
        return o && baseEquals(*o) && itemPlacer == o->itemPlacer;
    }
};

// The x-values whose labels are measured: the first, the last a step apart, the middle.
std::vector<double> measuredLabelValues(const CartesianChartRanges& r) {
    std::vector<double> v{r.minX};
    if (r.xLength() < r.xStep) return v;
    v.push_back(r.minX + r.xStep * std::floor(r.xLength() / r.xStep));
    if (r.xLength() >= 2 * r.xStep) v.push_back(r.minX + r.xStep * roundedToNearest(r.xLength() / 2 / r.xStep));
    return v;
}
std::vector<double> labelValuesIn(const CartesianDrawingContext& context, kt::Range<double> visibleXRange, kt::Range<double> fullXRange, int offset = 0,
                                  int spacing = 1) {
    const CartesianChartRanges& ranges = context.ranges;
    double remainder = std::fmod((visibleXRange.first - ranges.minX) / ranges.xStep - offset, spacing);
    double firstValue = visibleXRange.first + std::fmod(spacing - remainder, spacing) * ranges.xStep;
    double minXOffset = std::fmod(ranges.minX, ranges.xStep);
    std::vector<double> values;
    int multiplier = -kLabelOverflowSize;
    bool hasEndOverflow = false;
    while (true) {
        double v = firstValue + multiplier++ * spacing * ranges.xStep;
        v = ranges.xStep * roundedToNearest((v - minXOffset) / ranges.xStep) + minXOffset;
        if (v < ranges.minX || v == fullXRange.first) continue;
        if (v > ranges.maxX || v == fullXRange.last) break;
        values.push_back(v);
        if (v > visibleXRange.last) {
            if (hasEndOverflow) break;
            hasEndOverflow = true;
        }
    }
    return values;
}

struct BaseHorizontalPlacer : HorizontalAxis::ItemPlacer::Impl {
    bool shiftExtremeLines = true;
    bool getShiftExtremeLines(const CartesianDrawingContext&) const override { return shiftExtremeLines; }
    std::vector<double> getHeightMeasurementLabelValues(const CartesianMeasuringContext& context, const CartesianLayerDimensions&, kt::Range<double>,
                                                        float) const override {
        return measuredLabelValues(context.ranges);
    }
    float extremeMargin(float tickThickness) const { return shiftExtremeLines ? tickThickness : half(tickThickness); }
};

struct AlignedPlacer : BaseHorizontalPlacer {
    std::function<int(const ExtraStore&)> spacing, offset;
    bool addExtremeLabelPadding = true, shiftExtremeLabels = false;

    int spacingOf(const CartesianMeasuringContext& context) const {
        int s = spacing ? spacing(context.model.extraStore) : 1;
        if (s <= 0) throw std::invalid_argument("`spacing` must return a positive value.");
        return s;
    }
    int offsetOf(const CartesianMeasuringContext& context) const {
        int o = offset ? offset(context.model.extraStore) : 0;
        if (o < 0) throw std::invalid_argument("`offset` must return a nonnegative value.");
        return o;
    }
    bool getShiftExtremeLabels(const CartesianMeasuringContext&) const override { return shiftExtremeLabels; }
    std::optional<double> getFirstLabelValue(const CartesianMeasuringContext& context, float) const override {
        if (!addExtremeLabelPadding) return std::nullopt;
        return context.ranges.minX + offsetOf(context) * context.ranges.xStep;
    }
    std::optional<double> getLastLabelValue(const CartesianMeasuringContext& context, float) const override {
        if (!addExtremeLabelPadding) return std::nullopt;
        const CartesianChartRanges& r = context.ranges;
        return r.maxX - std::fmod(r.xLength() - r.xStep * offsetOf(context), r.xStep * spacingOf(context));
    }
    std::vector<double> getLabelValues(const CartesianDrawingContext& context, kt::Range<double> visibleXRange, kt::Range<double> fullXRange,
                                       float maxLabelWidth) const override {
        int s = spacingOf(context);
        int factor = addExtremeLabelPadding && maxLabelWidth != 0 ? int(std::ceil(maxLabelWidth / (context.layerDimensions.xSpacing * s))) : 1;
        return labelValuesIn(context, visibleXRange, fullXRange, offsetOf(context), s * factor);
    }
    std::vector<double> getWidthMeasurementLabelValues(const CartesianMeasuringContext& context, const CartesianLayerDimensions&,
                                                       kt::Range<double>) const override {
        return addExtremeLabelPadding ? measuredLabelValues(context.ranges) : std::vector<double>{};
    }
    float getStartLayerMargin(const CartesianMeasuringContext&, const CartesianLayerDimensions& d, float tickThickness, float) const override {
        return std::max(0.f, extremeMargin(tickThickness) - d.unscalableStartPadding);
    }
    float getEndLayerMargin(const CartesianMeasuringContext&, const CartesianLayerDimensions& d, float tickThickness, float) const override {
        return std::max(0.f, extremeMargin(tickThickness) - d.unscalableEndPadding);
    }
};

struct SegmentedPlacer : BaseHorizontalPlacer {
    std::vector<double> getLabelValues(const CartesianDrawingContext& context, kt::Range<double> visibleXRange, kt::Range<double> fullXRange,
                                       float) const override {
        return labelValuesIn(context, visibleXRange, fullXRange);
    }
    std::vector<double> getWidthMeasurementLabelValues(const CartesianMeasuringContext&, const CartesianLayerDimensions&, kt::Range<double>) const override {
        return {};
    }
    std::optional<std::vector<double>> getLineValues(const CartesianDrawingContext& context, kt::Range<double> visibleXRange, kt::Range<double>,
                                                     float) const override {
        const CartesianChartRanges& r = context.ranges;
        double remainder = std::fmod(visibleXRange.first - r.minX + r.xStep / 2, r.xStep);
        double firstValue = visibleXRange.first + std::fmod(r.xStep - remainder, r.xStep);
        int multiplier = -kSegmentedTickOverflowSize;
        std::vector<double> values;
        while (true) {
            double v = firstValue + multiplier++ * r.xStep;
            if (v < r.minX - r.xStep / 2) continue;
            if (v > r.maxX + r.xStep / 2) break;
            values.push_back(v);
            if (v > visibleXRange.last) break;
        }
        return values;
    }
    float getStartLayerMargin(const CartesianMeasuringContext&, const CartesianLayerDimensions&, float tickThickness, float) const override {
        return extremeMargin(tickThickness);
    }
    float getEndLayerMargin(const CartesianMeasuringContext&, const CartesianLayerDimensions&, float tickThickness, float) const override {
        return extremeMargin(tickThickness);
    }
};

struct ExtremesPlacer : BaseHorizontalPlacer {
    bool getShiftExtremeLabels(const CartesianMeasuringContext&) const override { return true; }
    static std::vector<double> ends(kt::Range<double> r) {
        return r.first == r.last ? std::vector<double>{r.first} : std::vector<double>{r.first, r.last};
    }
    std::vector<double> getLabelValues(const CartesianDrawingContext&, kt::Range<double> visibleXRange, kt::Range<double>, float) const override {
        return ends(visibleXRange);
    }
    std::optional<std::vector<double>> getLineValues(const CartesianDrawingContext&, kt::Range<double> visibleXRange, kt::Range<double>,
                                                     float) const override {
        return ends(visibleXRange);
    }
    std::vector<double> getWidthMeasurementLabelValues(const CartesianMeasuringContext&, const CartesianLayerDimensions&, kt::Range<double>) const override {
        return {};
    }
    float getStartLayerMargin(const CartesianMeasuringContext&, const CartesianLayerDimensions&, float tickThickness, float) const override {
        return extremeMargin(tickThickness);
    }
    float getEndLayerMargin(const CartesianMeasuringContext&, const CartesianLayerDimensions&, float tickThickness, float) const override {
        return extremeMargin(tickThickness);
    }
};

// (the remembered value replaced only when what is made differs: equal ones keep their identity)
template <class T>
T rememberEqual(const T& made, CallSite site) {
    auto& slot = remember([] { return std::optional<T>(); }, site);
    if (!slot || !(*slot == made)) slot = made;
    return *slot;
}

bool isSentinel(const std::optional<LineComponent>& value, const std::optional<LineComponent>& sentinel) {
    return value && sentinel && value->impl() == sentinel->impl();
}

} // namespace

// ---- Placers ----

VerticalAxis::ItemPlacer VerticalAxis::ItemPlacer::step(std::function<std::optional<double>(const ExtraStore&)> step, bool shiftTopLines) {
    auto p = std::make_shared<StepPlacer>();
    p->key = step ? std::string() : std::string("step:") + (shiftTopLines ? "1" : "0");
    p->step = std::move(step), p->shiftTopLines = shiftTopLines;
    return ItemPlacer(p);
}
VerticalAxis::ItemPlacer VerticalAxis::ItemPlacer::count(std::function<std::optional<int>(const ExtraStore&)> count, bool shiftTopLines) {
    auto p = std::make_shared<CountPlacer>();
    p->key = count ? std::string() : std::string("count:") + (shiftTopLines ? "1" : "0");
    p->count = std::move(count), p->shiftTopLines = shiftTopLines;
    return ItemPlacer(p);
}
HorizontalAxis::ItemPlacer HorizontalAxis::ItemPlacer::aligned(std::function<int(const ExtraStore&)> spacing, std::function<int(const ExtraStore&)> offset,
                                                               bool shiftExtremeLines, bool addExtremeLabelPadding, bool shiftExtremeLabels) {
    auto p = std::make_shared<AlignedPlacer>();
    if (!spacing && !offset)
        p->key = std::string("aligned:") + (shiftExtremeLines ? "1" : "0") + (addExtremeLabelPadding ? "1" : "0") + (shiftExtremeLabels ? "1" : "0");
    p->spacing = std::move(spacing), p->offset = std::move(offset), p->shiftExtremeLines = shiftExtremeLines;
    p->addExtremeLabelPadding = addExtremeLabelPadding, p->shiftExtremeLabels = shiftExtremeLabels;
    return ItemPlacer(p);
}
HorizontalAxis::ItemPlacer HorizontalAxis::ItemPlacer::segmented(bool shiftExtremeLines) {
    auto p = std::make_shared<SegmentedPlacer>();
    p->shiftExtremeLines = shiftExtremeLines, p->key = std::string("segmented:") + (shiftExtremeLines ? "1" : "0");
    return ItemPlacer(p);
}
HorizontalAxis::ItemPlacer HorizontalAxis::ItemPlacer::extremes(bool shiftExtremeLines) {
    auto p = std::make_shared<ExtremesPlacer>();
    p->shiftExtremeLines = shiftExtremeLines, p->key = std::string("extremes:") + (shiftExtremeLines ? "1" : "0");
    return ItemPlacer(p);
}

// ---- Axes ----

namespace {

void setBase(BaseAxisImpl& a, AxisPosition position, std::optional<LineComponent> line, std::optional<TextComponent> label, float labelRotationDegrees,
             CartesianValueFormatter valueFormatter, std::optional<LineComponent> tick, float tickLength, std::optional<LineComponent> guideline,
             AxisSize size, std::optional<TextComponent> titleComponent, std::function<std::optional<std::string>(const ExtraStore&)> title,
             AxisTickPosition tickPosition, AxisLineDrawingOrder lineDrawingOrder, AxisTitlePosition titlePosition) {
    a.position_ = position, a.line = std::move(line), a.label = std::move(label), a.labelRotationDegrees = labelRotationDegrees;
    a.valueFormatter = std::move(valueFormatter), a.tick = std::move(tick), a.tickLength_ = tickLength, a.guideline = std::move(guideline);
    a.size = std::move(size), a.titleComponent = std::move(titleComponent), a.title = std::move(title), a.tickPosition = tickPosition;
    a.lineDrawingOrder = lineDrawingOrder, a.titlePosition = titlePosition;
}

} // namespace

VerticalAxis::VerticalAxis(AxisPosition position, std::optional<LineComponent> line, std::optional<TextComponent> label, float labelRotationDegrees,
                           HorizontalLabelPosition horizontalLabelPosition, vico::Position::Vertical verticalLabelPosition, CartesianValueFormatter valueFormatter,
                           std::optional<LineComponent> tick, float tickLength, std::optional<LineComponent> guideline, ItemPlacer itemPlacer, AxisSize size,
                           std::optional<TextComponent> titleComponent, std::function<std::optional<std::string>(const ExtraStore&)> title,
                           AxisTickPosition tickPosition, AxisLineDrawingOrder lineDrawingOrder, AxisTitlePosition titlePosition) {
    if (!isVertical(position)) throw std::invalid_argument("VerticalAxis: its position is Start or End.");
    auto a = std::make_shared<VerticalAxisImpl>(std::move(itemPlacer));
    setBase(*a, position, std::move(line), std::move(label), labelRotationDegrees, std::move(valueFormatter), std::move(tick), tickLength,
            std::move(guideline), std::move(size), std::move(titleComponent), std::move(title), tickPosition, lineDrawingOrder, titlePosition);
    a->horizontalLabelPosition = horizontalLabelPosition, a->verticalLabelPosition = verticalLabelPosition;
    impl_ = a;
}

HorizontalAxis::HorizontalAxis(AxisPosition position, std::optional<LineComponent> line, std::optional<TextComponent> label, float labelRotationDegrees,
                               CartesianValueFormatter valueFormatter, std::optional<LineComponent> tick, float tickLength,
                               std::optional<LineComponent> guideline, ItemPlacer itemPlacer, AxisSize size, std::optional<TextComponent> titleComponent,
                               std::function<std::optional<std::string>(const ExtraStore&)> title, AxisTickPosition tickPosition,
                               AxisLineDrawingOrder lineDrawingOrder, AxisTitlePosition titlePosition) {
    if (isVertical(position)) throw std::invalid_argument("HorizontalAxis: its position is Top or Bottom.");
    auto a = std::make_shared<HorizontalAxisImpl>(std::move(itemPlacer));
    setBase(*a, position, std::move(line), std::move(label), labelRotationDegrees, std::move(valueFormatter), std::move(tick), tickLength,
            std::move(guideline), std::move(size), std::move(titleComponent), std::move(title), tickPosition, lineDrawingOrder, titlePosition);
    impl_ = a;
}

// (the markers: their own components, compared by identity where the defaults are asked for)
const std::optional<LineComponent> VerticalAxis::Default = LineComponent(Fill(colors::Black), 1, Shape{}, Insets(), Fill(colors::Transparent));
const std::optional<LineComponent> VerticalAxis::DefaultGuideline = LineComponent(Fill(colors::Black), 1, Shape{}, Insets(), Fill(colors::Transparent));
const std::optional<TextComponent> VerticalAxis::DefaultLabel = TextComponent(TextStyle{}, 1, TextOverflow::Ellipsis, Insets(), Insets(), Component(),
                                                                              TextComponent::MinWidth::fixed(-1));

namespace {

struct AxisDefaults {
    std::optional<LineComponent> line, tick, guideline;
    std::optional<TextComponent> label;
};

// What the default markers stand for: the theme's components, remembered where the axis is.
AxisDefaults resolveDefaults(const std::optional<LineComponent>& line, const std::optional<TextComponent>& label,
                             const std::optional<LineComponent>& tick, const std::optional<LineComponent>& guideline) {
    AxisDefaults d{line, tick, guideline, label};
    {
        KompozableScope scope(CallSite::current());
        if (isSentinel(line, VerticalAxis::Default)) d.line = rememberAxisLineComponent();
    }
    {
        KompozableScope scope(CallSite::current());
        if (label && VerticalAxis::DefaultLabel && label->data_ == VerticalAxis::DefaultLabel->data_) d.label = rememberAxisLabelComponent();
    }
    {
        KompozableScope scope(CallSite::current());
        if (isSentinel(tick, VerticalAxis::Default)) d.tick = rememberAxisTickComponent();
    }
    {
        KompozableScope scope(CallSite::current());
        if (isSentinel(guideline, VerticalAxis::DefaultGuideline)) d.guideline = rememberAxisGuidelineComponent();
    }
    return d;
}

} // namespace

VerticalAxis detail::rememberVerticalAxis(AxisPosition position, std::optional<LineComponent> line, std::optional<TextComponent> label,
                                          float labelRotationDegrees, VerticalAxis::HorizontalLabelPosition horizontalLabelPosition,
                                          vico::Position::Vertical verticalLabelPosition, std::optional<CartesianValueFormatter> valueFormatter,
                                          std::optional<LineComponent> tick, float tickLength, std::optional<LineComponent> guideline,
                                          std::optional<VerticalAxis::ItemPlacer> itemPlacer, AxisSize size,
                                          std::optional<TextComponent> titleComponent,
                                          std::function<std::optional<std::string>(const ExtraStore&)> title,
                                          std::optional<AxisTickPosition> tickPosition, AxisLineDrawingOrder lineDrawingOrder,
                                          AxisTitlePosition titlePosition, CallSite site) {
    KompozableScope scope(site);
    AxisDefaults d = resolveDefaults(line, label, tick, guideline);
    AxisTickPosition ticks = tickPosition.value_or(horizontalLabelPosition == VerticalAxis::HorizontalLabelPosition::Outside ? AxisTickPosition::Outside
                                                                                                                            : AxisTickPosition::Inside);
    VerticalAxis made(position, d.line, d.label, labelRotationDegrees, horizontalLabelPosition, verticalLabelPosition,
                      valueFormatter.value_or(CartesianValueFormatter::decimal()), d.tick, tickLength, d.guideline,
                      itemPlacer.value_or(VerticalAxis::ItemPlacer::step()), std::move(size), std::move(titleComponent), std::move(title), ticks,
                      lineDrawingOrder, titlePosition);
    return rememberEqual(made, CallSite::current());
}

HorizontalAxis detail::rememberHorizontalAxis(AxisPosition position, std::optional<LineComponent> line, std::optional<TextComponent> label,
                                              float labelRotationDegrees, std::optional<CartesianValueFormatter> valueFormatter,
                                              std::optional<LineComponent> tick, float tickLength, std::optional<LineComponent> guideline,
                                              std::optional<HorizontalAxis::ItemPlacer> itemPlacer, AxisSize size,
                                              std::optional<TextComponent> titleComponent,
                                              std::function<std::optional<std::string>(const ExtraStore&)> title, AxisTickPosition tickPosition,
                                              AxisLineDrawingOrder lineDrawingOrder, AxisTitlePosition titlePosition, CallSite site) {
    KompozableScope scope(site);
    AxisDefaults d = resolveDefaults(line, label, tick, guideline);
    HorizontalAxis made(position, d.line, d.label, labelRotationDegrees, valueFormatter.value_or(CartesianValueFormatter::decimal()), d.tick, tickLength,
                        d.guideline, itemPlacer.value_or(HorizontalAxis::ItemPlacer::aligned()), std::move(size), std::move(titleComponent),
                        std::move(title), tickPosition, lineDrawingOrder, titlePosition);
    return rememberEqual(made, CallSite::current());
}


// ---- Axis components ----

TextComponent detail::rememberAxisLabelComponent(std::optional<TextStyle> style, int lineCount, TextOverflow overflow, Insets margins,
                                                 Insets padding, Component background, TextComponent::MinWidth minWidth, CallSite site) {
    KompozableScope scope(site);
    TextStyle themed;
    themed.color = vicoTheme().textColor, themed.fontSize = 12;
    TextStyle s = style.value_or(themed);
    return rememberTextComponent(s, lineCount, overflow, margins, padding, std::move(background), std::move(minWidth), CallSite::current());
}
LineComponent detail::rememberAxisLineComponent(std::optional<Fill> fill, float thickness, Shape shape, Insets margins, Fill strokeFill,
                                                float strokeThickness, std::vector<Shadow> shadows, CallSite site) {
    KompozableScope scope(site);
    return rememberLineComponent(fill.value_or(Fill(vicoTheme().lineColor)), thickness, std::move(shape), margins, std::move(strokeFill), strokeThickness,
                                 std::move(shadows), CallSite::current());
}
LineComponent detail::rememberAxisTickComponent(std::optional<Fill> fill, float thickness, Shape shape, Insets margins, Fill strokeFill,
                                                float strokeThickness, std::vector<Shadow> shadows, CallSite site) {
    KompozableScope scope(site);
    return rememberLineComponent(fill.value_or(Fill(vicoTheme().lineColor)), thickness, std::move(shape), margins, std::move(strokeFill), strokeThickness,
                                 std::move(shadows), CallSite::current());
}
LineComponent detail::rememberAxisGuidelineComponent(std::optional<Fill> fill, float thickness, std::optional<Shape> shape, Insets margins,
                                                     Fill strokeFill, float strokeThickness, std::vector<Shadow> shadows, CallSite site) {
    KompozableScope scope(site);
    // (the dashed shape remembered, so the component stays the same from one composition to the next)
    Shape dashed = shape ? *shape : remember([] { return DashedShape(); });
    return rememberLineComponent(fill.value_or(Fill(vicoTheme().lineColor)), thickness, dashed, margins, std::move(strokeFill), strokeThickness,
                                 std::move(shadows), CallSite::current());
}

} // namespace kompoz::vico

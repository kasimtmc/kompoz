// Vico's line layer (vico_cartesian.hpp): LineCartesianLayer, its lines, fills, strokes, points and
// interpolators.

#include "vico_internal.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace kompoz::vico {

namespace {

float half(float v) { return v / 2; }

// The paint of a fill over `size` (Compose's Brush.applyTo: a brush's shader made for that size,
// from the canvas's origin).
Paint paintOf(const Fill& fill, Size size) {
    Paint p;
    p.color = fill.color();
    if (fill.brush()) p.shader = fill.brush()->createShader(size), p.color = colors::Black;
    return p;
}

// Where y = splitY is on the canvas, the line's half thickness below (Vico's getCanvasSplitY).
float canvasSplitY(CartesianDrawingContext& context, const std::function<double(const ExtraStore&)>& splitY, float halfLineThickness,
                   std::optional<AxisPosition> verticalAxisPosition) {
    CartesianChartRanges::YRange yRange = context.ranges.getYRange(verticalAxisPosition);
    const Rect& layer = context.layerBounds;
    double split = splitY ? splitY(context.model.extraStore) : 0.0;
    float base = layer.bottom() - float((split - yRange.minY) / yRange.length()) * layer.height;
    return std::clamp(std::ceil(base), layer.y, layer.bottom()) + std::ceil(halfLineThickness);
}

struct SingleLineFill : LineCartesianLayer::LineFill::Impl {
    Fill fill;
    explicit SingleLineFill(Fill f) : fill(std::move(f)) {}
    void draw(CartesianDrawingContext& context, float halfLineThickness, std::optional<AxisPosition>) const override {
        const Rect& layer = context.layerBounds;
        float top = layer.y - halfLineThickness, bottom = layer.bottom() + halfLineThickness;
        context.canvas->drawRect(layer.x, top, layer.right(), bottom, paintOf(fill, {layer.width, bottom - top}));
    }
    bool equals(const Impl& other) const override {
        auto* o = dynamic_cast<const SingleLineFill*>(&other);
        return o && fill == o->fill;
    }
    std::optional<Color> singleColor() const override { return fill.brush() ? std::nullopt : std::optional<Color>(fill.color()); }
    Color colorAt(CartesianDrawingContext& context, float halfLineThickness, std::optional<AxisPosition>, Point p) const override {
        const Rect& layer = context.layerBounds;
        return detail::colorAt(fill, {layer.width, layer.height + 2 * halfLineThickness}, p);  // (its brush made for that size, from the origin)
    }
};

struct DoubleLineFill : LineCartesianLayer::LineFill::Impl {
    Fill topFill, bottomFill;
    std::function<double(const ExtraStore&)> splitY;
    DoubleLineFill(Fill t, Fill b, std::function<double(const ExtraStore&)> s) : topFill(std::move(t)), bottomFill(std::move(b)), splitY(std::move(s)) {}
    void draw(CartesianDrawingContext& context, float halfLineThickness, std::optional<AxisPosition> verticalAxisPosition) const override {
        const Rect& layer = context.layerBounds;
        graphics::Canvas& canvas = *context.canvas;
        float split = canvasSplitY(context, splitY, halfLineThickness, verticalAxisPosition);
        Paint top = paintOf(topFill, {layer.width, split - layer.y - halfLineThickness});
        canvas.save();
        canvas.translate(layer.x, layer.y);
        canvas.drawRect(0, -halfLineThickness, layer.width, split - layer.y, top);
        canvas.restore();
        Paint bottom = paintOf(bottomFill, {layer.width, layer.bottom() - split + halfLineThickness});
        canvas.save();
        canvas.translate(layer.x, split);
        canvas.drawRect(0, 0, layer.width, layer.bottom() - split + halfLineThickness, bottom);
        canvas.restore();
    }
    Color colorAt(CartesianDrawingContext& context, float halfLineThickness, std::optional<AxisPosition> verticalAxisPosition, Point p) const override {
        const Rect& layer = context.layerBounds;
        float split = canvasSplitY(context, splitY, halfLineThickness, verticalAxisPosition);
        if (p.y < split) return detail::colorAt(topFill, {layer.width, split - layer.y - halfLineThickness}, {p.x - layer.x, p.y - layer.y});
        return detail::colorAt(bottomFill, {layer.width, layer.bottom() - split + halfLineThickness}, {p.x - layer.x, p.y - split});
    }
    bool equals(const Impl& other) const override {
        auto* o = dynamic_cast<const DoubleLineFill*>(&other);
        return o && topFill == o->topFill && bottomFill == o->bottomFill && !splitY && !o->splitY;
    }
};

// A color scale's gradient (Vico's ColorScaleShader): its colors from the top value's down, each at
// where its value is between `from` and `to` (the layer area's top and bottom).
struct ColorScale {
    std::function<void(ColorScaleScope&)> colors;
    std::optional<AxisPosition> verticalAxisPosition;
    Brush brush(CartesianDrawingContext& context, float translationY = 0) const {
        ColorScaleScope scope(context.model.extraStore);
        if (colors) colors(scope);
        std::vector<std::pair<double, Color>> entries = scope.build();
        std::vector<std::pair<double, Color>> sorted = entries;
        std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        CartesianChartRanges::YRange yRange = context.ranges.getYRange(verticalAxisPosition);
        std::vector<float> positions;
        if (yRange.length() == 0) {
            for (size_t i = 0; i < entries.size(); ++i) positions.push_back(entries.size() == 1 ? 0.f : float(i) / float(entries.size() - 1));
        } else {
            for (const auto& [value, color] : entries) positions.push_back(1 - float((value - yRange.minY) / yRange.length()));
            std::sort(positions.begin(), positions.end());
        }
        std::vector<ColorStop> stops;
        if (sorted.size() >= 2 && positions.size() >= 2) {
            for (size_t i = 0; i < sorted.size(); ++i) stops.push_back({positions[i], sorted[i].second});
        } else if (!sorted.empty()) {
            float at = positions.empty() ? 0.f : positions.front();
            stops = {{positions.empty() ? 0.f : at, sorted.front().second}, {positions.empty() ? 1.f : at, sorted.front().second}};
        } else {
            stops = {{0, colors::Transparent}, {1, colors::Transparent}};
        }
        const Rect& layer = context.layerBounds;
        return Brush::linearGradient(stops, {0, layer.y - translationY}, {0, layer.bottom() - translationY});
    }
    bool sameAs(const ColorScale& o) const { return !colors && !o.colors && verticalAxisPosition == o.verticalAxisPosition; }
};

struct ColorScaleLineFill : LineCartesianLayer::LineFill::Impl {
    ColorScale scale;
    void draw(CartesianDrawingContext& context, float halfLineThickness, std::optional<AxisPosition>) const override {
        const Rect& layer = context.layerBounds;
        Paint paint;
        paint.shader = scale.brush(context).createShader({context.canvasSize.width, context.canvasSize.height}), paint.color = colors::Black;
        context.canvas->drawRect(layer.x, layer.y - halfLineThickness, layer.right(), layer.bottom() + halfLineThickness, paint);
    }
    Color colorAt(CartesianDrawingContext& context, float, std::optional<AxisPosition>, Point p) const override {
        return scale.brush(context).colorAt(p, {0, 0, context.canvasSize.width, context.canvasSize.height});
    }
    bool equals(const Impl& other) const override {
        auto* o = dynamic_cast<const ColorScaleLineFill*>(&other);
        return o && scale.sameAs(o->scale);
    }
};

// The area between a line and y = splitY, filled (Vico's BaseAreaFill).
struct BaseAreaFill : LineCartesianLayer::AreaFill::Impl {
    std::function<double(const ExtraStore&)> splitY;
    virtual void drawAreas(CartesianDrawingContext& context, const Path& areaPath, float canvasSplitY) const = 0;
    void draw(CartesianDrawingContext& context, const Path& linePath, float halfLineThickness,
              std::optional<AxisPosition> verticalAxisPosition) const override {
        Rect areaBounds = linePath.bounds();
        const Rect& layer = context.layerBounds;
        float split = std::clamp(canvasSplitY(context, splitY, halfLineThickness, verticalAxisPosition), layer.y, layer.bottom());
        bool ltr = context.isLtr();
        Path areaPath = linePath;
        areaPath.lineTo(ltr ? areaBounds.right() : areaBounds.x, split);
        areaPath.lineTo(ltr ? areaBounds.x : areaBounds.right(), split);
        areaPath.close();
        drawAreas(context, areaPath, split);
    }
    void fillArea(CartesianDrawingContext& context, const Path& areaPath, const Paint& paint, const Rect& fillBounds) const {
        if (fillBounds.width <= 0 || fillBounds.height <= 0) return;
        Path translated;
        translated.addPath(areaPath, {-fillBounds.x, -fillBounds.y});
        graphics::Canvas& canvas = *context.canvas;
        canvas.save();
        canvas.clipRect(fillBounds);
        canvas.translate(fillBounds.x, fillBounds.y);
        canvas.drawPath(translated, paint);
        canvas.restore();
    }
};

struct SingleAreaFill : BaseAreaFill {
    Fill fill;
    explicit SingleAreaFill(Fill f) : fill(std::move(f)) {}
    void drawAreas(CartesianDrawingContext& context, const Path& areaPath, float) const override {
        const Rect& layer = context.layerBounds;
        fillArea(context, areaPath, paintOf(fill, {layer.width, layer.height}), layer);
    }
    bool equals(const Impl& other) const override {
        auto* o = dynamic_cast<const SingleAreaFill*>(&other);
        return o && fill == o->fill && !splitY && !o->splitY;
    }
};

struct DoubleAreaFill : BaseAreaFill {
    Fill topFill, bottomFill;
    DoubleAreaFill(Fill t, Fill b) : topFill(std::move(t)), bottomFill(std::move(b)) {}
    void drawAreas(CartesianDrawingContext& context, const Path& areaPath, float split) const override {
        const Rect& layer = context.layerBounds;
        if (split > layer.y) {
            Rect b = ltrb(layer.x, layer.y, layer.right(), split);
            fillArea(context, areaPath, paintOf(topFill, {b.width, b.height}), b);
        }
        if (split < layer.bottom()) {
            Rect b = ltrb(layer.x, split, layer.right(), layer.bottom());
            fillArea(context, areaPath, paintOf(bottomFill, {b.width, b.height}), b);
        }
    }
    bool equals(const Impl& other) const override {
        auto* o = dynamic_cast<const DoubleAreaFill*>(&other);
        return o && topFill == o->topFill && bottomFill == o->bottomFill && !splitY && !o->splitY;
    }
};

struct ColorScaleAreaFill : BaseAreaFill {
    ColorScale scale;
    void drawAreas(CartesianDrawingContext& context, const Path& areaPath, float) const override {
        const Rect& layer = context.layerBounds;
        Paint paint;
        // (the gradient in the area's own coordinates, as fillArea draws it from the layer's top left)
        paint.shader = scale.brush(context, layer.y).createShader({layer.width, layer.height}), paint.color = colors::Black;
        fillArea(context, areaPath, paint, layer);
    }
    bool equals(const Impl& other) const override {
        auto* o = dynamic_cast<const ColorScaleAreaFill*>(&other);
        return o && scale.sameAs(o->scale);
    }
};

// The y-values a cubic Bézier reaches between its ends (Vico's cubicBezierExtrema).
double evalCubicBezier(double a, double b, double c, double d, double t) {
    double u = 1 - t;
    return u * u * u * a + 3 * u * u * t * b + 3 * u * t * t * c + t * t * t * d;
}
std::vector<double> cubicBezierExtrema(double a, double b, double c, double d) {
    double qa = d - 3 * c + 3 * b - a, qb = 2 * a - 4 * b + 2 * c, qc = b - a;
    if (qa == 0) {
        if (qb == 0) return {};
        double t = -qc / qb;
        return t >= 0 && t <= 1 ? std::vector<double>{evalCubicBezier(a, b, c, d, t)} : std::vector<double>{};
    }
    double discriminant = qb * qb - 4 * qa * qc;
    if (discriminant < 0) return {};
    double sqrtD = std::sqrt(discriminant);
    std::vector<double> results;
    for (double t : {(-qb + sqrtD) / (2 * qa), (-qb - sqrtD) / (2 * qa)})
        if (t > 0 && t < 1) results.push_back(evalCubicBezier(a, b, c, d, t));
    return results;
}
kt::Range<double> catmullRomYRange(const std::vector<double>& y, float alpha) {
    double minY = *std::min_element(y.begin(), y.end()), maxY = *std::max_element(y.begin(), y.end());
    if (y.size() < 2) return {minY, maxY};
    double scale = (1.0 - alpha) / 6.0;
    int last = int(y.size()) - 1;
    for (int i = 1; i <= last; ++i) {
        double y0 = y[size_t(std::max(i - 2, 0))], y1 = y[size_t(i - 1)], y2 = y[size_t(i)], y3 = y[size_t(std::min(i + 1, last))];
        for (double e : cubicBezierExtrema(y1, y1 + scale * (y2 - y0), y2 - scale * (y3 - y1), y2)) minY = std::min(minY, e), maxY = std::max(maxY, e);
    }
    return {minY, maxY};
}

// The entries' indices in [start, end], `padding` more on each side (none: all) (Vico's getSliceIndices).
kt::Range<int> sliceIndices(const std::vector<LineCartesianLayerEntry>& series, double start, double end, std::optional<int> padding) {
    int size = int(series.size());
    if (size == 0) return {0, -1};
    if (!padding) return {0, size - 1};
    int firstVisible = size;
    for (int i = 0; i < size; ++i)
        if (series[size_t(i)].x >= start) {
            firstVisible = i;
            break;
        }
    int lastVisibleExclusive = size;
    for (int i = firstVisible; i < size; ++i)
        if (series[size_t(i)].x > end) {
            lastVisibleExclusive = i;
            break;
        }
    int from = std::max(firstVisible - *padding, 0), toExclusive = std::min(lastVisibleExclusive + *padding, size);
    return toExclusive <= from ? kt::Range<int>{0, -1} : kt::Range<int>{from, toExclusive - 1};
}

struct LineLayerImpl : CartesianLayer::Impl {
    LineCartesianLayer::LineProvider lineProvider;
    float pointSpacing = 32;
    CartesianLayerRangeProvider rangeProvider;
    std::optional<AxisPosition> verticalAxisPosition;

    LineCartesianLayer::Line lineOf(const LineCartesianLayerModel& model, size_t seriesIndex) const {
        return lineProvider.getLine(model.seriesKeys()[seriesIndex], int(seriesIndex), model.extraStore());
    }

    void draw(CartesianDrawingContext& context, const CartesianChartModel& chartModel, size_t index) override {
        if (index >= chartModel.lineModels.size()) return;
        const LineCartesianLayerModel& model = chartModel.lineModels[index];
        // (Vico's BaseCartesianLayer: drawn clipped to the layer area and the margins it asked for)
        CartesianLayerMargins margins;
        updateLayerMargins(context, margins, context.layerDimensions, chartModel, index);
        const Rect& layer = context.layerBounds;
        bool ltr = context.isLtr();
        graphics::Canvas& canvas = *context.canvas;
        canvas.save();
        canvas.clipRect(layer.x - margins.getLeft(ltr), layer.y - margins.top, layer.right() + margins.getRight(ltr), layer.bottom() + margins.bottom);
        drawInternal(context, model);
        canvas.restore();
    }

    void updateMarkerTargets(CartesianDrawingContext& context, const CartesianChartModel& chartModel, size_t index) override {
        markerTargets.clear();
        if (index >= chartModel.lineModels.size()) return;
        const LineCartesianLayerModel& model = chartModel.lineModels[index];
        bool ltr = context.isLtr();
        const Rect& layer = context.layerBounds;
        std::map<double, std::shared_ptr<LineCartesianLayerMarkerTarget>> targets;  // (one at an x: each series' point there)
        for (size_t seriesIndex = 0; seriesIndex < model.series().size(); ++seriesIndex) {
            const auto& series = model.series()[seriesIndex];
            LineCartesianLayer::Line line = lineOf(model, seriesIndex);
            float drawingStart = (ltr ? layer.x : layer.right()) + context.layoutDirectionMultiplier() * context.layerDimensions.startPadding() - context.scroll;
            float halfThickness = half(line.stroke.thickness);
            // (each point in view, its line's color there)
            std::optional<Color> single = line.fill.impl ? line.fill.impl->singleColor() : std::nullopt;
            forEachPointInBounds(context, series, drawingStart, [&](const LineCartesianLayerEntry& entry, float x, float y, auto, auto) {
                if (x <= layer.x - 1 || x >= layer.right() + 1) return;
                float limitedY = std::clamp(y, layer.y, layer.bottom());
                Color color = single ? *single
                              : line.fill.impl
                                  ? line.fill.impl->colorAt(context, halfThickness, verticalAxisPosition,
                                                            {std::clamp(std::round(x), std::ceil(layer.x), std::floor(layer.right() - 1)), std::round(limitedY)})
                                  : colors::Transparent;
                auto& target = targets[entry.x];
                if (!target) target = std::make_shared<LineCartesianLayerMarkerTarget>(), target->x = entry.x, target->canvasX = x;
                target->points.push_back({entry, limitedY, color});
            });
        }
        for (auto& [x, target] : targets) markerTargets[x] = {target};
    }

    void drawInternal(CartesianDrawingContext& context, const LineCartesianLayerModel& model) {
        graphics::Canvas& canvas = *context.canvas;
        bool ltr = context.isLtr();
        const Rect& layer = context.layerBounds;
        canvas.save();
        for (size_t seriesIndex = 0; seriesIndex < model.series().size(); ++seriesIndex) {
            const auto& series = model.series()[seriesIndex];
            LineCartesianLayer::Line line = lineOf(model, seriesIndex);
            float drawingStart = (ltr ? layer.x : layer.right()) + context.layoutDirectionMultiplier() * context.layerDimensions.startPadding() - context.scroll;
            std::vector<Offset> points;
            kt::Range<int> visible = collectPoints(context, line.interpolator, series, drawingStart, line.stroke.dashed, points);
            Path linePath;
            if (!points.empty() && !visible.isEmpty()) line.interpolator.interpolate(context, linePath, points, visible);
            Paint linePaint;
            linePaint.style = PaintingStyle::Stroke;
            linePaint.strokeWidth = line.stroke.thickness, linePaint.strokeCap = line.stroke.cap;
            if (line.stroke.dashed) linePaint.pathEffect = PathEffect::dashPathEffect({line.stroke.dashLength, line.stroke.gapLength}, 0);
            float halfThickness = half(line.stroke.thickness);
            if (line.areaFill) line.areaFill->draw(context, linePath, halfThickness, verticalAxisPosition);
            if (std::optional<Color> color = line.fill.impl ? line.fill.impl->singleColor() : std::nullopt) {
                linePaint.color = *color;
                canvas.drawPath(linePath, linePaint);
            } else if (line.fill.impl) {
                // (Vico's line and fill bitmaps: the fill kept where the line is, as SrcIn composites them)
                Rect whole{0, 0, context.canvasSize.width, context.canvasSize.height};
                canvas.saveLayer(whole, Paint());
                linePaint.color = colors::Black;
                canvas.drawPath(linePath, linePaint);
                Paint srcIn;
                srcIn.blendMode = BlendMode::SrcIn;
                canvas.saveLayer(whole, srcIn);
                line.fill.draw(context, halfThickness, verticalAxisPosition);
                canvas.restore();
                canvas.restore();
            }
            drawPointsAndDataLabels(context, line, series, drawingStart);
        }
        canvas.restore();
    }

    float drawX(CartesianDrawingContext& context, float drawingStart, const LineCartesianLayerEntry& e) const {
        return drawingStart + context.layoutDirectionMultiplier() * context.layerDimensions.xSpacing * float((e.x - context.ranges.minX) / context.ranges.xStep);
    }
    float drawY(CartesianDrawingContext& context, const LineCartesianLayerEntry& e) const {
        CartesianChartRanges::YRange yRange = context.ranges.getYRange(verticalAxisPosition);
        return context.layerBounds.bottom() - float((e.y - yRange.minY) / yRange.length()) * context.layerBounds.height;
    }

    kt::Range<int> collectPoints(CartesianDrawingContext& context, const LineCartesianLayer::Interpolator& interpolator,
                                 const std::vector<LineCartesianLayerEntry>& series, float drawingStart, bool drawFullLineLength,
                                 std::vector<Offset>& points) const {
        bool ltr = context.isLtr();
        kt::Range<double> visibleXRange = context.getVisibleXRange();
        std::optional<int> padding = interpolator.visiblePadding ? std::optional<int>(*interpolator.visiblePadding + 1) : std::nullopt;
        float boundsStart = ltr ? context.layerBounds.x : context.layerBounds.right();
        float boundsEnd = boundsStart + context.layoutDirectionMultiplier() * context.layerBounds.width;
        kt::Range<int> indices = sliceIndices(series, visibleXRange.first, visibleXRange.last, padding);
        if (indices.isEmpty()) return {0, -1};
        for (int i = indices.first; i <= indices.last; ++i) points.push_back({drawX(context, drawingStart, series[size_t(i)]), drawY(context, series[size_t(i)])});
        int visibleStart = -1, visibleEnd = -1;
        for (size_t i = 0; i < points.size(); ++i) {
            float px = points[i].x;
            std::optional<float> nextPx = i + 1 < points.size() ? std::optional<float>(points[i + 1].x) : std::nullopt;
            bool inBounds = drawFullLineLength || !nextPx || !((ltr && px < boundsStart) || (!ltr && px > boundsStart)) ||
                            !((ltr && *nextPx < boundsStart) || (!ltr && *nextPx > boundsStart));
            bool pastEnd = (ltr && px > boundsEnd) || (!ltr && px < boundsEnd);
            if (inBounds && visibleStart == -1) visibleStart = int(i);
            if (inBounds) visibleEnd = int(i);
            if (pastEnd) {
                if (visibleEnd == -1) visibleEnd = int(i);
                break;
            }
        }
        return visibleStart == -1 ? kt::Range<int>{0, -1} : kt::Range<int>{visibleStart, visibleEnd};
    }

    // Each entry drawn in view: its x and y, the previous and next one's x (Vico's forEachPointInBounds).
    template <class F>
    void forEachPointInBounds(CartesianDrawingContext& context, const std::vector<LineCartesianLayerEntry>& series, float drawingStart, F action) const {
        bool ltr = context.isLtr();
        kt::Range<double> visibleXRange = context.getVisibleXRange();
        float boundsStart = ltr ? context.layerBounds.x : context.layerBounds.right();
        float boundsEnd = boundsStart + context.layoutDirectionMultiplier() * context.layerBounds.width;
        kt::Range<int> indices = sliceIndices(series, visibleXRange.first, visibleXRange.last, 1);
        if (indices.isEmpty()) return;
        std::optional<float> x, nextX;
        for (int i = indices.first; i <= indices.last; ++i) {
            const LineCartesianLayerEntry& entry = series[size_t(i)];
            std::optional<float> previousX = x;
            float thisX = nextX ? *nextX : drawX(context, drawingStart, entry);
            std::optional<float> thisNextX =
                size_t(i + 1) < series.size() ? std::optional<float>(drawX(context, drawingStart, series[size_t(i + 1)])) : std::nullopt;
            x = thisX, nextX = thisNextX;
            if (thisNextX && ((ltr && thisX < boundsStart) || (!ltr && thisX > boundsStart)) &&
                ((ltr && *thisNextX < boundsStart) || (!ltr && *thisNextX > boundsStart)))
                continue;
            action(entry, thisX, drawY(context, entry), previousX, nextX);
            if ((ltr && thisX > boundsEnd) || (!ltr && thisX < boundsEnd)) return;
        }
    }

    void drawPointsAndDataLabels(CartesianDrawingContext& context, const LineCartesianLayer::Line& line, const std::vector<LineCartesianLayerEntry>& series,
                                 float drawingStart) const {
        const CartesianChartRanges& ranges = context.ranges;
        const CartesianLayerDimensions& dims = context.layerDimensions;
        forEachPointInBounds(context, series, drawingStart, [&](const LineCartesianLayerEntry& entry, float x, float y, std::optional<float> previousX,
                                                               std::optional<float> nextX) {
            std::optional<LineCartesianLayer::Point> point = line.pointProvider ? line.pointProvider->getPoint(entry, context.model.extraStore) : std::nullopt;
            if (point) point->draw(context, x, y);
            if (!line.dataLabel) return;
            bool labeled = (entry.x != ranges.minX && entry.x != ranges.maxX) || (entry.x == ranges.minX && dims.startPadding() > 0) ||
                           (entry.x == ranges.maxX && dims.endPadding() > 0);
            if (!labeled) return;
            float distanceFromLine = half(std::max(line.stroke.thickness, point ? point->size : 0.f));
            std::string text = line.dataLabelValueFormatter.format(context, entry.y, verticalAxisPosition);
            int maxWidth = maxDataLabelWidth(context, entry, x, previousX, nextX);
            float height = line.dataLabel->getHeight(context, text, maxWidth, TextComponent::kDefaultLayoutSize, line.dataLabelRotationDegrees);
            Position::Vertical position = inBounds(line.dataLabelPosition, context.layerBounds, height, y, distanceFromLine);
            float labelY = y + (position == Position::Vertical::Top ? -distanceFromLine : position == Position::Vertical::Center ? 0 : distanceFromLine);
            line.dataLabel->draw(context, text, x, labelY, Position::Horizontal::Center, position, maxWidth, TextComponent::kDefaultLayoutSize,
                                 line.dataLabelRotationDegrees);
        });
    }
    // (Vico's Position.Vertical.inBounds: the position kept where the label fits, else the other side)
    static Position::Vertical inBounds(Position::Vertical p, const Rect& bounds, float componentHeight, float referenceY, float referenceDistance) {
        bool topFits = referenceY - referenceDistance - componentHeight >= bounds.y;
        bool centerFits = referenceY - half(componentHeight) >= bounds.y && referenceY + half(componentHeight) <= bounds.bottom();
        bool bottomFits = referenceY + referenceDistance + componentHeight <= bounds.bottom();
        switch (p) {
        case Position::Vertical::Top: return topFits ? p : Position::Vertical::Bottom;
        case Position::Vertical::Bottom: return bottomFits ? p : Position::Vertical::Top;
        case Position::Vertical::Center: return centerFits ? p : topFits ? Position::Vertical::Top : Position::Vertical::Bottom;
        }
        return p;
    }
    int maxDataLabelWidth(CartesianDrawingContext& context, const LineCartesianLayerEntry& entry, float x, std::optional<float> previousX,
                          std::optional<float> nextX) const {
        const CartesianChartRanges& ranges = context.ranges;
        const CartesianLayerDimensions& dims = context.layerDimensions;
        float w;
        if (previousX && nextX) w = std::min(std::abs(x - *previousX), std::abs(*nextX - x));
        else if (!previousX && !nextX) w = 2 * std::min(dims.startPadding(), dims.endPadding());
        else if (nextX)
            w = std::min(float(2 * ((entry.x - ranges.minX) / ranges.xStep * dims.xSpacing + dims.startPadding())), std::abs(*nextX - x));
        else
            w = std::min(float(2 * ((ranges.maxX - entry.x) / ranges.xStep * dims.xSpacing + dims.endPadding())), std::abs(x - *previousX));
        return int(w);
    }

    void updateDimensions(CartesianMeasuringContext& context, CartesianLayerDimensions& dimensions, const CartesianChartModel& chartModel,
                          size_t index) override {
        if (index >= chartModel.lineModels.size()) return;
        const LineCartesianLayerModel& model = chartModel.lineModels[index];
        float maxPointSize = 0;
        for (size_t i = 0; i < model.series().size(); ++i) {
            LineCartesianLayer::Line line = lineOf(model, i);
            if (line.pointProvider)
                if (auto p = line.pointProvider->getLargestPoint(model.extraStore())) maxPointSize = std::max(maxPointSize, p->size);
        }
        const CartesianLayerPadding& padding = context.layerPadding;
        dimensions.ensureValuesAtLeast(maxPointSize + pointSpacing, padding.scalableStart, padding.scalableEnd, half(maxPointSize) + padding.unscalableStart,
                                       half(maxPointSize) + padding.unscalableEnd);
    }
    void updateChartRanges(CartesianChartRanges& ranges, const CartesianChartModel& chartModel, size_t index) override {
        if (index >= chartModel.lineModels.size()) return;
        const LineCartesianLayerModel& model = chartModel.lineModels[index];
        double minY = model.minY(), maxY = model.maxY();
        for (size_t i = 0; i < model.series().size(); ++i) {
            LineCartesianLayer::Interpolator interpolator = lineOf(model, i).interpolator;
            std::vector<double> y;
            for (const auto& e : model.series()[i]) y.push_back(e.y);
            kt::Range<double> r = interpolator.getYRange ? interpolator.getYRange(y)
                                                         : kt::Range<double>{*std::min_element(y.begin(), y.end()), *std::max_element(y.begin(), y.end())};
            minY = std::min(minY, r.first), maxY = std::max(maxY, r.last);
        }
        const ExtraStore& extras = model.extraStore();
        ranges.tryUpdate(rangeProvider.getMinX(model.minX(), model.maxX(), extras), rangeProvider.getMaxX(model.minX(), model.maxX(), extras),
                         rangeProvider.getMinY(minY, maxY, extras), rangeProvider.getMaxY(minY, maxY, extras), verticalAxisPosition);
    }
    void updateLayerMargins(CartesianMeasuringContext&, CartesianLayerMargins& margins, const CartesianLayerDimensions&, const CartesianChartModel& chartModel,
                            size_t index) override {
        if (index >= chartModel.lineModels.size()) return;
        const LineCartesianLayerModel& model = chartModel.lineModels[index];
        float largest = 0;
        for (size_t i = 0; i < model.series().size(); ++i) {
            LineCartesianLayer::Line line = lineOf(model, i);
            float pointSize = 0;
            if (line.pointProvider)
                if (auto p = line.pointProvider->getLargestPoint(model.extraStore())) pointSize = p->size;
            largest = std::max(largest, std::max(line.stroke.thickness, pointSize));
        }
        margins.ensureValuesAtLeast(0, half(largest), 0, half(largest));
    }
    ModelKind modelKind() const override { return ModelKind::Line; }
    bool equals(const CartesianLayer::Impl& other) const override {
        auto* o = dynamic_cast<const LineLayerImpl*>(&other);
        return o && lineProvider == o->lineProvider && pointSpacing == o->pointSpacing && rangeProvider == o->rangeProvider &&
               verticalAxisPosition == o->verticalAxisPosition;
    }
};

} // namespace

// ---- Fills ----

LineCartesianLayer::LineFill LineCartesianLayer::LineFill::single(Fill fill) { return {std::make_shared<SingleLineFill>(std::move(fill))}; }
LineCartesianLayer::LineFill LineCartesianLayer::LineFill::double_(Fill topFill, Fill bottomFill, std::function<double(const ExtraStore&)> splitY) {
    return {std::make_shared<DoubleLineFill>(std::move(topFill), std::move(bottomFill), std::move(splitY))};
}
LineCartesianLayer::LineFill LineCartesianLayer::LineFill::colorScale(std::optional<AxisPosition> verticalAxisPosition,
                                                                     std::function<void(ColorScaleScope&)> colors) {
    auto f = std::make_shared<ColorScaleLineFill>();
    f->scale = {std::move(colors), verticalAxisPosition};
    return {f};
}
LineCartesianLayer::AreaFill LineCartesianLayer::AreaFill::colorScale(std::optional<AxisPosition> verticalAxisPosition,
                                                                     std::function<void(ColorScaleScope&)> colors) {
    auto f = std::make_shared<ColorScaleAreaFill>();
    f->scale = {std::move(colors), verticalAxisPosition};
    return {f};
}
LineCartesianLayer::AreaFill LineCartesianLayer::AreaFill::single(Fill fill, std::function<double(const ExtraStore&)> splitY) {
    auto f = std::make_shared<SingleAreaFill>(std::move(fill));
    f->splitY = std::move(splitY);
    return {f};
}
LineCartesianLayer::AreaFill LineCartesianLayer::AreaFill::double_(Fill topFill, Fill bottomFill, std::function<double(const ExtraStore&)> splitY) {
    auto f = std::make_shared<DoubleAreaFill>(std::move(topFill), std::move(bottomFill));
    f->splitY = std::move(splitY);
    return {f};
}

// ---- Interpolators ----

LineCartesianLayer::Interpolator LineCartesianLayer::Interpolator::Sharp() {
    Interpolator i;
    i.interpolate = [](CartesianDrawingContext&, Path& path, const std::vector<Offset>& points, kt::Range<int> range) {
        for (int index : range) {
            const Offset& p = points[size_t(index)];
            if (index == range.first) path.moveTo(p.x, p.y);
            else path.lineTo(p.x, p.y);
        }
    };
    i.key = "sharp";
    return i;
}
LineCartesianLayer::Interpolator LineCartesianLayer::Interpolator::cubic(float curvature) {
    if (!(curvature > 0 && curvature <= 1)) throw std::invalid_argument("`curvature` must be in (0, 1].");
    Interpolator i;
    i.interpolate = [curvature](CartesianDrawingContext& context, Path& path, const std::vector<Offset>& points, kt::Range<int> range) {
        if (range.isEmpty()) return;
        constexpr float kYMultiplier = 4;
        path.moveTo(points[size_t(range.first)].x, points[size_t(range.first)].y);
        for (int index = range.first + 1; index <= range.last; ++index) {
            const Offset &prev = points[size_t(index - 1)], &current = points[size_t(index)];
            float xDelta = std::min(kYMultiplier * std::abs(current.y - prev.y) / context.layerBounds.height, 1.f) * curvature * (current.x - prev.x);
            path.cubicTo(prev.x + xDelta, prev.y, current.x - xDelta, current.y, current.x, current.y);
        }
    };
    i.key = "cubic:" + std::to_string(curvature);
    return i;
}
LineCartesianLayer::Interpolator LineCartesianLayer::Interpolator::catmullRom(float alpha) {
    if (!(alpha >= 0 && alpha < 1)) throw std::invalid_argument("`alpha` must be in [0, 1).");
    Interpolator i;
    float scale = (1 - alpha) / 6;
    i.interpolate = [scale](CartesianDrawingContext&, Path& path, const std::vector<Offset>& points, kt::Range<int> range) {
        if (range.isEmpty()) return;
        path.moveTo(points[size_t(range.first)].x, points[size_t(range.first)].y);
        int last = int(points.size()) - 1;
        for (int index = range.first + 1; index <= range.last; ++index) {
            const Offset &p0 = points[size_t(std::max(index - 2, 0))], &p1 = points[size_t(index - 1)], &p2 = points[size_t(index)],
                         &p3 = points[size_t(std::min(index + 1, last))];
            float minX = std::min(p1.x, p2.x), maxX = std::max(p1.x, p2.x);
            float cp1x = std::clamp(p1.x + scale * (p2.x - p0.x), minX, maxX), cp1y = p1.y + scale * (p2.y - p0.y);
            float cp2x = std::clamp(p2.x - scale * (p3.x - p1.x), minX, maxX), cp2y = p2.y - scale * (p3.y - p1.y);
            path.cubicTo(cp1x, cp1y, cp2x, cp2y, p2.x, p2.y);
        }
    };
    i.getYRange = [alpha](const std::vector<double>& y) { return catmullRomYRange(y, alpha); };
    i.visiblePadding = 1;
    i.key = "catmullRom:" + std::to_string(alpha);
    return i;
}

// ---- Points, lines ----

void LineCartesianLayer::Point::draw(CartesianDrawingContext& context, float x, float y) const {
    float h = size / 2;
    component.draw(context, x - h, y - h, x + h, y + h);
}

LineCartesianLayer::PointProvider LineCartesianLayer::PointProvider::single(Point point) {
    PointProvider p;
    p.getPoint = [point](const LineCartesianLayerEntry&, const ExtraStore&) { return std::optional<Point>(point); };
    p.getLargestPoint = [point](const ExtraStore&) { return std::optional<Point>(point); };
    // (equal when their points are: the point's own identity and size)
    p.key = "single:" + std::to_string(reinterpret_cast<uintptr_t>(point.component.impl())) + ":" + std::to_string(point.size);
    return p;
}

LineCartesianLayer::LineProvider LineCartesianLayer::LineProvider::series(std::vector<Line> lines) {
    if (lines.empty()) throw std::invalid_argument("LineProvider.series: at least one line.");
    LineProvider p;
    p.getLine = [lines](const SeriesKey&, int seriesIndex, const ExtraStore&) { return lines[size_t(seriesIndex) % lines.size()]; };
    p.lines = std::move(lines);
    return p;
}

LineCartesianLayer::LineCartesianLayer(LineProvider lineProvider, float pointSpacing, CartesianLayerRangeProvider rangeProvider,
                                       std::optional<AxisPosition> verticalAxisPosition) {
    auto l = std::make_shared<LineLayerImpl>();
    l->lineProvider = std::move(lineProvider), l->pointSpacing = pointSpacing, l->rangeProvider = std::move(rangeProvider);
    l->verticalAxisPosition = verticalAxisPosition;
    impl_ = l;
}

namespace {

template <class T>
T rememberEqual(const T& made, CallSite site) {
    auto& slot = remember([] { return std::optional<T>(); }, site);
    if (!slot || !(*slot == made)) slot = made;
    return *slot;
}

} // namespace

LineCartesianLayer::Line detail::rememberLine(std::optional<LineCartesianLayer::LineFill> fill, LineCartesianLayer::LineStroke stroke,
                                              std::optional<LineCartesianLayer::AreaFill> areaFill,
                                              std::optional<LineCartesianLayer::PointProvider> pointProvider,
                                              LineCartesianLayer::Interpolator interpolator, std::optional<TextComponent> dataLabel,
                                              Position::Vertical dataLabelPosition, CartesianValueFormatter dataLabelValueFormatter,
                                              float dataLabelRotationDegrees, CallSite site) {
    KompozableScope scope(site);
    LineCartesianLayer::LineFill f;
    {
        KompozableScope defaults(CallSite::current());  // (the same groups whether the fill is given or not)
        if (fill) {
            f = *fill;
        } else {
            Color color = vicoTheme().lineCartesianLayerColors.front();
            f = remember(color, [&] { return LineCartesianLayer::LineFill::single(Fill(color)); });
        }
    }
    LineCartesianLayer::Line made{f, stroke, std::move(areaFill), std::move(pointProvider), std::move(interpolator), std::move(dataLabel),
                                  dataLabelPosition, std::move(dataLabelValueFormatter), dataLabelRotationDegrees};
    return rememberEqual(made, CallSite::current());
}

LineCartesianLayer detail::rememberLineCartesianLayer(std::optional<LineCartesianLayer::LineProvider> lineProvider, float pointSpacing,
                                                      CartesianLayerRangeProvider rangeProvider, std::optional<AxisPosition> verticalAxisPosition,
                                                      CallSite site) {
    KompozableScope scope(site);
    if (!lineProvider) {
        std::vector<LineCartesianLayer::Line> lines;
        std::vector<Color> colors = vicoTheme().lineCartesianLayerColors;
        for (size_t i = 0; i < colors.size(); ++i)
            key(i, [&] { lines.push_back(LineCartesianLayer::rememberLine(LineCartesianLayer::LineFill::single(Fill(colors[i])))); });
        lineProvider = LineCartesianLayer::LineProvider::series(std::move(lines));
    }
    LineCartesianLayer made(*lineProvider, pointSpacing, std::move(rangeProvider), verticalAxisPosition);
    return rememberEqual(made, CallSite::current());
}

} // namespace kompoz::vico

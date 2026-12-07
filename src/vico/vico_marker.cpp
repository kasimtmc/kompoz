// Vico's markers, their controllers, decorations, fading edges and color scales (vico_cartesian.hpp).

#include "vico_internal.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace kompoz::vico {

using Targets = CartesianMarker::Targets;

// ---- The default marker ----

namespace {

struct DefaultValueFormatter {
    int decimalCount;
    std::string decimalSeparator, thousandsSeparator, prefix, suffix;
    bool colorCode;

    void append(AnnotatedStringBuilder& b, double y, std::optional<Color> color = std::nullopt) const {
        std::string text = formatVicoValue(y, decimalCount, decimalSeparator, thousandsSeparator, prefix, suffix);
        if (colorCode && color) {
            SpanStyle style;
            style.color = *color;
            b.withStyle(style, [&] { b.append(text); });
        } else {
            b.append(text);
        }
    }
    void append(AnnotatedStringBuilder& b, const CartesianMarker::Target& target, bool shorten) const {
        if (auto* c = dynamic_cast<const CandlestickCartesianLayerMarkerTarget*>(&target)) {
            if (shorten) {
                append(b, c->entry.closing, c->closingColor);
            } else {
                b.append("O ");
                append(b, c->entry.opening, c->openingColor);
                b.append(", C ");
                append(b, c->entry.closing, c->closingColor);
                b.append(", L ");
                append(b, c->entry.low, c->lowColor);
                b.append(", H ");
                append(b, c->entry.high, c->highColor);
            }
        } else if (auto* col = dynamic_cast<const ColumnCartesianLayerMarkerTarget*>(&target)) {
            bool includeSum = col->columns.size() > 1;
            if (includeSum) {
                double sum = 0;
                for (const auto& c : col->columns) sum += c.entry.y;
                append(b, sum);
                b.append(" (");
            }
            for (size_t i = 0; i < col->columns.size(); ++i) {
                append(b, col->columns[i].entry.y, col->columns[i].color);
                if (i + 1 != col->columns.size()) b.append(", ");
            }
            if (includeSum) b.append(")");
        } else if (auto* line = dynamic_cast<const LineCartesianLayerMarkerTarget*>(&target)) {
            for (size_t i = 0; i < line->points.size(); ++i) {
                append(b, line->points[i].entry.y, line->points[i].color);
                if (i + 1 != line->points.size()) b.append(", ");
            }
        } else {
            throw std::invalid_argument("Unexpected `CartesianMarker.Target` implementation.");
        }
    }
    CharSequence operator()(CartesianDrawingContext&, const Targets& targets) const {
        AnnotatedStringBuilder b;
        for (size_t i = 0; i < targets.size(); ++i) {
            append(b, *targets[i], targets.size() > 1);
            if (i + 1 != targets.size()) b.append(", ");
        }
        return CharSequence(b.toAnnotatedString());
    }
};

// The y of what a target's top (or bottom) is: its highest (lowest) point.
float topYOf(const CartesianMarker::Target& t) {
    if (auto* c = dynamic_cast<const CandlestickCartesianLayerMarkerTarget*>(&t)) return c->highCanvasY;
    if (auto* col = dynamic_cast<const ColumnCartesianLayerMarkerTarget*>(&t)) {
        float y = kInfinity;
        for (const auto& c : col->columns) y = std::min(y, c.canvasY);
        return y;
    }
    if (auto* line = dynamic_cast<const LineCartesianLayerMarkerTarget*>(&t)) {
        float y = kInfinity;
        for (const auto& p : line->points) y = std::min(y, p.canvasY);
        return y;
    }
    throw std::invalid_argument("Unexpected `CartesianMarker.Target` implementation.");
}
float bottomYOf(const CartesianMarker::Target& t) {
    if (auto* c = dynamic_cast<const CandlestickCartesianLayerMarkerTarget*>(&t)) return c->lowCanvasY;
    if (auto* col = dynamic_cast<const ColumnCartesianLayerMarkerTarget*>(&t)) {
        float y = -kInfinity;
        for (const auto& c : col->columns) y = std::max(y, c.canvasY);
        return y;
    }
    if (auto* line = dynamic_cast<const LineCartesianLayerMarkerTarget*>(&t)) {
        float y = -kInfinity;
        for (const auto& p : line->points) y = std::max(y, p.canvasY);
        return y;
    }
    throw std::invalid_argument("Unexpected `CartesianMarker.Target` implementation.");
}

struct DefaultMarkerImpl : CartesianMarker::Impl {
    TextComponent label;
    DefaultCartesianMarker::ValueFormatter valueFormatter;
    DefaultCartesianMarker::LabelPosition labelPosition = DefaultCartesianMarker::LabelPosition::Top;
    std::function<Component(Color)> indicator;
    float indicatorSize = 16;
    std::optional<LineComponent> guideline;
    std::optional<MarkerCornerBasedShape> markerShape;  // (the label's background's, where it is one: its tick follows the targets)

    float tickSize() const { return markerShape ? markerShape->tickSize() : 0; }

    void drawOverLayers(CartesianDrawingContext& context, const Targets& targets) override {
        drawGuideline(context, targets);
        float half = indicatorSize / 2;
        for (const auto& target : targets) {
            if (auto* c = dynamic_cast<const CandlestickCartesianLayerMarkerTarget*>(target.get())) {
                drawIndicator(context, c->canvasX, c->openingCanvasY, c->openingColor, half);
                drawIndicator(context, c->canvasX, c->closingCanvasY, c->closingColor, half);
                drawIndicator(context, c->canvasX, c->lowCanvasY, c->lowColor, half);
                drawIndicator(context, c->canvasX, c->highCanvasY, c->highColor, half);
            } else if (auto* col = dynamic_cast<const ColumnCartesianLayerMarkerTarget*>(target.get())) {
                for (const auto& column : col->columns) drawIndicator(context, col->canvasX, column.canvasY, column.color, half);
            } else if (auto* line = dynamic_cast<const LineCartesianLayerMarkerTarget*>(target.get())) {
                for (const auto& point : line->points) drawIndicator(context, line->canvasX, point.canvasY, point.color, half);
            }
        }
        drawLabel(context, targets);
    }
    void drawIndicator(CartesianDrawingContext& context, float x, float y, Color color, float half) const {
        if (!indicator) return;
        indicator(color).draw(context, x - half, y - half, x + half, y + half);
    }
    void drawLabel(CartesianDrawingContext& context, const Targets& targets) const {
        if (targets.empty()) return;
        using LP = DefaultCartesianMarker::LabelPosition;
        CharSequence text = valueFormatter.format(context, targets);
        float targetX = 0;
        for (const auto& t : targets) targetX += t->canvasX;
        targetX /= float(targets.size());
        const Rect& layer = context.layerBounds;
        Rect labelBounds = label.getBounds(context, text, int(layer.width));
        float halfOfTextWidth = labelBounds.width / 2;
        float x = targetX - halfOfTextWidth < layer.x            ? layer.x + halfOfTextWidth
                  : targetX + halfOfTextWidth > layer.right() ? layer.right() - halfOfTextWidth
                                                                : targetX;
        if (markerShape) markerShape->setTickX(targetX - x);
        MarkerCornerBasedShape::TickPosition tickPosition;
        float y;
        Position::Vertical verticalPosition;
        switch (labelPosition) {
        case LP::Top:
            tickPosition = MarkerCornerBasedShape::TickPosition::Bottom, y = layer.y - tickSize(), verticalPosition = Position::Vertical::Top;
            break;
        case LP::Bottom:
            tickPosition = MarkerCornerBasedShape::TickPosition::Top, y = layer.bottom() + tickSize(), verticalPosition = Position::Vertical::Bottom;
            break;
        case LP::AroundPoint:
        case LP::AbovePoint: {
            float topPointY = kInfinity;
            for (const auto& t : targets) topPointY = std::min(topPointY, topYOf(*t));
            bool flip = labelPosition == LP::AroundPoint && topPointY - labelBounds.height - tickSize() < layer.y;
            tickPosition = flip ? MarkerCornerBasedShape::TickPosition::Top : MarkerCornerBasedShape::TickPosition::Bottom;
            y = topPointY + (flip ? 1 : -1) * tickSize();
            verticalPosition = flip ? Position::Vertical::Bottom : Position::Vertical::Top;
            break;
        }
        case LP::BelowPoint: {
            float bottomPointY = -kInfinity;
            for (const auto& t : targets) bottomPointY = std::max(bottomPointY, bottomYOf(*t));
            tickPosition = MarkerCornerBasedShape::TickPosition::Top, y = bottomPointY + tickSize(), verticalPosition = Position::Vertical::Bottom;
            break;
        }
        }
        if (markerShape) markerShape->setTickPosition(tickPosition);
        label.draw(context, text, x, y, Position::Horizontal::Center, verticalPosition,
                   int(std::ceil(2 * std::min(layer.right() - x, x - layer.x))));
    }
    void drawGuideline(CartesianDrawingContext& context, const Targets& targets) const {
        if (!guideline) return;
        std::set<float> xs;
        for (const auto& t : targets) xs.insert(t->canvasX);
        for (float x : xs) guideline->drawVertical(context, x, context.layerBounds.y, context.layerBounds.bottom());
    }
    void updateLayerMargins(CartesianMeasuringContext& context, CartesianLayerMargins& margins, const CartesianLayerDimensions&) override {
        using LP = DefaultCartesianMarker::LabelPosition;
        float h = label.getHeight(context) + tickSize();
        if (labelPosition == LP::Top || labelPosition == LP::AbovePoint) margins.ensureValuesAtLeast(0, h, 0, 0);
        else if (labelPosition == LP::Bottom || labelPosition == LP::BelowPoint) margins.ensureValuesAtLeast(0, 0, 0, h);
        // (AroundPoint: within the chart)
    }
    bool equals(const CartesianMarker::Impl& other) const override {
        auto* o = dynamic_cast<const DefaultMarkerImpl*>(&other);
        return o && label == o->label && valueFormatter == o->valueFormatter && labelPosition == o->labelPosition && !indicator && !o->indicator &&
               indicatorSize == o->indicatorSize && guideline == o->guideline;
    }
};

} // namespace

DefaultCartesianMarker::ValueFormatter DefaultCartesianMarker::ValueFormatter::default_(int decimalCount, std::string decimalSeparator,
                                                                                       std::string thousandsSeparator, std::string prefix,
                                                                                       std::string suffix, bool colorCode) {
    ValueFormatter f;
    f.key = "default:" + std::to_string(decimalCount) + '\x1f' + decimalSeparator + '\x1f' + thousandsSeparator + '\x1f' + prefix + '\x1f' + suffix +
            (colorCode ? "\x1f" "1" : "\x1f" "0");
    f.format = DefaultValueFormatter{decimalCount, std::move(decimalSeparator), std::move(thousandsSeparator), std::move(prefix), std::move(suffix),
                                     colorCode};
    return f;
}

DefaultCartesianMarker::DefaultCartesianMarker(TextComponent label, ValueFormatter valueFormatter, LabelPosition labelPosition,
                                               std::function<Component(Color)> indicator, float indicatorSize, std::optional<LineComponent> guideline) {
    auto m = std::make_shared<DefaultMarkerImpl>();
    if (std::optional<Shape> shape = shapeOf(label.background())) m->markerShape = MarkerCornerBasedShape::of(*shape);
    m->label = std::move(label), m->valueFormatter = std::move(valueFormatter), m->labelPosition = labelPosition;
    m->indicator = std::move(indicator), m->indicatorSize = indicatorSize, m->guideline = std::move(guideline);
    impl_ = m;
}

DefaultCartesianMarker detail::rememberDefaultCartesianMarker(TextComponent label, DefaultCartesianMarker::ValueFormatter valueFormatter,
                                                              DefaultCartesianMarker::LabelPosition labelPosition,
                                                              std::function<Component(Color)> indicator, float indicatorSize,
                                                              std::optional<LineComponent> guideline, CallSite site) {
    KompozableScope scope(site);
    DefaultCartesianMarker made(std::move(label), std::move(valueFormatter), labelPosition, std::move(indicator), indicatorSize, std::move(guideline));
    auto& slot = remember([] { return std::optional<DefaultCartesianMarker>(); });
    if (!slot || !(*slot == made)) slot = made;
    return *slot;
}

// ---- Controllers ----

namespace {

struct ShowOnPress : CartesianMarkerController::Impl {
    bool consume = false, isPressed = false;
    bool acceptsLongPress() const override { return false; }
    CartesianMarkerController::Lock lock() const override { return CartesianMarkerController::Lock::Position; }
    bool consumeMoveEvents() const override { return consume; }
    bool shouldAcceptInteraction(const Interaction& i, const Targets&) override {
        if (i.is<Interaction::Press>()) return isPressed = true;
        if (i.is<Interaction::Move>()) return isPressed;
        if (i.is<Interaction::Release>()) {
            isPressed = false;
            return true;
        }
        return false;
    }
    bool shouldShowMarker(const Interaction& i, const Targets&) override { return !i.is<Interaction::Release>(); }
};
struct ShowOnHover : CartesianMarkerController::Impl {
    bool isHovering = false;
    CartesianMarkerController::Lock lock() const override { return CartesianMarkerController::Lock::Position; }
    bool shouldAcceptInteraction(const Interaction& i, const Targets&) override {
        return i.is<Interaction::Enter>() || i.is<Interaction::Exit>() || i.is<Interaction::Press>() || i.is<Interaction::Move>();
    }
    bool shouldShowMarker(const Interaction& i, const Targets& targets) override {
        if (i.is<Interaction::Enter>()) isHovering = !targets.empty();
        else if (auto* exit = std::get_if<Interaction::Exit>(&i.kompoz_value)) isHovering = exit->isInBounds;
        return isHovering;
    }
};
struct ToggleOnTap : CartesianMarkerController::Impl {
    std::optional<std::vector<std::pair<double, float>>> lastTargets;  // (the targets last shown: where they were)
    bool acceptsLongPress() const override { return false; }
    bool shouldAcceptInteraction(const Interaction& i, const Targets& targets) override { return i.is<Interaction::Tap>() && !targets.empty(); }
    bool shouldShowMarker(const Interaction&, const Targets& targets) override {
        std::vector<std::pair<double, float>> now;
        for (const auto& t : targets) now.emplace_back(t->x, t->canvasX);
        bool show = !lastTargets || *lastTargets != now;
        if (show) lastTargets = now;
        else lastTargets.reset();
        return show;
    }
};

} // namespace

CartesianMarkerController CartesianMarkerController::showOnPress(bool consumeMoveEvents) {
    auto c = std::make_shared<ShowOnPress>();
    c->consume = consumeMoveEvents;
    return CartesianMarkerController(c);
}
CartesianMarkerController CartesianMarkerController::showOnHover() { return CartesianMarkerController(std::make_shared<ShowOnHover>()); }
CartesianMarkerController CartesianMarkerController::toggleOnTap() { return CartesianMarkerController(std::make_shared<ToggleOnTap>()); }

// ---- Decorations ----

namespace {

float xAt(Position::Horizontal p, const CartesianDrawingContext& context) {
    const Rect& l = context.layerBounds;
    bool ltr = context.isLtr();
    return p == Position::Horizontal::Start ? (ltr ? l.x : l.right()) : p == Position::Horizontal::Center ? l.center().x : (ltr ? l.right() : l.x);
}

struct HorizontalLineImpl : Decoration::Impl {
    std::function<double(const ExtraStore&)> y;
    LineComponent line{Fill(colors::Black)};
    std::optional<TextComponent> labelComponent;
    std::function<CharSequence(const ExtraStore&)> label;
    Position::Horizontal horizontalLabelPosition = Position::Horizontal::Start;
    Position::Vertical verticalLabelPosition = Position::Vertical::Top;
    float labelRotationDegrees = 0;
    std::optional<AxisPosition> verticalAxisPosition;

    void drawOverLayers(CartesianDrawingContext& context) override {
        CartesianChartRanges::YRange yRange = context.ranges.getYRange(verticalAxisPosition);
        const ExtraStore& extras = context.model.extraStore;
        double value = y(extras);
        CharSequence text = label ? label(extras) : CharSequence(formatVicoValue(value));
        const Rect& l = context.layerBounds;
        float canvasY = l.bottom() - float((value - yRange.minY) / yRange.length()) * l.height;
        line.drawHorizontal(context, l.x, l.right(), canvasY);
        if (!labelComponent) return;
        float halfThickness = line.thickness() / 2;
        Position::Vertical position =
            inBounds(verticalLabelPosition, l,
                     labelComponent->getHeight(context, text, TextComponent::kDefaultLayoutSize, TextComponent::kDefaultLayoutSize, labelRotationDegrees),
                     canvasY, halfThickness);
        float labelY = position == Position::Vertical::Top ? canvasY - halfThickness : position == Position::Vertical::Center ? canvasY : canvasY + halfThickness;
        labelComponent->draw(context, text, xAt(horizontalLabelPosition, context), labelY, flipped(horizontalLabelPosition), position, int(l.width),
                             TextComponent::kDefaultLayoutSize, labelRotationDegrees);
    }
};

struct HorizontalBoxImpl : Decoration::Impl {
    std::function<kt::Range<double>(const ExtraStore&)> y;
    ShapeComponent box;
    std::optional<TextComponent> labelComponent;
    std::function<CharSequence(const ExtraStore&)> label;
    Position::Horizontal horizontalLabelPosition = Position::Horizontal::Start;
    Position::Vertical verticalLabelPosition = Position::Vertical::Top;
    float labelRotationDegrees = 0;
    std::optional<AxisPosition> verticalAxisPosition;

    void drawOverLayers(CartesianDrawingContext& context) override {
        CartesianChartRanges::YRange yRange = context.ranges.getYRange(verticalAxisPosition);
        const ExtraStore& extras = context.model.extraStore;
        kt::Range<double> range = y(extras);
        // (Vico's: "a–b", each formatted)
        CharSequence text = label ? label(extras) : CharSequence(formatVicoValue(range.first) + "\xe2\x80\x93" + formatVicoValue(range.last));
        const Rect& l = context.layerBounds;
        float topY = l.bottom() - float((range.last - yRange.minY) / yRange.length()) * l.height;
        float bottomY = float(l.bottom() - (range.first - yRange.minY) / yRange.length() * l.height);
        float labelY = verticalLabelPosition == Position::Vertical::Top      ? topY
                       : verticalLabelPosition == Position::Vertical::Center ? (topY + bottomY) / 2
                                                                              : bottomY;
        box.draw(context, l.x, topY, l.right(), bottomY);
        if (!labelComponent) return;
        Position::Vertical position =
            inBounds(verticalLabelPosition, l,
                     labelComponent->getHeight(context, text, TextComponent::kDefaultLayoutSize, TextComponent::kDefaultLayoutSize, labelRotationDegrees),
                     labelY);
        labelComponent->draw(context, text, xAt(horizontalLabelPosition, context), labelY, flipped(horizontalLabelPosition), position, int(l.width),
                             TextComponent::kDefaultLayoutSize, labelRotationDegrees);
    }
};

} // namespace

HorizontalLine::HorizontalLine(std::function<double(const ExtraStore&)> y, LineComponent line, std::optional<TextComponent> labelComponent,
                               std::function<CharSequence(const ExtraStore&)> label, Position::Horizontal horizontalLabelPosition,
                               Position::Vertical verticalLabelPosition, float labelRotationDegrees, std::optional<AxisPosition> verticalAxisPosition) {
    auto d = std::make_shared<HorizontalLineImpl>();
    d->y = std::move(y), d->line = std::move(line), d->labelComponent = std::move(labelComponent), d->label = std::move(label);
    d->horizontalLabelPosition = horizontalLabelPosition, d->verticalLabelPosition = verticalLabelPosition, d->labelRotationDegrees = labelRotationDegrees;
    d->verticalAxisPosition = verticalAxisPosition;
    impl_ = d;
}
HorizontalBox::HorizontalBox(std::function<kt::Range<double>(const ExtraStore&)> y, ShapeComponent box, std::optional<TextComponent> labelComponent,
                             std::function<CharSequence(const ExtraStore&)> label, Position::Horizontal horizontalLabelPosition,
                             Position::Vertical verticalLabelPosition, float labelRotationDegrees, std::optional<AxisPosition> verticalAxisPosition) {
    auto d = std::make_shared<HorizontalBoxImpl>();
    d->y = std::move(y), d->box = std::move(box), d->labelComponent = std::move(labelComponent), d->label = std::move(label);
    d->horizontalLabelPosition = horizontalLabelPosition, d->verticalLabelPosition = verticalLabelPosition, d->labelRotationDegrees = labelRotationDegrees;
    d->verticalAxisPosition = verticalAxisPosition;
    impl_ = d;
}

// ---- Fading edges ----

FadingEdges::FadingEdges(float startWidth, float endWidth, float visibilityThreshold, Easing visibilityEasing)
    : startWidth(startWidth), endWidth(endWidth), visibilityThreshold(visibilityThreshold), visibilityEasing(visibilityEasing) {
    if (startWidth < 0) throw std::invalid_argument("`startWidth` must be nonnegative.");
    if (endWidth < 0) throw std::invalid_argument("`endWidth` must be nonnegative.");
}

float maxScrollDistance(const CartesianDrawingContext& context) {
    float d = float(context.layoutDirectionMultiplier()) * (context.layerDimensions.getContentWidth(context) - context.layerBounds.width);
    return std::ceil(context.isLtr() ? std::max(d, 0.f) : std::min(d, 0.f));
}

void FadingEdges::draw(CartesianDrawingContext& context) const {
    float maxScroll = maxScrollDistance(context);
    const Rect& l = context.layerBounds;
    // (the edge erased toward the layer's end, DstOut: what is under it fades)
    auto edge = [&](float left, float right, int direction, float alpha) {
        Color faded = colors::Black.copy(alpha);
        Paint paint;
        paint.blendMode = BlendMode::DstOut;
        paint.shader = Brush::horizontalGradient({direction < 0 ? faded : colors::Transparent, direction < 0 ? colors::Transparent : faded}, left, right)
                           .createShader({right - left, l.height});
        context.canvas->drawRect(ltrb(left, l.y, right, l.bottom()), paint);
    };
    if (context.scrollEnabled && startWidth > 0 && context.scroll > 0)
        edge(l.x, l.x + startWidth, -1, visibilityEasing(std::min(context.scroll / visibilityThreshold, 1.f)));
    if (context.scrollEnabled && endWidth > 0 && context.scroll < maxScroll)
        edge(l.right() - endWidth, l.right(), 1, visibilityEasing(std::min((maxScroll - context.scroll) / visibilityThreshold, 1.f)));
}

// ---- Color scales ----

std::vector<std::pair<double, Color>> ColorScaleScope::build() const {
    std::vector<std::pair<double, Color>> out;
    for (const auto& [value, color] : entries_) {  // (Vico's map: a value given again keeps its place, its latest color)
        auto it = std::find_if(out.begin(), out.end(), [&](const auto& e) { return e.first == value; });
        if (it != out.end()) it->second = color;
        else out.emplace_back(value, color);
    }
    return out;
}

} // namespace kompoz::vico

// Vico's common parts (vico.hpp): fills, the theme, components, text, the value formatting.

#include "vico_internal.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <sstream>

namespace kompoz::vico {

namespace {

constexpr float kPiRad = 180;

// (the theme where one is provided)
KompozitionLocal<std::optional<VicoTheme>>& localVicoTheme() {
    static auto local = staticKompozitionLocalOf([]() -> std::optional<VicoTheme> { return std::nullopt; });
    return local;
}

VicoTheme themeOf(Color bullish, Color neutral, Color bearish, std::vector<Color> layers, Color line, Color text) {
    VicoTheme t;
    t.candlestickCartesianLayerColors = {bullish, neutral, bearish};
    t.columnCartesianLayerColors = layers;
    t.lineCartesianLayerColors = layers;
    t.pieChartColors = layers;
    t.lineColor = line;
    t.textColor = text;
    return t;
}

Color argb(uint32_t v) { return Color::argb(v); }

// A rect turned `degrees` about its center: the box around it.
Rect rotated(const Rect& r, float degrees) {
    if (std::fmod(degrees, 2 * kPiRad) == 0) return r;
    double a = degrees * std::numbers::pi / kPiRad;
    float c = float(std::abs(std::cos(a))), s = float(std::abs(std::sin(a)));
    float w = r.width * c + r.height * s, h = r.width * s + r.height * c;
    float cx = r.x + r.width / 2, cy = r.y + r.height / 2;
    return {cx - w / 2, cy - h / 2, w, h};
}

} // namespace

// ---- Fill, Insets, ExtraStore ----

Fill::Fill(Brush brush) : color_(colors::Black), brush_(std::move(brush)) {}
const Fill Fill::Black{colors::Black};
const Fill Fill::Transparent{colors::Transparent};
const Insets Insets::Zero{};
const ExtraStore ExtraStore::Empty{};

bool operator==(const ExtraStore& a, const ExtraStore& b) {
    if (a.values_.size() != b.values_.size()) return false;
    for (const auto& [key, value] : a.values_) {
        auto it = b.values_.find(key);
        if (it == b.values_.end() || it->second.value.type() != value.value.type()) return false;
        const std::any &x = value.value, &y = it->second.value;
        if (x.type() == typeid(double) && std::any_cast<double>(x) != std::any_cast<double>(y)) return false;
        if (x.type() == typeid(float) && std::any_cast<float>(x) != std::any_cast<float>(y)) return false;
        if (x.type() == typeid(int) && std::any_cast<int>(x) != std::any_cast<int>(y)) return false;
        if (x.type() == typeid(std::string) && std::any_cast<std::string>(x) != std::any_cast<std::string>(y)) return false;
    }
    return true;
}

// ---- The theme ----

VicoTheme VicoTheme::Light() {
    return themeOf(argb(0xff0ac285), argb(0xff000000), argb(0xffe8304f), {argb(0xff3287ff), argb(0xff0ac285), argb(0xffffab02)}, argb(0xffbcbfc2),
                   argb(0xff000000));
}
VicoTheme VicoTheme::Dark() {
    return themeOf(argb(0xff0ac285), argb(0xffffffff), argb(0xffe8304f), {argb(0xff3287ff), argb(0xff0ac285), argb(0xffffab02)}, argb(0xff494c50),
                   argb(0xffffffff));
}

VicoTheme vicoTheme() {
    if (std::optional<VicoTheme> provided = localVicoTheme().current()) return *provided;
    return isSystemInDarkTheme() ? VicoTheme::Dark() : VicoTheme::Light();
}

void ProvideVicoTheme(const VicoTheme& theme, const Content& content, CallSite site) {
    KompozitionLocalProvider(localVicoTheme().provides(std::optional<VicoTheme>(theme)), content, site);
}

// ---- Drawing ----

void DrawingContext::withCanvas(graphics::Canvas& other, const std::function<void()>& block) {
    graphics::Canvas* original = canvas;
    canvas = &other;
    block();
    canvas = original;
}

// ---- Shapes and lines ----

struct ShapeComponent::Data : Component::Impl {
    // (not Fill::Black: the axes' default markers are made before another file's statics may be)
    Fill fill{colors::Black};
    Shape shape = RectangleShape;
    Insets margins;
    Fill strokeFill{colors::Transparent};
    float strokeThickness = 0;
    std::vector<Shadow> shadows;
    float thickness = 0;  // (a LineComponent's)

    void draw(DrawingContext& context, float left, float top, float right, float bottom) const override {
        bool ltr = context.isLtr();
        left += margins.left(ltr), top += margins.top, right -= margins.right(ltr), bottom -= margins.bottom;
        if (left >= right || top >= bottom) return;
        if (strokeThickness != 0) {
            left += strokeThickness / 2, top += strokeThickness / 2, right -= strokeThickness / 2, bottom -= strokeThickness / 2;
            if (left > right || top > bottom) return;
        }
        Size size{right - left, bottom - top};
        Outline outline = shape.createOutline(size, context.layoutDirection);
        graphics::Canvas& canvas = *context.canvas;
        Paint paint;
        paint.color = fill.color();
        if (fill.brush()) paint.shader = fill.brush()->createShader(size), paint.color = colors::Black;
        canvas.save();
        canvas.translate(left, top);
        canvas.drawOutline(outline, paint);
        if (strokeThickness != 0 && strokeFill.color().alpha() != 0) {
            Paint stroke;
            stroke.style = PaintingStyle::Stroke;
            stroke.strokeWidth = strokeThickness;
            stroke.color = strokeFill.color();
            if (strokeFill.brush()) stroke.shader = strokeFill.brush()->createShader(size), stroke.color = colors::Black;
            canvas.drawOutline(outline, stroke);
        }
        canvas.restore();
    }
    bool equals(const Component::Impl& other) const override {
        auto* o = dynamic_cast<const Data*>(&other);
        return o && fill == o->fill && shape == o->shape && margins == o->margins && strokeFill == o->strokeFill &&
               strokeThickness == o->strokeThickness && shadows == o->shadows && thickness == o->thickness;
    }
};

ShapeComponent::ShapeComponent(Fill fill, Shape shape, Insets margins, Fill strokeFill, float strokeThickness, std::vector<Shadow> shadows) {
    auto d = std::make_shared<Data>();
    d->fill = std::move(fill), d->shape = std::move(shape), d->margins = margins, d->strokeFill = std::move(strokeFill);
    d->strokeThickness = std::max(0.f, strokeThickness), d->shadows = std::move(shadows);
    impl_ = d;
}
const ShapeComponent::Data& ShapeComponent::data() const { return static_cast<const Data&>(*impl_); }
Fill ShapeComponent::fill() const { return data().fill; }
Shape ShapeComponent::shape() const { return data().shape; }
Fill ShapeComponent::strokeFill() const { return data().strokeFill; }
Insets ShapeComponent::margins() const { return data().margins; }
float ShapeComponent::strokeThickness() const { return data().strokeThickness; }
std::vector<Shadow> ShapeComponent::shadows() const { return data().shadows; }
std::optional<Shape> shapeOf(const Component& component) {
    if (auto* d = dynamic_cast<const ShapeComponent::Data*>(component.impl())) return d->shape;
    return std::nullopt;
}
Fill ShapeComponent::effectiveStrokeFill() const { return data().strokeFill.color().alpha() == 0 ? data().fill : data().strokeFill; }
ShapeComponent ShapeComponent::copy(std::optional<Fill> fill, std::optional<Shape> shape, std::optional<Insets> margins, std::optional<Fill> strokeFill,
                                    std::optional<float> strokeThickness, std::optional<std::vector<Shadow>> shadows) const {
    const Data& d = data();
    return ShapeComponent(fill.value_or(d.fill), shape.value_or(d.shape), margins.value_or(d.margins), strokeFill.value_or(d.strokeFill),
                          strokeThickness.value_or(d.strokeThickness), shadows.value_or(d.shadows));
}

LineComponent::LineComponent(Fill fill, float thickness, Shape shape, Insets margins, Fill strokeFill, float strokeThickness, std::vector<Shadow> shadows)
    : ShapeComponent(std::move(fill), std::move(shape), margins, std::move(strokeFill), strokeThickness, std::move(shadows)) {
    auto d = std::make_shared<Data>(static_cast<const Data&>(*impl_));
    d->thickness = thickness;
    impl_ = d;
}
float LineComponent::thickness() const { return data().thickness; }
LineComponent LineComponent::copy(std::optional<Fill> fill, std::optional<float> thickness, std::optional<Shape> shape, std::optional<Insets> margins,
                                  std::optional<Fill> strokeFill, std::optional<float> strokeThickness,
                                  std::optional<std::vector<Shadow>> shadows) const {
    const Data& d = data();
    return LineComponent(fill.value_or(d.fill), thickness.value_or(d.thickness), shape.value_or(d.shape), margins.value_or(d.margins),
                         strokeFill.value_or(d.strokeFill), strokeThickness.value_or(d.strokeThickness), shadows.value_or(d.shadows));
}
void LineComponent::drawHorizontal(DrawingContext& context, float left, float right, float y, float thicknessFactor) const {
    float half = thicknessFactor * thickness() / 2;
    draw(context, left, y - half, right, y + half);
}
void LineComponent::drawVertical(DrawingContext& context, float x, float top, float bottom, float thicknessFactor) const {
    float half = thicknessFactor * thickness() / 2;
    draw(context, x - half, top, x + half, bottom);
}

Shape DashedShape(Shape shape, float dashLength, float gapLength, DashedShapeFitStrategy fitStrategy) {
    return OutlineShape([shape, dashLength, gapLength, fitStrategy](Size size, LayoutDirection direction) {
        Path path;
        bool horizontal = size.width > size.height;
        float length = horizontal ? size.width : size.height;
        float dash = dashLength, gap = gapLength;
        if (dashLength == 0 && gapLength == 0) {
            dash = length, gap = 0;
        } else if (fitStrategy == DashedShapeFitStrategy::Resize) {
            if (length < dashLength + gapLength) {
                dash = length, gap = 0;
            } else {
                float both = gapLength + dashLength;
                float ratio = length / (dashLength + std::ceil(length / both) * both);
                dash = dashLength * ratio, gap = gapLength * ratio;
            }
        }
        float drawn = 0;
        for (int index = 0; length - drawn > 0 && (dash > 0 || gap > 0); ++index) {
            if (index % 2 == 0) {
                Rect r = horizontal ? Rect{drawn, 0, dash, size.height} : Rect{0, drawn, size.width, dash};
                if (r.width > 0 && r.height > 0) {
                    Outline o = shape.createOutline({r.width, r.height}, direction);
                    Path piece = o.asPath();
                    path.addPath(piece, {r.x, r.y});
                }
                drawn += dash;
            } else {
                drawn += gap;
            }
        }
        return Outline::Generic(path);
    });
}

// ---- Text ----

struct TextComponent::Data {
    TextStyle textStyle;
    int lineCount = 1;
    TextOverflow textOverflow = TextOverflow::Ellipsis;
    Insets margins, padding;
    Component background;
    MinWidth minWidth = MinWidth::fixed();
};

namespace {

// (the text laid out, cached in the context's store while it stays the same)
// Text laid out, and the width it was given (what Vico's layout constraints keep).
struct Laid {
    TextLayoutResult layout;
    float constraintWidth = 0;
};

// (the text laid out as Vico's getTextLayoutResult does: in whole pixels, its margins and padding
// taken off the room; cached in the context's store while it stays the same)
Laid layoutOf(MeasuringContext& context, const TextComponent::Data& d, const CharSequence& text, int width, int height, float rotationDegrees) {
    int widthWithoutMargins = width - int(d.margins.horizontal()), heightWithoutMargins = height - int(d.margins.vertical());
    TextStyle style = d.textStyle;
    style.maxLines = d.lineCount;
    style.overflow = d.textOverflow;
    auto measure = [&](float w) {
        return context.textMeasurer ? context.textMeasurer->measure(text.annotated(), style, w, float(height)) : TextLayoutResult{};
    };
    int corrected;
    if (std::fmod(rotationDegrees, kPiRad) == 0) {
        corrected = widthWithoutMargins;
    } else if (std::fmod(rotationDegrees, kPiRad / 2) == 0) {
        corrected = heightWithoutMargins;
    } else {
        TextLayoutResult r = measure(float(width));
        float cumulatedHeight = d.lineCount * r.size().height + float(int(d.padding.vertical()));
        double alpha = rotationDegrees * std::numbers::pi / kPiRad;
        double sinA = std::abs(std::sin(alpha)), cosA = std::abs(std::cos(alpha));
        corrected = int(std::min((widthWithoutMargins - cumulatedHeight * sinA) / cosA, (heightWithoutMargins - cumulatedHeight * cosA) / sinA));
    }
    corrected = std::max(0, corrected - int(d.padding.horizontal()));
    if (!context.cache || text.styled()) return {measure(float(corrected)), float(corrected)};  // (styled text: not cached by its text)
    std::ostringstream key;
    key << "text|" << &d << '|' << text.text() << '|' << corrected << '|' << height;
    auto it = context.cache->find(key.str());
    if (it != context.cache->end()) return {std::any_cast<TextLayoutResult>(it->second), float(corrected)};
    TextLayoutResult r = measure(float(corrected));
    (*context.cache)[key.str()] = r;
    return {r, float(corrected)};
}

float baseWidth(MeasuringContext& context, const TextComponent& component, const TextComponent::Data& d, int maxWidth, int maxHeight,
                float rotationDegrees, const Laid& laid) {
    float min = d.minWidth.value ? d.minWidth.value(context, component, maxWidth, maxHeight, rotationDegrees) - d.padding.horizontal() : 0;
    return std::min(std::max(laid.layout.size().width, min), laid.constraintWidth);
}

} // namespace

TextComponent::MinWidth TextComponent::MinWidth::fixed(float value) {
    return {[value](MeasuringContext&, const TextComponent&, int, int, float) { return value; }, "fixed:" + std::to_string(value)};
}
TextComponent::MinWidth TextComponent::MinWidth::text(std::string text) {
    return {[text](MeasuringContext& context, const TextComponent& component, int maxWidth, int maxHeight, float rotationDegrees) {
                return layoutOf(context, *component.data_, text, maxWidth, maxHeight, rotationDegrees).layout.size().width +
                       component.data_->padding.horizontal();
            },
            "text:" + text};
}

TextComponent::TextComponent(TextStyle textStyle, int lineCount, TextOverflow textOverflow, Insets margins, Insets padding, Component background,
                             MinWidth minWidth) {
    auto d = std::make_shared<Data>();
    d->textStyle = std::move(textStyle), d->lineCount = lineCount, d->textOverflow = textOverflow, d->margins = margins, d->padding = padding;
    d->background = std::move(background), d->minWidth = std::move(minWidth);
    data_ = d;
}

Component TextComponent::background() const { return data_ ? data_->background : Component(); }

bool operator==(const TextComponent& a, const TextComponent& b) {
    if (a.data_ == b.data_) return true;
    const auto &x = *a.data_, &y = *b.data_;
    return x.textStyle == y.textStyle && x.lineCount == y.lineCount && x.textOverflow == y.textOverflow && x.margins == y.margins &&
           x.padding == y.padding && x.background == y.background && x.minWidth == y.minWidth;
}

void TextComponent::draw(DrawingContext& context, const CharSequence& text, float x, float y, Position::Horizontal horizontalPosition,
                         Position::Vertical verticalPosition, int maxWidth, int maxHeight, float rotationDegrees) const {
    if (text.isBlank()) return;
    const Data& d = *data_;
    Laid laid = layoutOf(context, d, text, maxWidth, maxHeight, rotationDegrees);
    const TextLayoutResult& layout = laid.layout;
    bool shouldRotate = std::fmod(rotationDegrees, 2 * kPiRad) != 0;
    bool ltr = context.isLtr();
    float w = layout.size().width, h = layout.size().height;
    float textStart = 0;
    auto leftOf = [&](float base) { return base + d.padding.left(ltr) + d.margins.left(ltr); };
    auto rightOf = [&](float base) { return base - d.padding.right(ltr) - d.margins.right(ltr) - w; };
    switch (horizontalPosition) {
    case Position::Horizontal::Start: textStart = ltr ? rightOf(x) : leftOf(x); break;
    case Position::Horizontal::Center: textStart = x - w / 2; break;
    case Position::Horizontal::End: textStart = ltr ? leftOf(x) : rightOf(x); break;
    }
    float textTop = y;
    switch (verticalPosition) {
    case Position::Vertical::Top: textTop += -h - d.padding.bottom - d.margins.bottom; break;
    case Position::Vertical::Center: textTop += -h / 2; break;
    case Position::Vertical::Bottom: textTop += d.padding.top + d.margins.top; break;
    }
    graphics::Canvas& canvas = *context.canvas;
    canvas.save();
    float base = baseWidth(context, *this, d, maxWidth, maxHeight, rotationDegrees, laid);
    float pl = d.padding.left(ltr), pr = d.padding.right(ltr);
    // (the text's bounds as laid out at its origin, padded, centered on the text)
    Rect bounds{w / 2 - base / 2 - pl, -d.padding.top, base + pl + pr, h + d.padding.top + d.padding.bottom};
    float xCorrection = 0, yCorrection = 0;
    if (shouldRotate) {
        Rect after = rotated(bounds, rotationDegrees);
        float heightDelta = bounds.height - after.height, widthDelta = bounds.width - after.width;
        xCorrection = (horizontalPosition == Position::Horizontal::Start ? widthDelta / 2
                       : horizontalPosition == Position::Horizontal::End ? -widthDelta / 2
                                                                              : 0) *
                      context.layoutDirectionMultiplier();
        yCorrection = verticalPosition == Position::Vertical::Top ? heightDelta / 2 : verticalPosition == Position::Vertical::Bottom ? -heightDelta / 2 : 0;
    }
    bounds.x += textStart + xCorrection, bounds.y += textTop + yCorrection;
    if (shouldRotate) canvas.rotate(rotationDegrees, bounds.x + bounds.width / 2, bounds.y + bounds.height / 2);
    if (d.background) d.background.draw(context, bounds.x, bounds.y, bounds.x + bounds.width, bounds.y + bounds.height);
    float alignment = 0;
    TextAlign align = d.textStyle.textAlign;
    if (align == TextAlign::End || align == TextAlign::Right) alignment = base - w;
    else if (align == TextAlign::Center) alignment = (base - w) / 2;
    canvas.translate(bounds.x + pl + alignment, bounds.y + d.padding.top);
    TextPainter::paint(canvas, layout);
    canvas.restore();
}

Rect TextComponent::getBounds(MeasuringContext& context, const std::optional<CharSequence>& text, int maxWidth, int maxHeight, float rotationDegrees,
                              std::optional<bool> pad) const {
    const Data& d = *data_;
    CharSequence measured = text.value_or(CharSequence());
    if (pad.value_or(!text.has_value())) {
        const std::string& t = measured.text();
        int lines = int(std::count(t.begin(), t.end(), '\n')) + 1;
        if (lines < d.lineCount) {  // (the lines it may have, the spans kept)
            AnnotatedString padded(t + std::string(size_t(d.lineCount - lines), '\n'));
            for (const auto& span : measured.annotated().spans()) padded.addStyle(span.style, span.start, span.end);
            measured = CharSequence(std::move(padded));
        }
    }
    Laid laid = layoutOf(context, d, measured, maxWidth, maxHeight, rotationDegrees);
    const TextLayoutResult& layout = laid.layout;
    Rect r{0, 0, baseWidth(context, *this, d, maxWidth, maxHeight, rotationDegrees, laid) + d.padding.horizontal(),
           layout.size().height + d.padding.vertical()};
    r = rotated(r, rotationDegrees);
    r.width += d.margins.horizontal(), r.height += d.margins.vertical();
    return r;
}
float TextComponent::getWidth(MeasuringContext& context, const std::optional<CharSequence>& text, int maxWidth, int maxHeight, float rotationDegrees,
                              std::optional<bool> pad) const {
    return getBounds(context, text, maxWidth, maxHeight, rotationDegrees, pad).width;
}
float TextComponent::getHeight(MeasuringContext& context, const std::optional<CharSequence>& text, int maxWidth, int maxHeight, float rotationDegrees,
                               std::optional<bool> pad) const {
    return getBounds(context, text, maxWidth, maxHeight, rotationDegrees, pad).height;
}

// ---- Remembered ----

namespace detail {


LineComponent rememberLineComponent(Fill fill, float thickness, Shape shape, Insets margins, Fill strokeFill, float strokeThickness,
                                    std::vector<Shadow> shadows, CallSite site) {
    KompozableScope scope(site);
    return remember(std::tuple(fill, thickness, shape, margins, strokeFill, strokeThickness, shadows),
                    [&] { return LineComponent(fill, thickness, shape, margins, strokeFill, strokeThickness, shadows); });
}
ShapeComponent rememberShapeComponent(Fill fill, Shape shape, Insets margins, Fill strokeFill, float strokeThickness, std::vector<Shadow> shadows,
                                      CallSite site) {
    KompozableScope scope(site);
    return remember(std::tuple(fill, shape, margins, strokeFill, strokeThickness, shadows),
                    [&] { return ShapeComponent(fill, shape, margins, strokeFill, strokeThickness, shadows); });
}
TextComponent rememberTextComponent(TextStyle style, int lineCount, TextOverflow overflow, Insets margins, Insets padding, Component background,
                                    TextComponent::MinWidth minWidth, CallSite site) {
    KompozableScope scope(site);
    return remember(std::tuple(style, lineCount, overflow, margins, padding, background, minWidth),
                    [&] { return TextComponent(style, lineCount, overflow, margins, padding, background, minWidth); });
}

} // namespace detail

// ---- Values ----

namespace {

constexpr int kSignificantDigits = 15;  // (what any decimal keeps through a double)

double timesPowerOfTen(double v, int exponent) {
    return exponent >= 0 ? v * std::pow(10.0, exponent / 2) * std::pow(10.0, exponent - exponent / 2) : v / std::pow(10.0, -exponent);
}
long long longPowerOfTen(int exponent) {
    long long r = 1;
    for (int i = 0; i < exponent; ++i) r *= 10;
    return r;
}

// The integer and fraction digits of a finite value >= 0: rounded to 15 significant digits (1.005
// stays 1.005), then half up to `decimalCount` decimals, the fraction without trailing zeros.
std::pair<std::string, std::string> decimalDigits(double v, int decimalCount) {
    if (v == 0) return {"0", ""};
    int exponent = int(std::floor(std::log10(v)));
    if (exponent < -decimalCount - 1) return {"0", ""};
    int scale = kSignificantDigits - 1 - exponent;
    long long significand = std::llround(timesPowerOfTen(v, scale));
    if (significand >= longPowerOfTen(kSignificantDigits)) significand = std::llround(timesPowerOfTen(v, --scale));
    if (scale > decimalCount) {
        long long divisor = longPowerOfTen(scale - decimalCount);
        significand = (significand + divisor / 2) / divisor;
        scale = decimalCount;
    }
    std::string digits = std::to_string(significand);
    auto trimmed = [](std::string s) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        return s;
    };
    if (scale <= 0) return {digits + std::string(size_t(-scale), '0'), ""};
    if ((int)digits.size() > scale) return {digits.substr(0, digits.size() - size_t(scale)), trimmed(digits.substr(digits.size() - size_t(scale)))};
    return {"0", trimmed(std::string(size_t(scale) - digits.size(), '0') + digits)};
}

} // namespace

std::string formatVicoValue(double value, int decimalCount, const std::string& decimalSeparator, const std::string& thousandsSeparator,
                            const std::string& prefix, const std::string& suffix) {
    const char* minus = "\xe2\x88\x92";  // (Vico's: U+2212)
    if (!std::isfinite(value)) return prefix + (value < 0 ? minus : "") + (std::isnan(value) ? "NaN" : "Infinity") + suffix;
    auto [integer, fraction] = decimalDigits(std::abs(value), std::max(0, decimalCount));
    bool negative = value < 0 && (integer != "0" || !fraction.empty());
    if (!thousandsSeparator.empty()) {
        std::string grouped;
        for (size_t i = 0; i < integer.size(); ++i) {
            if (i > 0 && (integer.size() - i) % 3 == 0) grouped += thousandsSeparator;
            grouped += integer[i];
        }
        integer = grouped;
    }
    std::string out = prefix + (negative ? minus : "") + integer;
    if (!fraction.empty()) out += decimalSeparator + fraction;
    return out + suffix;
}

} // namespace kompoz::vico

namespace kompoz::vico {

// ---- Layered components ----

namespace {

struct LayeredData : Component::Impl {
    Component back, front;
    Insets padding, margins;
    void draw(DrawingContext& context, float left, float top, float right, float bottom) const override {
        bool ltr = context.isLtr();
        float l = left + margins.left(ltr), t = top + margins.top, r = right - margins.right(ltr), b = bottom - margins.bottom;
        back.draw(context, l, t, r, b);
        front.draw(context, l + padding.left(ltr), t + padding.top, r - padding.right(ltr), b - padding.bottom);
    }
    bool equals(const Component::Impl& other) const override {
        auto* o = dynamic_cast<const LayeredData*>(&other);
        return o && back == o->back && front == o->front && padding == o->padding && margins == o->margins;
    }
};

} // namespace

LayeredComponent::LayeredComponent(Component back, Component front, Insets padding, Insets margins) {
    auto d = std::make_shared<LayeredData>();
    d->back = std::move(back), d->front = std::move(front), d->padding = padding, d->margins = margins;
    impl_ = d;
}

// ---- The marker's shape ----

struct MarkerCornerBasedShape::State {
    Shape base;
    float tickSize = 6;
    std::optional<float> tickX;
    TickPosition tickPosition = TickPosition::Bottom;
};

namespace {

// (what a marker shape's outline is made by: found again in a Shape by its type)
struct MarkerOutline {
    std::shared_ptr<MarkerCornerBasedShape::State> state;
    Outline operator()(Size size, LayoutDirection direction) const;
};

// A corner's size in `size`: 0 topStart, 1 topEnd, 2 bottomEnd, 3 bottomStart.
float cornerOf(const Shape& s, int corner, Size size) {
    float shorter = std::min(size.width, size.height);
    if (s.kind == Shape::Kind::Circle) return shorter / 2;
    if (s.perCorner) {
        CornerSize c = s.corners[size_t(corner)];
        return std::max(0.f, c.dp + c.percent / 100 * shorter);
    }
    if (s.kind == Shape::Kind::Rounded) return std::min(s.radius + s.percent / 100 * shorter, shorter / 2);
    return 0;
}

Outline MarkerOutline::operator()(Size size, LayoutDirection direction) const {
    const MarkerCornerBasedShape::State& st = *state;
    Outline baseOutline = st.base.createOutline(size, direction);
    if (!st.tickX) return baseOutline;
    float tickTipX = size.width / 2 + *st.tickX;
    // (where the tick's base may be: between the corners on its side)
    bool top = st.tickPosition == MarkerCornerBasedShape::TickPosition::Top;
    float startSize = cornerOf(st.base, top ? 0 : 3, size), endSize = cornerOf(st.base, top ? 1 : 2, size);
    bool ltr = direction == LayoutDirection::Ltr;
    float minTickBaseX = ltr ? startSize : endSize, maxTickBaseX = size.width - (ltr ? endSize : startSize);
    if (minTickBaseX >= maxTickBaseX) return baseOutline;
    Path path = baseOutline.asPath();
    float coercedTickSize = std::min(st.tickSize, (maxTickBaseX - minTickBaseX) / 2);
    float tickBaseLeft = std::clamp(tickTipX - coercedTickSize, minTickBaseX, maxTickBaseX - 2 * coercedTickSize);
    float tickBaseY = top ? 0 : size.height;
    float tickDirection = top ? -1 : 1;
    Path tick;
    tick.moveTo(tickBaseLeft, tickBaseY);
    tick.lineTo(tickTipX, tickBaseY + tickDirection * st.tickSize);
    tick.lineTo(tickBaseLeft + 2 * coercedTickSize, tickBaseY);
    return Outline::Generic(Path::combine(PathOperation::Union, path, tick));
}

} // namespace

MarkerCornerBasedShape::MarkerCornerBasedShape(Shape base, float tickSize) : state_(std::make_shared<State>()) {
    state_->base = std::move(base), state_->tickSize = tickSize;
}
Shape MarkerCornerBasedShape::base() const { return state_->base; }
float MarkerCornerBasedShape::tickSize() const { return state_->tickSize; }
std::optional<float> MarkerCornerBasedShape::tickX() const { return state_->tickX; }
void MarkerCornerBasedShape::setTickX(std::optional<float> x) const { state_->tickX = x; }
MarkerCornerBasedShape::TickPosition MarkerCornerBasedShape::tickPosition() const { return state_->tickPosition; }
void MarkerCornerBasedShape::setTickPosition(TickPosition position) const { state_->tickPosition = position; }
MarkerCornerBasedShape::operator Shape() const {
    Shape s = OutlineShape(MarkerOutline{state_});
    return s;
}
std::optional<MarkerCornerBasedShape> MarkerCornerBasedShape::of(const Shape& shape) {
    if (shape.kind != Shape::Kind::Generic || !shape.generic) return std::nullopt;
    if (const MarkerOutline* m = shape.generic->target<MarkerOutline>()) return MarkerCornerBasedShape(m->state);
    return std::nullopt;
}

// ---- Fills' colors ----

Color detail::colorAt(const Fill& fill, Size size, Offset point) {
    if (!fill.brush()) return fill.color();
    return fill.brush()->colorAt(point, Rect{0, 0, std::max(size.width, 1.f), std::max(size.height, 1.f)});
}

// ---- Legends ----

float LegendItem::getLabelHeight(MeasuringContext& context, float iconSize, float iconLabelSpacing, float maxWidth) const {
    return labelComponent.getHeight(context, label, int(maxWidth - iconSize - iconLabelSpacing));
}
float LegendItem::getLabelWidth(MeasuringContext& context, float iconSize, float iconLabelSpacing, float maxWidth) const {
    return labelComponent.getWidth(context, label, int(maxWidth - iconSize - iconLabelSpacing));
}
float LegendItem::getWidth(MeasuringContext& context, float iconSize, float iconLabelSpacing, float maxWidth) const {
    return getLabelWidth(context, iconSize, iconLabelSpacing, maxWidth) + iconSize + iconLabelSpacing;
}

namespace {

// The items, made again where the chart's extras changed (Vico's LegendItemManager).
struct LegendItemManager {
    LegendItems items;
    std::vector<LegendItem> itemList;
    std::optional<ExtraStore> previous;
    void addItems(MeasuringContext& context) {
        const ExtraStore& extras = context.modelExtraStore();
        if (previous && *previous == extras && !itemList.empty()) return;
        itemList.clear();
        AdditionScope<LegendItem> scope([this](LegendItem item) { itemList.push_back(std::move(item)); });
        if (items) items(scope, extras);
        previous = extras;
    }
};

struct HorizontalLegendImpl : Legend::Impl {
    LegendItemManager manager;
    float iconSize = 8, iconLabelSpacing = 8, rowSpacing = 10, columnSpacing = 16;
    Insets padding;
    std::vector<float> heights;
    std::vector<std::vector<LegendItem>> lines;

    void buildLines(MeasuringContext& context, float availableWidth, const std::function<void(const LegendItem&)>& callback) {
        float remainWidth = availableWidth;
        lines.assign(1, {});
        for (const LegendItem& item : manager.itemList) {
            remainWidth -= item.getWidth(context, iconSize, iconLabelSpacing, availableWidth) + columnSpacing;
            if (remainWidth >= 0 || remainWidth == availableWidth) {
                lines.back().push_back(item);
                continue;
            }
            remainWidth = availableWidth - item.getWidth(context, iconSize, iconLabelSpacing, availableWidth) - columnSpacing;
            lines.push_back({item});
            callback(item);
        }
    }
    float getHeight(MeasuringContext& context, float maxWidth) override {
        manager.addItems(context);
        if (manager.itemList.empty()) return 0;
        heights.clear();  // (Vico's adds to them each time; drawn from the first: the same where nothing changes)
        float height = std::max(manager.itemList.front().getLabelHeight(context, iconSize, iconLabelSpacing, maxWidth), iconSize);
        heights.push_back(height);
        buildLines(context, maxWidth, [&](const LegendItem& item) {
            float h = std::max(item.getLabelHeight(context, iconSize, iconLabelSpacing, maxWidth), iconSize);
            heights.push_back(h);
            height += h;
        });
        return height + float(lines.size() - 1) * rowSpacing + padding.vertical();
    }
    void draw(DrawingContext& context) override {
        bool ltr = context.isLtr();
        float currentTop = bounds.y + padding.top;
        float startX = ltr ? bounds.x + padding.start : bounds.right() - padding.start - iconSize;
        float availableWidth = bounds.width;
        for (size_t index = 0; index < lines.size(); ++index) {
            const auto& line = lines[index];
            if (line.empty()) continue;
            float currentStart = 0;
            float lineHeight = index < heights.size() ? heights[index] : line.front().getLabelHeight(context, iconSize, iconLabelSpacing, availableWidth);
            float centerY = currentTop + lineHeight / 2;
            for (const LegendItem& item : line) {
                item.icon.draw(context, startX + currentStart, centerY - iconSize / 2, startX + iconSize + currentStart, centerY + iconSize / 2);
                currentStart += ltr ? iconSize + iconLabelSpacing : -iconLabelSpacing;
                item.labelComponent.draw(context, item.label, startX + currentStart, centerY, Position::Horizontal::End, Position::Vertical::Center,
                                         int(bounds.width - (iconSize + iconLabelSpacing + padding.horizontal())));
                float labelWidth = item.getLabelWidth(context, iconSize, iconLabelSpacing, availableWidth);
                currentStart += ltr ? labelWidth + columnSpacing : -(labelWidth + columnSpacing + iconSize);
            }
            currentTop += lineHeight + rowSpacing;
        }
    }
};

struct VerticalLegendImpl : Legend::Impl {
    LegendItemManager manager;
    float iconSize = 8, iconLabelSpacing = 8, rowSpacing = 10;
    Insets padding;
    std::vector<float> heights;  // (each item's)

    float getHeight(MeasuringContext& context, float maxWidth) override {
        manager.addItems(context);
        if (manager.itemList.empty()) return 0;
        heights.clear();
        float sum = 0;
        for (const LegendItem& item : manager.itemList) {
            float h = std::max(iconSize, item.getLabelHeight(context, iconSize, iconLabelSpacing, maxWidth));
            heights.push_back(h);
            sum += h;
        }
        return sum + padding.vertical() + rowSpacing * float(manager.itemList.size() - 1);
    }
    void draw(DrawingContext& context) override {
        bool ltr = context.isLtr();
        float currentTop = bounds.y + padding.top;
        for (size_t i = 0; i < manager.itemList.size() && i < heights.size(); ++i) {
            const LegendItem& item = manager.itemList[i];
            float centerY = currentTop + heights[i] / 2;
            float startX = ltr ? bounds.x + padding.start : bounds.right() - padding.start - iconSize;
            item.icon.draw(context, startX, centerY - iconSize / 2, startX + iconSize, centerY + iconSize / 2);
            startX += ltr ? iconSize + iconLabelSpacing : -iconLabelSpacing;
            item.labelComponent.draw(context, item.label, startX, centerY, Position::Horizontal::End, Position::Vertical::Center,
                                     int(bounds.width - (iconSize + iconLabelSpacing + padding.horizontal())));
            currentTop += heights[i] + rowSpacing;
        }
    }
};

} // namespace

HorizontalLegend::HorizontalLegend(LegendItems items, float iconSize, float iconLabelSpacing, float rowSpacing, float columnSpacing, Insets padding) {
    auto l = std::make_shared<HorizontalLegendImpl>();
    l->manager.items = std::move(items), l->iconSize = iconSize, l->iconLabelSpacing = iconLabelSpacing, l->rowSpacing = rowSpacing;
    l->columnSpacing = columnSpacing, l->padding = padding;
    impl_ = l;
}
VerticalLegend::VerticalLegend(LegendItems items, float iconSize, float iconLabelSpacing, float rowSpacing, Insets padding) {
    auto l = std::make_shared<VerticalLegendImpl>();
    l->manager.items = std::move(items), l->iconSize = iconSize, l->iconLabelSpacing = iconLabelSpacing, l->rowSpacing = rowSpacing, l->padding = padding;
    impl_ = l;
}

// (remembered while its sizes stay the same: its items, a function, are taken as they come)
HorizontalLegend detail::rememberHorizontalLegend(LegendItems items, float iconSize, float iconLabelSpacing, float rowSpacing, float columnSpacing,
                                                  Insets padding, CallSite site) {
    KompozableScope scope(site);
    auto& kept = remember(std::tuple(iconSize, iconLabelSpacing, rowSpacing, columnSpacing, padding),
                          [&] { return HorizontalLegend(items, iconSize, iconLabelSpacing, rowSpacing, columnSpacing, padding); });
    auto& manager = static_cast<HorizontalLegendImpl*>(kept.impl())->manager;
    manager.items = std::move(items), manager.previous.reset();  // (items made again: what they give may have changed)
    return kept;
}
VerticalLegend detail::rememberVerticalLegend(LegendItems items, float iconSize, float iconLabelSpacing, float rowSpacing, Insets padding,
                                              CallSite site) {
    KompozableScope scope(site);
    auto& kept = remember(std::tuple(iconSize, iconLabelSpacing, rowSpacing, padding),
                          [&] { return VerticalLegend(items, iconSize, iconLabelSpacing, rowSpacing, padding); });
    auto& manager = static_cast<VerticalLegendImpl*>(kept.impl())->manager;
    manager.items = std::move(items), manager.previous.reset();  // (items made again: what they give may have changed)
    return kept;
}

} // namespace kompoz::vico

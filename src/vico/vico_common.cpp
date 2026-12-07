// Vico's common parts (vico.hpp): fills, the theme, components, text, the value formatting.

#include <kompoz/vico.hpp>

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
Laid layoutOf(MeasuringContext& context, const TextComponent::Data& d, const std::string& text, int width, int height, float rotationDegrees) {
    int widthWithoutMargins = width - int(d.margins.horizontal()), heightWithoutMargins = height - int(d.margins.vertical());
    TextStyle style = d.textStyle;
    style.maxLines = d.lineCount;
    style.overflow = d.textOverflow;
    auto measure = [&](float w) {
        return context.textMeasurer ? context.textMeasurer->measure(text, style, w, float(height)) : TextLayoutResult{};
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
    if (!context.cache) return {measure(float(corrected)), float(corrected)};
    std::ostringstream key;
    key << "text|" << &d << '|' << text << '|' << corrected << '|' << height;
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

bool operator==(const TextComponent& a, const TextComponent& b) {
    if (a.data_ == b.data_) return true;
    const auto &x = *a.data_, &y = *b.data_;
    return x.textStyle == y.textStyle && x.lineCount == y.lineCount && x.textOverflow == y.textOverflow && x.margins == y.margins &&
           x.padding == y.padding && x.background == y.background && x.minWidth == y.minWidth;
}

void TextComponent::draw(DrawingContext& context, const std::string& text, float x, float y, Position::Horizontal horizontalPosition,
                         Position::Vertical verticalPosition, int maxWidth, int maxHeight, float rotationDegrees) const {
    if (text.find_first_not_of(" \t\n") == std::string::npos) return;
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

Rect TextComponent::getBounds(MeasuringContext& context, const std::optional<std::string>& text, int maxWidth, int maxHeight, float rotationDegrees,
                              std::optional<bool> pad) const {
    const Data& d = *data_;
    std::string measured = text.value_or("");
    if (pad.value_or(!text.has_value())) {
        int lines = int(std::count(measured.begin(), measured.end(), '\n')) + 1;
        for (int i = lines; i < d.lineCount; ++i) measured += '\n';
    }
    Laid laid = layoutOf(context, d, measured, maxWidth, maxHeight, rotationDegrees);
    const TextLayoutResult& layout = laid.layout;
    Rect r{0, 0, baseWidth(context, *this, d, maxWidth, maxHeight, rotationDegrees, laid) + d.padding.horizontal(),
           layout.size().height + d.padding.vertical()};
    r = rotated(r, rotationDegrees);
    r.width += d.margins.horizontal(), r.height += d.margins.vertical();
    return r;
}
float TextComponent::getWidth(MeasuringContext& context, const std::optional<std::string>& text, int maxWidth, int maxHeight, float rotationDegrees,
                              std::optional<bool> pad) const {
    return getBounds(context, text, maxWidth, maxHeight, rotationDegrees, pad).width;
}
float TextComponent::getHeight(MeasuringContext& context, const std::optional<std::string>& text, int maxWidth, int maxHeight, float rotationDegrees,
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

#pragma once

// Charts with Vico's API (patrykandpatrick/vico 3.4, its Compose Multiplatform module): a
// CartesianChart of layers (lines; columns and candlesticks follow) between axes, fed by a
// CartesianChartModelProducer, shown by CartesianChartHost.
//
//   val modelProducer = remember { CartesianChartModelProducer() }
//   LaunchedEffect(Unit) { modelProducer.runTransaction { lineModel { series(13, 8, 7, 12, 0, 1, 15) } } }
//   CartesianChartHost(
//       rememberCartesianChart(rememberLineCartesianLayer(), startAxis = VerticalAxis.rememberStart(),
//                              bottomAxis = HorizontalAxis.rememberBottom()),
//       modelProducer,
//   )
//
// Kompoz draws in dp: what Vico measures in pixels (a Dp's `pixels`) is in dp here, the renderer
// scaling it. Vico's interfaces and open classes are handles over implementations (copies share
// them); an app's own is made from a class deriving from the implementation's interface.

#include "draw.hpp"
#include "graphics.hpp"
#include "kotlin.hpp"
#include "layout.hpp"
#include "named.hpp"
#include "runtime.hpp"
#include "text_measure.hpp"
#include "coroutines.hpp"
#include "widgets.hpp"

#include <any>
#include <array>
#include <algorithm>
#include <variant>
#include <limits>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <typeindex>
#include <vector>

namespace kompoz::vico {

// ---- Common ----

// A component's paint: a color, or a brush (Vico's Fill).
class Fill {
public:
    Fill(Color color) : color_(color) {}
    Fill(Brush brush);
    Color color() const { return color_; }
    const std::optional<Brush>& brush() const { return brush_; }
    static const Fill Black, Transparent;
    friend bool operator==(const Fill&, const Fill&) = default;

private:
    Color color_;
    std::optional<Brush> brush_;
};

// Space around something, in dp (Vico's Insets): start and end follow the layout direction.
struct Insets {
    float start = 0, top = 0, end = 0, bottom = 0;
    Insets() = default;
    Insets(float start, float top, float end, float bottom) : start(start), top(top), end(end), bottom(bottom) {}
    Insets(float horizontal, float vertical) : start(horizontal), top(vertical), end(horizontal), bottom(vertical) {}
    explicit Insets(float all) : start(all), top(all), end(all), bottom(all) {}
    // Insets(horizontal = 8, vertical = 4), Insets(start = 4, top = 2), Insets(all = 4) (vico_named.hpp)
    template <class... A>
        requires(::kompoz::detail::anyNamedArgument<A...>)
    explicit Insets(A&&... args);
    float horizontal() const { return start + end; }
    float vertical() const { return top + bottom; }
    float left(bool ltr) const { return ltr ? start : end; }
    float right(bool ltr) const { return ltr ? end : start; }
    static const Insets Zero;
    friend bool operator==(const Insets&, const Insets&) = default;
};

// Where something goes (Vico's Position).
namespace Position {
enum class Horizontal { Start, Center, End };
enum class Vertical { Top, Center, Bottom };
} // namespace Position

// Values a chart keeps beside its data, by key (Vico's ExtraStore): what a transaction's extras
// gave, read back by the chart's providers.
class ExtraStore {
public:
    template <class T>
    struct Key {
        std::shared_ptr<int> id = std::make_shared<int>(0);
        friend bool operator==(const Key&, const Key&) = default;
    };
    template <class T>
    std::optional<T> getOrNull(const Key<T>& key) const {
        auto it = values_.find(key.id.get());
        if (it == values_.end()) return std::nullopt;
        return std::any_cast<T>(it->second.value);
    }
    template <class T>
    T get(const Key<T>& key) const {
        std::optional<T> v = getOrNull(key);
        if (!v) throw std::out_of_range("ExtraStore: no value for this key");  // (Vico's: an exception too)
        return *v;
    }
    template <class T>
    T operator[](const Key<T>& key) const { return get(key); }  // (Kotlin's extraStore[key])
    template <class T>
    void set(const Key<T>& key, T value) { values_[key.id.get()] = {key.id, std::move(value)}; }
    template <class T>
    void remove(const Key<T>& key) { values_.erase(key.id.get()); }
    void clear() { values_.clear(); }
    bool empty() const { return values_.empty(); }
    friend bool operator==(const ExtraStore& a, const ExtraStore& b);
    static const ExtraStore Empty;

private:
    struct Value {
        std::shared_ptr<int> keepAlive;
        std::any value;
    };
    std::map<const int*, Value> values_;
};
using MutableExtraStore = ExtraStore;

// Vico's colors for its defaults, light or dark as the system is (or as ProvideVicoTheme says).
struct VicoTheme {
    struct CandlestickCartesianLayerColors {
        Color bullish, neutral, bearish;
        friend bool operator==(const CandlestickCartesianLayerColors&, const CandlestickCartesianLayerColors&) = default;
    };
    CandlestickCartesianLayerColors candlestickCartesianLayerColors;
    std::vector<Color> columnCartesianLayerColors;
    std::vector<Color> lineCartesianLayerColors;
    std::vector<Color> pieChartColors;
    Color lineColor, textColor;
    friend bool operator==(const VicoTheme&, const VicoTheme&) = default;
    static VicoTheme Light();
    static VicoTheme Dark();
};
// The theme in effect where it is read (in a composable).
VicoTheme vicoTheme();
void ProvideVicoTheme(const VicoTheme& theme, const Content& content, CallSite site = CallSite::current());

class DrawingContext;
class MeasuringContext;

// Something drawn in a rect (Vico's Component).
class Component {
public:
    struct Impl {
        virtual ~Impl() = default;
        virtual void draw(DrawingContext& context, float left, float top, float right, float bottom) const = 0;
        virtual bool equals(const Impl& other) const { return this == &other; }
    };
    Component() = default;
    explicit Component(std::shared_ptr<const Impl> impl) : impl_(std::move(impl)) {}
    void draw(DrawingContext& context, float left, float top, float right, float bottom) const {
        if (impl_) impl_->draw(context, left, top, right, bottom);
    }
    explicit operator bool() const { return impl_ != nullptr; }
    const Impl* impl() const { return impl_.get(); }
    friend bool operator==(const Component& a, const Component& b) {
        return a.impl_ == b.impl_ || (a.impl_ && b.impl_ && a.impl_->equals(*b.impl_));
    }

protected:
    std::shared_ptr<const Impl> impl_;
};

// A shape filled (and stroked), within margins (Vico's ShapeComponent).
class ShapeComponent : public Component {
public:
    explicit ShapeComponent(Fill fill = Fill::Black, Shape shape = RectangleShape, Insets margins = {}, Fill strokeFill = Fill::Transparent,
                            float strokeThickness = 0, std::vector<Shadow> shadows = {});
    Fill fill() const;
    Shape shape() const;
    Insets margins() const;
    Fill strokeFill() const;
    float strokeThickness() const;
    std::vector<Shadow> shadows() const;
    Fill effectiveStrokeFill() const;  // (its stroke's where that shows, else its fill: Vico's, a wick's color)
    // A copy with other values where given (Vico's copy(fill = …, …); by name: vico_named.hpp).
    ShapeComponent copy(std::optional<Fill> fill = std::nullopt, std::optional<Shape> shape = std::nullopt, std::optional<Insets> margins = std::nullopt,
                        std::optional<Fill> strokeFill = std::nullopt, std::optional<float> strokeThickness = std::nullopt,
                        std::optional<std::vector<Shadow>> shadows = std::nullopt) const;
    template <class... A>
        requires(::kompoz::detail::anyNamedArgument<A...>)
    ShapeComponent copy(A&&... args) const;
    // ShapeComponent(fill = …, shape = …, …) (vico_named.hpp)
    template <class... A>
        requires(::kompoz::detail::anyNamedArgument<A...>)
    explicit ShapeComponent(A&&... args);

    struct Data;  // (its values: what a ShapeComponent's draw has)

protected:
    ShapeComponent(std::shared_ptr<const Impl> impl) : Component(std::move(impl)) {}
    const Data& data() const;
};

// A ShapeComponent drawn as a line `thickness` thick (Vico's LineComponent).
class LineComponent : public ShapeComponent {
public:
    explicit LineComponent(Fill fill, float thickness = 1, Shape shape = RectangleShape, Insets margins = {}, Fill strokeFill = Fill::Transparent,
                           float strokeThickness = 0, std::vector<Shadow> shadows = {});
    float thickness() const;
    LineComponent copy(std::optional<Fill> fill = std::nullopt, std::optional<float> thickness = std::nullopt, std::optional<Shape> shape = std::nullopt,
                       std::optional<Insets> margins = std::nullopt, std::optional<Fill> strokeFill = std::nullopt,
                       std::optional<float> strokeThickness = std::nullopt, std::optional<std::vector<Shadow>> shadows = std::nullopt) const;
    template <class... A>
        requires(::kompoz::detail::anyNamedArgument<A...>)
    LineComponent copy(A&&... args) const;
    // LineComponent(fill = …, thickness = …, …) (vico_named.hpp)
    template <class... A>
        requires(::kompoz::detail::anyNamedArgument<A...>)
    explicit LineComponent(A&&... args);
    void drawHorizontal(DrawingContext& context, float left, float right, float y, float thicknessFactor = 1) const;
    void drawVertical(DrawingContext& context, float x, float top, float bottom, float thicknessFactor = 1) const;
};

// A shape cut into dashes along its longer side (Vico's DashedShape).
enum class DashedShapeFitStrategy { Resize, Fixed };
Shape DashedShape(Shape shape = RectangleShape, float dashLength = 4, float gapLength = 2, DashedShapeFitStrategy fitStrategy = DashedShapeFitStrategy::Resize);
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
Shape DashedShape(A&&... args);  // (DashedShape(dashLength = 6, gapLength = 3): vico_named.hpp)

// Text as Vico takes it (Kotlin's CharSequence): a plain string, or an AnnotatedString with its
// spans' styles (a marker's values in their series' colors).
class CharSequence {
public:
    CharSequence() = default;
    CharSequence(std::string text) : value_(std::move(text)) {}
    CharSequence(const char* text) : value_(std::string(text)) {}
    CharSequence(AnnotatedString text) : value_(std::move(text)) {}
    const AnnotatedString& annotated() const { return value_; }
    const std::string& text() const { return value_.text(); }
    bool isBlank() const { return text().find_first_not_of(" \t\n") == std::string::npos; }
    bool styled() const { return !value_.spans().empty() || !value_.paragraphStyles().empty(); }
    friend bool operator==(const CharSequence&, const CharSequence&) = default;

private:
    AnnotatedString value_;
};

// Text drawn at a point (Vico's TextComponent): its style, lines, overflow, margins, padding and
// background, at least `minWidth` wide.
class TextComponent {
public:
    struct MinWidth {
        std::function<float(MeasuringContext&, const TextComponent&, int maxWidth, int maxHeight, float rotationDegrees)> value;
        std::string key;  // (what it is: equal ones are the same)
        static MinWidth fixed(float value = 0);
        static MinWidth text(std::string text);
        template <class... A>
            requires(::kompoz::detail::anyNamedArgument<A...>)
        static MinWidth fixed(A&&... args);
        template <class... A>
            requires(::kompoz::detail::anyNamedArgument<A...>)
        static MinWidth text(A&&... args);
        friend bool operator==(const MinWidth& a, const MinWidth& b) { return a.key == b.key; }
    };
    static constexpr int kDefaultLayoutSize = 10000;
    explicit TextComponent(TextStyle textStyle = {}, int lineCount = 1, TextOverflow textOverflow = TextOverflow::Ellipsis, Insets margins = {},
                           Insets padding = {}, Component background = {}, MinWidth minWidth = MinWidth::fixed());
    // TextComponent(textStyle = …, lineCount = …, …) (vico_named.hpp)
    template <class... A>
        requires(::kompoz::detail::anyNamedArgument<A...>)
    explicit TextComponent(A&&... args);
    void draw(DrawingContext& context, const CharSequence& text, float x, float y,
              Position::Horizontal horizontalPosition = Position::Horizontal::Center,
              Position::Vertical verticalPosition = Position::Vertical::Center, int maxWidth = kDefaultLayoutSize,
              int maxHeight = kDefaultLayoutSize, float rotationDegrees = 0) const;
    float getWidth(MeasuringContext& context, const std::optional<CharSequence>& text = std::nullopt, int maxWidth = kDefaultLayoutSize,
                   int maxHeight = kDefaultLayoutSize, float rotationDegrees = 0, std::optional<bool> pad = std::nullopt) const;
    float getHeight(MeasuringContext& context, const std::optional<CharSequence>& text = std::nullopt, int maxWidth = kDefaultLayoutSize,
                    int maxHeight = kDefaultLayoutSize, float rotationDegrees = 0, std::optional<bool> pad = std::nullopt) const;
    Rect getBounds(MeasuringContext& context, const std::optional<CharSequence>& text = std::nullopt, int maxWidth = kDefaultLayoutSize,
                   int maxHeight = kDefaultLayoutSize, float rotationDegrees = 0, std::optional<bool> pad = std::nullopt) const;
    Component background() const;  // (Vico's public background: a marker label's, its shape)
    friend bool operator==(const TextComponent& a, const TextComponent& b);

    struct Data;
    std::shared_ptr<const Data> data_;
};

// Remembered components (Vico's rememberLineComponent, rememberShapeComponent, rememberTextComponent):
// constants taking their arguments by name (vico_named.hpp), these their implementations.
namespace detail {
LineComponent rememberLineComponent(Fill fill, float thickness, Shape shape, Insets margins, Fill strokeFill, float strokeThickness,
                                    std::vector<Shadow> shadows, CallSite site);
ShapeComponent rememberShapeComponent(Fill fill, Shape shape, Insets margins, Fill strokeFill, float strokeThickness, std::vector<Shadow> shadows,
                                      CallSite site);
TextComponent rememberTextComponent(TextStyle style, int lineCount, TextOverflow overflow, Insets margins, Insets padding, Component background,
                                    TextComponent::MinWidth minWidth, CallSite site);
} // namespace detail

// What measuring has (Vico's MeasuringContext): the canvas's width, the layout direction, the
// text measurer, the extras, a cache kept while things stay the same.
class MeasuringContext {
public:
    virtual ~MeasuringContext() = default;
    float canvasWidth = 0;
    Size canvasSize;
    LayoutDirection layoutDirection = LayoutDirection::Ltr;
    ExtraStore extraStore;
    bool isLtr() const { return layoutDirection == LayoutDirection::Ltr; }
    int layoutDirectionMultiplier() const { return isLtr() ? 1 : -1; }
    const TextLayoutMeasurer* textMeasurer = nullptr;  // (the host's: text laid out with it)
    std::map<std::string, std::any>* cache = nullptr;  // (kept from one draw to the next while used)
    // The chart's data's extras (a legend's items read them): a cartesian chart's model's.
    virtual const ExtraStore& modelExtraStore() const { return extraStore; }
};

// What drawing has besides (Vico's DrawingContext): the canvas drawn on.
class DrawingContext : public virtual MeasuringContext {
public:
    graphics::Canvas* canvas = nullptr;
    DrawScope* drawScope = nullptr;  // (Vico's mutableDrawScope: shadows)
    void withCanvas(graphics::Canvas& other, const std::function<void()>& block);
};

// A point (Vico's Point): an x and a y in the chart's canvas.
using Point = Offset;

// One component in front of another (Vico's LayeredComponent): `front` within `padding` of
// `back`, both within `margins` (a marker's indicator: a ring around a dot).
class LayeredComponent : public Component {
public:
    LayeredComponent(Component back, Component front, Insets padding = {}, Insets margins = {});
    template <class... A>
        requires(::kompoz::detail::anyNamedArgument<A...>)
    explicit LayeredComponent(A&&... args);  // (LayeredComponent(back = …, front = …, padding = …): vico_named.hpp)
};

// A shape with a tick toward what it points at (Vico's MarkerCornerBasedShape): `base` (a corner
// based shape: rounded or cut) with a `tickSize` tick at the bottom or the top, where a
// DefaultCartesianMarker puts it under its label's point. As a Shape: a label's background's.
class MarkerCornerBasedShape {
public:
    enum class TickPosition { Top, Bottom };
    explicit MarkerCornerBasedShape(Shape base, float tickSize = 6);
    Shape base() const;
    float tickSize() const;
    // Where the tick's tip is, from the shape's middle (none: no tick), and on which side.
    std::optional<float> tickX() const;
    void setTickX(std::optional<float> x) const;
    TickPosition tickPosition() const;
    void setTickPosition(TickPosition position) const;
    operator Shape() const;  // (the shape its outline makes, the tick as now set)
    // The marker shape a Shape is, if it is one.
    static std::optional<MarkerCornerBasedShape> of(const Shape& shape);
    friend bool operator==(const MarkerCornerBasedShape& a, const MarkerCornerBasedShape& b) { return a.state_ == b.state_; }

    struct State;

private:
    explicit MarkerCornerBasedShape(std::shared_ptr<State> state) : state_(std::move(state)) {}
    std::shared_ptr<State> state_;
};

// What an addition block adds to (Vico's AdditionScope): legend items, with add.
template <class E>
class AdditionScope {
public:
    explicit AdditionScope(std::function<void(E)> add) : add_(std::move(add)) {}
    void add(E element) { add_(std::move(element)); }

private:
    std::function<void(E)> add_;
};

// A legend's item (Vico's LegendItem): an icon and a label beside it.
class LegendItem {
public:
    LegendItem(Component icon, TextComponent labelComponent, CharSequence label)
        : icon(std::move(icon)), labelComponent(std::move(labelComponent)), label(std::move(label)) {}
    template <class... A>
        requires(::kompoz::detail::anyNamedArgument<A...>)
    explicit LegendItem(A&&... args);  // (LegendItem(icon = …, labelComponent = …, label = …): vico_named.hpp)
    Component icon;
    TextComponent labelComponent;
    CharSequence label;
    float getLabelHeight(MeasuringContext& context, float iconSize, float iconLabelSpacing, float maxWidth) const;
    float getLabelWidth(MeasuringContext& context, float iconSize, float iconLabelSpacing, float maxWidth) const;
    float getWidth(MeasuringContext& context, float iconSize, float iconLabelSpacing, float maxWidth) const;
};

// A chart's legend (Vico's Legend): its height in a width, drawn in its bounds. An app's own derives
// from Impl.
class Legend {
public:
    struct Impl {
        virtual ~Impl() = default;
        virtual float getHeight(MeasuringContext& context, float maxWidth) = 0;
        virtual void draw(DrawingContext& context) = 0;
        Rect bounds;
    };
    Legend() = default;
    explicit Legend(std::shared_ptr<Impl> impl) : impl_(std::move(impl)) {}
    explicit operator bool() const { return impl_ != nullptr; }
    Impl* impl() const { return impl_.get(); }
    friend bool operator==(const Legend& a, const Legend& b) { return a.impl_ == b.impl_; }

protected:
    std::shared_ptr<Impl> impl_;
};
using LegendItems = std::function<void(AdditionScope<LegendItem>&, const ExtraStore&)>;
// Items side by side, wrapping onto rows (Vico's HorizontalLegend).
class HorizontalLegend : public Legend {
public:
    explicit HorizontalLegend(LegendItems items, float iconSize = 8, float iconLabelSpacing = 8, float rowSpacing = 10, float columnSpacing = 16,
                              Insets padding = {});
};
// Items one under another (Vico's VerticalLegend).
class VerticalLegend : public Legend {
public:
    explicit VerticalLegend(LegendItems items, float iconSize = 8, float iconLabelSpacing = 8, float rowSpacing = 10, Insets padding = {});
};
namespace detail {
struct RememberHorizontalLegend;
struct RememberVerticalLegend;
HorizontalLegend rememberHorizontalLegend(LegendItems items, float iconSize, float iconLabelSpacing, float rowSpacing, float columnSpacing, Insets padding,
                                          CallSite site);
VerticalLegend rememberVerticalLegend(LegendItems items, float iconSize, float iconLabelSpacing, float rowSpacing, Insets padding, CallSite site);
// The color a fill paints at a point of a `size` area (Vico's extractColor: a brush sampled there).
Color colorAt(const Fill& fill, Size size, Offset point);
} // namespace detail

// "1,234.50": a number with `decimalCount` decimals at most (Vico's formatting of values).
std::string formatVicoValue(double value, int decimalCount = 2, const std::string& decimalSeparator = ".", const std::string& thousandsSeparator = "",
                            const std::string& prefix = "", const std::string& suffix = "");

} // namespace kompoz::vico

#include "vico_cartesian.hpp"
#include "vico_named.hpp"

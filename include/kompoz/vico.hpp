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

protected:
    struct Data;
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
    void draw(DrawingContext& context, const std::string& text, float x, float y,
              Position::Horizontal horizontalPosition = Position::Horizontal::Center,
              Position::Vertical verticalPosition = Position::Vertical::Center, int maxWidth = kDefaultLayoutSize,
              int maxHeight = kDefaultLayoutSize, float rotationDegrees = 0) const;
    float getWidth(MeasuringContext& context, const std::optional<std::string>& text = std::nullopt, int maxWidth = kDefaultLayoutSize,
                   int maxHeight = kDefaultLayoutSize, float rotationDegrees = 0, std::optional<bool> pad = std::nullopt) const;
    float getHeight(MeasuringContext& context, const std::optional<std::string>& text = std::nullopt, int maxWidth = kDefaultLayoutSize,
                    int maxHeight = kDefaultLayoutSize, float rotationDegrees = 0, std::optional<bool> pad = std::nullopt) const;
    Rect getBounds(MeasuringContext& context, const std::optional<std::string>& text = std::nullopt, int maxWidth = kDefaultLayoutSize,
                   int maxHeight = kDefaultLayoutSize, float rotationDegrees = 0, std::optional<bool> pad = std::nullopt) const;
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
};

// What drawing has besides (Vico's DrawingContext): the canvas drawn on.
class DrawingContext : public virtual MeasuringContext {
public:
    graphics::Canvas* canvas = nullptr;
    DrawScope* drawScope = nullptr;  // (Vico's mutableDrawScope: shadows)
    void withCanvas(graphics::Canvas& other, const std::function<void()>& block);
};

// "1,234.50": a number with `decimalCount` decimals at most (Vico's formatting of values).
std::string formatVicoValue(double value, int decimalCount = 2, const std::string& decimalSeparator = ".", const std::string& thousandsSeparator = "",
                            const std::string& prefix = "", const std::string& suffix = "");

} // namespace kompoz::vico

#include "vico_cartesian.hpp"
#include "vico_named.hpp"

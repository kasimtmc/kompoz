#pragma once

// Vico's calls by name (vico.hpp), as Kotlin's: the remembered ones are constants taking their
// arguments in order, then by name (rememberCartesianChart(layer, startAxis = …)); the factories and
// constructors have overloads taking them by name (CartesianValueFormatter.decimal(decimalCount = 0)).
// kompozc writes the names as arg::name = value.

#include "vico.hpp"

namespace kompoz::vico {

namespace detail {

namespace n = ::kompoz::detail::names;
using ::kompoz::detail::Params;

inline TextStyle defaultTextComponentStyle() {
    TextStyle s;
    s.fontSize = 12;
    return s;
}
using Title = std::function<std::optional<std::string>(const ExtraStore&)>;

VerticalAxis rememberVerticalAxis(AxisPosition position, std::optional<LineComponent> line, std::optional<TextComponent> label, float labelRotationDegrees,
                                  VerticalAxis::HorizontalLabelPosition horizontalLabelPosition, Position::Vertical verticalLabelPosition,
                                  std::optional<CartesianValueFormatter> valueFormatter, std::optional<LineComponent> tick, float tickLength,
                                  std::optional<LineComponent> guideline, std::optional<VerticalAxis::ItemPlacer> itemPlacer, AxisSize size,
                                  std::optional<TextComponent> titleComponent, Title title, std::optional<AxisTickPosition> tickPosition,
                                  AxisLineDrawingOrder lineDrawingOrder, AxisTitlePosition titlePosition, CallSite site);
HorizontalAxis rememberHorizontalAxis(AxisPosition position, std::optional<LineComponent> line, std::optional<TextComponent> label,
                                      float labelRotationDegrees, std::optional<CartesianValueFormatter> valueFormatter, std::optional<LineComponent> tick,
                                      float tickLength, std::optional<LineComponent> guideline, std::optional<HorizontalAxis::ItemPlacer> itemPlacer,
                                      AxisSize size, std::optional<TextComponent> titleComponent, Title title, AxisTickPosition tickPosition,
                                      AxisLineDrawingOrder lineDrawingOrder, AxisTitlePosition titlePosition, CallSite site);

// ---- Components ----

struct RememberLineComponentImpl {
    using P = Params<n::Fill, n::Thickness, n::Shape, n::Margins, n::StrokeFill, n::StrokeThickness, n::Shadows>;
    template <class... A>
    static LineComponent call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        return rememberLineComponent(P::get<n::Fill>(Fill::Black, args...), P::get<n::Thickness>(1.f, args...), P::get<n::Shape>(RectangleShape, args...),
                                     P::get<n::Margins>(Insets(), args...), P::get<n::StrokeFill>(Fill::Transparent, args...),
                                     P::get<n::StrokeThickness>(0.f, args...), P::get<n::Shadows>(std::vector<Shadow>(), args...), site);
    }
};
struct RememberShapeComponentImpl {
    using P = Params<n::Fill, n::Shape, n::Margins, n::StrokeFill, n::StrokeThickness, n::Shadows>;
    template <class... A>
    static ShapeComponent call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        return rememberShapeComponent(P::get<n::Fill>(Fill::Black, args...), P::get<n::Shape>(RectangleShape, args...), P::get<n::Margins>(Insets(), args...),
                                      P::get<n::StrokeFill>(Fill::Transparent, args...), P::get<n::StrokeThickness>(0.f, args...),
                                      P::get<n::Shadows>(std::vector<Shadow>(), args...), site);
    }
};
struct RememberTextComponentImpl {
    using P = Params<n::Style, n::LineCount, n::Overflow, n::Margins, n::Padding, n::Background, n::MinWidth>;
    template <class... A>
    static TextComponent call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        std::optional<Component> background = P::get<n::Background>(std::optional<Component>(), args...);
        return rememberTextComponent(P::get<n::Style>(defaultTextComponentStyle(), args...), P::get<n::LineCount>(1, args...),
                                     P::get<n::Overflow>(TextOverflow::Ellipsis, args...), P::get<n::Margins>(Insets(), args...),
                                     P::get<n::Padding>(Insets(), args...), background.value_or(Component()),
                                     P::get<n::MinWidth>(TextComponent::MinWidth::fixed(), args...), site);
    }
};

// The axes' components (rememberAxisLabelComponent and the others).
struct RememberAxisLabelComponentImpl {
    using P = Params<n::Style, n::LineCount, n::Overflow, n::Margins, n::Padding, n::Background, n::MinWidth>;
    template <class... A>
    static TextComponent call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        std::optional<Component> background = P::get<n::Background>(std::optional<Component>(), args...);
        return rememberAxisLabelComponent(P::get<n::Style>(std::optional<TextStyle>(), args...), P::get<n::LineCount>(1, args...),
                                          P::get<n::Overflow>(TextOverflow::Ellipsis, args...), P::get<n::Margins>(Insets(0, 0), args...),
                                          P::get<n::Padding>(Insets(4, 4), args...), background.value_or(Component()),
                                          P::get<n::MinWidth>(TextComponent::MinWidth::fixed(), args...), site);
    }
};
template <int Which>  // (0 the line, 1 the tick, 2 the guideline)
struct RememberAxisLineImpl {
    using P = Params<n::Fill, n::Thickness, n::Shape, n::Margins, n::StrokeFill, n::StrokeThickness, n::Shadows>;
    template <class... A>
    static LineComponent call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        std::optional<Fill> fill = P::get<n::Fill>(std::optional<Fill>(), args...);
        float thickness = P::get<n::Thickness>(1.f, args...);
        Insets margins = P::get<n::Margins>(Insets(), args...);
        Fill strokeFill = P::get<n::StrokeFill>(Fill::Transparent, args...);
        float strokeThickness = P::get<n::StrokeThickness>(0.f, args...);
        std::vector<Shadow> shadows = P::get<n::Shadows>(std::vector<Shadow>(), args...);
        if constexpr (Which == 2)
            return rememberAxisGuidelineComponent(fill, thickness, P::get<n::Shape>(std::optional<Shape>(), args...), margins, strokeFill, strokeThickness,
                                                  shadows, site);
        else if constexpr (Which == 1)
            return rememberAxisTickComponent(fill, thickness, P::get<n::Shape>(RectangleShape, args...), margins, strokeFill, strokeThickness, shadows, site);
        else
            return rememberAxisLineComponent(fill, thickness, P::get<n::Shape>(RectangleShape, args...), margins, strokeFill, strokeThickness, shadows, site);
    }
};

// ---- Axes ----

template <AxisPosition Pos>
struct RememberVerticalAxis {
    using P = Params<n::Line, n::Label, n::LabelRotationDegrees, n::HorizontalLabelPosition, n::VerticalLabelPosition, n::ValueFormatter, n::Tick,
                     n::TickLength, n::Guideline, n::ItemPlacer, n::Size, n::TitleComponent, n::Title, n::TickPosition, n::LineDrawingOrder,
                     n::TitlePosition>;
    template <class... A>
    static VerticalAxis call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        return rememberVerticalAxis(
            Pos, P::get<n::Line>(VerticalAxis::Default, args...), P::get<n::Label>(VerticalAxis::DefaultLabel, args...),
            P::get<n::LabelRotationDegrees>(0.f, args...), P::get<n::HorizontalLabelPosition>(VerticalAxis::HorizontalLabelPosition::Outside, args...),
            P::get<n::VerticalLabelPosition>(Position::Vertical::Center, args...),
            P::get<n::ValueFormatter>(std::optional<CartesianValueFormatter>(), args...), P::get<n::Tick>(VerticalAxis::Default, args...),
            P::get<n::TickLength>(4.f, args...), P::get<n::Guideline>(VerticalAxis::DefaultGuideline, args...),
            P::get<n::ItemPlacer>(std::optional<VerticalAxis::ItemPlacer>(), args...), P::get<n::Size>(AxisSize::Auto(), args...),
            P::get<n::TitleComponent>(std::optional<TextComponent>(), args...), P::get<n::Title>(Title(), args...),
            P::get<n::TickPosition>(std::optional<AxisTickPosition>(), args...), P::get<n::LineDrawingOrder>(AxisLineDrawingOrder::UnderLayers, args...),
            P::get<n::TitlePosition>(AxisTitlePosition::Side, args...), site);
    }
};
template <AxisPosition Pos>
struct RememberHorizontalAxis {
    using P = Params<n::Line, n::Label, n::LabelRotationDegrees, n::ValueFormatter, n::Tick, n::TickLength, n::Guideline, n::ItemPlacer, n::Size,
                     n::TitleComponent, n::Title, n::TickPosition, n::LineDrawingOrder, n::TitlePosition>;
    template <class... A>
    static HorizontalAxis call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        return rememberHorizontalAxis(
            Pos, P::get<n::Line>(VerticalAxis::Default, args...), P::get<n::Label>(VerticalAxis::DefaultLabel, args...),
            P::get<n::LabelRotationDegrees>(0.f, args...), P::get<n::ValueFormatter>(std::optional<CartesianValueFormatter>(), args...),
            P::get<n::Tick>(VerticalAxis::Default, args...), P::get<n::TickLength>(4.f, args...),
            P::get<n::Guideline>(VerticalAxis::DefaultGuideline, args...), P::get<n::ItemPlacer>(std::optional<HorizontalAxis::ItemPlacer>(), args...),
            P::get<n::Size>(AxisSize::Auto(), args...), P::get<n::TitleComponent>(std::optional<TextComponent>(), args...),
            P::get<n::Title>(Title(), args...), P::get<n::TickPosition>(AxisTickPosition::Outside, args...),
            P::get<n::LineDrawingOrder>(AxisLineDrawingOrder::UnderLayers, args...), P::get<n::TitlePosition>(AxisTitlePosition::Side, args...), site);
    }
};

// ---- Lines ----

struct RememberLine {
    using P = Params<n::Fill, n::Stroke, n::AreaFill, n::PointProvider, n::Interpolator, n::DataLabel, n::DataLabelPosition, n::DataLabelValueFormatter,
                     n::DataLabelRotationDegrees>;
    template <class... A>
    static LineCartesianLayer::Line call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        return rememberLine(P::get<n::Fill>(std::optional<LineCartesianLayer::LineFill>(), args...),
                            P::get<n::Stroke>(LineCartesianLayer::LineStroke::Continuous(), args...),
                            P::get<n::AreaFill>(std::optional<LineCartesianLayer::AreaFill>(), args...),
                            P::get<n::PointProvider>(std::optional<LineCartesianLayer::PointProvider>(), args...),
                            P::get<n::Interpolator>(LineCartesianLayer::Interpolator::Sharp(), args...),
                            P::get<n::DataLabel>(std::optional<TextComponent>(), args...),
                            P::get<n::DataLabelPosition>(Position::Vertical::Top, args...),
                            P::get<n::DataLabelValueFormatter>(CartesianValueFormatter::decimal(), args...),
                            P::get<n::DataLabelRotationDegrees>(0.f, args...), site);
    }
};
struct RememberLineCartesianLayerImpl {
    using P = Params<n::LineProvider, n::PointSpacing, n::RangeProvider, n::VerticalAxisPosition>;
    template <class... A>
    static LineCartesianLayer call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        return rememberLineCartesianLayer(P::get<n::LineProvider>(std::optional<LineCartesianLayer::LineProvider>(), args...),
                                          P::get<n::PointSpacing>(32.f, args...),
                                          P::get<n::RangeProvider>(CartesianLayerRangeProvider::auto_(), args...),
                                          P::get<n::VerticalAxisPosition>(std::optional<AxisPosition>(), args...), site);
    }
};

struct RememberColumnCartesianLayerImpl {
    using P = Params<n::ColumnProvider, n::GroupSpacing, n::StackKeyProvider, n::StackSpacing, n::DataLabel, n::DataLabelPosition,
                     n::DataLabelValueFormatter, n::DataLabelRotationDegrees, n::RangeProvider, n::VerticalAxisPosition>;
    template <class... A>
    static ColumnCartesianLayer call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        return rememberColumnCartesianLayer(
            P::get<n::ColumnProvider>(std::optional<ColumnCartesianLayer::ColumnProvider>(), args...), P::get<n::GroupSpacing>(16.f, args...),
            P::get<n::StackKeyProvider>(ColumnCartesianLayer::StackKeyProvider::Grouped(), args...), P::get<n::StackSpacing>(8.f, args...),
            P::get<n::DataLabel>(std::optional<TextComponent>(), args...), P::get<n::DataLabelPosition>(Position::Vertical::Top, args...),
            P::get<n::DataLabelValueFormatter>(CartesianValueFormatter::decimal(), args...), P::get<n::DataLabelRotationDegrees>(0.f, args...),
            P::get<n::RangeProvider>(CartesianLayerRangeProvider::auto_(), args...),
            P::get<n::VerticalAxisPosition>(std::optional<AxisPosition>(), args...), site);
    }
};

// ---- Candles ----

struct RememberAbsoluteCandles {
    using P = Params<n::Bullish, n::Neutral, n::Bearish>;
    template <class... A>
    static CandlestickCartesianLayer::CandleProvider call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        using O = std::optional<CandlestickCartesianLayer::Candle>;
        return rememberAbsoluteCandles(P::get<n::Bullish>(O(), args...), P::get<n::Neutral>(O(), args...), P::get<n::Bearish>(O(), args...), site);
    }
};
struct RememberAbsoluteRelativeCandles {
    using P = Params<n::AbsolutelyBullishRelativelyBullish, n::AbsolutelyBullishRelativelyNeutral, n::AbsolutelyBullishRelativelyBearish,
                     n::AbsolutelyNeutralRelativelyBullish, n::AbsolutelyNeutralRelativelyNeutral, n::AbsolutelyNeutralRelativelyBearish,
                     n::AbsolutelyBearishRelativelyBullish, n::AbsolutelyBearishRelativelyNeutral, n::AbsolutelyBearishRelativelyBearish>;
    template <class... A>
    static CandlestickCartesianLayer::CandleProvider call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        using O = std::optional<CandlestickCartesianLayer::Candle>;
        return rememberAbsoluteRelativeCandles(
            {P::get<n::AbsolutelyBullishRelativelyBullish>(O(), args...), P::get<n::AbsolutelyBullishRelativelyNeutral>(O(), args...),
             P::get<n::AbsolutelyBullishRelativelyBearish>(O(), args...), P::get<n::AbsolutelyNeutralRelativelyBullish>(O(), args...),
             P::get<n::AbsolutelyNeutralRelativelyNeutral>(O(), args...), P::get<n::AbsolutelyNeutralRelativelyBearish>(O(), args...),
             P::get<n::AbsolutelyBearishRelativelyBullish>(O(), args...), P::get<n::AbsolutelyBearishRelativelyNeutral>(O(), args...),
             P::get<n::AbsolutelyBearishRelativelyBearish>(O(), args...)},
            site);
    }
};
struct RememberCandlestickCartesianLayerImpl {
    using P = Params<n::CandleProvider, n::MinCandleBodyHeight, n::CandleSpacing, n::ScaleCandleWicks, n::RangeProvider, n::VerticalAxisPosition>;
    template <class... A>
    static CandlestickCartesianLayer call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        return rememberCandlestickCartesianLayer(P::get<n::CandleProvider>(std::optional<CandlestickCartesianLayer::CandleProvider>(), args...),
                                                 P::get<n::MinCandleBodyHeight>(1.f, args...), P::get<n::CandleSpacing>(4.f, args...),
                                                 P::get<n::ScaleCandleWicks>(false, args...),
                                                 P::get<n::RangeProvider>(CartesianLayerRangeProvider::auto_(), args...),
                                                 P::get<n::VerticalAxisPosition>(std::optional<AxisPosition>(), args...), site);
    }
};

// A collection of numbers as doubles.
template <class C>
std::vector<double> doubles(const C& c) {
    return std::vector<double>(std::begin(c), std::end(c));
}

// ---- The chart and its host ----

// rememberCartesianChart(layers…, startAxis = …, …): the layers without names first, then the rest by name.
struct RememberCartesianChartImpl {
    using P = Params<n::StartAxis, n::TopAxis, n::EndAxis, n::BottomAxis, n::Marker, n::MarkerVisibilityListener, n::LayerPadding, n::Legend,
                     n::FadingEdges, n::Decorations, n::PersistentMarkers, n::GetXStep, n::MarkerController>;
    template <class... A>
    static constexpr size_t layerCount() {
        constexpr bool named[] = {::kompoz::detail::isNamed<A>..., true};
        size_t i = 0;
        while (i < sizeof...(A) && !named[i]) ++i;
        return i;
    }
    template <class... N>
    static CartesianChart named(CallSite site, std::vector<CartesianLayer> layers, N&&... args) {
        static_assert(P::check<N...>());
        static_assert(P::template positional<N...>() == 0, "rememberCartesianChart: its axes and the rest by name (startAxis = …)");
        auto axis = [](std::optional<Axis> a) { return a.value_or(Axis()); };
        CartesianChartParts parts;
        parts.layers = std::move(layers);
        parts.startAxis = axis(P::get<n::StartAxis>(std::optional<Axis>(), args...));
        parts.topAxis = axis(P::get<n::TopAxis>(std::optional<Axis>(), args...));
        parts.endAxis = axis(P::get<n::EndAxis>(std::optional<Axis>(), args...));
        parts.bottomAxis = axis(P::get<n::BottomAxis>(std::optional<Axis>(), args...));
        parts.marker = P::get<n::Marker>(std::optional<CartesianMarker>(), args...).value_or(CartesianMarker());
        parts.markerVisibilityListener = P::get<n::MarkerVisibilityListener>(std::optional<CartesianMarkerVisibilityListener>(), args...);
        parts.layerPadding = P::get<n::LayerPadding>(std::function<CartesianLayerPadding(const ExtraStore&)>(), args...);
        parts.legend = P::get<n::Legend>(std::optional<Legend>(), args...).value_or(Legend());
        parts.fadingEdges = P::get<n::FadingEdges>(std::optional<FadingEdges>(), args...);
        parts.decorations = P::get<n::Decorations>(std::vector<Decoration>(), args...);
        parts.persistentMarkers = P::get<n::PersistentMarkers>(PersistentMarkers(), args...);
        parts.getXStep = P::get<n::GetXStep>(std::function<double(const CartesianChartModel&, double, double)>(), args...);
        parts.markerController = P::get<n::MarkerController>(std::optional<CartesianMarkerController>(), args...);
        return rememberCartesianChart(std::move(parts), site);
    }
    template <class... A>
    static CartesianChart call(CallSite site, A&&... args) {
        constexpr size_t k = layerCount<A...>();
        auto all = std::forward_as_tuple(std::forward<A>(args)...);
        return [&]<size_t... L, size_t... R>(std::index_sequence<L...>, std::index_sequence<R...>) {
            std::vector<CartesianLayer> layers;
            (layers.push_back(CartesianLayer(std::get<L>(all))), ...);  // (a vector of them too, as Vico's vararg spread)
            return named(site, std::move(layers), std::get<k + R>(std::move(all))...);
        }(std::make_index_sequence<k>{}, std::make_index_sequence<sizeof...(A) - k>{});
    }
};

// ---- Markers, legends, fading edges ----

template <int Which>  // (0 show on press, 1 show on hover, 2 toggle on tap)
struct RememberMarkerController {
    using P = Params<n::ConsumeMoveEvents>;
    template <class... A>
    static CartesianMarkerController call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        static_assert(Which == 0 || sizeof...(A) == 0, "only rememberShowOnPress takes consumeMoveEvents");
        bool consume = P::get<n::ConsumeMoveEvents>(false, args...);
        KompozableScope scope(site);
        auto& kept = remember(consume, [&] {
            return Which == 0 ? CartesianMarkerController::showOnPress(consume)
                   : Which == 1 ? CartesianMarkerController::showOnHover()
                                : CartesianMarkerController::toggleOnTap();
        });
        return kept;
    }
};
struct RememberDefaultCartesianMarker {
    using P = Params<n::Label, n::ValueFormatter, n::LabelPosition, n::Indicator, n::IndicatorSize, n::Guideline>;
    template <class... A>
    static DefaultCartesianMarker call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        return rememberDefaultCartesianMarker(TextComponent(P::arg<n::Label>(args...)),
                                              P::get<n::ValueFormatter>(DefaultCartesianMarker::ValueFormatter::default_(), args...),
                                              P::get<n::LabelPosition>(DefaultCartesianMarker::LabelPosition::Top, args...),
                                              P::get<n::Indicator>(std::function<Component(Color)>(), args...), P::get<n::IndicatorSize>(16.f, args...),
                                              P::get<n::Guideline>(std::optional<LineComponent>(), args...), site);
    }
};
struct RememberHorizontalLegend {
    using P = Params<n::Items, n::IconSize, n::IconLabelSpacing, n::RowSpacing, n::ColumnSpacing, n::Padding>;
    template <class... A>
    static HorizontalLegend call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        return rememberHorizontalLegend(LegendItems(P::arg<n::Items>(args...)), P::get<n::IconSize>(8.f, args...), P::get<n::IconLabelSpacing>(8.f, args...),
                                        P::get<n::RowSpacing>(10.f, args...), P::get<n::ColumnSpacing>(16.f, args...), P::get<n::Padding>(Insets(), args...),
                                        site);
    }
};
struct RememberVerticalLegend {
    using P = Params<n::Items, n::IconSize, n::IconLabelSpacing, n::RowSpacing, n::Padding>;
    template <class... A>
    static VerticalLegend call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        return rememberVerticalLegend(LegendItems(P::arg<n::Items>(args...)), P::get<n::IconSize>(8.f, args...), P::get<n::IconLabelSpacing>(8.f, args...),
                                      P::get<n::RowSpacing>(10.f, args...), P::get<n::Padding>(Insets(), args...), site);
    }
};
// rememberFadingEdges(startWidth, endWidth, …) or rememberFadingEdges(width = …, …).
struct RememberFadingEdges {
    using Both = Params<n::StartWidth, n::EndWidth, n::VisibilityThreshold, n::VisibilityEasing>;
    using One = Params<n::Width, n::VisibilityThreshold, n::VisibilityEasing>;
    template <class... A>
    static FadingEdges call(CallSite site, A&&... args) {
        FadingEdges made = [&] {
            if constexpr (::kompoz::detail::countOf<n::Width, A...> > 0) {
                static_assert(One::check<A...>());
                float w = One::get<n::Width>(32.f, args...);
                return FadingEdges(w, w, One::get<n::VisibilityThreshold>(16.f, args...), One::get<n::VisibilityEasing>(FastOutSlowInEasing, args...));
            } else {
                static_assert(Both::check<A...>());
                return FadingEdges(Both::get<n::StartWidth>(32.f, args...), Both::get<n::EndWidth>(32.f, args...),
                                   Both::get<n::VisibilityThreshold>(16.f, args...), Both::get<n::VisibilityEasing>(FastOutSlowInEasing, args...));
            }
        }();
        KompozableScope scope(site);
        auto& slot = remember([] { return std::optional<FadingEdges>(); });
        if (!slot || !(*slot == made)) slot = made;
        return *slot;
    }
};

// CartesianChartHost(chart, modelProducer, …) or (chart, model, …).
struct CartesianChartHostImpl {
    using Producer = Params<n::Chart, n::ModelProducer, n::Modifier, n::ChartAreaHeight, n::Placeholder>;
    using Model = Params<n::Chart, n::Model, n::Modifier, n::ChartAreaHeight>;
    template <class... A>
    static constexpr bool producerForm() {
        if constexpr (::kompoz::detail::countOf<n::ModelProducer, A...> > 0) return true;
        else if constexpr (::kompoz::detail::countOf<n::Model, A...> > 0) return false;
        else if constexpr (Producer::template positional<A...>() < 2) return true;
        else return std::is_convertible_v<std::tuple_element_t<1, std::tuple<A...>>, const CartesianChartModelProducer&>;
    }
    template <class... A>
    static void call(CallSite site, A&&... args) {
        if constexpr (producerForm<A...>()) {
            using P = Producer;
            static_assert(P::check<A...>());
            CartesianChartHost(P::arg<n::Chart>(args...), P::arg<n::ModelProducer>(args...), P::get<n::Modifier>(Modifier(), args...),
                               P::get<n::ChartAreaHeight>(192.f, args...), P::get<n::Placeholder>(Content(), args...), site);
        } else {
            using P = Model;
            static_assert(P::check<A...>());
            CartesianChartHost(P::arg<n::Chart>(args...), CartesianChartModel(P::arg<n::Model>(args...)), P::get<n::Modifier>(Modifier(), args...),
                               P::get<n::ChartAreaHeight>(192.f, args...), site);
        }
    }
};

} // namespace detail

inline constexpr Composable<detail::RememberLineComponentImpl> rememberLineComponent;
inline constexpr Composable<detail::RememberShapeComponentImpl> rememberShapeComponent;
inline constexpr Composable<detail::RememberTextComponentImpl> rememberTextComponent;
inline constexpr Composable<detail::RememberAxisLabelComponentImpl> rememberAxisLabelComponent;
inline constexpr Composable<detail::RememberAxisLineImpl<0>> rememberAxisLineComponent;
inline constexpr Composable<detail::RememberAxisLineImpl<1>> rememberAxisTickComponent;
inline constexpr Composable<detail::RememberAxisLineImpl<2>> rememberAxisGuidelineComponent;
inline constexpr Composable<detail::RememberLineCartesianLayerImpl> rememberLineCartesianLayer;
inline constexpr Composable<detail::RememberColumnCartesianLayerImpl> rememberColumnCartesianLayer;
inline constexpr Composable<detail::RememberCandlestickCartesianLayerImpl> rememberCandlestickCartesianLayer;
inline constexpr Composable<detail::RememberCartesianChartImpl> rememberCartesianChart;
inline constexpr Composable<detail::CartesianChartHostImpl> CartesianChartHost;
inline constexpr Composable<detail::RememberDefaultCartesianMarker> rememberDefaultCartesianMarker;
inline constexpr Composable<detail::RememberHorizontalLegend> rememberHorizontalLegend;
inline constexpr Composable<detail::RememberVerticalLegend> rememberVerticalLegend;
inline constexpr Composable<detail::RememberFadingEdges> rememberFadingEdges;

// ---- Constructors and factories by name ----

namespace detail {
template <class P, class... A>
constexpr bool namesOnly() {
    return ((::kompoz::detail::isNamed<A> && ::kompoz::detail::oneOfParams<::kompoz::detail::TagOf<A>, P>) && ...);
}
} // namespace detail

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
Insets::Insets(A&&... args) {
    namespace n = ::kompoz::detail::names;
    using Pair = ::kompoz::detail::Params<n::Horizontal, n::Vertical>;
    using All = ::kompoz::detail::Params<n::All>;
    using Sides = ::kompoz::detail::Params<n::Start, n::Top, n::End, n::Bottom>;
    if constexpr (detail::namesOnly<Pair, A...>()) {
        *this = Insets(Pair::get<n::Horizontal>(0.f, args...), Pair::get<n::Vertical>(0.f, args...));
    } else if constexpr (detail::namesOnly<All, A...>()) {
        *this = Insets(All::get<n::All>(0.f, args...));
    } else {
        static_assert(Sides::check<A...>(), "Insets: start, top, end and bottom; horizontal and vertical; or all, by name");
        *this = Insets(Sides::get<n::Start>(0.f, args...), Sides::get<n::Top>(0.f, args...), Sides::get<n::End>(0.f, args...),
                       Sides::get<n::Bottom>(0.f, args...));
    }
}

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
ShapeComponent::ShapeComponent(A&&... args) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Fill, n::Shape, n::Margins, n::StrokeFill, n::StrokeThickness, n::Shadows>;
    static_assert(P::check<A...>());
    *this = ShapeComponent(P::get<n::Fill>(Fill::Black, args...), P::get<n::Shape>(RectangleShape, args...), P::get<n::Margins>(Insets(), args...),
                           P::get<n::StrokeFill>(Fill::Transparent, args...), P::get<n::StrokeThickness>(0.f, args...),
                           P::get<n::Shadows>(std::vector<Shadow>(), args...));
}

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
LineComponent::LineComponent(A&&... args) : ShapeComponent(std::shared_ptr<const Impl>()) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Fill, n::Thickness, n::Shape, n::Margins, n::StrokeFill, n::StrokeThickness, n::Shadows>;
    static_assert(P::check<A...>());
    static_assert(P::template given<n::Fill, A...>(), "LineComponent: its fill");
    *this = LineComponent(Fill(P::arg<n::Fill>(args...)), P::get<n::Thickness>(1.f, args...), P::get<n::Shape>(RectangleShape, args...),
                          P::get<n::Margins>(Insets(), args...), P::get<n::StrokeFill>(Fill::Transparent, args...), P::get<n::StrokeThickness>(0.f, args...),
                          P::get<n::Shadows>(std::vector<Shadow>(), args...));
}

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
TextComponent::TextComponent(A&&... args) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::TextStyle, n::LineCount, n::TextOverflow, n::Margins, n::Padding, n::Background, n::MinWidth>;
    static_assert(P::check<A...>());
    std::optional<Component> background = P::get<n::Background>(std::optional<Component>(), args...);
    *this = TextComponent(P::get<n::TextStyle>(TextStyle(), args...), P::get<n::LineCount>(1, args...), P::get<n::TextOverflow>(TextOverflow::Ellipsis, args...),
                          P::get<n::Margins>(Insets(), args...), P::get<n::Padding>(Insets(), args...), background.value_or(Component()),
                          P::get<n::MinWidth>(MinWidth::fixed(), args...));
}

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
TextComponent::MinWidth TextComponent::MinWidth::fixed(A&&... args) {
    using P = ::kompoz::detail::Params<::kompoz::detail::names::Value>;
    static_assert(P::check<A...>());
    return fixed(P::get<::kompoz::detail::names::Value>(0.f, args...));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
TextComponent::MinWidth TextComponent::MinWidth::text(A&&... args) {
    using P = ::kompoz::detail::Params<::kompoz::detail::names::Text>;
    static_assert(P::check<A...>());
    return text(std::string(P::arg<::kompoz::detail::names::Text>(args...)));
}

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
Shape DashedShape(A&&... args) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Shape, n::DashLength, n::GapLength, n::FitStrategy>;
    static_assert(P::check<A...>());
    return DashedShape(P::get<n::Shape>(RectangleShape, args...), P::get<n::DashLength>(4.f, args...), P::get<n::GapLength>(2.f, args...),
                       P::get<n::FitStrategy>(DashedShapeFitStrategy::Resize, args...));
}

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
CartesianLayerRangeProvider CartesianLayerRangeProvider::fixed(A&&... args) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::MinX, n::MaxX, n::MinY, n::MaxY>;
    static_assert(P::check<A...>());
    using O = std::optional<double>;
    return fixed(P::get<n::MinX>(O(), args...), P::get<n::MaxX>(O(), args...), P::get<n::MinY>(O(), args...), P::get<n::MaxY>(O(), args...));
}

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
CartesianValueFormatter CartesianValueFormatter::decimal(A&&... args) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::DecimalCount, n::DecimalSeparator, n::ThousandsSeparator, n::Prefix, n::Suffix>;
    static_assert(P::check<A...>());
    using S = std::string;
    return decimal(P::get<n::DecimalCount>(2, args...), P::get<n::DecimalSeparator>(S("."), args...), P::get<n::ThousandsSeparator>(S(), args...),
                   P::get<n::Prefix>(S(), args...), P::get<n::Suffix>(S(), args...));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
CartesianValueFormatter CartesianValueFormatter::yPercent(A&&... args) {
    using P = ::kompoz::detail::Params<::kompoz::detail::names::DecimalCount>;
    static_assert(P::check<A...>());
    return yPercent(P::get<::kompoz::detail::names::DecimalCount>(2, args...));
}

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
AxisSize AxisSize::Auto(A&&... args) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Min, n::Max>;
    static_assert(P::check<A...>());
    return Auto(P::get<n::Min>(0.f, args...), P::get<n::Max>(kInfinity, args...));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
AxisSize AxisSize::Fixed(A&&... args) {
    using P = ::kompoz::detail::Params<::kompoz::detail::names::Value>;
    static_assert(P::check<A...>());
    return Fixed(float(P::arg<::kompoz::detail::names::Value>(args...)));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
AxisSize AxisSize::Text(A&&... args) {
    using P = ::kompoz::detail::Params<::kompoz::detail::names::Text>;
    static_assert(P::check<A...>());
    return Text(std::string(P::arg<::kompoz::detail::names::Text>(args...)));
}

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
VerticalAxis::ItemPlacer VerticalAxis::ItemPlacer::step(A&&... args) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Step, n::ShiftTopLines>;
    static_assert(P::check<A...>());
    return step(P::get<n::Step>(std::function<std::optional<double>(const ExtraStore&)>(), args...), P::get<n::ShiftTopLines>(true, args...));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
VerticalAxis::ItemPlacer VerticalAxis::ItemPlacer::count(A&&... args) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Count, n::ShiftTopLines>;
    static_assert(P::check<A...>());
    return count(P::get<n::Count>(std::function<std::optional<int>(const ExtraStore&)>(), args...), P::get<n::ShiftTopLines>(true, args...));
}

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
HorizontalAxis::ItemPlacer HorizontalAxis::ItemPlacer::aligned(A&&... args) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Spacing, n::Offset, n::ShiftExtremeLines, n::AddExtremeLabelPadding, n::ShiftExtremeLabels>;
    static_assert(P::check<A...>());
    using F = std::function<int(const ExtraStore&)>;
    return aligned(P::get<n::Spacing>(F(), args...), P::get<n::Offset>(F(), args...), P::get<n::ShiftExtremeLines>(true, args...),
                   P::get<n::AddExtremeLabelPadding>(true, args...), P::get<n::ShiftExtremeLabels>(false, args...));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
HorizontalAxis::ItemPlacer HorizontalAxis::ItemPlacer::segmented(A&&... args) {
    using P = ::kompoz::detail::Params<::kompoz::detail::names::ShiftExtremeLines>;
    static_assert(P::check<A...>());
    return segmented(P::get<::kompoz::detail::names::ShiftExtremeLines>(true, args...));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
HorizontalAxis::ItemPlacer HorizontalAxis::ItemPlacer::extremes(A&&... args) {
    using P = ::kompoz::detail::Params<::kompoz::detail::names::ShiftExtremeLines>;
    static_assert(P::check<A...>());
    return extremes(P::get<::kompoz::detail::names::ShiftExtremeLines>(true, args...));
}

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
LineCartesianLayer::LineFill LineCartesianLayer::LineFill::double_(A&&... args) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::TopFill, n::BottomFill, n::SplitY>;
    static_assert(P::check<A...>());
    return double_(Fill(P::arg<n::TopFill>(args...)), Fill(P::arg<n::BottomFill>(args...)),
                   P::get<n::SplitY>(std::function<double(const ExtraStore&)>(), args...));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
LineCartesianLayer::AreaFill LineCartesianLayer::AreaFill::single(A&&... args) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Fill, n::SplitY>;
    static_assert(P::check<A...>());
    return single(Fill(P::arg<n::Fill>(args...)), P::get<n::SplitY>(std::function<double(const ExtraStore&)>(), args...));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
LineCartesianLayer::AreaFill LineCartesianLayer::AreaFill::double_(A&&... args) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::TopFill, n::BottomFill, n::SplitY>;
    static_assert(P::check<A...>());
    return double_(Fill(P::arg<n::TopFill>(args...)), Fill(P::arg<n::BottomFill>(args...)),
                   P::get<n::SplitY>(std::function<double(const ExtraStore&)>(), args...));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
LineCartesianLayer::LineStroke LineCartesianLayer::LineStroke::Continuous(A&&... args) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Thickness, n::Cap>;
    static_assert(P::check<A...>());
    return Continuous(P::get<n::Thickness>(2.f, args...), P::get<n::Cap>(StrokeCap::Butt, args...));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
LineCartesianLayer::LineStroke LineCartesianLayer::LineStroke::Dashed(A&&... args) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Thickness, n::Cap, n::DashLength, n::GapLength>;
    static_assert(P::check<A...>());
    return Dashed(P::get<n::Thickness>(2.f, args...), P::get<n::Cap>(StrokeCap::Butt, args...), P::get<n::DashLength>(8.f, args...),
                  P::get<n::GapLength>(4.f, args...));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
LineCartesianLayer::Interpolator LineCartesianLayer::Interpolator::cubic(A&&... args) {
    using P = ::kompoz::detail::Params<::kompoz::detail::names::Curvature>;
    static_assert(P::check<A...>());
    return cubic(P::get<::kompoz::detail::names::Curvature>(0.5f, args...));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
LineCartesianLayer::Interpolator LineCartesianLayer::Interpolator::catmullRom(A&&... args) {
    using P = ::kompoz::detail::Params<::kompoz::detail::names::Alpha>;
    static_assert(P::check<A...>());
    return catmullRom(P::get<::kompoz::detail::names::Alpha>(0.f, args...));
}

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
LineCartesianLayer::Point::Point(A&&... args) : Point(Component()) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Component, n::Size>;
    static_assert(P::check<A...>());
    *this = Point(Component(P::arg<n::Component>(args...)), P::get<n::Size>(8.f, args...));
}

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
LineCartesianLayer::LineCartesianLayer(A&&... args) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::LineProvider, n::PointSpacing, n::RangeProvider, n::VerticalAxisPosition>;
    static_assert(P::check<A...>());
    *this = LineCartesianLayer(LineProvider(P::arg<n::LineProvider>(args...)), P::get<n::PointSpacing>(32.f, args...),
                               P::get<n::RangeProvider>(CartesianLayerRangeProvider::auto_(), args...),
                               P::get<n::VerticalAxisPosition>(std::optional<AxisPosition>(), args...));
}

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
ColumnCartesianLayer::ColumnCartesianLayer(A&&... args) : ColumnCartesianLayer(ColumnProvider::series(std::vector<LineComponent>{LineComponent(Fill::Black)})) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::ColumnProvider, n::GroupSpacing, n::StackKeyProvider, n::StackSpacing, n::DataLabel, n::DataLabelPosition,
                                       n::DataLabelValueFormatter, n::DataLabelRotationDegrees, n::RangeProvider, n::VerticalAxisPosition>;
    static_assert(P::check<A...>());
    *this = ColumnCartesianLayer(ColumnProvider(P::arg<n::ColumnProvider>(args...)), P::get<n::GroupSpacing>(16.f, args...),
                                 P::get<n::StackKeyProvider>(StackKeyProvider::Grouped(), args...), P::get<n::StackSpacing>(8.f, args...),
                                 P::get<n::DataLabel>(std::optional<TextComponent>(), args...), P::get<n::DataLabelPosition>(Position::Vertical::Top, args...),
                                 P::get<n::DataLabelValueFormatter>(CartesianValueFormatter::decimal(), args...),
                                 P::get<n::DataLabelRotationDegrees>(0.f, args...),
                                 P::get<n::RangeProvider>(CartesianLayerRangeProvider::auto_(), args...),
                                 P::get<n::VerticalAxisPosition>(std::optional<AxisPosition>(), args...));
}

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
ShapeComponent ShapeComponent::copy(A&&... args) const {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Fill, n::Shape, n::Margins, n::StrokeFill, n::StrokeThickness, n::Shadows>;
    static_assert(P::check<A...>());
    return copy(P::get<n::Fill>(std::optional<Fill>(), args...), P::get<n::Shape>(std::optional<Shape>(), args...),
                P::get<n::Margins>(std::optional<Insets>(), args...), P::get<n::StrokeFill>(std::optional<Fill>(), args...),
                P::get<n::StrokeThickness>(std::optional<float>(), args...), P::get<n::Shadows>(std::optional<std::vector<Shadow>>(), args...));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
LineComponent LineComponent::copy(A&&... args) const {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Fill, n::Thickness, n::Shape, n::Margins, n::StrokeFill, n::StrokeThickness, n::Shadows>;
    static_assert(P::check<A...>());
    return copy(P::get<n::Fill>(std::optional<Fill>(), args...), P::get<n::Thickness>(std::optional<float>(), args...),
                P::get<n::Shape>(std::optional<Shape>(), args...), P::get<n::Margins>(std::optional<Insets>(), args...),
                P::get<n::StrokeFill>(std::optional<Fill>(), args...), P::get<n::StrokeThickness>(std::optional<float>(), args...),
                P::get<n::Shadows>(std::optional<std::vector<Shadow>>(), args...));
}

template <class... A>
    requires(sizeof...(A) >= 4)
CandlestickCartesianLayerModel CandlestickCartesianLayerModel::build(A&&... args) {
    namespace n = ::kompoz::detail::names;
    using WithX = ::kompoz::detail::Params<n::X, n::Opening, n::Closing, n::Low, n::High, n::Key>;
    using NoX = ::kompoz::detail::Params<n::Opening, n::Closing, n::Low, n::High, n::Key>;
    constexpr size_t positional = WithX::template positional<A...>();
    // (x given: by name, or a fifth collection without one)
    constexpr bool withX = [] {
        if constexpr (::kompoz::detail::countOf<n::X, A...> > 0) return true;
        else if constexpr (positional >= 5) return detail::NumberCollection<std::remove_cvref_t<std::tuple_element_t<4, std::tuple<A...>>>>;
        else return false;
    }();
    auto key = [&](auto p) { return p.template get<n::Key>(SeriesKey(0), args...); };
    if constexpr (withX) {
        static_assert(WithX::check<A...>());
        return fromPrices(detail::doubles(WithX::arg<n::X>(args...)), detail::doubles(WithX::arg<n::Opening>(args...)),
                     detail::doubles(WithX::arg<n::Closing>(args...)), detail::doubles(WithX::arg<n::Low>(args...)),
                     detail::doubles(WithX::arg<n::High>(args...)), key(WithX()));
    } else {
        static_assert(NoX::check<A...>());
        std::vector<double> opening = detail::doubles(NoX::arg<n::Opening>(args...));
        std::vector<double> x(opening.size());
        for (size_t i = 0; i < x.size(); ++i) x[i] = double(i);
        return fromPrices(x, opening, detail::doubles(NoX::arg<n::Closing>(args...)), detail::doubles(NoX::arg<n::Low>(args...)),
                          detail::doubles(NoX::arg<n::High>(args...)), key(NoX()));
    }
}

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
CandlestickCartesianLayer::Candle::Candle(A&&... args) : Candle(LineComponent(Fill::Black)) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Body, n::TopWick, n::BottomWick>;
    static_assert(P::check<A...>());
    LineComponent body(P::arg<n::Body>(args...));
    if constexpr (P::template given<n::BottomWick, A...>()) {
        LineComponent top = P::get<n::TopWick>(Candle(body).topWick, args...);
        *this = Candle(body, top, LineComponent(P::arg<n::BottomWick>(args...)));
    } else if constexpr (P::template given<n::TopWick, A...>()) {
        *this = Candle(body, LineComponent(P::arg<n::TopWick>(args...)));
    } else {
        *this = Candle(body);
    }
}

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
CandlestickCartesianLayer::CandlestickCartesianLayer(A&&... args) : CandlestickCartesianLayer(CandleProvider{}) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::CandleProvider, n::MinCandleBodyHeight, n::CandleSpacing, n::ScaleCandleWicks, n::RangeProvider,
                                       n::VerticalAxisPosition>;
    static_assert(P::check<A...>());
    *this = CandlestickCartesianLayer(CandleProvider(P::arg<n::CandleProvider>(args...)), P::get<n::MinCandleBodyHeight>(1.f, args...),
                                      P::get<n::CandleSpacing>(4.f, args...), P::get<n::ScaleCandleWicks>(false, args...),
                                      P::get<n::RangeProvider>(CartesianLayerRangeProvider::auto_(), args...),
                                      P::get<n::VerticalAxisPosition>(std::optional<AxisPosition>(), args...));
}

template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
LayeredComponent::LayeredComponent(A&&... args) : LayeredComponent(Component(), Component()) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Back, n::Front, n::Padding, n::Margins>;
    static_assert(P::check<A...>());
    *this = LayeredComponent(Component(P::arg<n::Back>(args...)), Component(P::arg<n::Front>(args...)), P::get<n::Padding>(Insets(), args...),
                             P::get<n::Margins>(Insets(), args...));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
LegendItem::LegendItem(A&&... args) : LegendItem(Component(), TextComponent(), CharSequence()) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Icon, n::LabelComponent, n::Label>;
    static_assert(P::check<A...>());
    *this = LegendItem(Component(P::arg<n::Icon>(args...)), TextComponent(P::arg<n::LabelComponent>(args...)), CharSequence(P::arg<n::Label>(args...)));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
DefaultCartesianMarker::ValueFormatter DefaultCartesianMarker::ValueFormatter::default_(A&&... args) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::DecimalCount, n::DecimalSeparator, n::ThousandsSeparator, n::Prefix, n::Suffix, n::ColorCode>;
    static_assert(P::check<A...>());
    using S = std::string;
    return default_(P::get<n::DecimalCount>(2, args...), P::get<n::DecimalSeparator>(S("."), args...), P::get<n::ThousandsSeparator>(S(), args...),
                    P::get<n::Prefix>(S(), args...), P::get<n::Suffix>(S(), args...), P::get<n::ColorCode>(true, args...));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
DefaultCartesianMarker::DefaultCartesianMarker(A&&... args) : DefaultCartesianMarker(TextComponent()) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Label, n::ValueFormatter, n::LabelPosition, n::Indicator, n::IndicatorSize, n::Guideline>;
    static_assert(P::check<A...>());
    *this = DefaultCartesianMarker(TextComponent(P::arg<n::Label>(args...)), P::get<n::ValueFormatter>(ValueFormatter::default_(), args...),
                                   P::get<n::LabelPosition>(LabelPosition::Top, args...), P::get<n::Indicator>(std::function<Component(Color)>(), args...),
                                   P::get<n::IndicatorSize>(16.f, args...), P::get<n::Guideline>(std::optional<LineComponent>(), args...));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
HorizontalLine::HorizontalLine(A&&... args) : HorizontalLine([](const ExtraStore&) { return 0.0; }, LineComponent(Fill::Black)) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Y, n::Line, n::LabelComponent, n::Label, n::HorizontalLabelPosition, n::VerticalLabelPosition,
                                       n::LabelRotationDegrees, n::VerticalAxisPosition>;
    static_assert(P::check<A...>());
    *this = HorizontalLine(std::function<double(const ExtraStore&)>(P::arg<n::Y>(args...)), LineComponent(P::arg<n::Line>(args...)),
                           P::get<n::LabelComponent>(std::optional<TextComponent>(), args...),
                           P::get<n::Label>(std::function<CharSequence(const ExtraStore&)>(), args...),
                           P::get<n::HorizontalLabelPosition>(Position::Horizontal::Start, args...),
                           P::get<n::VerticalLabelPosition>(Position::Vertical::Top, args...), P::get<n::LabelRotationDegrees>(0.f, args...),
                           P::get<n::VerticalAxisPosition>(std::optional<AxisPosition>(), args...));
}
template <class... A>
    requires(::kompoz::detail::anyNamedArgument<A...>)
HorizontalBox::HorizontalBox(A&&... args) : HorizontalBox([](const ExtraStore&) { return kt::Range<double>{0, 0}; }, ShapeComponent()) {
    namespace n = ::kompoz::detail::names;
    using P = ::kompoz::detail::Params<n::Y, n::Box, n::LabelComponent, n::Label, n::HorizontalLabelPosition, n::VerticalLabelPosition,
                                       n::LabelRotationDegrees, n::VerticalAxisPosition>;
    static_assert(P::check<A...>());
    *this = HorizontalBox(std::function<kt::Range<double>(const ExtraStore&)>(P::arg<n::Y>(args...)), ShapeComponent(P::arg<n::Box>(args...)),
                          P::get<n::LabelComponent>(std::optional<TextComponent>(), args...),
                          P::get<n::Label>(std::function<CharSequence(const ExtraStore&)>(), args...),
                          P::get<n::HorizontalLabelPosition>(Position::Horizontal::Start, args...),
                          P::get<n::VerticalLabelPosition>(Position::Vertical::Top, args...), P::get<n::LabelRotationDegrees>(0.f, args...),
                          P::get<n::VerticalAxisPosition>(std::optional<AxisPosition>(), args...));
}

} // namespace kompoz::vico

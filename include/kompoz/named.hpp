#pragma once

// Named arguments, as Kotlin's, and blocks:
//
//   Text("Merhaba", fontSize = 22, color = colors::Red);
//   Column(modifier = Modifier().padding(16), verticalArrangement = Arrangement::spacedBy(8), [=] {
//       Text("İlk");
//   });
//
// A name (kompoz::fontSize, ...) is a constant; `name = value` makes a Named<Tag, V>. A composable
// takes named arguments in any order after its positional ones, each at most once and only the names
// it knows (anything else is a compile error), and a block last. Its block runs in a scope of its
// own: when only what the block read changes, the block alone runs again, so it captures by value
// ([=]), as a Kotlin lambda does; what it captures by reference must outlive the composable.
//
// A composable is a constant of Composable<Impl>: its calls take the call site (a default argument
// can't follow a parameter pack, so there is an overload for each count of arguments) and give it to
// Impl::call(site, args...). <kompoz/blocks.hpp> adds the block form Compose writes:
// Column(modifier = m) { … };

#include "runtime.hpp"

#include <functional>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace kompoz {

template <class Tag, class V>
struct Named {
    V value;
};

template <class Tag>
struct Param {
    template <class V>
    constexpr Named<Tag, std::decay_t<V>> operator=(V&& value) const {
        return {std::forward<V>(value)};
    }
};

namespace detail {

template <class A>
struct NamedTag {
    using type = void;  // not a named argument
};
template <class Tag, class V>
struct NamedTag<Named<Tag, V>> {
    using type = Tag;
};
template <class A>
using TagOf = typename NamedTag<std::remove_cvref_t<A>>::type;
template <class A>
constexpr bool isNamed = !std::is_void_v<TagOf<A>>;
template <class T, class... L>
constexpr bool oneOf = (std::is_same_v<T, L> || ...);
template <class T, class... A>
constexpr int countOf = (int(std::is_same_v<T, TagOf<A>>) + ... + 0);

// A block: a callable given without a name.
template <class A>
constexpr bool isBlock = !isNamed<A> && std::is_invocable_v<std::remove_cvref_t<A>&>;

template <class... A>
constexpr bool lastIsBlock() {
    if constexpr (sizeof...(A) == 0) return false;
    else return isBlock<std::tuple_element_t<sizeof...(A) - 1, std::tuple<A...>>>;
}

// Whether a call starts with a callable given without a name and still has a block after it: a
// Card(onClick, …, block) that can be clicked.
template <class... A>
constexpr bool startsWithClick() {
    if constexpr (sizeof...(A) < 2) return false;
    else return isBlock<std::tuple_element_t<0, std::tuple<A...>>> && lastIsBlock<A...>();
}

// Whether a call's first argument is a T (a composable's other form: DropdownMenuItem(checked, …)).
template <class T, class... A>
constexpr bool startsWith() {
    if constexpr (sizeof...(A) == 0) return false;
    else return std::is_same_v<std::remove_cvref_t<std::tuple_element_t<0, std::tuple<A...>>>, T>;
}

// What a parameter list ends with when its composable takes a block last: one called with Args
// (Scaffold's gets its padding), or with nothing.
template <class... Args>
struct BlockWith {};
using Block = BlockWith<>;
template <class P>
constexpr bool isBlockParam = false;
template <class... Args>
constexpr bool isBlockParam<BlockWith<Args...>> = true;
// Whether a call's last argument is a block of `B`'s: a callable given without a name, taking B's Args.
template <class B, class... A>
constexpr bool endsWithBlockOf = false;
template <class... Args, class... A>
constexpr bool endsWithBlockOf<BlockWith<Args...>, A...> = [] {
    if constexpr (sizeof...(A) == 0) return false;
    else {
        using L = std::tuple_element_t<sizeof...(A) - 1, std::tuple<A...>>;
        return !isNamed<L> && std::is_invocable_v<std::remove_cvref_t<L>&, Args...>;
    }
}();

template <class T, class... L>
constexpr size_t indexOf = [] {
    size_t i = 0;
    bool found = false;
    ((found = found || std::is_same_v<T, L>, i += found ? 0 : 1), ...);
    return i;
}();

// A composable's parameters, in order (Block last if it takes one), as Kotlin's: the arguments given
// without a name fill them in that order, then come named ones in any order, each at most once and
// only names it has, then the block. Anything else is a compile error.
// A std::vector<E> going where a std::vector<U> is taken, each E a U (a subtype's list as its supertype's).
template <class T, class V>
inline constexpr bool covariantList = false;
template <class U, class UA, class E, class EA>
inline constexpr bool covariantList<std::vector<U, UA>, std::vector<E, EA>> = !std::is_same_v<U, E> && std::is_convertible_v<const E&, U>;
template <class... P>
struct Params {
    static constexpr bool takesBlock = (isBlockParam<P> || ...);
    static constexpr size_t count = sizeof...(P) - (takesBlock ? 1 : 0);  // (the block isn't one)
    using BlockParam = std::tuple_element_t<sizeof...(P), std::tuple<void, P...>>;  // (when it takes one: last)

    template <class... A>
    static constexpr bool blockGiven() {
        if constexpr (takesBlock) return endsWithBlockOf<BlockParam, A...>;
        else return false;
    }
    // How many arguments are given without a name (before the first named one).
    template <class... A>
    static constexpr size_t positional() {
        constexpr bool named[] = {isNamed<A>..., true};
        size_t end = sizeof...(A) - (blockGiven<A...>() ? 1 : 0), i = 0;
        while (i < end && !named[i]) ++i;
        return i;
    }
    template <class... A>
    static constexpr bool check() {
        constexpr size_t n = sizeof...(A), named = (size_t(isNamed<A>) + ... + 0), pos = positional<A...>();
        static_assert(pos + named + (blockGiven<A...>() ? 1 : 0) == n,
                      "kompoz: arguments without a name first, then named ones (color = …), then a block");
        static_assert(pos <= count, "kompoz: more arguments without a name than the composable takes");
        static_assert(((!isNamed<A> || oneOf<TagOf<A>, P...>) && ...), "kompoz: a named argument this composable doesn't take");
        static_assert(((!isNamed<A> || countOf<TagOf<A>, A...> == 1) && ...), "kompoz: a named argument given twice");
        static_assert(((!isNamed<A> || indexOf<TagOf<A>, P...> >= pos) && ...), "kompoz: a named argument also given without its name");
        return true;
    }
    // An argument as a T: a list as a list of a supertype too (Kotlin's List<out E>: a List<HorizontalLine> is a List<Decoration>).
    template <class T, class V>
    static constexpr bool convertible = std::is_convertible_v<V, T> || covariantList<T, std::remove_cvref_t<V>>;
    template <class T, class V>
    static T convert(V&& v) {
        if constexpr (std::is_convertible_v<V, T>) return T(std::forward<V>(v));
        else return T(std::begin(v), std::end(v));
    }
    // The argument for `Tag` (by its name, or by its place), as a T; `fallback` if not given.
    template <class Tag, class T, class... A>
    static T get(T fallback, A&&... args) {
        constexpr size_t k = indexOf<Tag, P...>, pos = positional<A...>();
        auto all = std::forward_as_tuple(std::forward<A>(args)...);
        T out = std::move(fallback);
        [&]<size_t... I>(std::index_sequence<I...>) {
            (
                [&] {
                    using Ai = std::tuple_element_t<I, std::tuple<A...>>;
                    if constexpr (std::is_same_v<TagOf<Ai>, Tag>) {
                        static_assert(convertible<T, decltype((std::get<I>(all).value))>,
                                      "kompoz: a named argument of a type this composable can't take");
                        out = convert<T>(std::forward<Ai>(std::get<I>(all)).value);
                    } else if constexpr (I < pos && I == k) {
                        static_assert(convertible<T, Ai>, "kompoz: an argument without a name of a type its place can't take");
                        out = convert<T>(std::forward<Ai>(std::get<I>(all)));
                    }
                }(),
                ...);
        }(std::index_sequence_for<A...>{});
        return out;
    }
    template <class Tag, class... A>
    static constexpr bool given() {
        return countOf<Tag, A...> > 0 || indexOf<Tag, P...> < positional<A...>();
    }
    // Where the argument for `Tag` is: its index among the arguments (by its name, or by its place).
    template <class Tag, class... A>
    static constexpr size_t argIndex() {
        constexpr bool byName[] = {std::is_same_v<TagOf<A>, Tag>..., false};
        for (size_t i = 0; i < sizeof...(A); ++i)
            if (byName[i]) return i;
        return indexOf<Tag, P...>;  // (given by its place: given() says it was)
    }
    // The argument for `Tag`, one the composable needs (onClick, value, ...): as it was given, by its
    // name or by its place.
    template <class Tag, class... A>
    static decltype(auto) arg(A&&... args) {
        static_assert(given<Tag, A...>(), "kompoz: an argument the composable needs is missing");
        constexpr size_t i = argIndex<Tag, A...>();
        using Ai = std::tuple_element_t<i, std::tuple<A...>>;
        auto&& a = std::get<i>(std::forward_as_tuple(std::forward<A>(args)...));
        if constexpr (isNamed<Ai>) return (std::forward<Ai>(a).value);
        else return std::forward<Ai>(a);
    }
    // Whether the call is the form whose first parameter is `Tag`, a T: Tag given by name, or a
    // T given first without one (Icon(painter = p) or Icon(p) for the Painter form).
    template <class Tag, class T, class... A>
    static constexpr bool form() {
        if constexpr (countOf<Tag, A...> > 0) return true;
        else if constexpr (positional<A...>() == 0) return false;
        else return std::is_convertible_v<std::tuple_element_t<0, std::tuple<A...>>, T>;
    }
    // `field` set from the argument for `Tag`, if one was given (an options struct filled so).
    template <class Tag, class T, class... A>
    static void set(T& field, A&&... args) {
        if constexpr (given<Tag, A...>()) field = get<Tag>(T(field), args...);
    }
    // The block given last, in a scope of its own; empty if none was.
    template <class... A>
    static auto block(A&&... args);
    // The block given last as it is, run in its caller's scope (MaterialTheme's content, which
    // C++ callers give capturing by reference): empty if none was.
    template <class... A>
    static Content plainBlock(A&&... args) {
        if constexpr (blockGiven<A...>()) return Content(std::get<sizeof...(A) - 1>(std::forward_as_tuple(std::forward<A>(args)...)));
        else return Content();
    }
};

// Whether a Params lists Tag.
template <class Tag, class Q>
constexpr bool oneOfParams = false;
template <class Tag, class... P>
constexpr bool oneOfParams<Tag, Params<P...>> = oneOf<Tag, P...>;

// f(last, the others…): a call whose last argument (a trailing lambda) isn't one of its Params'.
template <class F, class... A>
decltype(auto) splitLast(F&& f, A&&... args) {
    auto all = std::forward_as_tuple(std::forward<A>(args)...);
    return [&]<size_t... I>(std::index_sequence<I...>) -> decltype(auto) {
        return f(std::get<sizeof...(A) - 1>(std::move(all)), std::get<I>(std::move(all))...);
    }(std::make_index_sequence<sizeof...(A) - 1>{});
}
template <class... A>
constexpr bool lastIsCallable() {
    if constexpr (sizeof...(A) == 0) return false;
    else {
        using L = std::tuple_element_t<sizeof...(A) - 1, std::tuple<A...>>;
        return !isNamed<L> && std::is_invocable_v<std::remove_cvref_t<L>&>;
    }
}
// rememberPagerState(initialPage = 0) { count } and the like: `First` (by name or first) and a
// count, by name or as the trailing lambda.
template <class First, class Count, class R, class Make, class... A>
R rememberWithCount(Make make, CallSite site, A&&... args) {
    if constexpr (lastIsCallable<A...>()) {
        return splitLast([&](auto&& count, auto&&... rest) {
            using P = Params<First>;
            static_assert(P::template check<decltype(rest)...>());
            return make(P::template get<First>(0, rest...), std::function<int()>(count), site);
        }, std::forward<A>(args)...);
    } else {
        using P = Params<First, Count>;
        static_assert(P::template check<A...>());
        return make(P::template get<First>(0, args...), std::function<int()>(P::template arg<Count>(args...)), site);
    }
}

// The block given last, if it was: its content, run in a scope of its own.
Content scopedBlock(Content block);
template <class... A>
Content blockOf(A&&... args) {
    if constexpr (lastIsBlock<A...>()) {
        auto&& last = std::get<sizeof...(A) - 1>(std::forward_as_tuple(std::forward<A>(args)...));
        return scopedBlock(Content(std::forward<decltype(last)>(last)));
    } else {
        return {};
    }
}

// A block called with arguments: each call in a scope of its own, as a plain block's.
template <class... Args>
struct ScopedBlockWith;
template <class... Args>
struct ScopedBlockWith<BlockWith<Args...>> {
    using type = std::function<void(Args...)>;
    template <class F>
    static std::function<void(Args...)> of(F&& f) {
        return [f = std::function<void(Args...)>(std::forward<F>(f))](Args... a) {
            scopedBlock([f, a...] { f(a...); })();
        };
    }
};

template <class... P>
template <class... A>
auto Params<P...>::block(A&&... args) {
    if constexpr (!takesBlock) {
        return Content();
    } else if constexpr (std::is_same_v<BlockParam, Block>) {
        if constexpr (blockGiven<A...>()) return blockOf(std::forward<A>(args)...);
        else return Content();
    } else {
        using Fn = typename ScopedBlockWith<BlockParam>::type;
        if constexpr (blockGiven<A...>())
            return ScopedBlockWith<BlockParam>::of(std::get<sizeof...(A) - 1>(std::forward_as_tuple(std::forward<A>(args)...)));
        else return Fn();
    }
}

// A call made before its block: <kompoz/blocks.hpp>'s Column(…) { … } gives it the block with +.
template <class Impl, class... A>
struct BlockCall {
    CallSite site;
    std::tuple<A&&...> args;
    template <class F>
    decltype(auto) operator+(F&& block) && {
        return std::apply([&](A&&... a) -> decltype(auto) { return Impl::call(site, std::forward<A>(a)..., std::forward<F>(block)); },
                          std::move(args));
    }
};

} // namespace detail

// The names, as Compose's parameters are named (a composable takes those it lists).
namespace detail::names {
struct Modifier {};
struct VerticalArrangement {};
struct HorizontalAlignment {};
struct HorizontalArrangement {};
struct VerticalAlignment {};
struct ContentAlignment {};
struct Color {};
struct FontSize {};
struct FontStyle {};
struct FontWeight {};
struct FontFamily {};
struct LetterSpacing {};
struct TextDecoration {};
struct TextAlign {};
struct LineHeight {};
struct Overflow {};
struct SoftWrap {};
struct MaxLines {};
struct MinLines {};
struct InlineContent {};
struct OnTextLayout {};
struct Style {};
struct AutoSize {};
struct Enabled {};
struct ContainerColor {};
struct ContentColor {};
struct InteractionSource {};
struct Shapes {};
struct ContentPadding {};
struct CheckedContainerColor {};
struct CheckedContentColor {};
struct Tint {};
struct Alignment {};
struct ContentScale {};
struct Alpha {};
struct ColorFilter {};
struct ThumbContent {};
struct OnValueChangeFinished {};
struct SliderColors {};
struct Steps {};
struct ValueFrom {};
struct ValueTo {};
struct ValueRange {};
struct ActiveRangeStart {};
struct ActiveRangeEnd {};
struct Thumb {};
struct Track {};
struct StartThumb {};
struct EndThumb {};
struct RangeTrack {};
struct EndInteractionSource {};
struct OverflowIndicator {};
struct SelectedTabIndex {};
struct Tooltip {};
struct Shadow {};
struct LineHeightStyle {};
struct TextIndent {};
struct FontFeatureSettings {};
struct LineBreak {};
struct DrawStyle {};
struct TextGeometricTransform {};
struct Iterations {};
struct AnimationMode {};
struct RepeatDelayMillis {};
struct InitialDelayMillis {};
struct Velocity {};
struct Spacing {};
struct DurationMillis {};
struct DelayMillis {};
struct Easing {};
struct StartDragImmediately {};
struct OnDragStarted {};
struct OnDragStopped {};
struct MinDurationMs {};
struct MinFractionVisible {};
struct ViewportBounds {};
struct Items {};
struct Matcher {};
struct KeyboardModifiers {};
struct CanPan {};
struct LockRotationOnZoomPan {};
struct TooltipPlacement {};
struct PopupPositionProvider {};
struct Offset {};
struct MaxItemCount {};
struct Threshold {};
struct Elevation {};
struct IsMeasurementApproachInProgress {};
struct ApproachMeasure {};
struct Navigator {};
struct ListPane {};
struct DetailPane {};
struct MainPane {};
struct SupportingPane {};
struct ListPaneWidth {};
struct SupportingPaneWidth {};
struct SpacerSize {};
struct HandleBack {};
struct MaxHorizontalPartitions {};
struct PaneExpansionState {};
struct PaneExpansionDragHandle {};
struct PositionProvider {};
struct CaretSize {};
struct ModeToggleButton {};
struct BackgroundContent {};
struct EnableDismissFromStartToEnd {};
struct EnableDismissFromEndToStart {};
struct ConfirmValueChange {};
struct InputField {};
struct TextFieldState {};
struct OnSearch {};
struct SearchBarState {};
struct Indication {};
struct ReverseScrolling {};
struct EdgePadding {};
struct Button {};
struct SelectedContentColor {};
struct UnselectedContentColor {};
struct ContainerSize {};
struct CheckedContainerSize {};
struct ScrollState {};
struct ExpandedRatio {};
struct LeadingButton {};
struct TrailingButton {};
struct IsPersistent {};
struct ReverseDirection {};
struct ReadOnly {};
struct TextStyle {};
struct Label {};
struct Placeholder {};
struct LeadingIcon {};
struct TrailingIcon {};
struct Prefix {};
struct Suffix {};
struct SupportingText {};
struct IsError {};
struct VisualTransformation {};
struct KeyboardOptions {};
struct KeyboardActions {};
struct SingleLine {};
struct Shape {};
struct TextFieldColors {};
struct LineLimits {};
struct OnSubmit {};
struct InputTransformation {};
struct OutputTransformation {};
struct LabelPosition {};
struct Decorator {};
struct TextObfuscationMode {};
struct TextObfuscationCharacter {};
struct TopBar {};
struct BottomBar {};
struct SnackbarHost {};
struct FloatingActionButton {};
struct FloatingActionButtonPosition {};
struct ContentWindowInsets {};
struct Title {};
struct Subtitle {};
struct NavigationIcon {};
struct Actions {};
struct ExpandedHeight {};
struct CollapsedHeight {};
struct WindowInsets {};
struct ScrolledContainerColor {};
struct NavigationIconContentColor {};
struct TitleContentColor {};
struct ActionIconContentColor {};
struct SubtitleContentColor {};
struct ScrollBehavior {};
struct TitleHorizontalAlignment {};
struct Expanded {};
struct FloatingToolbarColors {};
struct LeadingContent {};
struct HeadlineContent {};
struct OverlineContent {};
struct SupportingContent {};
struct OnLongClick {};
struct TrailingContent {};
struct ShadowElevation {};
struct TonalElevation {};
struct Action {};
struct DismissAction {};
struct ActionOnNewLine {};
struct ActionColor {};
struct ActionContentColor {};
struct DismissActionContentColor {};
struct Header {};
struct State {};
struct CollapsedWidth {};
struct ExpandedWidth {};
struct Arrangement {};
struct Icon {};
struct RailExpanded {};
struct IconPosition {};
struct HideOnCollapse {};
struct Properties {};
struct ConfirmButton {};
struct DismissButton {};
struct Text {};
struct IconContentColor {};
struct TextContentColor {};
struct CheckedLeadingIcon {};
struct OnClick {};
struct SheetState {};
struct SheetContent {};
struct ScaffoldState {};
struct SheetPeekHeight {};
struct SheetContainerColor {};
struct SheetShadowElevation {};
struct SheetDragHandle {};
struct SheetSwipeEnabled {};
struct DrawerContent {};
struct DrawerState {};
struct GesturesEnabled {};
struct Badge {};
struct Selected {};
struct ReverseLayout {};
struct FlingBehavior {};
struct UserScrollEnabled {};
struct OverscrollEffect {};
struct VerticalItemSpacing {};
struct HorizontalItemSpacing {};
struct PageSize {};
struct BeyondViewportPageCount {};
struct PageSpacing {};
struct PageKey {};
struct SnapPosition {};
struct Checked {};
struct Columns {};
struct Rows {};
struct OnCheckedChange {};
struct OnDismissRequest {};
struct OnCloseRequest {};
struct OnAction {};
struct Popup {};
struct IsMinimized {};
struct OnExpandedChange {};
struct OnValueChange {};
struct Value {};
struct ImageVector {};
struct Painter {};
struct Bitmap {};
struct ContentDescription {};
struct Data {};
struct Colors {};
struct Saver {};
struct Key {};
struct ContentType {};
struct ColorScheme {};
struct MotionScheme {};
struct Start {};
struct Top {};
struct End {};
struct Bottom {};
struct Horizontal {};
struct Vertical {};
struct All {};
struct Width {};
struct Height {};
struct X {};
struct Y {};
struct Brush {};
struct Border {};
struct Red {};
struct Green {};
struct Blue {};
struct InitialValue {};
struct TargetValue {};
struct AnimationSpec {};
struct Content {};
struct MergeDescendants {};
struct TopLeft {};
struct MinHeightInLines {};
struct MaxHeightInLines {};
struct ExtraSmall {};
struct Small {};
struct Medium {};
struct Large {};
struct ExtraLarge {};
struct Radius {};
struct Center {};
struct Cap {};
struct Join {};
struct Miter {};
struct PathEffect {};
struct Size {};
struct StartAngle {};
struct SweepAngle {};
struct UseCenter {};
struct CornerRadius {};
struct Pivot {};
struct ClipOp {};
struct Left {};
struct Right {};
struct Points {};
struct PointMode {};
struct CrossfadeMillis {};
struct Visible {};
struct Enter {};
struct Exit {};
struct TargetState {};
struct TransitionSpec {};
struct ContentKey {};
// Data tables (datatable.hpp).
struct BackgroundColor {};
struct OnSort {};
struct Resizable {};
struct SortColumnIndex {};
struct SortAscending {};
struct FrozenColumns {};
struct MatchAnchorWidth {};
struct Step {};
struct Decimals {};
struct Length {};
struct ObscureText {};
struct KeyboardType {};
struct OnComplete {};
struct DecorationBox {};
struct OnToastDismissed {};
struct MaxVisibleToasts {};
struct Swipeable {};
struct RichColors {};
struct DarkTheme {};
struct ShowCloseButton {};
struct ShadowAmbientColor {};
struct ShadowSpotColor {};
struct ContainerPadding {};
struct WidthPolicy {};
struct EnterTransitionDuration {};
struct ExitTransitionDuration {};
struct DismissPause {};
struct SwipeDirections {};
struct IconSlot {};
struct MessageSlot {};
struct ActionSlot {};
struct CloseButton {};
struct ToastBox {};
struct HighlightColor {};
struct ProgressForMaxAlpha {};
struct Highlight {};
struct PlaceholderFadeAnimationSpec {};
struct ContentFadeAnimationSpec {};
struct CustomShimmer {};
struct Gestures {};
struct ClipToBounds {};
struct ZoomSpec {};
struct AutoApplyTransformations {};
struct HardwareShortcutsSpec {};
struct MaxZoomFactor {};
struct MinZoomFactor {};
struct OverzoomEffect {};
struct Maximum {};
struct Minimum {};
struct Factor {};
struct Pan {};
struct ShortcutDetector {};
struct ZoomFactor {};
struct Centroid {};
struct NumOfStars {};
struct SpaceBetween {};
struct IsIndicator {};
struct StepSize {};
struct HideInactiveStars {};
struct PainterEmpty {};
struct PainterFilled {};
struct OnRatingChanged {};
struct CurrentStep {};
struct OnTodo {};
struct OnCurrent {};
struct OnDone {};
struct LeadingLabel {};
struct TrailingLabel {};
struct IsCollapsible {};
struct OverflowAction {};
struct ChevronVisible {};
struct Inactive {};
struct ChevronColors {};
struct Interaction {};
struct ItemContent {};
struct Default_ {};
struct Hovered {};
struct Pressed {};
struct Disabled {};
struct Count {};
struct Controller {};
struct WheelImageBitmap {};
struct DrawOnPosSelected {};
struct DrawDefaultWheelIndicator {};
struct OnColorChanged {};
struct OnColorPickingFinished {};
struct OnStart {};
struct OnFinish {};
struct InitialColor {};
struct PaletteImageBitmap {};
struct PaletteContentScale {};
struct PreviewImagePainter {};
struct BorderRadius {};
struct BorderSize {};
struct BorderColor {};
struct WheelRadius {};
struct WheelColor {};
struct WheelAlpha {};
struct WheelPaint {};
struct TileOddColor {};
struct TileEvenColor {};
struct TileSize {};
struct SelectedColor {};
struct CaptureBackPresses {};
struct AdditionalHttpHeaders {};
struct RequestInterceptor {};
struct WebViewJsBridge {};
struct ConsoleBridge {};
struct ExtraSettings {};
struct BaseUrl {};
struct Encoding {};
struct MimeType {};
struct HistoryUrl {};
struct FileName {};
struct ReadType {};
struct Html {};
struct Script {};
struct Callback {};
struct PostData {};
struct OnCreated {};
struct OnDispose {};
struct FromUser {};
struct Source {};
struct Point {};
struct Hue {};
struct Brightness {};
struct Saturation {};
struct Hsv {};
struct H {};
struct S {};
struct V {};
struct DebounceDuration {};
struct ShimmerBounds {};
struct Theme {};
struct InnerModifier {};
struct ReadOnlyChips {};
struct ChipStyle {};
struct ChipVerticalSpacing {};
struct ChipHorizontalSpacing {};
struct ChipLeadingIcon {};
struct ChipTrailingIcon {};
struct OnChipClick {};
struct OnChipLongClick {};
struct Chips {};
struct CursorColor {};
struct FocusedBorderWidth {};
struct UnfocusedBorderWidth {};
struct DisabledBorderWidth {};
struct FocusedBorderColor {};
struct UnfocusedBorderColor {};
struct DisabledBorderColor {};
struct FocusedTextColor {};
struct UnfocusedTextColor {};
struct DisabledTextColor {};
struct FocusedBackgroundColor {};
struct UnfocusedBackgroundColor {};
struct DisabledBackgroundColor {};
struct HeaderHeight {};
struct RowHeight {};
struct HorizontalPadding {};
struct HeaderBackgroundColor {};
// File dialogs (filekit.hpp).
struct Type {};
struct Mode {};
struct Directory {};
struct DialogSettings {};
struct OnResult {};
struct SuggestedName {};
struct DefaultExtension {};
struct AllowedExtensions {};
// Rich text (richtext.hpp).
struct HistoryLimit {};
// Window's (window.hpp).
struct Undecorated {};
struct Transparent {};
struct Url {};
struct Position {};
struct TextRange {};
// Markdown (markdown.hpp).
struct CodeText {};
struct InlineCodeText {};
struct LinkText {};
struct CodeBackground {};
struct InlineCodeBackground {};
struct DividerColor {};
struct TableText {};
struct TableBackground {};
struct H1 {};
struct H2 {};
struct H3 {};
struct H4 {};
struct H5 {};
struct H6 {};
struct Code {};
struct InlineCode {};
struct Quote {};
struct Paragraph {};
struct Ordered {};
struct Bullet {};
struct TextLink {};
struct Table {};
struct Block {};
struct ListItemTop {};
struct ListItemBottom {};
struct ListIndent {};
struct CodeBlock {};
struct BlockQuote {};
struct BlockQuoteText {};
struct CodeFence {};
struct Heading1 {};
struct Heading2 {};
struct Heading3 {};
struct Heading4 {};
struct Heading5 {};
struct Heading6 {};
struct OrderedList {};
struct UnorderedList {};
struct Image {};
struct HorizontalRule {};
struct Checkbox {};
struct Padding {};
struct Components {};
struct CoalesceWindowMs {};
// widthIn(min = …, max = …), heightIn's.
struct Min {};
struct Max {};
// Trees (tree.hpp).
struct Tree {};
struct TreeState {};
struct SelectionMode {};
struct OnElementClick {};
struct OnElementDoubleClick {};
struct OnSelectionChange {};
struct IndentSize {};
struct Id {};
// Split panes (splitpane.hpp).
struct MinSize {};
struct InitialPositionPercentage {};
struct MoveEnabled {};
struct SplitPaneState {};
// Reorderable lists (reorderable.hpp).
struct ScrollThresholdPadding {};
struct ScrollThreshold {};
struct OnMove {};
struct OnSettle {};
struct AnimateItemModifier {};
struct List {};
struct DragGestureDetector {};
struct LazyListState {};
struct LazyGridState {};
struct LazyStaggeredGridState {};
struct InitialOffsetX {};
struct InitialOffsetY {};
struct TargetOffsetX {};
struct TargetOffsetY {};
struct SharedContentState {};
struct AnimatedVisibilityScope {};
struct BoundsTransform {};
struct RenderInOverlayDuringTransition {};
struct ZIndexInOverlay {};
struct ResizeMode {};
struct Orientation {};
struct Target {};
struct ShouldStartDragAndDrop {};
struct NavController {};
struct StartDestination {};
struct Route {};
struct DeepLinks {};
struct EnterTransition {};
struct ExitTransition {};
struct PopEnterTransition {};
struct PopExitTransition {};
struct OnDoubleClick {};
struct Typography {};
struct Primary {};
struct OnPrimary {};
struct PrimaryContainer {};
struct OnPrimaryContainer {};
struct Background {};
struct OnBackground {};
struct Surface {};
struct OnSurface {};
struct SurfaceContainer {};
struct OnSurfaceVariant {};
struct Outline {};
struct OutlineVariant {};
struct InverseSurface {};
struct InverseOnSurface {};
struct InversePrimary {};
struct SecondaryContainer {};
struct OnSecondaryContainer {};
struct Secondary {};
struct OnSecondary {};
struct Tertiary {};
struct OnTertiary {};
struct OnError {};
struct SurfaceContainerLow {};
struct SurfaceContainerHighest {};
struct TertiaryContainer {};
struct OnTertiaryContainer {};
struct ErrorContainer {};
struct OnErrorContainer {};
struct SurfaceVariant {};
struct SurfaceTint {};
struct Scrim {};
struct SurfaceBright {};
struct SurfaceDim {};
struct SurfaceContainerLowest {};
struct PrimaryFixed {};
struct PrimaryFixedDim {};
struct OnPrimaryFixed {};
struct OnPrimaryFixedVariant {};
struct SecondaryFixed {};
struct SecondaryFixedDim {};
struct OnSecondaryFixed {};
struct OnSecondaryFixedVariant {};
struct TertiaryFixed {};
struct TertiaryFixedDim {};
struct OnTertiaryFixed {};
struct OnTertiaryFixedVariant {};
struct DisplayLarge {};
struct DisplayMedium {};
struct DisplaySmall {};
struct HeadlineLarge {};
struct HeadlineMedium {};
struct HeadlineSmall {};
struct TitleLarge {};
struct TitleMedium {};
struct BodyLarge {};
struct TitleSmall {};
struct BodyMedium {};
struct BodySmall {};
struct LabelLarge {};
struct LabelMedium {};
struct LabelSmall {};
struct NavigationSuiteItems {};
struct HostState {};
struct Progress {};
struct ActionLabel {};
struct WithDismissAction {};
struct Duration {};
struct Role {};
struct Avatar {};
struct StrokeWidth {};
struct TrackColor {};
struct StrokeCap {};
struct GapSize {};
struct LayoutType {};
struct RailHeader {};
struct DrawerHeader {};
struct PrimaryActionContent {};
struct Message {};
struct Snackbar {};
struct Model {};
struct OnState {};
struct Error {};
struct InitialPage {};
struct InitialPageOffsetFraction {};
struct PageCount {};
struct InitialItem {};
struct ItemCount {};
struct PreferredItemWidth {};
struct ItemWidth {};
struct MaxItemWidth {};
struct ItemSpacing {};
struct MinSmallItemWidth {};
struct MaxSmallItemWidth {};
struct Adapter {};
struct IsRefreshing {};
struct OnRefresh {};
struct Indicator {};
struct Span {};
struct Options {};
struct MeasurePolicy {};
struct Thickness {};
struct ZIndex {};
struct MinWidth {};
struct MaxWidth {};
struct MinHeight {};
struct MaxHeight {};
struct Config {};
struct MaxItemsInEachLine {};
struct Row {};
struct Column {};
struct RowSpan {};
struct ColumnSpan {};
struct ScaleX {};
struct ScaleY {};
struct TranslationX {};
struct TranslationY {};
struct RotationX {};
struct RotationY {};
struct RotationZ {};
struct CameraDistance {};
struct TransformOrigin {};
struct Clip {};
struct RenderEffect {};
struct AmbientShadowColor {};
struct SpotShadowColor {};
struct CompositingStrategy {};
struct BlendMode {};
struct VisibleState {};
struct TrackStrokeWidth {};
struct StopSize {};
struct Amplitude {};
struct IndeterminateAmplitude {};
struct Wavelength {};
struct WaveSpeed {};
struct IndicatorColor {};
struct AmbientColor {};
struct SpotColor {};
struct SizeToIntrinsics {};
struct SourceCenter {};
struct MagnifierCenter {};
struct Zoom {};
struct EdgeTreatment {};
struct BlurType {};
struct RadiusX {};
struct RadiusY {};
struct BlurRadiusSpec {};
struct DampingRatio {};
struct Stiffness {};
struct InitialAlpha {};
struct TargetAlpha {};
struct InitialScale {};
struct TargetScale {};
struct NavigationItems {};
struct NavigationSuiteType {};
struct Shortcut {};
struct Placement {};  // (WindowState's)
// (the video player's: videoplayer.hpp)
struct AudioMode {};
struct CacheConfig {};
struct Subtitles {};
struct CurrentTimeMs {};
struct IsPlaying {};
struct DurationMs {};
struct SubtitleTrack {};
struct SubtitlesEnabled {};
struct PlayerState {};
struct Overlay {};
struct Bitrate {};
struct FrameRate {};
struct AudioChannels {};
struct AudioSampleRate {};
struct Uri {};
struct File {};
struct InitializeplayerState {};
struct Artist {};
struct ArtworkUri {};
struct Headers {};
struct StartIndex {};
struct AudioOnly {};
struct FrequencyHz {};
struct GainDb {};
struct Language {};
struct PositionMs {};
struct MaxSize {};
// Vico's charts (vico.hpp).
struct StartAxis {};
struct TopAxis {};
struct EndAxis {};
struct BottomAxis {};
struct LayerPadding {};
struct GetXStep {};
struct Fill {};
struct Margins {};
struct StrokeFill {};
struct StrokeThickness {};
struct Shadows {};
struct LineCount {};
struct Line {};
struct LabelRotationDegrees {};
struct HorizontalLabelPosition {};
struct VerticalLabelPosition {};
struct ValueFormatter {};
struct Tick {};
struct TickLength {};
struct Guideline {};
struct ItemPlacer {};
struct TitleComponent {};
struct TickPosition {};
struct LineDrawingOrder {};
struct TitlePosition {};
struct LineProvider {};
struct PointSpacing {};
struct RangeProvider {};
struct VerticalAxisPosition {};
struct Stroke {};
struct AreaFill {};
struct PointProvider {};
struct Interpolator {};
struct DataLabel {};
struct DataLabelPosition {};
struct DataLabelValueFormatter {};
struct DataLabelRotationDegrees {};
struct ModelProducer {};
struct ChartAreaHeight {};
struct ShiftTopLines {};
struct ShiftExtremeLines {};
struct AddExtremeLabelPadding {};
struct ShiftExtremeLabels {};
struct TopFill {};
struct BottomFill {};
struct SplitY {};
struct DecimalCount {};
struct DecimalSeparator {};
struct ThousandsSeparator {};
struct MinX {};
struct MaxX {};
struct MinY {};
struct MaxY {};
struct Curvature {};
struct DashLength {};
struct GapLength {};
struct Component {};
struct FitStrategy {};
struct Marker {};
struct MarkerVisibilityListener {};
struct Legend {};
struct FadingEdges {};
struct Decorations {};
struct PersistentMarkers {};
struct MarkerController {};
struct IndicatorSize {};
struct ColorCode {};
struct IconSize {};
struct IconLabelSpacing {};
struct RowSpacing {};
struct ColumnSpacing {};
struct Back {};
struct Front {};
struct Base {};
struct TickSize {};
struct LabelComponent {};
struct Box {};
struct StartWidth {};
struct EndWidth {};
struct VisibilityThreshold {};
struct VisibilityEasing {};
struct ConsumeMoveEvents {};
struct Opening {};
struct Closing {};
struct Low {};
struct High {};
struct Body {};
struct TopWick {};
struct BottomWick {};
struct Bullish {};
struct Neutral {};
struct Bearish {};
struct CandleProvider {};
struct MinCandleBodyHeight {};
struct CandleSpacing {};
struct ScaleCandleWicks {};
struct AbsolutelyBullishRelativelyBullish {};
struct AbsolutelyBullishRelativelyNeutral {};
struct AbsolutelyBullishRelativelyBearish {};
struct AbsolutelyNeutralRelativelyBullish {};
struct AbsolutelyNeutralRelativelyNeutral {};
struct AbsolutelyNeutralRelativelyBearish {};
struct AbsolutelyBearishRelativelyBullish {};
struct AbsolutelyBearishRelativelyNeutral {};
struct AbsolutelyBearishRelativelyBearish {};
struct ColumnProvider {};
struct GroupSpacing {};
struct StackKeyProvider {};
struct StackSpacing {};
struct Chart {};
struct TextOverflow {};
} // namespace detail::names
inline namespace args {
inline constexpr Param<detail::names::Modifier> modifier;
inline constexpr Param<detail::names::VerticalArrangement> verticalArrangement;
inline constexpr Param<detail::names::HorizontalAlignment> horizontalAlignment;
inline constexpr Param<detail::names::HorizontalArrangement> horizontalArrangement;
inline constexpr Param<detail::names::VerticalAlignment> verticalAlignment;
inline constexpr Param<detail::names::ContentAlignment> contentAlignment;
inline constexpr Param<detail::names::Color> color;
inline constexpr Param<detail::names::FontSize> fontSize;
inline constexpr Param<detail::names::FontStyle> fontStyle;
inline constexpr Param<detail::names::FontWeight> fontWeight;
inline constexpr Param<detail::names::FontFamily> fontFamily;
inline constexpr Param<detail::names::LetterSpacing> letterSpacing;
inline constexpr Param<detail::names::TextDecoration> textDecoration;
inline constexpr Param<detail::names::TextAlign> textAlign;
inline constexpr Param<detail::names::LineHeight> lineHeight;
inline constexpr Param<detail::names::Overflow> overflow;
inline constexpr Param<detail::names::SoftWrap> softWrap;
inline constexpr Param<detail::names::MaxLines> maxLines;
inline constexpr Param<detail::names::MinLines> minLines;
inline constexpr Param<detail::names::InlineContent> inlineContent;
inline constexpr Param<detail::names::OnTextLayout> onTextLayout;
inline constexpr Param<detail::names::Style> style;
inline constexpr Param<detail::names::AutoSize> autoSize;
inline constexpr Param<detail::names::Enabled> enabled;
inline constexpr Param<detail::names::ContainerColor> containerColor;
inline constexpr Param<detail::names::ContentColor> contentColor;
inline constexpr Param<detail::names::InteractionSource> interactionSource;
inline constexpr Param<detail::names::Shapes> shapes;
inline constexpr Param<detail::names::ContentPadding> contentPadding;
inline constexpr Param<detail::names::CheckedContainerColor> checkedContainerColor;
inline constexpr Param<detail::names::CheckedContentColor> checkedContentColor;
inline constexpr Param<detail::names::Tint> tint;
inline constexpr Param<detail::names::Alignment> alignment;
inline constexpr Param<detail::names::ContentScale> contentScale;
inline constexpr Param<detail::names::Alpha> alpha;
inline constexpr Param<detail::names::ColorFilter> colorFilter;
inline constexpr Param<detail::names::ThumbContent> thumbContent;
inline constexpr Param<detail::names::OnValueChangeFinished> onValueChangeFinished;
inline constexpr Param<detail::names::SliderColors> sliderColors;
inline constexpr Param<detail::names::Steps> steps;
inline constexpr Param<detail::names::ValueFrom> valueFrom;
inline constexpr Param<detail::names::ValueTo> valueTo;
inline constexpr Param<detail::names::ValueRange> valueRange;
inline constexpr Param<detail::names::ActiveRangeStart> activeRangeStart;
inline constexpr Param<detail::names::ActiveRangeEnd> activeRangeEnd;
inline constexpr Param<detail::names::OverflowIndicator> overflowIndicator;
inline constexpr Param<detail::names::ExpandedRatio> expandedRatio;
inline constexpr Param<detail::names::LeadingButton> leadingButton;
inline constexpr Param<detail::names::TrailingButton> trailingButton;
inline constexpr Param<detail::names::IsPersistent> isPersistent;
inline constexpr Param<detail::names::SelectedTabIndex> selectedTabIndex;
inline constexpr Param<detail::names::Tooltip> tooltip;
inline constexpr Param<detail::names::Shadow> shadow;
inline constexpr Param<detail::names::LineHeightStyle> lineHeightStyle;
inline constexpr Param<detail::names::TextIndent> textIndent;
inline constexpr Param<detail::names::FontFeatureSettings> fontFeatureSettings;
inline constexpr Param<detail::names::LineBreak> lineBreak;
inline constexpr Param<detail::names::DrawStyle> drawStyle;
inline constexpr Param<detail::names::TextGeometricTransform> textGeometricTransform;
inline constexpr Param<detail::names::Iterations> iterations;
inline constexpr Param<detail::names::AnimationMode> animationMode;
inline constexpr Param<detail::names::RepeatDelayMillis> repeatDelayMillis;
inline constexpr Param<detail::names::InitialDelayMillis> initialDelayMillis;
inline constexpr Param<detail::names::Velocity> velocity;
inline constexpr Param<detail::names::Spacing> spacing;
inline constexpr Param<detail::names::DurationMillis> durationMillis;
inline constexpr Param<detail::names::DelayMillis> delayMillis;
inline constexpr Param<detail::names::Easing> easing;
inline constexpr Param<detail::names::StartDragImmediately> startDragImmediately;
inline constexpr Param<detail::names::OnDragStarted> onDragStarted;
inline constexpr Param<detail::names::OnDragStopped> onDragStopped;
inline constexpr Param<detail::names::MinDurationMs> minDurationMs;
inline constexpr Param<detail::names::MinFractionVisible> minFractionVisible;
inline constexpr Param<detail::names::ViewportBounds> viewportBounds;
inline constexpr Param<detail::names::Matcher> matcher;
inline constexpr Param<detail::names::KeyboardModifiers> keyboardModifiers;
inline constexpr Param<detail::names::CanPan> canPan;
inline constexpr Param<detail::names::LockRotationOnZoomPan> lockRotationOnZoomPan;
inline constexpr Param<detail::names::TooltipPlacement> tooltipPlacement;
inline constexpr Param<detail::names::PopupPositionProvider> popupPositionProvider;
inline constexpr Param<detail::names::Offset> offset;
inline constexpr Param<detail::names::MaxItemCount> maxItemCount;
inline constexpr Param<detail::names::Threshold> threshold;
inline constexpr Param<detail::names::Elevation> elevation;
inline constexpr Param<detail::names::IsMeasurementApproachInProgress> isMeasurementApproachInProgress;
inline constexpr Param<detail::names::ApproachMeasure> approachMeasure;
inline constexpr Param<detail::names::Navigator> navigator;
inline constexpr Param<detail::names::ListPane> listPane;
inline constexpr Param<detail::names::DetailPane> detailPane;
inline constexpr Param<detail::names::MainPane> mainPane;
inline constexpr Param<detail::names::SupportingPane> supportingPane;
inline constexpr Param<detail::names::ListPaneWidth> listPaneWidth;
inline constexpr Param<detail::names::SupportingPaneWidth> supportingPaneWidth;
inline constexpr Param<detail::names::SpacerSize> spacerSize;
inline constexpr Param<detail::names::HandleBack> handleBack;
inline constexpr Param<detail::names::MaxHorizontalPartitions> maxHorizontalPartitions;
inline constexpr Param<detail::names::PaneExpansionState> paneExpansionState;
inline constexpr Param<detail::names::PaneExpansionDragHandle> paneExpansionDragHandle;
inline constexpr Param<detail::names::PositionProvider> positionProvider;
inline constexpr Param<detail::names::CaretSize> caretSize;
inline constexpr Param<detail::names::ModeToggleButton> modeToggleButton;
inline constexpr Param<detail::names::BackgroundContent> backgroundContent;
inline constexpr Param<detail::names::EnableDismissFromStartToEnd> enableDismissFromStartToEnd;
inline constexpr Param<detail::names::EnableDismissFromEndToStart> enableDismissFromEndToStart;
inline constexpr Param<detail::names::ConfirmValueChange> confirmValueChange;
inline constexpr Param<detail::names::InputField> inputField;
inline constexpr Param<detail::names::TextFieldState> textFieldState;
inline constexpr Param<detail::names::OnSearch> onSearch;
inline constexpr Param<detail::names::SearchBarState> searchBarState;
inline constexpr Param<detail::names::Indication> indication;
inline constexpr Param<detail::names::ReverseScrolling> reverseScrolling;
inline constexpr Param<detail::names::EdgePadding> edgePadding;
inline constexpr Param<detail::names::Button> button;
inline constexpr Param<detail::names::SelectedContentColor> selectedContentColor;
inline constexpr Param<detail::names::UnselectedContentColor> unselectedContentColor;
inline constexpr Param<detail::names::ContainerSize> containerSize;
inline constexpr Param<detail::names::CheckedContainerSize> checkedContainerSize;
inline constexpr Param<detail::names::ScrollState> scrollState;
inline constexpr Param<detail::names::Thumb> thumb;
inline constexpr Param<detail::names::Track> track;
inline constexpr Param<detail::names::StartThumb> startThumb;
inline constexpr Param<detail::names::EndThumb> endThumb;
inline constexpr Param<detail::names::RangeTrack> rangeTrack;
inline constexpr Param<detail::names::EndInteractionSource> endInteractionSource;
inline constexpr Param<detail::names::ReverseDirection> reverseDirection;
inline constexpr Param<detail::names::ReadOnly> readOnly;
inline constexpr Param<detail::names::TextStyle> textStyle;
inline constexpr Param<detail::names::Label> label;
inline constexpr Param<detail::names::Placeholder> placeholder;
inline constexpr Param<detail::names::LeadingIcon> leadingIcon;
inline constexpr Param<detail::names::TrailingIcon> trailingIcon;
inline constexpr Param<detail::names::Prefix> prefix;
inline constexpr Param<detail::names::Suffix> suffix;
inline constexpr Param<detail::names::SupportingText> supportingText;
inline constexpr Param<detail::names::IsError> isError;
inline constexpr Param<detail::names::VisualTransformation> visualTransformation;
inline constexpr Param<detail::names::KeyboardOptions> keyboardOptions;
inline constexpr Param<detail::names::KeyboardActions> keyboardActions;
inline constexpr Param<detail::names::SingleLine> singleLine;
inline constexpr Param<detail::names::Shape> shape;
inline constexpr Param<detail::names::TextFieldColors> textFieldColors;
inline constexpr Param<detail::names::LineLimits> lineLimits;
inline constexpr Param<detail::names::OnSubmit> onSubmit;
inline constexpr Param<detail::names::InputTransformation> inputTransformation;
inline constexpr Param<detail::names::OutputTransformation> outputTransformation;
inline constexpr Param<detail::names::LabelPosition> labelPosition;
inline constexpr Param<detail::names::Decorator> decorator;
inline constexpr Param<detail::names::TextObfuscationMode> textObfuscationMode;
inline constexpr Param<detail::names::TextObfuscationCharacter> textObfuscationCharacter;
inline constexpr Param<detail::names::TopBar> topBar;
inline constexpr Param<detail::names::BottomBar> bottomBar;
inline constexpr Param<detail::names::SnackbarHost> snackbarHost;
inline constexpr Param<detail::names::FloatingActionButton> floatingActionButton;
inline constexpr Param<detail::names::FloatingActionButtonPosition> floatingActionButtonPosition;
inline constexpr Param<detail::names::ContentWindowInsets> contentWindowInsets;
inline constexpr Param<detail::names::Title> title;
inline constexpr Param<detail::names::Subtitle> subtitle;
inline constexpr Param<detail::names::NavigationIcon> navigationIcon;
inline constexpr Param<detail::names::Actions> actions;
inline constexpr Param<detail::names::ExpandedHeight> expandedHeight;
inline constexpr Param<detail::names::CollapsedHeight> collapsedHeight;
inline constexpr Param<detail::names::WindowInsets> windowInsets;
inline constexpr Param<detail::names::ScrolledContainerColor> scrolledContainerColor;
inline constexpr Param<detail::names::NavigationIconContentColor> navigationIconContentColor;
inline constexpr Param<detail::names::TitleContentColor> titleContentColor;
inline constexpr Param<detail::names::ActionIconContentColor> actionIconContentColor;
inline constexpr Param<detail::names::SubtitleContentColor> subtitleContentColor;
inline constexpr Param<detail::names::ScrollBehavior> scrollBehavior;
inline constexpr Param<detail::names::TitleHorizontalAlignment> titleHorizontalAlignment;
inline constexpr Param<detail::names::Expanded> expanded;
inline constexpr Param<detail::names::FloatingToolbarColors> floatingToolbarColors;
inline constexpr Param<detail::names::LeadingContent> leadingContent;
inline constexpr Param<detail::names::TrailingContent> trailingContent;
inline constexpr Param<detail::names::ShadowElevation> shadowElevation;
inline constexpr Param<detail::names::TonalElevation> tonalElevation;
inline constexpr Param<detail::names::Action> action;
inline constexpr Param<detail::names::DismissAction> dismissAction;
inline constexpr Param<detail::names::ActionOnNewLine> actionOnNewLine;
inline constexpr Param<detail::names::ActionColor> actionColor;
inline constexpr Param<detail::names::ActionContentColor> actionContentColor;
inline constexpr Param<detail::names::DismissActionContentColor> dismissActionContentColor;
inline constexpr Param<detail::names::Header> header;
inline constexpr Param<detail::names::State> state;
inline constexpr Param<detail::names::CollapsedWidth> collapsedWidth;
inline constexpr Param<detail::names::ExpandedWidth> expandedWidth;
inline constexpr Param<detail::names::Arrangement> arrangement;
inline constexpr Param<detail::names::Icon> icon;
inline constexpr Param<detail::names::RailExpanded> railExpanded;
inline constexpr Param<detail::names::IconPosition> iconPosition;
inline constexpr Param<detail::names::HideOnCollapse> hideOnCollapse;
inline constexpr Param<detail::names::Properties> properties;
inline constexpr Param<detail::names::ConfirmButton> confirmButton;
inline constexpr Param<detail::names::DismissButton> dismissButton;
inline constexpr Param<detail::names::Text> text;
inline constexpr Param<detail::names::IconContentColor> iconContentColor;
inline constexpr Param<detail::names::TextContentColor> textContentColor;
inline constexpr Param<detail::names::CheckedLeadingIcon> checkedLeadingIcon;
inline constexpr Param<detail::names::OnClick> onClick;
inline constexpr Param<detail::names::SheetState> sheetState;
inline constexpr Param<detail::names::SheetContent> sheetContent;
inline constexpr Param<detail::names::ScaffoldState> scaffoldState;
inline constexpr Param<detail::names::SheetPeekHeight> sheetPeekHeight;
inline constexpr Param<detail::names::SheetContainerColor> sheetContainerColor;
inline constexpr Param<detail::names::SheetShadowElevation> sheetShadowElevation;
inline constexpr Param<detail::names::SheetDragHandle> sheetDragHandle;
inline constexpr Param<detail::names::SheetSwipeEnabled> sheetSwipeEnabled;
inline constexpr Param<detail::names::DrawerContent> drawerContent;
inline constexpr Param<detail::names::DrawerState> drawerState;
inline constexpr Param<detail::names::GesturesEnabled> gesturesEnabled;
inline constexpr Param<detail::names::Badge> badge;
inline constexpr Param<detail::names::Selected> selected;
inline constexpr Param<detail::names::ReverseLayout> reverseLayout;
inline constexpr Param<detail::names::FlingBehavior> flingBehavior;
inline constexpr Param<detail::names::UserScrollEnabled> userScrollEnabled;
inline constexpr Param<detail::names::OverscrollEffect> overscrollEffect;
inline constexpr Param<detail::names::VerticalItemSpacing> verticalItemSpacing;
inline constexpr Param<detail::names::HorizontalItemSpacing> horizontalItemSpacing;
inline constexpr Param<detail::names::PageSize> pageSize;
inline constexpr Param<detail::names::BeyondViewportPageCount> beyondViewportPageCount;
inline constexpr Param<detail::names::PageSpacing> pageSpacing;
inline constexpr Param<detail::names::PageKey> pageKey;
inline constexpr Param<detail::names::SnapPosition> snapPosition;
inline constexpr Param<detail::names::HeadlineContent> headlineContent;
inline constexpr Param<detail::names::OverlineContent> overlineContent;
inline constexpr Param<detail::names::SupportingContent> supportingContent;
inline constexpr Param<detail::names::OnLongClick> onLongClick;
inline constexpr Param<detail::names::Checked> checked;
inline constexpr Param<detail::names::Columns> columns;
inline constexpr Param<detail::names::Rows> rows;
inline constexpr Param<detail::names::OnCheckedChange> onCheckedChange;
inline constexpr Param<detail::names::OnDismissRequest> onDismissRequest;
inline constexpr Param<detail::names::OnCloseRequest> onCloseRequest;
inline constexpr Param<detail::names::OnAction> onAction;  // (Tray's: its icon clicked)
inline constexpr Param<detail::names::IsMinimized> isMinimized;
inline constexpr Param<detail::names::OnExpandedChange> onExpandedChange;
inline constexpr Param<detail::names::OnValueChange> onValueChange;
inline constexpr Param<detail::names::Value> value;
inline constexpr Param<detail::names::ImageVector> imageVector;
inline constexpr Param<detail::names::Painter> painter;
inline constexpr Param<detail::names::Bitmap> bitmap;
inline constexpr Param<detail::names::ContentDescription> contentDescription;
inline constexpr Param<detail::names::Data> data;
inline constexpr Param<detail::names::VisibleState> visibleState;
inline constexpr Param<detail::names::TrackStrokeWidth> trackStrokeWidth;
inline constexpr Param<detail::names::StopSize> stopSize;
inline constexpr Param<detail::names::Amplitude> amplitude;
inline constexpr Param<detail::names::IndeterminateAmplitude> indeterminateAmplitude;
inline constexpr Param<detail::names::Wavelength> wavelength;
inline constexpr Param<detail::names::WaveSpeed> waveSpeed;
inline constexpr Param<detail::names::IndicatorColor> indicatorColor;
inline constexpr Param<detail::names::AmbientColor> ambientColor;
inline constexpr Param<detail::names::SpotColor> spotColor;
inline constexpr Param<detail::names::SizeToIntrinsics> sizeToIntrinsics;
inline constexpr Param<detail::names::SourceCenter> sourceCenter;
inline constexpr Param<detail::names::MagnifierCenter> magnifierCenter;
inline constexpr Param<detail::names::Zoom> zoom;
inline constexpr Param<detail::names::EdgeTreatment> edgeTreatment;
inline constexpr Param<detail::names::BlurType> blurType;
inline constexpr Param<detail::names::RadiusX> radiusX;
inline constexpr Param<detail::names::RadiusY> radiusY;
inline constexpr Param<detail::names::BlurRadiusSpec> blurRadiusSpec;
inline constexpr Param<detail::names::DampingRatio> dampingRatio;
inline constexpr Param<detail::names::Stiffness> stiffness;
inline constexpr Param<detail::names::InitialAlpha> initialAlpha;
inline constexpr Param<detail::names::TargetAlpha> targetAlpha;
inline constexpr Param<detail::names::InitialScale> initialScale;
inline constexpr Param<detail::names::TargetScale> targetScale;
inline constexpr Param<detail::names::NavigationItems> navigationItems;
inline constexpr Param<detail::names::Shortcut> shortcut;
// Reorderable lists (reorderable.hpp).
inline constexpr Param<detail::names::ScrollThresholdPadding> scrollThresholdPadding;
inline constexpr Param<detail::names::ScrollThreshold> scrollThreshold;
inline constexpr Param<detail::names::OnMove> onMove;
inline constexpr Param<detail::names::OnSettle> onSettle;
inline constexpr Param<detail::names::AnimateItemModifier> animateItemModifier;
inline constexpr Param<detail::names::DragGestureDetector> dragGestureDetector;
inline constexpr Param<detail::names::LazyListState> lazyListState;
inline constexpr Param<detail::names::LazyGridState> lazyGridState;
inline constexpr Param<detail::names::LazyStaggeredGridState> lazyStaggeredGridState;
// Data tables (datatable.hpp).
inline constexpr Param<detail::names::BackgroundColor> backgroundColor;
inline constexpr Param<detail::names::OnSort> onSort;
inline constexpr Param<detail::names::Resizable> resizable;
inline constexpr Param<detail::names::SortColumnIndex> sortColumnIndex;
inline constexpr Param<detail::names::SortAscending> sortAscending;
inline constexpr Param<detail::names::FrozenColumns> frozenColumns;
inline constexpr Param<detail::names::MatchAnchorWidth> matchAnchorWidth;
inline constexpr Param<detail::names::Decimals> decimals;
// (OtpField's)
inline constexpr Param<detail::names::ObscureText> obscureText;
inline constexpr Param<detail::names::KeyboardType> keyboardType;
inline constexpr Param<detail::names::OnComplete> onComplete;
// (ChipTextField's, and ChipTextFieldDefaults.chipStyle's)
inline constexpr Param<detail::names::DecorationBox> decorationBox;
// (Toaster's, rememberToasterState's)
inline constexpr Param<detail::names::OnToastDismissed> onToastDismissed;
inline constexpr Param<detail::names::MaxVisibleToasts> maxVisibleToasts;
inline constexpr Param<detail::names::Swipeable> swipeable;
inline constexpr Param<detail::names::RichColors> richColors;
inline constexpr Param<detail::names::DarkTheme> darkTheme;
inline constexpr Param<detail::names::ShowCloseButton> showCloseButton;
inline constexpr Param<detail::names::ShadowAmbientColor> shadowAmbientColor;
inline constexpr Param<detail::names::ShadowSpotColor> shadowSpotColor;
inline constexpr Param<detail::names::ContainerPadding> containerPadding;
inline constexpr Param<detail::names::WidthPolicy> widthPolicy;
inline constexpr Param<detail::names::EnterTransitionDuration> enterTransitionDuration;
inline constexpr Param<detail::names::ExitTransitionDuration> exitTransitionDuration;
inline constexpr Param<detail::names::DismissPause> dismissPause;
inline constexpr Param<detail::names::SwipeDirections> swipeDirections;
inline constexpr Param<detail::names::IconSlot> iconSlot;
inline constexpr Param<detail::names::MessageSlot> messageSlot;
inline constexpr Param<detail::names::ActionSlot> actionSlot;
inline constexpr Param<detail::names::CloseButton> closeButton;
inline constexpr Param<detail::names::ToastBox> toastBox;
// (placeholder's, PlaceholderHighlight's, shimmer's and rememberShimmer's)
inline constexpr Param<detail::names::HighlightColor> highlightColor;
inline constexpr Param<detail::names::ProgressForMaxAlpha> progressForMaxAlpha;
inline constexpr Param<detail::names::Highlight> highlight;
inline constexpr Param<detail::names::PlaceholderFadeAnimationSpec> placeholderFadeAnimationSpec;
inline constexpr Param<detail::names::ContentFadeAnimationSpec> contentFadeAnimationSpec;
inline constexpr Param<detail::names::CustomShimmer> customShimmer;
inline constexpr Param<detail::names::ShimmerBounds> shimmerBounds;
inline constexpr Param<detail::names::InnerModifier> innerModifier;
// (zoomable's, rememberZoomableState's, ZoomSpec's, ZoomLimit's, EnabledZoomGestures', HardwareShortcutsSpec's,
// ZoomableState's zoomTo/zoomBy/panBy, DoubleClickToZoomListener.cycle's)
inline constexpr Param<detail::names::Gestures> gestures;
inline constexpr Param<detail::names::ClipToBounds> clipToBounds;
inline constexpr Param<detail::names::ZoomSpec> zoomSpec;
inline constexpr Param<detail::names::AutoApplyTransformations> autoApplyTransformations;
inline constexpr Param<detail::names::HardwareShortcutsSpec> hardwareShortcutsSpec;
inline constexpr Param<detail::names::MaxZoomFactor> maxZoomFactor;
inline constexpr Param<detail::names::MinZoomFactor> minZoomFactor;
inline constexpr Param<detail::names::OverzoomEffect> overzoomEffect;
inline constexpr Param<detail::names::Maximum> maximum;
inline constexpr Param<detail::names::Minimum> minimum;
inline constexpr Param<detail::names::Factor> factor;
inline constexpr Param<detail::names::Pan> pan;
inline constexpr Param<detail::names::ShortcutDetector> shortcutDetector;
inline constexpr Param<detail::names::ZoomFactor> zoomFactor;
inline constexpr Param<detail::names::Centroid> centroid;
// (RatingBar's)
inline constexpr Param<detail::names::NumOfStars> numOfStars;
inline constexpr Param<detail::names::SpaceBetween> spaceBetween;
inline constexpr Param<detail::names::IsIndicator> isIndicator;
inline constexpr Param<detail::names::StepSize> stepSize;
inline constexpr Param<detail::names::HideInactiveStars> hideInactiveStars;
inline constexpr Param<detail::names::PainterEmpty> painterEmpty;
inline constexpr Param<detail::names::PainterFilled> painterFilled;
inline constexpr Param<detail::names::OnRatingChanged> onRatingChanged;
// (KotStep's, its scope's step, StepStyles.default's and LineStyles.default's)
inline constexpr Param<detail::names::CurrentStep> currentStep;
inline constexpr Param<detail::names::OnTodo> onTodo;
inline constexpr Param<detail::names::OnCurrent> onCurrent;
inline constexpr Param<detail::names::OnDone> onDone;
inline constexpr Param<detail::names::LeadingLabel> leadingLabel;
inline constexpr Param<detail::names::TrailingLabel> trailingLabel;
inline constexpr Param<detail::names::IsCollapsible> isCollapsible;
// (BreadcrumbBar's, its items', OverflowRowScope.items')
inline constexpr Param<detail::names::OverflowAction> overflowAction;
inline constexpr Param<detail::names::ChevronVisible> chevronVisible;
inline constexpr Param<detail::names::Inactive> inactive;
inline constexpr Param<detail::names::ChevronColors> chevronColors;
inline constexpr Param<detail::names::Interaction> interaction;
inline constexpr Param<detail::names::ItemContent> itemContent;
// (the color pickers', sliders' and AlphaTile's)
inline constexpr Param<detail::names::Controller> controller;
inline constexpr Param<detail::names::WheelImageBitmap> wheelImageBitmap;
inline constexpr Param<detail::names::DrawOnPosSelected> drawOnPosSelected;
inline constexpr Param<detail::names::DrawDefaultWheelIndicator> drawDefaultWheelIndicator;
inline constexpr Param<detail::names::OnColorChanged> onColorChanged;
inline constexpr Param<detail::names::OnColorPickingFinished> onColorPickingFinished;
inline constexpr Param<detail::names::OnStart> onStart;
inline constexpr Param<detail::names::OnFinish> onFinish;
inline constexpr Param<detail::names::InitialColor> initialColor;
inline constexpr Param<detail::names::PaletteImageBitmap> paletteImageBitmap;
inline constexpr Param<detail::names::PaletteContentScale> paletteContentScale;
inline constexpr Param<detail::names::PreviewImagePainter> previewImagePainter;
inline constexpr Param<detail::names::BorderRadius> borderRadius;
inline constexpr Param<detail::names::BorderSize> borderSize;
inline constexpr Param<detail::names::BorderColor> borderColor;
inline constexpr Param<detail::names::WheelRadius> wheelRadius;
inline constexpr Param<detail::names::WheelColor> wheelColor;
inline constexpr Param<detail::names::WheelAlpha> wheelAlpha;
inline constexpr Param<detail::names::WheelPaint> wheelPaint;
inline constexpr Param<detail::names::TileOddColor> tileOddColor;
inline constexpr Param<detail::names::TileEvenColor> tileEvenColor;
inline constexpr Param<detail::names::TileSize> tileSize;
inline constexpr Param<detail::names::SelectedColor> selectedColor;
// (WebView's)
inline constexpr Param<detail::names::CaptureBackPresses> captureBackPresses;
inline constexpr Param<detail::names::OnCreated> onCreated;
inline constexpr Param<detail::names::OnDispose> onDispose;
inline constexpr Param<detail::names::FromUser> fromUser;
inline constexpr Param<detail::names::Hsv> hsv;
inline constexpr Param<detail::names::DebounceDuration> debounceDuration;
inline constexpr Param<detail::names::ReadOnlyChips> readOnlyChips;
inline constexpr Param<detail::names::ChipStyle> chipStyle;
inline constexpr Param<detail::names::ChipVerticalSpacing> chipVerticalSpacing;
inline constexpr Param<detail::names::ChipHorizontalSpacing> chipHorizontalSpacing;
inline constexpr Param<detail::names::ChipLeadingIcon> chipLeadingIcon;
inline constexpr Param<detail::names::ChipTrailingIcon> chipTrailingIcon;
inline constexpr Param<detail::names::OnChipClick> onChipClick;
inline constexpr Param<detail::names::OnChipLongClick> onChipLongClick;
inline constexpr Param<detail::names::Chips> chips;
inline constexpr Param<detail::names::CursorColor> cursorColor;
inline constexpr Param<detail::names::FocusedBorderWidth> focusedBorderWidth;
inline constexpr Param<detail::names::UnfocusedBorderWidth> unfocusedBorderWidth;
inline constexpr Param<detail::names::DisabledBorderWidth> disabledBorderWidth;
inline constexpr Param<detail::names::FocusedBorderColor> focusedBorderColor;
inline constexpr Param<detail::names::UnfocusedBorderColor> unfocusedBorderColor;
inline constexpr Param<detail::names::DisabledBorderColor> disabledBorderColor;
inline constexpr Param<detail::names::FocusedTextColor> focusedTextColor;
inline constexpr Param<detail::names::UnfocusedTextColor> unfocusedTextColor;
inline constexpr Param<detail::names::DisabledTextColor> disabledTextColor;
inline constexpr Param<detail::names::FocusedBackgroundColor> focusedBackgroundColor;
inline constexpr Param<detail::names::UnfocusedBackgroundColor> unfocusedBackgroundColor;
inline constexpr Param<detail::names::DisabledBackgroundColor> disabledBackgroundColor;
inline constexpr Param<detail::names::HeaderHeight> headerHeight;
inline constexpr Param<detail::names::RowHeight> rowHeight;
inline constexpr Param<detail::names::HorizontalPadding> horizontalPadding;
inline constexpr Param<detail::names::DialogSettings> dialogSettings;
inline constexpr Param<detail::names::OnResult> onResult;
inline constexpr Param<detail::names::SuggestedName> suggestedName;
inline constexpr Param<detail::names::DefaultExtension> defaultExtension;
inline constexpr Param<detail::names::AllowedExtensions> allowedExtensions;
inline constexpr Param<detail::names::HistoryLimit> historyLimit;
inline constexpr Param<detail::names::Undecorated> undecorated;
inline constexpr Param<detail::names::Transparent> transparent;
inline constexpr Param<detail::names::Url> url;
inline constexpr Param<detail::names::Position> position;
inline constexpr Param<detail::names::TextRange> textRange;
inline constexpr Param<detail::names::CoalesceWindowMs> coalesceWindowMs;
inline constexpr Param<detail::names::HeaderBackgroundColor> headerBackgroundColor;
// Trees (tree.hpp).
inline constexpr Param<detail::names::TreeState> treeState;
inline constexpr Param<detail::names::SelectionMode> selectionMode;
inline constexpr Param<detail::names::OnElementClick> onElementClick;
inline constexpr Param<detail::names::OnElementDoubleClick> onElementDoubleClick;
inline constexpr Param<detail::names::OnSelectionChange> onSelectionChange;
inline constexpr Param<detail::names::IndentSize> indentSize;
// Split panes (splitpane.hpp).
inline constexpr Param<detail::names::MinSize> minSize;
inline constexpr Param<detail::names::InitialPositionPercentage> initialPositionPercentage;
inline constexpr Param<detail::names::MoveEnabled> moveEnabled;
inline constexpr Param<detail::names::SplitPaneState> splitPaneState;
} // namespace args
// The names as kompozc writes them (arg::colors = …): all of args', and those that are something
// else of Kompoz's too (colors: the colors' namespace).
namespace arg {
using namespace args;
// (names too common to take from you: BreadcrumbBarDefaults' colors (default = …: C++'s keyword, default_ here),
// OverflowRowScope.items' count)
inline constexpr Param<detail::names::Default_> default_;
inline constexpr Param<detail::names::Hovered> hovered;
// (WebView's state and navigator's)
inline constexpr Param<detail::names::AdditionalHttpHeaders> additionalHttpHeaders;
inline constexpr Param<detail::names::ExtraSettings> extraSettings;
inline constexpr Param<detail::names::BaseUrl> baseUrl;
inline constexpr Param<detail::names::Encoding> encoding;
inline constexpr Param<detail::names::MimeType> mimeType;
inline constexpr Param<detail::names::HistoryUrl> historyUrl;
inline constexpr Param<detail::names::FileName> fileName;
inline constexpr Param<detail::names::ReadType> readType;
inline constexpr Param<detail::names::Html> html;
inline constexpr Param<detail::names::Script> script;
inline constexpr Param<detail::names::Callback> callback;
inline constexpr Param<detail::names::PostData> postData;
inline constexpr Param<detail::names::RequestInterceptor> requestInterceptor;
inline constexpr Param<detail::names::WebViewJsBridge> webViewJsBridge;
inline constexpr Param<detail::names::ConsoleBridge> consoleBridge;
inline constexpr Param<detail::names::Pressed> pressed;
inline constexpr Param<detail::names::Disabled> disabled;
inline constexpr Param<detail::names::Count> count;
// (a ColorPickerController's: selectByCoordinate(point = …), selectByHsv(h = …, s = …, v = …), setHue(hue = …, source = …), …)
inline constexpr Param<detail::names::Source> source;
inline constexpr Param<detail::names::Point> point;
inline constexpr Param<detail::names::Hue> hue;
inline constexpr Param<detail::names::Brightness> brightness;
inline constexpr Param<detail::names::Saturation> saturation;
inline constexpr Param<detail::names::H> h;
inline constexpr Param<detail::names::S> s;
inline constexpr Param<detail::names::V> v;
inline constexpr Param<detail::names::Colors> colors;
inline constexpr Param<detail::names::Saver> saver;
// (kompoz::key(id) { … } is the composable that gives an identity: these are a lazy item's)
inline constexpr Param<detail::names::Key> key;
inline constexpr Param<detail::names::ContentType> contentType;
// (kompoz::items(…) adds a lazy list's items: this is ContextMenuArea's items = { … })
inline constexpr Param<detail::names::Items> items;
// (a name too common to take from you: ReorderableColumn's list = …)
inline constexpr Param<detail::names::List> list;
// (names too common to take from you: LazyTree's tree = …, addNode's id = …)
inline constexpr Param<detail::names::Tree> tree;
inline constexpr Param<detail::names::Id> id;
// (names too common to take from you: the file dialogs' type = …, mode = …, directory = …)
inline constexpr Param<detail::names::Type> type;
inline constexpr Param<detail::names::Mode> mode;
inline constexpr Param<detail::names::Directory> directory;
// (a name too common to take from you: NumberField's step = …)
inline constexpr Param<detail::names::Step> step;
// (a name too common to take from you: OtpField's length = …)
inline constexpr Param<detail::names::Length> length;
// (a name too common to take from you: rememberShimmer's theme = …)
inline constexpr Param<detail::names::Theme> theme;
// (Markdown's: markdownColor's, markdownTypography's, markdownPadding's, markdownComponents' and Markdown's names)
inline constexpr Param<detail::names::CodeText> codeText;
inline constexpr Param<detail::names::InlineCodeText> inlineCodeText;
inline constexpr Param<detail::names::LinkText> linkText;
inline constexpr Param<detail::names::CodeBackground> codeBackground;
inline constexpr Param<detail::names::InlineCodeBackground> inlineCodeBackground;
inline constexpr Param<detail::names::DividerColor> dividerColor;
inline constexpr Param<detail::names::TableText> tableText;
inline constexpr Param<detail::names::TableBackground> tableBackground;
inline constexpr Param<detail::names::H1> h1;
inline constexpr Param<detail::names::H2> h2;
inline constexpr Param<detail::names::H3> h3;
inline constexpr Param<detail::names::H4> h4;
inline constexpr Param<detail::names::H5> h5;
inline constexpr Param<detail::names::H6> h6;
inline constexpr Param<detail::names::Code> code;
inline constexpr Param<detail::names::InlineCode> inlineCode;
inline constexpr Param<detail::names::Quote> quote;
inline constexpr Param<detail::names::Paragraph> paragraph;
inline constexpr Param<detail::names::Ordered> ordered;
inline constexpr Param<detail::names::Bullet> bullet;
inline constexpr Param<detail::names::TextLink> textLink;
inline constexpr Param<detail::names::Table> table;
inline constexpr Param<detail::names::Block> block;
inline constexpr Param<detail::names::ListItemTop> listItemTop;
inline constexpr Param<detail::names::ListItemBottom> listItemBottom;
inline constexpr Param<detail::names::ListIndent> listIndent;
inline constexpr Param<detail::names::CodeBlock> codeBlock;
inline constexpr Param<detail::names::BlockQuote> blockQuote;
inline constexpr Param<detail::names::BlockQuoteText> blockQuoteText;
inline constexpr Param<detail::names::CodeFence> codeFence;
inline constexpr Param<detail::names::Heading1> heading1;
inline constexpr Param<detail::names::Heading2> heading2;
inline constexpr Param<detail::names::Heading3> heading3;
inline constexpr Param<detail::names::Heading4> heading4;
inline constexpr Param<detail::names::Heading5> heading5;
inline constexpr Param<detail::names::Heading6> heading6;
inline constexpr Param<detail::names::OrderedList> orderedList;
inline constexpr Param<detail::names::UnorderedList> unorderedList;
inline constexpr Param<detail::names::Image> image;
inline constexpr Param<detail::names::HorizontalRule> horizontalRule;
inline constexpr Param<detail::names::Checkbox> checkbox;
inline constexpr Param<detail::names::Padding> padding;
inline constexpr Param<detail::names::Components> components;
// (words too common to take from you: widthIn's and heightIn's min = …, max = …)
inline constexpr Param<detail::names::Min> min;
inline constexpr Param<detail::names::Max> max;
// (NavigationSuiteScaffoldDefaults::navigationSuiteType(…) is the function: this is NavigationSuiteItem's and the scaffold's argument)
inline constexpr Param<detail::names::NavigationSuiteType> navigationSuiteType;
// (kompoz::colorScheme() and motionScheme() read the theme's: these are MaterialTheme's names)
inline constexpr Param<detail::names::ColorScheme> colorScheme;
inline constexpr Param<detail::names::MotionScheme> motionScheme;
// (kompoz::typography() reads the theme's: this is MaterialTheme's name; shapes is args' already)
inline constexpr Param<detail::names::Typography> typography;
// (Shapes' corner sizes: words too common to be names of all of kompoz's)
inline constexpr Param<detail::names::ExtraSmall> extraSmall;
inline constexpr Param<detail::names::Small> small;
inline constexpr Param<detail::names::Medium> medium;
inline constexpr Param<detail::names::Large> large;
inline constexpr Param<detail::names::ExtraLarge> extraLarge;
// (Window's: a tray icon's panel; a word too common to be a name of all of kompoz's)
inline constexpr Param<detail::names::Popup> popup;
// Members' (Modifier's, Color's, InfiniteTransition's): words too common to be names of all of kompoz's (end, x, width).
inline constexpr Param<detail::names::Start> start;
inline constexpr Param<detail::names::Top> top;
inline constexpr Param<detail::names::End> end;
inline constexpr Param<detail::names::Bottom> bottom;
inline constexpr Param<detail::names::Horizontal> horizontal;
inline constexpr Param<detail::names::Vertical> vertical;
inline constexpr Param<detail::names::All> all;
inline constexpr Param<detail::names::Width> width;
inline constexpr Param<detail::names::Height> height;
inline constexpr Param<detail::names::X> x;
inline constexpr Param<detail::names::Y> y;
inline constexpr Param<detail::names::Brush> brush;
inline constexpr Param<detail::names::Border> border;
inline constexpr Param<detail::names::Red> red;
inline constexpr Param<detail::names::Green> green;
inline constexpr Param<detail::names::Blue> blue;
inline constexpr Param<detail::names::InitialValue> initialValue;
inline constexpr Param<detail::names::TargetValue> targetValue;
inline constexpr Param<detail::names::AnimationSpec> animationSpec;
// (a composable's block, given by name as Compose's content = … : kompoz::Content is its type)
inline constexpr Param<detail::names::Content> content;
inline constexpr Param<detail::names::MergeDescendants> mergeDescendants;
inline constexpr Param<detail::names::TopLeft> topLeft;
inline constexpr Param<detail::names::MinHeightInLines> minHeightInLines;
inline constexpr Param<detail::names::MaxHeightInLines> maxHeightInLines;
// (DrawScope's: drawCircle(radius = …, center = …), Stroke(width = …, cap = …), rotate(pivot = …) { })
inline constexpr Param<detail::names::Radius> radius;
inline constexpr Param<detail::names::Center> center;
inline constexpr Param<detail::names::Cap> cap;
inline constexpr Param<detail::names::Join> join;
inline constexpr Param<detail::names::Miter> miter;
inline constexpr Param<detail::names::PathEffect> pathEffect;
inline constexpr Param<detail::names::Size> size;
inline constexpr Param<detail::names::StartAngle> startAngle;
inline constexpr Param<detail::names::SweepAngle> sweepAngle;
inline constexpr Param<detail::names::UseCenter> useCenter;
inline constexpr Param<detail::names::CornerRadius> cornerRadius;
inline constexpr Param<detail::names::Pivot> pivot;
inline constexpr Param<detail::names::ClipOp> clipOp;
inline constexpr Param<detail::names::Left> left;
inline constexpr Param<detail::names::Right> right;
inline constexpr Param<detail::names::Points> points;
inline constexpr Param<detail::names::PointMode> pointMode;
inline constexpr Param<detail::names::CrossfadeMillis> crossfadeMillis;
// (animation: AnimatedVisibility(visible, enter = …, exit = …), AnimatedContent(targetState, transitionSpec = { }),
// slideInVertically(initialOffsetY = { }), sharedElement(sharedContentState, animatedVisibilityScope, …))
inline constexpr Param<detail::names::Visible> visible;
inline constexpr Param<detail::names::Enter> enter;
inline constexpr Param<detail::names::Exit> exit;
inline constexpr Param<detail::names::TargetState> targetState;
inline constexpr Param<detail::names::TransitionSpec> transitionSpec;
inline constexpr Param<detail::names::ContentKey> contentKey;
inline constexpr Param<detail::names::InitialOffsetX> initialOffsetX;
inline constexpr Param<detail::names::InitialOffsetY> initialOffsetY;
inline constexpr Param<detail::names::TargetOffsetX> targetOffsetX;
inline constexpr Param<detail::names::TargetOffsetY> targetOffsetY;
inline constexpr Param<detail::names::SharedContentState> sharedContentState;
inline constexpr Param<detail::names::AnimatedVisibilityScope> animatedVisibilityScope;
inline constexpr Param<detail::names::BoundsTransform> boundsTransform;
inline constexpr Param<detail::names::RenderInOverlayDuringTransition> renderInOverlayDuringTransition;
inline constexpr Param<detail::names::ZIndexInOverlay> zIndexInOverlay;
inline constexpr Param<detail::names::ResizeMode> resizeMode;
// (gestures: draggable(orientation = …, state = …), dragAndDropTarget(shouldStartDragAndDrop = { }, target = …))
inline constexpr Param<detail::names::Orientation> orientation;
inline constexpr Param<detail::names::Target> target;
inline constexpr Param<detail::names::ShouldStartDragAndDrop> shouldStartDragAndDrop;
// (navigation: NavHost(navController, startDestination, enterTransition = { }, …), kompozable(route, deepLinks = …))
inline constexpr Param<detail::names::NavController> navController;
inline constexpr Param<detail::names::StartDestination> startDestination;
inline constexpr Param<detail::names::Route> route;
inline constexpr Param<detail::names::DeepLinks> deepLinks;
inline constexpr Param<detail::names::EnterTransition> enterTransition;
inline constexpr Param<detail::names::ExitTransition> exitTransition;
inline constexpr Param<detail::names::PopEnterTransition> popEnterTransition;
inline constexpr Param<detail::names::PopExitTransition> popExitTransition;
inline constexpr Param<detail::names::OnDoubleClick> onDoubleClick;
inline constexpr Param<detail::names::Primary> primary;
inline constexpr Param<detail::names::OnPrimary> onPrimary;
inline constexpr Param<detail::names::PrimaryContainer> primaryContainer;
inline constexpr Param<detail::names::OnPrimaryContainer> onPrimaryContainer;
inline constexpr Param<detail::names::Background> background;
inline constexpr Param<detail::names::OnBackground> onBackground;
inline constexpr Param<detail::names::Surface> surface;
inline constexpr Param<detail::names::OnSurface> onSurface;
inline constexpr Param<detail::names::SurfaceContainer> surfaceContainer;
inline constexpr Param<detail::names::OnSurfaceVariant> onSurfaceVariant;
inline constexpr Param<detail::names::Outline> outline;
inline constexpr Param<detail::names::OutlineVariant> outlineVariant;
inline constexpr Param<detail::names::InverseSurface> inverseSurface;
inline constexpr Param<detail::names::InverseOnSurface> inverseOnSurface;
inline constexpr Param<detail::names::InversePrimary> inversePrimary;
inline constexpr Param<detail::names::SecondaryContainer> secondaryContainer;
inline constexpr Param<detail::names::OnSecondaryContainer> onSecondaryContainer;
inline constexpr Param<detail::names::Secondary> secondary;
inline constexpr Param<detail::names::OnSecondary> onSecondary;
inline constexpr Param<detail::names::Tertiary> tertiary;
inline constexpr Param<detail::names::OnTertiary> onTertiary;
inline constexpr Param<detail::names::OnError> onError;
inline constexpr Param<detail::names::SurfaceContainerLow> surfaceContainerLow;
inline constexpr Param<detail::names::SurfaceContainerHighest> surfaceContainerHighest;
inline constexpr Param<detail::names::TertiaryContainer> tertiaryContainer;
inline constexpr Param<detail::names::OnTertiaryContainer> onTertiaryContainer;
inline constexpr Param<detail::names::ErrorContainer> errorContainer;
inline constexpr Param<detail::names::OnErrorContainer> onErrorContainer;
inline constexpr Param<detail::names::SurfaceVariant> surfaceVariant;
inline constexpr Param<detail::names::SurfaceTint> surfaceTint;
inline constexpr Param<detail::names::Scrim> scrim;
inline constexpr Param<detail::names::SurfaceBright> surfaceBright;
inline constexpr Param<detail::names::SurfaceDim> surfaceDim;
inline constexpr Param<detail::names::SurfaceContainerLowest> surfaceContainerLowest;
inline constexpr Param<detail::names::PrimaryFixed> primaryFixed;
inline constexpr Param<detail::names::PrimaryFixedDim> primaryFixedDim;
inline constexpr Param<detail::names::OnPrimaryFixed> onPrimaryFixed;
inline constexpr Param<detail::names::OnPrimaryFixedVariant> onPrimaryFixedVariant;
inline constexpr Param<detail::names::SecondaryFixed> secondaryFixed;
inline constexpr Param<detail::names::SecondaryFixedDim> secondaryFixedDim;
inline constexpr Param<detail::names::OnSecondaryFixed> onSecondaryFixed;
inline constexpr Param<detail::names::OnSecondaryFixedVariant> onSecondaryFixedVariant;
inline constexpr Param<detail::names::TertiaryFixed> tertiaryFixed;
inline constexpr Param<detail::names::TertiaryFixedDim> tertiaryFixedDim;
inline constexpr Param<detail::names::OnTertiaryFixed> onTertiaryFixed;
inline constexpr Param<detail::names::OnTertiaryFixedVariant> onTertiaryFixedVariant;
inline constexpr Param<detail::names::DisplayLarge> displayLarge;
inline constexpr Param<detail::names::DisplayMedium> displayMedium;
inline constexpr Param<detail::names::DisplaySmall> displaySmall;
inline constexpr Param<detail::names::HeadlineLarge> headlineLarge;
inline constexpr Param<detail::names::HeadlineMedium> headlineMedium;
inline constexpr Param<detail::names::HeadlineSmall> headlineSmall;
inline constexpr Param<detail::names::TitleLarge> titleLarge;
inline constexpr Param<detail::names::TitleMedium> titleMedium;
inline constexpr Param<detail::names::BodyLarge> bodyLarge;
inline constexpr Param<detail::names::TitleSmall> titleSmall;
inline constexpr Param<detail::names::BodyMedium> bodyMedium;
inline constexpr Param<detail::names::BodySmall> bodySmall;
inline constexpr Param<detail::names::LabelLarge> labelLarge;
inline constexpr Param<detail::names::LabelMedium> labelMedium;
inline constexpr Param<detail::names::LabelSmall> labelSmall;
inline constexpr Param<detail::names::NavigationSuiteItems> navigationSuiteItems;
inline constexpr Param<detail::names::HostState> hostState;
inline constexpr Param<detail::names::Progress> progress;
inline constexpr Param<detail::names::ActionLabel> actionLabel;
inline constexpr Param<detail::names::WithDismissAction> withDismissAction;
inline constexpr Param<detail::names::Duration> duration;
inline constexpr Param<detail::names::Role> role;
inline constexpr Param<detail::names::Avatar> avatar;
inline constexpr Param<detail::names::StrokeWidth> strokeWidth;
inline constexpr Param<detail::names::TrackColor> trackColor;
inline constexpr Param<detail::names::StrokeCap> strokeCap;
inline constexpr Param<detail::names::GapSize> gapSize;
inline constexpr Param<detail::names::LayoutType> layoutType;
inline constexpr Param<detail::names::RailHeader> railHeader;
inline constexpr Param<detail::names::DrawerHeader> drawerHeader;
inline constexpr Param<detail::names::PrimaryActionContent> primaryActionContent;
inline constexpr Param<detail::names::Message> message;
inline constexpr Param<detail::names::Snackbar> snackbar;
inline constexpr Param<detail::names::Model> model;
inline constexpr Param<detail::names::OnState> onState;
inline constexpr Param<detail::names::Error> error;
inline constexpr Param<detail::names::InitialPage> initialPage;
inline constexpr Param<detail::names::InitialPageOffsetFraction> initialPageOffsetFraction;
inline constexpr Param<detail::names::PageCount> pageCount;
inline constexpr Param<detail::names::InitialItem> initialItem;
inline constexpr Param<detail::names::ItemCount> itemCount;
inline constexpr Param<detail::names::PreferredItemWidth> preferredItemWidth;
inline constexpr Param<detail::names::ItemWidth> itemWidth;
inline constexpr Param<detail::names::MaxItemWidth> maxItemWidth;
inline constexpr Param<detail::names::ItemSpacing> itemSpacing;
inline constexpr Param<detail::names::MinSmallItemWidth> minSmallItemWidth;
inline constexpr Param<detail::names::MaxSmallItemWidth> maxSmallItemWidth;
inline constexpr Param<detail::names::Adapter> adapter;
inline constexpr Param<detail::names::IsRefreshing> isRefreshing;
inline constexpr Param<detail::names::OnRefresh> onRefresh;
inline constexpr Param<detail::names::Indicator> indicator;
inline constexpr Param<detail::names::Span> span;
inline constexpr Param<detail::names::Options> options;
inline constexpr Param<detail::names::MeasurePolicy> measurePolicy;
inline constexpr Param<detail::names::Thickness> thickness;
inline constexpr Param<detail::names::ZIndex> zIndex;
inline constexpr Param<detail::names::MinWidth> minWidth;
inline constexpr Param<detail::names::MaxWidth> maxWidth;
inline constexpr Param<detail::names::MinHeight> minHeight;
inline constexpr Param<detail::names::MaxHeight> maxHeight;
inline constexpr Param<detail::names::Config> config;
inline constexpr Param<detail::names::MaxItemsInEachLine> maxItemsInEachLine;
inline constexpr Param<detail::names::Row> row;
inline constexpr Param<detail::names::Column> column;
inline constexpr Param<detail::names::RowSpan> rowSpan;
inline constexpr Param<detail::names::ColumnSpan> columnSpan;
inline constexpr Param<detail::names::ScaleX> scaleX;
inline constexpr Param<detail::names::ScaleY> scaleY;
inline constexpr Param<detail::names::TranslationX> translationX;
inline constexpr Param<detail::names::TranslationY> translationY;
inline constexpr Param<detail::names::RotationX> rotationX;
inline constexpr Param<detail::names::RotationY> rotationY;
inline constexpr Param<detail::names::RotationZ> rotationZ;
inline constexpr Param<detail::names::CameraDistance> cameraDistance;
inline constexpr Param<detail::names::TransformOrigin> transformOrigin;
inline constexpr Param<detail::names::Clip> clip;
inline constexpr Param<detail::names::RenderEffect> renderEffect;
inline constexpr Param<detail::names::AmbientShadowColor> ambientShadowColor;
inline constexpr Param<detail::names::SpotShadowColor> spotShadowColor;
inline constexpr Param<detail::names::CompositingStrategy> compositingStrategy;
inline constexpr Param<detail::names::BlendMode> blendMode;
inline constexpr Param<detail::names::Placement> placement;  // (WindowState's)
// (the video player's: videoplayer.hpp)
inline constexpr Param<detail::names::AudioMode> audioMode;
inline constexpr Param<detail::names::CacheConfig> cacheConfig;
inline constexpr Param<detail::names::Subtitles> subtitles;
inline constexpr Param<detail::names::CurrentTimeMs> currentTimeMs;
inline constexpr Param<detail::names::IsPlaying> isPlaying;
inline constexpr Param<detail::names::DurationMs> durationMs;
inline constexpr Param<detail::names::SubtitleTrack> subtitleTrack;
inline constexpr Param<detail::names::SubtitlesEnabled> subtitlesEnabled;
inline constexpr Param<detail::names::PlayerState> playerState;
inline constexpr Param<detail::names::Overlay> overlay;
inline constexpr Param<detail::names::Bitrate> bitrate;
inline constexpr Param<detail::names::FrameRate> frameRate;
inline constexpr Param<detail::names::AudioChannels> audioChannels;
inline constexpr Param<detail::names::AudioSampleRate> audioSampleRate;
inline constexpr Param<detail::names::Uri> uri;
inline constexpr Param<detail::names::File> file;
inline constexpr Param<detail::names::InitializeplayerState> initializeplayerState;
inline constexpr Param<detail::names::Artist> artist;
inline constexpr Param<detail::names::ArtworkUri> artworkUri;
inline constexpr Param<detail::names::Headers> headers;
inline constexpr Param<detail::names::StartIndex> startIndex;
inline constexpr Param<detail::names::AudioOnly> audioOnly;
inline constexpr Param<detail::names::FrequencyHz> frequencyHz;
inline constexpr Param<detail::names::GainDb> gainDb;
inline constexpr Param<detail::names::Language> language;
inline constexpr Param<detail::names::PositionMs> positionMs;
inline constexpr Param<detail::names::MaxSize> maxSize;
// Vico's charts (vico.hpp): only as arg::, too common to take from you (line, tick, fill, stroke, …).
inline constexpr Param<detail::names::StartAxis> startAxis;
inline constexpr Param<detail::names::TopAxis> topAxis;
inline constexpr Param<detail::names::EndAxis> endAxis;
inline constexpr Param<detail::names::BottomAxis> bottomAxis;
inline constexpr Param<detail::names::LayerPadding> layerPadding;
inline constexpr Param<detail::names::GetXStep> getXStep;
inline constexpr Param<detail::names::Fill> fill;
inline constexpr Param<detail::names::Margins> margins;
inline constexpr Param<detail::names::StrokeFill> strokeFill;
inline constexpr Param<detail::names::StrokeThickness> strokeThickness;
inline constexpr Param<detail::names::Shadows> shadows;
inline constexpr Param<detail::names::LineCount> lineCount;
inline constexpr Param<detail::names::Line> line;
inline constexpr Param<detail::names::LabelRotationDegrees> labelRotationDegrees;
inline constexpr Param<detail::names::HorizontalLabelPosition> horizontalLabelPosition;
inline constexpr Param<detail::names::VerticalLabelPosition> verticalLabelPosition;
inline constexpr Param<detail::names::ValueFormatter> valueFormatter;
inline constexpr Param<detail::names::Tick> tick;
inline constexpr Param<detail::names::TickLength> tickLength;
inline constexpr Param<detail::names::Guideline> guideline;
inline constexpr Param<detail::names::ItemPlacer> itemPlacer;
inline constexpr Param<detail::names::TitleComponent> titleComponent;
inline constexpr Param<detail::names::TickPosition> tickPosition;
inline constexpr Param<detail::names::LineDrawingOrder> lineDrawingOrder;
inline constexpr Param<detail::names::TitlePosition> titlePosition;
inline constexpr Param<detail::names::LineProvider> lineProvider;
inline constexpr Param<detail::names::PointSpacing> pointSpacing;
inline constexpr Param<detail::names::RangeProvider> rangeProvider;
inline constexpr Param<detail::names::VerticalAxisPosition> verticalAxisPosition;
inline constexpr Param<detail::names::Stroke> stroke;
inline constexpr Param<detail::names::AreaFill> areaFill;
inline constexpr Param<detail::names::PointProvider> pointProvider;
inline constexpr Param<detail::names::Interpolator> interpolator;
inline constexpr Param<detail::names::DataLabel> dataLabel;
inline constexpr Param<detail::names::DataLabelPosition> dataLabelPosition;
inline constexpr Param<detail::names::DataLabelValueFormatter> dataLabelValueFormatter;
inline constexpr Param<detail::names::DataLabelRotationDegrees> dataLabelRotationDegrees;
inline constexpr Param<detail::names::ModelProducer> modelProducer;
inline constexpr Param<detail::names::ChartAreaHeight> chartAreaHeight;
inline constexpr Param<detail::names::ShiftTopLines> shiftTopLines;
inline constexpr Param<detail::names::ShiftExtremeLines> shiftExtremeLines;
inline constexpr Param<detail::names::AddExtremeLabelPadding> addExtremeLabelPadding;
inline constexpr Param<detail::names::ShiftExtremeLabels> shiftExtremeLabels;
inline constexpr Param<detail::names::TopFill> topFill;
inline constexpr Param<detail::names::BottomFill> bottomFill;
inline constexpr Param<detail::names::SplitY> splitY;
inline constexpr Param<detail::names::DecimalCount> decimalCount;
inline constexpr Param<detail::names::DecimalSeparator> decimalSeparator;
inline constexpr Param<detail::names::ThousandsSeparator> thousandsSeparator;
inline constexpr Param<detail::names::MinX> minX;
inline constexpr Param<detail::names::MaxX> maxX;
inline constexpr Param<detail::names::MinY> minY;
inline constexpr Param<detail::names::MaxY> maxY;
inline constexpr Param<detail::names::Curvature> curvature;
inline constexpr Param<detail::names::DashLength> dashLength;
inline constexpr Param<detail::names::GapLength> gapLength;
inline constexpr Param<detail::names::Component> component;
inline constexpr Param<detail::names::FitStrategy> fitStrategy;
inline constexpr Param<detail::names::Marker> marker;
inline constexpr Param<detail::names::MarkerVisibilityListener> markerVisibilityListener;
inline constexpr Param<detail::names::Legend> legend;
inline constexpr Param<detail::names::FadingEdges> fadingEdges;
inline constexpr Param<detail::names::Decorations> decorations;
inline constexpr Param<detail::names::PersistentMarkers> persistentMarkers;
inline constexpr Param<detail::names::MarkerController> markerController;
inline constexpr Param<detail::names::IndicatorSize> indicatorSize;
inline constexpr Param<detail::names::ColorCode> colorCode;
inline constexpr Param<detail::names::IconSize> iconSize;
inline constexpr Param<detail::names::IconLabelSpacing> iconLabelSpacing;
inline constexpr Param<detail::names::RowSpacing> rowSpacing;
inline constexpr Param<detail::names::ColumnSpacing> columnSpacing;
inline constexpr Param<detail::names::Back> back;
inline constexpr Param<detail::names::Front> front;
inline constexpr Param<detail::names::Base> base;
inline constexpr Param<detail::names::TickSize> tickSize;
inline constexpr Param<detail::names::LabelComponent> labelComponent;
inline constexpr Param<detail::names::Box> box;
inline constexpr Param<detail::names::StartWidth> startWidth;
inline constexpr Param<detail::names::EndWidth> endWidth;
inline constexpr Param<detail::names::VisibilityThreshold> visibilityThreshold;
inline constexpr Param<detail::names::VisibilityEasing> visibilityEasing;
inline constexpr Param<detail::names::ConsumeMoveEvents> consumeMoveEvents;
inline constexpr Param<detail::names::Opening> opening;
inline constexpr Param<detail::names::Closing> closing;
inline constexpr Param<detail::names::Low> low;
inline constexpr Param<detail::names::High> high;
inline constexpr Param<detail::names::Body> body;
inline constexpr Param<detail::names::TopWick> topWick;
inline constexpr Param<detail::names::BottomWick> bottomWick;
inline constexpr Param<detail::names::Bullish> bullish;
inline constexpr Param<detail::names::Neutral> neutral;
inline constexpr Param<detail::names::Bearish> bearish;
inline constexpr Param<detail::names::CandleProvider> candleProvider;
inline constexpr Param<detail::names::MinCandleBodyHeight> minCandleBodyHeight;
inline constexpr Param<detail::names::CandleSpacing> candleSpacing;
inline constexpr Param<detail::names::ScaleCandleWicks> scaleCandleWicks;
inline constexpr Param<detail::names::AbsolutelyBullishRelativelyBullish> absolutelyBullishRelativelyBullish;
inline constexpr Param<detail::names::AbsolutelyBullishRelativelyNeutral> absolutelyBullishRelativelyNeutral;
inline constexpr Param<detail::names::AbsolutelyBullishRelativelyBearish> absolutelyBullishRelativelyBearish;
inline constexpr Param<detail::names::AbsolutelyNeutralRelativelyBullish> absolutelyNeutralRelativelyBullish;
inline constexpr Param<detail::names::AbsolutelyNeutralRelativelyNeutral> absolutelyNeutralRelativelyNeutral;
inline constexpr Param<detail::names::AbsolutelyNeutralRelativelyBearish> absolutelyNeutralRelativelyBearish;
inline constexpr Param<detail::names::AbsolutelyBearishRelativelyBullish> absolutelyBearishRelativelyBullish;
inline constexpr Param<detail::names::AbsolutelyBearishRelativelyNeutral> absolutelyBearishRelativelyNeutral;
inline constexpr Param<detail::names::AbsolutelyBearishRelativelyBearish> absolutelyBearishRelativelyBearish;
inline constexpr Param<detail::names::ColumnProvider> columnProvider;
inline constexpr Param<detail::names::GroupSpacing> groupSpacing;
inline constexpr Param<detail::names::StackKeyProvider> stackKeyProvider;
inline constexpr Param<detail::names::StackSpacing> stackSpacing;
inline constexpr Param<detail::names::Chart> chart;
inline constexpr Param<detail::names::TextOverflow> textOverflow;
} // namespace arg

// KompozitionLocalProvider(LocalX provides x, content = content), with one to three values or a
// KompozitionLocalContext.
template <class F>
void KompozitionLocalProvider(const detail::Provided& a, const Named<detail::names::Content, F>& content,
                              CallSite site = CallSite::current()) {
    KompozitionLocalProvider({a}, Content(content.value), site);
}
template <class F>
void KompozitionLocalProvider(const detail::Provided& a, const detail::Provided& b, const Named<detail::names::Content, F>& content,
                              CallSite site = CallSite::current()) {
    KompozitionLocalProvider({a, b}, Content(content.value), site);
}
template <class F>
void KompozitionLocalProvider(const detail::Provided& a, const detail::Provided& b, const detail::Provided& c,
                              const Named<detail::names::Content, F>& content, CallSite site = CallSite::current()) {
    KompozitionLocalProvider({a, b, c}, Content(content.value), site);
}
template <class F>
void KompozitionLocalProvider(const KompozitionLocalContext& context, const Named<detail::names::Content, F>& content,
                              CallSite site = CallSite::current()) {
    KompozitionLocalProvider(context, Content(content.value), site);
}

// Compose's rememberSaveable(saver = …) { … } and rememberSaveable(inputs, saver = …) { … }.
template <class S, class F>
auto rememberSaveable(const Named<detail::names::Saver, CustomSaver<S>>& saver, F&& init, CallSite site = CallSite::current())
    -> std::decay_t<std::invoke_result_t<F&>>& {
    return rememberSaveable(saver.value, std::forward<F>(init), site);
}
template <class K, class S, class F>
auto rememberSaveable(const K& inputs, const Named<detail::names::Saver, CustomSaver<S>>& saver, F&& init,
                      CallSite site = CallSite::current()) -> std::decay_t<std::invoke_result_t<F&>>& {
    return rememberSaveable(inputs, saver.value, std::forward<F>(init), site);
}

namespace detail {
// A color or a brush given by name (drawRect(brush = …, blendMode = …)): a draw's paint, its arguments all named.
template <class N>
constexpr bool isPaintArgument = std::is_same_v<TagOf<N>, names::Color> || std::is_same_v<TagOf<N>, names::Brush>;
// content = { … } given by name (Compose's content parameter, often passed on, as in
// MaterialTheme(colorScheme = c, content = content)): the block, last, as the composable takes it.
template <class Impl, class... A>
decltype(auto) callImpl(CallSite site, A&&... args) {
    if constexpr (countOf<names::Content, A...> == 0 || requires { Impl::takesContentByName; }) {
        return Impl::call(site, std::forward<A>(args)...);
    } else {
        static_assert(countOf<names::Content, A...> == 1, "kompoz: content given twice");
        constexpr size_t at = indexOf<names::Content, TagOf<A>...>;
        auto all = std::forward_as_tuple(std::forward<A>(args)...);
        return [&]<size_t... I>(std::index_sequence<I...>) -> decltype(auto) {
            return Impl::call(site, std::get<(I < at ? I : I + 1)>(std::move(all))..., std::get<at>(std::move(all)).value);
        }(std::make_index_sequence<sizeof...(A) - 1>{});
    }
}
} // namespace detail

// A composable taking named arguments: each call's arguments and call site go to Impl::call.
template <class Impl>
struct Composable {
    // (One overload for each count of arguments, up to sixteen: a default argument can't follow a pack.)
    decltype(auto) operator()(CallSite site = CallSite::current()) const { return detail::callImpl<Impl>(site); }
    template <class A1>
    decltype(auto) operator()(A1&& a1, CallSite site = CallSite::current()) const { return detail::callImpl<Impl>(site, std::forward<A1>(a1)); }
    template <class A1, class A2>
    decltype(auto) operator()(A1&& a1, A2&& a2, CallSite site = CallSite::current()) const { return detail::callImpl<Impl>(site, std::forward<A1>(a1), std::forward<A2>(a2)); }
    template <class A1, class A2, class A3>
    decltype(auto) operator()(A1&& a1, A2&& a2, A3&& a3, CallSite site = CallSite::current()) const { return detail::callImpl<Impl>(site, std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3)); }
    template <class A1, class A2, class A3, class A4>
    decltype(auto) operator()(A1&& a1, A2&& a2, A3&& a3, A4&& a4, CallSite site = CallSite::current()) const { return detail::callImpl<Impl>(site, std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4)); }
    template <class A1, class A2, class A3, class A4, class A5>
    decltype(auto) operator()(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, CallSite site = CallSite::current()) const { return detail::callImpl<Impl>(site, std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5)); }
    template <class A1, class A2, class A3, class A4, class A5, class A6>
    decltype(auto) operator()(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, CallSite site = CallSite::current()) const { return detail::callImpl<Impl>(site, std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6)); }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7>
    decltype(auto) operator()(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, CallSite site = CallSite::current()) const { return detail::callImpl<Impl>(site, std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7)); }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7, class A8>
    decltype(auto) operator()(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, A8&& a8, CallSite site = CallSite::current()) const { return detail::callImpl<Impl>(site, std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7), std::forward<A8>(a8)); }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7, class A8, class A9>
    decltype(auto) operator()(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, A8&& a8, A9&& a9, CallSite site = CallSite::current()) const { return detail::callImpl<Impl>(site, std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7), std::forward<A8>(a8), std::forward<A9>(a9)); }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7, class A8, class A9, class A10>
    decltype(auto) operator()(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, A8&& a8, A9&& a9, A10&& a10, CallSite site = CallSite::current()) const { return detail::callImpl<Impl>(site, std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7), std::forward<A8>(a8), std::forward<A9>(a9), std::forward<A10>(a10)); }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7, class A8, class A9, class A10, class A11>
    decltype(auto) operator()(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, A8&& a8, A9&& a9, A10&& a10, A11&& a11, CallSite site = CallSite::current()) const { return detail::callImpl<Impl>(site, std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7), std::forward<A8>(a8), std::forward<A9>(a9), std::forward<A10>(a10), std::forward<A11>(a11)); }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7, class A8, class A9, class A10, class A11, class A12>
    decltype(auto) operator()(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, A8&& a8, A9&& a9, A10&& a10, A11&& a11, A12&& a12, CallSite site = CallSite::current()) const { return detail::callImpl<Impl>(site, std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7), std::forward<A8>(a8), std::forward<A9>(a9), std::forward<A10>(a10), std::forward<A11>(a11), std::forward<A12>(a12)); }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7, class A8, class A9, class A10, class A11, class A12, class A13>
    decltype(auto) operator()(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, A8&& a8, A9&& a9, A10&& a10, A11&& a11, A12&& a12, A13&& a13, CallSite site = CallSite::current()) const { return detail::callImpl<Impl>(site, std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7), std::forward<A8>(a8), std::forward<A9>(a9), std::forward<A10>(a10), std::forward<A11>(a11), std::forward<A12>(a12), std::forward<A13>(a13)); }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7, class A8, class A9, class A10, class A11, class A12, class A13, class A14>
    decltype(auto) operator()(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, A8&& a8, A9&& a9, A10&& a10, A11&& a11, A12&& a12, A13&& a13, A14&& a14, CallSite site = CallSite::current()) const { return detail::callImpl<Impl>(site, std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7), std::forward<A8>(a8), std::forward<A9>(a9), std::forward<A10>(a10), std::forward<A11>(a11), std::forward<A12>(a12), std::forward<A13>(a13), std::forward<A14>(a14)); }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7, class A8, class A9, class A10, class A11, class A12, class A13, class A14, class A15>
    decltype(auto) operator()(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, A8&& a8, A9&& a9, A10&& a10, A11&& a11, A12&& a12, A13&& a13, A14&& a14, A15&& a15, CallSite site = CallSite::current()) const { return detail::callImpl<Impl>(site, std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7), std::forward<A8>(a8), std::forward<A9>(a9), std::forward<A10>(a10), std::forward<A11>(a11), std::forward<A12>(a12), std::forward<A13>(a13), std::forward<A14>(a14), std::forward<A15>(a15)); }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7, class A8, class A9, class A10, class A11, class A12, class A13, class A14, class A15, class A16>
    decltype(auto) operator()(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, A8&& a8, A9&& a9, A10&& a10, A11&& a11, A12&& a12, A13&& a13, A14&& a14, A15&& a15, A16&& a16, CallSite site = CallSite::current()) const { return detail::callImpl<Impl>(site, std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7), std::forward<A8>(a8), std::forward<A9>(a9), std::forward<A10>(a10), std::forward<A11>(a11), std::forward<A12>(a12), std::forward<A13>(a13), std::forward<A14>(a14), std::forward<A15>(a15), std::forward<A16>(a16)); }

    // The call without its block yet, for <kompoz/blocks.hpp>: the block comes after it with +.
    detail::BlockCall<Impl> withBlock(CallSite site = CallSite::current()) const { return {site, std::forward_as_tuple()}; }
    template <class A1>
    detail::BlockCall<Impl, A1> withBlock(A1&& a1, CallSite site = CallSite::current()) const { return {site, std::forward_as_tuple(std::forward<A1>(a1))}; }
    template <class A1, class A2>
    detail::BlockCall<Impl, A1, A2> withBlock(A1&& a1, A2&& a2, CallSite site = CallSite::current()) const { return {site, std::forward_as_tuple(std::forward<A1>(a1), std::forward<A2>(a2))}; }
    template <class A1, class A2, class A3>
    detail::BlockCall<Impl, A1, A2, A3> withBlock(A1&& a1, A2&& a2, A3&& a3, CallSite site = CallSite::current()) const { return {site, std::forward_as_tuple(std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3))}; }
    template <class A1, class A2, class A3, class A4>
    detail::BlockCall<Impl, A1, A2, A3, A4> withBlock(A1&& a1, A2&& a2, A3&& a3, A4&& a4, CallSite site = CallSite::current()) const { return {site, std::forward_as_tuple(std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4))}; }
    template <class A1, class A2, class A3, class A4, class A5>
    detail::BlockCall<Impl, A1, A2, A3, A4, A5> withBlock(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, CallSite site = CallSite::current()) const { return {site, std::forward_as_tuple(std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5))}; }
    template <class A1, class A2, class A3, class A4, class A5, class A6>
    detail::BlockCall<Impl, A1, A2, A3, A4, A5, A6> withBlock(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, CallSite site = CallSite::current()) const { return {site, std::forward_as_tuple(std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6))}; }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7>
    detail::BlockCall<Impl, A1, A2, A3, A4, A5, A6, A7> withBlock(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, CallSite site = CallSite::current()) const { return {site, std::forward_as_tuple(std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7))}; }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7, class A8>
    detail::BlockCall<Impl, A1, A2, A3, A4, A5, A6, A7, A8> withBlock(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, A8&& a8, CallSite site = CallSite::current()) const { return {site, std::forward_as_tuple(std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7), std::forward<A8>(a8))}; }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7, class A8, class A9>
    detail::BlockCall<Impl, A1, A2, A3, A4, A5, A6, A7, A8, A9> withBlock(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, A8&& a8, A9&& a9, CallSite site = CallSite::current()) const { return {site, std::forward_as_tuple(std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7), std::forward<A8>(a8), std::forward<A9>(a9))}; }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7, class A8, class A9, class A10>
    detail::BlockCall<Impl, A1, A2, A3, A4, A5, A6, A7, A8, A9, A10> withBlock(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, A8&& a8, A9&& a9, A10&& a10, CallSite site = CallSite::current()) const { return {site, std::forward_as_tuple(std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7), std::forward<A8>(a8), std::forward<A9>(a9), std::forward<A10>(a10))}; }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7, class A8, class A9, class A10, class A11>
    detail::BlockCall<Impl, A1, A2, A3, A4, A5, A6, A7, A8, A9, A10, A11> withBlock(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, A8&& a8, A9&& a9, A10&& a10, A11&& a11, CallSite site = CallSite::current()) const { return {site, std::forward_as_tuple(std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7), std::forward<A8>(a8), std::forward<A9>(a9), std::forward<A10>(a10), std::forward<A11>(a11))}; }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7, class A8, class A9, class A10, class A11, class A12>
    detail::BlockCall<Impl, A1, A2, A3, A4, A5, A6, A7, A8, A9, A10, A11, A12> withBlock(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, A8&& a8, A9&& a9, A10&& a10, A11&& a11, A12&& a12, CallSite site = CallSite::current()) const { return {site, std::forward_as_tuple(std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7), std::forward<A8>(a8), std::forward<A9>(a9), std::forward<A10>(a10), std::forward<A11>(a11), std::forward<A12>(a12))}; }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7, class A8, class A9, class A10, class A11, class A12, class A13>
    detail::BlockCall<Impl, A1, A2, A3, A4, A5, A6, A7, A8, A9, A10, A11, A12, A13> withBlock(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, A8&& a8, A9&& a9, A10&& a10, A11&& a11, A12&& a12, A13&& a13, CallSite site = CallSite::current()) const { return {site, std::forward_as_tuple(std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7), std::forward<A8>(a8), std::forward<A9>(a9), std::forward<A10>(a10), std::forward<A11>(a11), std::forward<A12>(a12), std::forward<A13>(a13))}; }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7, class A8, class A9, class A10, class A11, class A12, class A13, class A14>
    detail::BlockCall<Impl, A1, A2, A3, A4, A5, A6, A7, A8, A9, A10, A11, A12, A13, A14> withBlock(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, A8&& a8, A9&& a9, A10&& a10, A11&& a11, A12&& a12, A13&& a13, A14&& a14, CallSite site = CallSite::current()) const { return {site, std::forward_as_tuple(std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7), std::forward<A8>(a8), std::forward<A9>(a9), std::forward<A10>(a10), std::forward<A11>(a11), std::forward<A12>(a12), std::forward<A13>(a13), std::forward<A14>(a14))}; }
    template <class A1, class A2, class A3, class A4, class A5, class A6, class A7, class A8, class A9, class A10, class A11, class A12, class A13, class A14, class A15>
    detail::BlockCall<Impl, A1, A2, A3, A4, A5, A6, A7, A8, A9, A10, A11, A12, A13, A14, A15> withBlock(A1&& a1, A2&& a2, A3&& a3, A4&& a4, A5&& a5, A6&& a6, A7&& a7, A8&& a8, A9&& a9, A10&& a10, A11&& a11, A12&& a12, A13&& a13, A14&& a14, A15&& a15, CallSite site = CallSite::current()) const { return {site, std::forward_as_tuple(std::forward<A1>(a1), std::forward<A2>(a2), std::forward<A3>(a3), std::forward<A4>(a4), std::forward<A5>(a5), std::forward<A6>(a6), std::forward<A7>(a7), std::forward<A8>(a8), std::forward<A9>(a9), std::forward<A10>(a10), std::forward<A11>(a11), std::forward<A12>(a12), std::forward<A13>(a13), std::forward<A14>(a14), std::forward<A15>(a15))}; }
};

} // namespace kompoz

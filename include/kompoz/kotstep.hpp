#pragma once

// Steppers: the steps of a flow (checkout, sign-up, an order's delivery) and how far along it
// is (binayshaw7777's KotStep, version 3's API; Material has none):
//
//   var currentStep by remember { mutableFloatStateOf(1f) }
//   KotStep(currentStep = { currentStep }, style = KotStepStyle(stepLayoutStyle = StepLayoutStyle.Horizontal)) {
//       step(title = "1", trailingLabel = { Text("Sepet") })
//       step(icon = Icons.Default.LocalShipping, trailingLabel = { Text("Kargo") })
//       step(trailingLabel = { Text("Teslim") })
//   }
//
// The steps before currentStep's whole part are done (a check mark), the one at it is the current
// one and its fraction is how far its line to the next step has filled; the rest are to do. Each
// state has its own step style (color, size, shape, text, icon, border) and line style (colors,
// length, thickness, padding, caps, solid, dashed or dotted); a step's labels go before and after
// it (a vertical stepper's: left and right; a horizontal one's: above and below), lined up with
// each other's; a collapsible step's labels and line close and open as it is clicked.

#include "graphics.hpp"
#include "layout.hpp"
#include "named.hpp"
#include "runtime.hpp"
#include "widgets.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace kompoz {

enum class StepLayoutStyle { Vertical, Horizontal };

// Where a step is (KotStep's StepState): to do, the current one, done.
struct StepState {
    int value = 0;
    static const StepState Todo, Current, Done;
    friend constexpr bool operator==(StepState, StepState) = default;
};
inline constexpr StepState StepState::Todo{0}, StepState::Current{1}, StepState::Done{2};

// A step's border (KotStep's BorderStyle; dp). Unspecified color: none.
struct BorderStyle {
    float width = 1;
    Color color = Color::Unspecified;
    Shape shape = CircleShape;
    friend bool operator==(const BorderStyle&, const BorderStyle&) = default;
};
// A step's icon (and the check mark of a done one). Unspecified tint: LocalContentColor's.
struct IconStyle {
    Color iconTint = Color::Unspecified;
    float iconSize = 16;
    friend bool operator==(const IconStyle&, const IconStyle&) = default;
};

// How a step looks in one state (KotStep's StepStyle): its indicator's color, size and shape, its
// title's text style, its icon's and its border.
struct StepStyle {
    Color stepColor = colors::Gray;
    float stepSize = 24;
    Shape stepShape = CircleShape;
    TextStyle textStyle{.fontSize = TextUnit::sp(16), .color = colors::Black};
    IconStyle iconStyle;
    BorderStyle borderStyle;
    // Gray at 30%, blue, green.
    static StepStyle defaultTodo();
    static StepStyle defaultCurrent();
    static StepStyle defaultDone();
    friend bool operator==(const StepStyle&, const StepStyle&) = default;
};
struct StepStyles {
    StepStyle onTodo, onCurrent, onDone;
    // KotStep's StepStyles.default(onTodo = …, …): the defaults where none is given.
    static StepStyles default_(std::optional<StepStyle> onTodo = {}, std::optional<StepStyle> onCurrent = {},
                               std::optional<StepStyle> onDone = {});
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    static StepStyles default_(A&&... args);
    friend bool operator==(const StepStyles&, const StepStyles&) = default;
};

// How a line is drawn (KotStep's LineType): solid, dashed (dash and gap, dp) or dotted (the gap
// between dots as wide as the line).
struct LineType {
    struct Dashed {
        float dashLength = 1, gapLength = 15;
        friend bool operator==(const Dashed&, const Dashed&) = default;
    };
    struct Dotted {
        float gapLength = 8;
        friend bool operator==(const Dotted&, const Dotted&) = default;
    };
    static const LineType Solid;
    LineType(Dashed dashed) : type(dashed) {}
    LineType(Dotted dotted) : type(dotted) {}
    std::variant<std::monostate, Dashed, Dotted> type;
    friend bool operator==(const LineType&, const LineType&) = default;

private:
    LineType() = default;
};

// The line from a step to the next one in one state (KotStep's LineStyle): its track's color and
// the progress drawn over it, its length (at least: a longer label stretches it), thickness,
// padding, caps and types.
struct LineStyle {
    Color lineColor = colors::Gray;
    Color progressColor = colors::Green;
    float lineLength = 16, lineThickness = 2;
    PaddingValues linePadding;
    StrokeCap lineStrokeCap = StrokeCap::Square, progressStrokeCap = StrokeCap::Square;
    LineType lineType = LineType::Solid, progressType = LineType::Solid;
    // A gray track at 30% each; the progress gray at 30%, blue, green.
    static LineStyle defaultTodo();
    static LineStyle defaultCurrent();
    static LineStyle defaultDone();
    friend bool operator==(const LineStyle&, const LineStyle&) = default;
};
struct LineStyles {
    LineStyle onTodo, onCurrent, onDone;
    static LineStyles default_(std::optional<LineStyle> onTodo = {}, std::optional<LineStyle> onCurrent = {},
                               std::optional<LineStyle> onDone = {});
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    static LineStyles default_(A&&... args);
    friend bool operator==(const LineStyles&, const LineStyles&) = default;
};

// A stepper's style (KotStep's KotStepStyle). ignoreCurrentState: the steps are done up to and at
// currentStep, to do after it (a timeline). itemPadding is kept, unused (as in KotStep 3).
struct KotStepStyle {
    StepLayoutStyle stepLayoutStyle = StepLayoutStyle::Vertical;
    float itemPadding = 8;
    bool showCheckMarkOnDone = true;
    bool ignoreCurrentState = false;
    StepStyles stepStyle = StepStyles::default_();
    LineStyles lineStyle = LineStyles::default_();
    friend bool operator==(const KotStepStyle&, const KotStepStyle&) = default;
};

// KotStep's content's receiver: its steps, in order. A step shows its title (a short text: "1"),
// its icon, content of its own, or (none) a ring with a dot. onDone is kept, not called (as in
// KotStep 3).
class KotStepScope {
public:
    struct Step {
        std::optional<std::string> title;
        std::optional<ImageVector> icon;
        std::function<void()> content, leadingLabel, trailingLabel;
        std::function<void()> onClick, onDone;
        bool isCollapsible = false;
    };
    void step(std::string title, std::function<void()> leadingLabel = [] {}, std::function<void()> onClick = [] {},
              std::function<void()> onDone = [] {}, std::function<void()> trailingLabel = [] {}, bool isCollapsible = false);
    void step(ImageVector icon, std::function<void()> leadingLabel = [] {}, std::function<void()> onClick = [] {},
              std::function<void()> onDone = [] {}, std::function<void()> trailingLabel = [] {}, bool isCollapsible = false);
    void step();
    // step(title = …, leadingLabel = { … }, onClick = { … }, onDone = { … }, trailingLabel = { … }, isCollapsible = …), with
    // icon = … or content = { … } in place of the title.
    template <class... A>
        requires(detail::anyNamedArgument<A...>)
    void step(A&&... args);

    const std::vector<Step>& steps() const { return steps_; }

private:
    std::vector<Step> steps_;
};

namespace detail {
// The state of step `index` with the current step at `current` (KotStep's step items').
StepState stepStateOf(float current, int index, bool ignoreCurrentState);
// How far step `index`'s line to the next one has filled.
float stepProgressOf(float current, int index);
void KotStep(const Modifier& modifier, std::function<float()> currentStep, const KotStepStyle& style,
             std::function<void(KotStepScope&)> content, CallSite site = CallSite::current());
struct KotStepImpl {
    using P = Params<names::Modifier, names::CurrentStep, names::Style, BlockWith<KotStepScope&>>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        static_assert(P::template blockGiven<A...>(), "KotStep: its steps, as the block");
        std::function<float()> current = [f = P::arg<names::CurrentStep>(args...)] { return float(f()); };
        KotStep(P::get<names::Modifier>(Modifier{}, args...), std::move(current), P::get<names::Style>(KotStepStyle{}, args...),
                std::function<void(KotStepScope&)>(std::get<sizeof...(A) - 1>(std::forward_as_tuple(std::forward<A>(args)...))), site);
    }
};
} // namespace detail
inline constexpr Composable<detail::KotStepImpl> KotStep;

// ---- by name ----

template <class... A>
    requires(detail::anyNamedArgument<A...>)
StepStyles StepStyles::default_(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::OnTodo, n::OnCurrent, n::OnDone>;
    static_assert(P::check<A...>());
    std::optional<StepStyle> todo, current, done;
    P::set<n::OnTodo>(todo, args...);
    P::set<n::OnCurrent>(current, args...);
    P::set<n::OnDone>(done, args...);
    return default_(todo, current, done);
}
template <class... A>
    requires(detail::anyNamedArgument<A...>)
LineStyles LineStyles::default_(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::OnTodo, n::OnCurrent, n::OnDone>;
    static_assert(P::check<A...>());
    std::optional<LineStyle> todo, current, done;
    P::set<n::OnTodo>(todo, args...);
    P::set<n::OnCurrent>(current, args...);
    P::set<n::OnDone>(done, args...);
    return default_(todo, current, done);
}

template <class... A>
    requires(detail::anyNamedArgument<A...>)
void KotStepScope::step(A&&... args) {
    namespace n = detail::names;
    using P = detail::Params<n::Title, n::LeadingLabel, n::OnClick, n::OnDone, n::TrailingLabel, n::IsCollapsible, n::Icon, n::Content>;
    static_assert(P::check<A...>());
    static_assert(int(P::template given<n::Title, A...>()) + int(P::template given<n::Icon, A...>()) +
                          int(P::template given<n::Content, A...>()) <= 1,
                  "KotStep's step: a title, an icon or content, one of them");
    Step s;
    if constexpr (P::template given<n::Title, A...>()) s.title = std::string(P::arg<n::Title>(args...));
    if constexpr (P::template given<n::Icon, A...>()) s.icon = ImageVector(P::arg<n::Icon>(args...));
    if constexpr (P::template given<n::Content, A...>()) {
        auto&& c = P::arg<n::Content>(args...);
        if constexpr (!requires { std::remove_cvref_t<decltype(c)>::kompozNull; }) s.content = c;
    }
    s.leadingLabel = P::get<n::LeadingLabel>(std::function<void()>([] {}), args...);
    s.onClick = P::get<n::OnClick>(std::function<void()>([] {}), args...);
    s.onDone = P::get<n::OnDone>(std::function<void()>([] {}), args...);
    s.trailingLabel = P::get<n::TrailingLabel>(std::function<void()>([] {}), args...);
    s.isCollapsible = P::get<n::IsCollapsible>(false, args...);
    steps_.push_back(std::move(s));
}

} // namespace kompoz

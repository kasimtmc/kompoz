// Steppers (kotstep.hpp: KotStep 3's).

#include <kompoz/animated.hpp>
#include <kompoz/animation.hpp>
#include <kompoz/draw.hpp>
#include <kompoz/icons.hpp>
#include <kompoz/kotstep.hpp>
#include <kompoz/strings.hpp>

#include <algorithm>
#include <cmath>

namespace kompoz {

// ---- Styles ---------------------------------------------------------------------------------

const LineType LineType::Solid{};

StepStyle StepStyle::defaultTodo() { return {.stepColor = colors::Gray.copy(0.3f)}; }
StepStyle StepStyle::defaultCurrent() { return {.stepColor = colors::Blue}; }
StepStyle StepStyle::defaultDone() { return {.stepColor = colors::Green}; }

StepStyles StepStyles::default_(std::optional<StepStyle> onTodo, std::optional<StepStyle> onCurrent, std::optional<StepStyle> onDone) {
    return {onTodo.value_or(StepStyle::defaultTodo()), onCurrent.value_or(StepStyle::defaultCurrent()), onDone.value_or(StepStyle::defaultDone())};
}

LineStyle LineStyle::defaultTodo() { return {.lineColor = colors::Gray.copy(0.3f), .progressColor = colors::Gray.copy(0.3f)}; }
LineStyle LineStyle::defaultCurrent() { return {.lineColor = colors::Gray.copy(0.3f), .progressColor = colors::Blue}; }
LineStyle LineStyle::defaultDone() { return {.lineColor = colors::Gray.copy(0.3f), .progressColor = colors::Green}; }

LineStyles LineStyles::default_(std::optional<LineStyle> onTodo, std::optional<LineStyle> onCurrent, std::optional<LineStyle> onDone) {
    return {onTodo.value_or(LineStyle::defaultTodo()), onCurrent.value_or(LineStyle::defaultCurrent()), onDone.value_or(LineStyle::defaultDone())};
}

// ---- The scope ------------------------------------------------------------------------------

void KotStepScope::step(std::string title, std::function<void()> leadingLabel, std::function<void()> onClick, std::function<void()> onDone,
                        std::function<void()> trailingLabel, bool isCollapsible) {
    Step s;
    s.title = std::move(title);
    s.leadingLabel = std::move(leadingLabel);
    s.onClick = std::move(onClick);
    s.onDone = std::move(onDone);
    s.trailingLabel = std::move(trailingLabel);
    s.isCollapsible = isCollapsible;
    steps_.push_back(std::move(s));
}

void KotStepScope::step(ImageVector icon, std::function<void()> leadingLabel, std::function<void()> onClick, std::function<void()> onDone,
                        std::function<void()> trailingLabel, bool isCollapsible) {
    Step s;
    s.icon = std::move(icon);
    s.leadingLabel = std::move(leadingLabel);
    s.onClick = std::move(onClick);
    s.onDone = std::move(onDone);
    s.trailingLabel = std::move(trailingLabel);
    s.isCollapsible = isCollapsible;
    steps_.push_back(std::move(s));
}

void KotStepScope::step() {
    Step s;
    s.leadingLabel = s.trailingLabel = s.onClick = s.onDone = [] {};
    steps_.push_back(std::move(s));
}

// ---- The stepper ----------------------------------------------------------------------------

namespace detail {

StepState stepStateOf(float current, int index, bool ignoreCurrentState) {
    if (ignoreCurrentState) return current >= float(index) ? StepState::Done : StepState::Todo;
    if (current < 0) return StepState::Todo;
    int whole = int(current);
    if (index < whole) return StepState::Done;
    if (index == whole) return StepState::Current;
    return StepState::Todo;
}

float stepProgressOf(float current, int index) {
    if (current < 0) return 0;
    int whole = int(current);
    if (index == whole) return current - float(whole);
    return index < whole ? 1.f : 0.f;
}

} // namespace detail

namespace {

constexpr int kDurationMillis = 300;  // (KotStep's AnimationConstants)

const StepStyle& stepStyleFor(const StepStyles& s, StepState state) {
    return state == StepState::Done ? s.onDone : state == StepState::Current ? s.onCurrent : s.onTodo;
}
const LineStyle& lineStyleFor(const LineStyles& s, StepState state) {
    return state == StepState::Done ? s.onDone : state == StepState::Current ? s.onCurrent : s.onTodo;
}

// The labels' and the line's way in and out (KotStep's AnimationConstants): slid from before the
// start by a third (the line: half) of their size as they expand from it, in 300 ms.
EnterTransition slideExpandIn(bool vertical, float fraction) {
    AnimationSpec spec = tween(kDurationMillis);
    return vertical ? slideInVertically(-fraction, spec) + expandVertically(spec) : slideInHorizontally(-fraction, spec) + expandHorizontally(spec);
}
ExitTransition slideShrinkOut(bool vertical, float fraction) {
    AnimationSpec spec = tween(kDurationMillis);
    return vertical ? slideOutVertically(-fraction, spec) + shrinkVertically(spec) : slideOutHorizontally(-fraction, spec) + shrinkHorizontally(spec);
}

// A step's indicator (KotStep's StepIndicator): its color in its shape, or (no title, icon or
// content) a ring of it with a dot; a check mark once done; read out as the step and its state.
void stepIndicator(const KotStepScope::Step& step, int index, StepState state, float size, Color containerColor, const StepStyle& style,
                   bool showCheckMark) {
    bool plain = (!step.title || step.title->empty()) && !step.icon && !step.content;
    const Strings& strings = LocalStrings.current();
    std::string description = step.title && !step.title->empty() ? strings.step + ": " + *step.title : strings.step;
    std::string stateDescription = state == StepState::Done ? strings.stepCompleted : state == StepState::Current ? strings.stepCurrent : strings.stepNotCompleted;
    Modifier m = Modifier().size(size).clip(style.stepShape).zIndex(1).semantics({.contentDescription = description, .stateDescription = stateDescription});
    if (plain) m = m.border(size * 0.1f, containerColor, style.stepShape);
    else {
        m = m.background(containerColor);
        if (style.borderStyle.color.isSpecified()) m = m.border(style.borderStyle.width, style.borderStyle.color, style.borderStyle.shape);
    }
    m = m.testTag("kotstep_indicator_" + std::to_string(index));  // (KotStep's tags, for UI tests)
    // (by value: a content block runs again by itself when what it read changes)
    Box(m, Alignment::Center, [=] {
        // (an unspecified tint: the icon as it is, black)
        Color tint = style.iconStyle.iconTint.isSpecified() ? style.iconStyle.iconTint : colors::Black;
        if (state == StepState::Done && showCheckMark) detail::Icon(Icons::Filled::Done, "", Modifier().size(style.iconStyle.iconSize), tint);
        else if (step.title && !step.title->empty()) Text(*step.title, arg::style = style.textStyle);
        else if (step.icon) detail::Icon(*step.icon, "", Modifier().size(style.iconStyle.iconSize));
        else if (step.content) step.content();
        else Box(Modifier().size(size * 0.6f).background(containerColor, style.stepShape));
    });
}

// The line to the next step (KotStep's KotStepVerticalProgress and KotStepHorizontalProgress): its
// track, then the progress over it from its start, each solid, dashed or dotted (a dotted track
// isn't drawn once the step is done; the horizontal one's dots spread over its length).
void progressLine(bool vertical, const Modifier& modifier, float length, float thickness, Color trackColor, Color progressColor,
                  const LineStyle& style, float progress, StepState state) {
    auto animated = animateFloatAsState(std::clamp(progress, 0.f, 1.f), tween(kDurationMillis));
    LineType trackType = style.lineType, progressType = style.progressType;
    StrokeCap trackCap = style.lineStrokeCap, progressCap = style.progressStrokeCap;
    Modifier m = vertical ? modifier.width(thickness).height(length) : modifier.width(length).height(thickness);
    Canvas(m, [=](DrawScope& d) {
        Size size = d.size();
        float across = vertical ? size.width / 2 : size.height / 2, along = vertical ? size.height : size.width;
        auto at = [&](float t) { return vertical ? Offset{across, t} : Offset{t, across}; };
        auto line = [&](LineType type, Color color, StrokeCap cap, float end, bool track) {
            if (auto* dotted = std::get_if<LineType::Dotted>(&type.type)) {
                if (track && state == StepState::Done) return;
                float radius = thickness / 2, space = radius * 2 + dotted->gapLength;
                int dots = int(end / space);
                if (!vertical && dots > 0) space = end / float(dots);  // (spread over it)
                for (int i = 0; i < dots; ++i) d.drawCircle(color, radius, at(float(i) * space + radius));
                return;
            }
            std::optional<PathEffect> effect;
            if (auto* dashed = std::get_if<LineType::Dashed>(&type.type)) effect = PathEffect::dashPathEffect({dashed->dashLength, dashed->gapLength});
            d.drawLine(color, at(0), at(end), thickness, cap, effect);
        };
        line(trackType, trackColor, trackCap, along, true);
        float end = along * animated.get();
        if (end > 0) line(progressType, progressColor, progressCap, end, false);
    });
}

// A label slot (KotStep's VerticalLabelSlot and HorizontalLabelSlot): at least as wide (high) as
// the widest (highest) label so far, so that they line up; it slides and expands in and out.
void labelSlot(bool vertical, float reserved, const std::function<void()>& label, bool visible, const std::string& tag,
               std::function<void(Size)> onSize) {
    if (label) {
        Box((vertical ? Modifier().widthIn(reserved) : Modifier().heightIn(reserved)).testTag(tag), [=] {
            AnimatedVisibility(visible, Modifier(), slideExpandIn(vertical, 1.f / 3), slideShrinkOut(vertical, 1.f / 3), [=] {
                Box(Modifier().onSizeChanged(onSize), Alignment::Center, [=] { label(); });
            });
        });
    } else if (reserved > 0) {
        Box((vertical ? Modifier().width(reserved) : Modifier().height(reserved)).testTag(tag));
    }
}

struct Shared {
    MutableState<float> leading{0}, trailing{0};  // the widest (vertical) or highest (horizontal) labels so far
};

void stepItem(bool vertical, const std::function<float()>& currentStep, const KotStepScope::Step& step, const KotStepStyle& style, int index,
              bool isLast, const Shared& shared) {
    float current = currentStep();
    StepState state = detail::stepStateOf(current, index, style.ignoreCurrentState);
    float progress = detail::stepProgressOf(current, index);
    const StepStyle& stepStyle = stepStyleFor(style.stepStyle, state);
    const LineStyle& lineStyle = lineStyleFor(style.lineStyle, state);
    float maxSize = std::max({style.stepStyle.onTodo.stepSize, style.stepStyle.onCurrent.stepSize, style.stepStyle.onDone.stepSize});
    // (the state's colors and sizes, changing with it: Compose's transition, its springs)
    Color lineColor = animateColorAsState(lineStyle.lineColor).get();
    Color progressColor = animateColorAsState(lineStyle.progressColor).get();
    Color containerColor = animateColorAsState(stepStyle.stepColor).get();
    float stepSize = animateDpAsState(stepStyle.stepSize).get();
    float lineLength = animateDpAsState(lineStyle.lineLength).get();
    auto& contentVisible = rememberSaveable([] { return mutableStateOf(true); });
    auto& trailingSize = remember([] { return mutableStateOf<std::optional<float>>(std::nullopt); });
    // The line reaches past the step as far as its trailing label (a vertical one's: down; a
    // horizontal one's: across), at least its length.
    float lineSpan = trailingSize.get() ? std::max(*trailingSize.get() - stepSize, lineLength) : lineLength;
    bool visible = contentVisible.get();
    auto onLeading = [shared, vertical](Size s) {
        float v = vertical ? s.width : s.height;
        if (v > shared.leading.peek()) shared.leading.set(v);
    };
    auto onTrailing = [shared, vertical, trailingSize](Size s) {
        float v = vertical ? s.width : s.height;
        trailingSize.set(vertical ? s.height : s.width);
        if (v > shared.trailing.peek()) shared.trailing.set(v);
    };
    // A click toggles a collapsible step's labels and line, and is the step's.
    std::function<void()> onClick = step.onClick;
    bool collapsible = step.isCollapsible;
    std::string number = std::to_string(index);
    Modifier clickable = Modifier().testTag("kotstep_step_" + number).minimumInteractiveComponentSize().clickable(
        [contentVisible, collapsible, onClick] {
            if (collapsible) contentVisible.set(!contentVisible.peek());
            if (onClick) onClick();
        },
        ClickableOptions{.indication = Indication(false)});
    // (the blocks by value: each runs again by itself when what it read changes)
    auto line = [=] {
        if (isLast) return;
        AnimatedVisibility(visible, Modifier(), slideExpandIn(vertical, 0.5f), slideShrinkOut(vertical, 0.5f), [=] {
            const PaddingValues& p = lineStyle.linePadding;
            Modifier padding = vertical ? Modifier().padding(0, p.calculateTopPadding() + stepStyle.borderStyle.width, 0, p.calculateBottomPadding())
                                        : Modifier().padding(p.calculateStartPadding() + stepStyle.borderStyle.width, 0, p.calculateEndPadding(), 0);
            progressLine(vertical, padding, lineSpan, lineStyle.lineThickness, lineColor, progressColor, lineStyle, progress, state);
        });
    };
    auto indicator = [=] { stepIndicator(step, index, state, stepSize, containerColor, stepStyle, style.showCheckMarkOnDone); };
    if (vertical) {
        detail::Row(Modifier().fillMaxWidth(), detail::RowStyle{.horizontalArrangement = Arrangement::Start, .verticalAlignment = Alignment::Top}, [=] {
            labelSlot(true, shared.leading.get(), step.leadingLabel, visible, "kotstep_leading_label_" + number, onLeading);
            detail::Column(clickable, detail::ColumnStyle{.horizontalAlignment = Alignment::Start}, [=] {
                detail::Row(Modifier(), detail::RowStyle{.verticalAlignment = Alignment::Top}, [=] {
                    detail::Column(Modifier().width(maxSize), detail::ColumnStyle{.verticalArrangement = Arrangement::Center, .horizontalAlignment = Alignment::CenterHorizontally},
                           [=] {
                               indicator();
                               line();
                           });
                    labelSlot(true, shared.trailing.get(), step.trailingLabel, visible, "kotstep_trailing_label_" + number, onTrailing);
                });
            });
        });
    } else {
        detail::Column(Modifier().wrapContentWidth(), detail::ColumnStyle{.horizontalAlignment = Alignment::Start}, [=] {
            labelSlot(false, shared.leading.get(), step.leadingLabel, visible, "kotstep_leading_label_" + number, onLeading);
            detail::Row(clickable, detail::RowStyle{.horizontalArrangement = Arrangement::Start, .verticalAlignment = Alignment::CenterVertically}, [=] {
                indicator();
                line();
            });
            labelSlot(false, shared.trailing.get(), step.trailingLabel, visible, "kotstep_trailing_label_" + number, onTrailing);
        });
    }
}

} // namespace

namespace detail {

void KotStep(const Modifier& modifier, std::function<float()> currentStep, const KotStepStyle& style, std::function<void(KotStepScope&)> content,
             CallSite site) {
    KompozableScope scope(site);
    KotStepScope steps;
    if (content) content(steps);
    auto& shared = remember([] { return Shared{}; });
    bool vertical = style.stepLayoutStyle == StepLayoutStyle::Vertical;
    std::vector<KotStepScope::Step> list = steps.steps();
    KotStepStyle s = style;
    auto items = [=] {
        for (size_t i = 0; i < list.size(); ++i)
            key(int(i), [=] { stepItem(vertical, currentStep, list[i], s, int(i), i + 1 == list.size(), shared); });
    };
    if (vertical) Column(modifier, ColumnStyle{.horizontalAlignment = Alignment::Start}, items);
    else Row(Modifier().fillMaxWidth().then(modifier), RowStyle{.verticalAlignment = Alignment::Top}, items);
}

} // namespace detail

} // namespace kompoz

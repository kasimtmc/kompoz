// A text field for a number with − and + at its end (number_field.hpp).

#include <kompoz/coroutines.hpp>
#include <kompoz/icons.hpp>
#include <kompoz/interaction.hpp>
#include <kompoz/number_field.hpp>
#include <kompoz/state.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>

namespace kompoz {

namespace {

// As many places as `step` has (0.25: 2), up to 6.
int placesOf(double step) {
    for (int places = 0; places <= 6; ++places) {
        double scaled = step * std::pow(10.0, places);
        if (std::abs(scaled - std::round(scaled)) < 1e-6 * std::max(1.0, std::abs(scaled))) return places;
    }
    return 6;
}

double roundTo(double v, int places) {
    double scale = std::pow(10.0, places);
    return std::round(v * scale) / scale;
}

struct Format {
    int places = 0;
    std::string separator = ".";
    double from = 0, to = 0;

    double fit(double v) const { return roundTo(std::clamp(v, from, to), places); }
    std::string show(double v) const {
        v = roundTo(v, places);
        if (v == 0) v = 0;  // (no "-0")
        char buffer[64];
        std::snprintf(buffer, sizeof buffer, "%.*f", places, v);
        std::string text = buffer;
        if (places > 0) text.replace(text.find('.'), 1, separator);
        return text;
    }
    // The text as a number (either separator), none if it isn't one ("", "-", ",").
    std::optional<double> read(std::string text) const {
        if (separator != ".")
            for (size_t at; (at = text.find(separator)) != std::string::npos;) text.replace(at, separator.size(), ".");
        std::replace(text.begin(), text.end(), ',', '.');
        double v = 0;
        auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), v);
        if (error != std::errc() || end != text.data() + text.size() || text.empty()) return std::nullopt;
        return v;
    }
    // What typing (or pasting) leaves: its digits, its first separator (none for whole numbers), a
    // minus first where the range goes below 0; the rest dropped ("1 234,5" pasted: 1234,5). The
    // other separator typed becomes this one.
    std::string allowed(std::string proposed) const {
        std::string other = separator == "." ? "," : ".";
        for (size_t at; (at = proposed.find(other)) != std::string::npos;) proposed.replace(at, other.size(), separator);
        std::string kept;
        bool separatorSeen = false;
        for (size_t i = 0; i < proposed.size();) {
            if (std::isdigit(static_cast<unsigned char>(proposed[i]))) {
                kept += proposed[i++];
            } else if (proposed[i] == '-' && kept.empty() && from < 0) {
                kept += proposed[i++];
            } else if (places > 0 && !separatorSeen && proposed.compare(i, separator.size(), separator) == 0) {
                separatorSeen = true;
                kept += separator;
                i += separator.size();
            } else {
                ++i;
            }
        }
        return kept;
    }
};

// A − or + button: a click steps once; held, it steps on, faster than a click could.
void stepButton(const ImageVector& icon, const std::string& description, bool enabled, std::function<void()> step) {
    auto& source = remember([] { return MutableInteractionSource(); });
    auto latest = rememberUpdatedState(std::move(step));
    auto& repeated = remember([] { return std::make_shared<bool>(false); });  // (this press stepped on its own: its click doesn't)
    bool pressed = source.collectIsPressedAsState();
    LaunchedEffect(pressed && enabled, [pressed, enabled, latest, repeated = repeated]() -> Task {
        if (!pressed || !enabled) co_return;
        *repeated = false;
        co_await delay(std::chrono::milliseconds(400));
        while (true) {
            *repeated = true;
            if (const auto& s = latest.get()) s();
            co_await delay(std::chrono::milliseconds(60));
        }
    });
    detail::IconButton(
        [latest, repeated = repeated] {
            if (std::exchange(*repeated, false)) return;
            if (const auto& s = latest.get()) s();
        },
        Modifier(), IconButtonStyle{.enabled = enabled, .interactionSource = source}, [&] { detail::Icon(icon, description); });
}

} // namespace

void detail::NumberField(double value, std::function<void(double)> onValueChange, const Modifier& modifier, NumberFieldOptions options,
                         CallSite site) {
    KompozableScope scope(site);
    const Strings& strings = LocalStrings.current();
    double step = options.step > 0 ? std::abs(options.step) : 1;
    Format format{.places = options.wholeNumbers ? 0 : options.decimals >= 0 ? options.decimals : placesOf(step),
                  .separator = strings.decimalSeparator,
                  .from = std::min(options.valueFrom, options.valueTo),
                  .to = std::max(options.valueFrom, options.valueTo)};
    auto& state = remember([&] { return TextFieldState(format.show(value)); });
    auto& focused = remember([] { return std::make_shared<bool>(false); });
    auto& shownText = remember([&] { return std::make_shared<std::string>(format.show(value)); });  // what Kompoz last put there
    auto latest = rememberUpdatedState(std::make_tuple(value, std::move(onValueChange), format));
    TextFieldState field = state;

    // A new value: told (if it changed), and shown as it is.
    auto show = [field, shownText = shownText](const std::string& text) {
        *shownText = text;
        if (field.text() != text) field.setTextAndPlaceCursorAtEnd(text);
    };
    auto set = [latest, show](double v) {
        const auto& [current, change, f] = latest.get();
        v = f.fit(v);
        show(f.show(v));
        if (change && v != current) change(v);
    };
    // The text the user typed (not what Kompoz last showed): the value it reads as, else the value back.
    auto commit = [latest, field, set, show, shownText = shownText] {
        const auto& [current, change, f] = latest.get();
        if (field.text() == *shownText) return show(f.show(f.fit(current)));  // (untouched: a value set meanwhile stays)
        std::optional<double> typed = f.read(field.text());
        set(typed ? *typed : current);
    };
    auto stepBy = [latest, field, set, step](double steps) {
        const auto& [current, change, f] = latest.get();
        double base = f.read(field.text()).value_or(current);
        set(base + steps * step);
    };
    // The field itself focused (not its buttons): being edited. Left, what was typed becomes the
    // value; not being edited, the text follows the value.
    auto& own = remember([] { return MutableInteractionSource(); });
    MutableInteractionSource source = options.field.interactionSource.value_or(own);
    bool editing = source.collectIsFocusedAsState();
    SideEffect([focused = focused, format, value, editing, commit, show] {
        bool was = std::exchange(*focused, editing);
        if (was && !editing) return commit();
        if (!editing) show(format.show(format.fit(value)));
    });

    bool editable = options.field.enabled && !options.field.readOnly;
    double fitted = format.fit(value);
    TextFieldOptions f = options.field;
    f.singleLine = true;
    f.lineLimits.reset();
    f.keyboardOptions.keyboardType = format.places > 0 ? KeyboardType::Decimal : KeyboardType::Number;
    f.keyboardOptions.imeAction = ImeAction::Done;
    f.onSubmit = commit;
    f.inputTransformation = InputTransformation::byValue([format](const std::string&, const std::string& proposed) { return format.allowed(proposed); });
    // (by value: the field composes it in a scope of its own, again later)
    f.trailingIcon = [canDecrease = editable && fitted > format.from, canIncrease = editable && fitted < format.to, stepBy,
                      decrease = strings.decrease, increase = strings.increase] {
        detail::Row(Modifier(), {.verticalAlignment = Alignment::CenterVertically}, [&] {
            stepButton(Icons::Filled::Remove, decrease, canDecrease, [stepBy] { stepBy(-1); });
            stepButton(Icons::Filled::Add, increase, canIncrease, [stepBy] { stepBy(1); });
        });
    };
    f.interactionSource = source;
    // Up and Down step it, Page Up and Page Down ten times as far (in the field or on its buttons).
    Modifier m = modifier.onPreviewKeyEvent([editable, stepBy](const KeyEvent& e) {
        if (!editable || e.type != KeyEventType::KeyDown) return false;
        switch (e.key) {
        case Key::Up: stepBy(1); return true;
        case Key::Down: stepBy(-1); return true;
        case Key::PageUp: stepBy(10); return true;
        case Key::PageDown: stepBy(-10); return true;
        default: return false;
        }
    });
    // Its range and value to accessibility services, which can set it (within a finite range).
    if (std::isfinite(format.from) && std::isfinite(format.to)) {
        SemanticsProperties semantics{.progressBarRangeInfo = ProgressBarRangeInfo{float(fitted), float(format.from), float(format.to), 0}};
        if (editable)
            semantics.setProgress = [set](float to) {
                set(to);
                return true;
            };
        m = m.semantics(semantics);
    }
    if (options.outlined) OutlinedTextField(field, m, std::move(f));
    else TextField(field, m, std::move(f));
}

} // namespace kompoz

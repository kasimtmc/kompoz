#pragma once

// A text field for a number, with buttons that step it (a spinner): Material 3's TextField and
// OutlinedTextField with − and + at its end. Compose has none, so it is written as Compose's own
// fields are, its value an Int, a Float or a Double:
//
//   var quantity by remember { mutableStateOf(1) }
//   NumberField(value = quantity, onValueChange = { quantity = it }, valueRange = 1..99, label = { Text("Adet") })
//
//   var weight by remember { mutableStateOf(2.5) }
//   OutlinedNumberField(value = weight, onValueChange = { weight = it }, valueRange = 0.0..20.0, step = 0.5,
//                       suffix = "kg", label = { Text("Ağırlık") })
//
// The text is typed freely (digits, the language's decimal separator, a minus where the range
// goes below 0; anything else typed or pasted is dropped) and becomes the value as the field loses the focus or Enter is pressed: read,
// kept in the range and rounded to `decimals` places (an Int's to whole numbers). The buttons, Up
// and Down step it by `step` at once (held, the buttons repeat; Page Up and Page Down step ten
// times as far), each step a new value. `decimals` unset: as many as `step` has. The value shown
// follows the value while the field isn't being edited. Accessibility services see its range and
// can set it.

#include "material.hpp"
#include "named.hpp"
#include "widgets.hpp"

#include <cmath>
#include <functional>
#include <limits>
#include <type_traits>

namespace kompoz {

struct NumberFieldOptions {
    double valueFrom = -std::numeric_limits<double>::infinity(), valueTo = std::numeric_limits<double>::infinity();
    double step = 1;
    int decimals = -1;      // places after the separator; -1: as many as `step` has
    bool wholeNumbers = false;  // an Int's: no separator, values rounded to whole numbers
    bool outlined = false;  // OutlinedNumberField's look
    // The field's own (label, placeholder, supporting text, prefix and suffix, a leading icon,
    // error, enabled, read-only, text style, colors, shape, interaction source); its text,
    // keyboard, line limits and trailing icon are the number field's.
    TextFieldOptions field;
};

namespace detail {
void NumberField(double value, std::function<void(double)> onValueChange, const Modifier& modifier, NumberFieldOptions options,
                 CallSite site = CallSite::current());
template <bool Outlined>
struct NumberFieldImpl {
    template <class... A>
    static void call(CallSite site, A&&... args) {
        using P = Params<names::Value, names::OnValueChange, names::Modifier, names::ValueRange, names::Step, names::Decimals, names::Enabled,
                         names::ReadOnly, names::TextStyle, names::Label, names::Placeholder, names::LeadingIcon, names::Prefix, names::Suffix,
                         names::SupportingText, names::IsError, names::InteractionSource, names::Shape, names::TextFieldColors, names::Colors>;
        static_assert(P::check<A...>());
        using T = std::remove_cvref_t<decltype(P::arg<names::Value>(args...))>;
        static_assert(std::is_arithmetic_v<T>, "kompoz: NumberField's value is a number (an Int, a Float or a Double)");
        constexpr bool whole = std::is_integral_v<T>;
        std::function<void(T)> onValueChange = P::arg<names::OnValueChange>(args...);
        NumberFieldOptions options;
        options.outlined = Outlined;
        options.wholeNumbers = whole;
        if constexpr (P::given<names::ValueRange, A...>()) {
            const auto& range = P::arg<names::ValueRange>(args...);
            if constexpr (requires { range.first; range.last; }) options.valueFrom = double(range.first), options.valueTo = double(range.last);
            else options.valueFrom = double(range.first), options.valueTo = double(range.second);
        }
        if constexpr (P::given<names::Step, A...>()) options.step = double(P::arg<names::Step>(args...));
        P::set<names::Decimals>(options.decimals, args...);
        TextFieldOptions& f = options.field;
        P::set<names::Enabled>(f.enabled, args...);
        P::set<names::ReadOnly>(f.readOnly, args...);
        P::set<names::TextStyle>(f.textStyle, args...);
        detail::textOrContent<names::Label>(f.label, f.labelContent, args...);
        detail::textOrContent<names::Placeholder>(f.placeholder, f.placeholderContent, args...);
        P::set<names::LeadingIcon>(f.leadingIcon, args...);
        P::set<names::Prefix>(f.prefix, args...);
        P::set<names::Suffix>(f.suffix, args...);
        detail::textOrContent<names::SupportingText>(f.supportingText, f.supportingTextContent, args...);
        P::set<names::IsError>(f.isError, args...);
        P::set<names::InteractionSource>(f.interactionSource, args...);
        P::set<names::Shape>(f.shape, args...);
        P::set<names::TextFieldColors>(f.colors, args...);
        P::set<names::Colors>(f.colors, args...);
        std::function<void(double)> changed;
        if (onValueChange)
            changed = [onValueChange](double v) {
                if constexpr (whole) onValueChange(T(std::llround(v)));
                else onValueChange(T(v));
            };
        NumberField(double(P::arg<names::Value>(args...)), std::move(changed), P::get<names::Modifier>(Modifier{}, args...), std::move(options),
                    site);
    }
};
} // namespace detail
inline constexpr Composable<detail::NumberFieldImpl<false>> NumberField;
inline constexpr Composable<detail::NumberFieldImpl<true>> OutlinedNumberField;

} // namespace kompoz

#pragma once

// A one-time code typed in boxes, a character each (a verification code, a PIN). Compose has
// none; it is written as Compose's own text fields are:
//
//   var code by remember { mutableStateOf("") }
//   OtpField(value = code, onValueChange = { code = it }, length = 6, onComplete = { verify(it) })
//
// One text field under the boxes: typing fills the next box, Backspace empties the last, a code
// pasted fills them all at once (only the characters the keyboard type takes: digits for Number
// and NumberPassword, else letters and digits; the rest dropped). The box the next character goes
// in is outlined in primary (error: isError), the caret blinking in it. onComplete is told the code
// as the last box is filled. obscureText shows dots for the characters typed (a PIN).

#include "named.hpp"
#include "widgets.hpp"

#include <functional>
#include <string>

namespace kompoz {

struct OtpFieldOptions {
    int length = 6;
    bool enabled = true;
    bool isError = false;
    bool obscureText = false;
    KeyboardType keyboardType = KeyboardType::Number;
    std::function<void(std::string)> onComplete;
    TextStyle textStyle;  // the characters' (MaterialTheme's headlineSmall, centered, by default)
    std::optional<MutableInteractionSource> interactionSource;
};

namespace detail {
void OtpField(const std::string& value, std::function<void(std::string)> onValueChange, const Modifier& modifier, const OtpFieldOptions& options,
              CallSite site = CallSite::current());
struct OtpFieldImpl {
    using P = Params<names::Value, names::OnValueChange, names::Modifier, names::Length, names::Enabled, names::IsError, names::ObscureText,
                     names::KeyboardType, names::OnComplete, names::TextStyle, names::InteractionSource>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        const std::string& value = P::arg<names::Value>(args...);
        std::function<void(std::string)> onValueChange = P::arg<names::OnValueChange>(args...);
        OtpFieldOptions options;
        P::set<names::Length>(options.length, args...);
        P::set<names::Enabled>(options.enabled, args...);
        P::set<names::IsError>(options.isError, args...);
        P::set<names::ObscureText>(options.obscureText, args...);
        P::set<names::KeyboardType>(options.keyboardType, args...);
        P::set<names::OnComplete>(options.onComplete, args...);
        P::set<names::TextStyle>(options.textStyle, args...);
        P::set<names::InteractionSource>(options.interactionSource, args...);
        OtpField(value, std::move(onValueChange), P::get<names::Modifier>(Modifier{}, args...), options, site);
    }
};
} // namespace detail
inline constexpr Composable<detail::OtpFieldImpl> OtpField;

} // namespace kompoz

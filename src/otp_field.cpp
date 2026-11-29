// A one-time code typed in boxes (otp_field.hpp).

#include <kompoz/animation.hpp>
#include <kompoz/interaction.hpp>
#include <kompoz/otp_field.hpp>
#include <kompoz/state.hpp>

#include <algorithm>
#include <string>
#include <vector>

namespace kompoz {

namespace {

// The code points of `text`, each as its bytes.
std::vector<std::string> charactersOf(const std::string& text) {
    std::vector<std::string> out;
    for (size_t i = 0; i < text.size();) {
        size_t start = i;
        utf8::next(text, i);
        out.push_back(text.substr(start, i - start));
    }
    return out;
}

// What the boxes take of `text`: the characters the keyboard's type allows (digits; or letters
// and digits), as many as there are boxes.
std::string codeOf(const std::string& text, bool digitsOnly, int length) {
    std::string kept;
    int count = 0;
    for (size_t i = 0; i < text.size() && count < length;) {
        size_t start = i;
        char32_t c = utf8::next(text, i);
        bool digit = c >= U'0' && c <= U'9';
        bool letter = (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z') || (c >= 0xC0 && c != 0xD7 && c != 0xF7 && c < 0x2000);
        if (digit || (!digitsOnly && letter)) {
            kept.append(text, start, i - start);
            ++count;
        }
    }
    return kept;
}

} // namespace

void detail::OtpField(const std::string& value, std::function<void(std::string)> onValueChange, const Modifier& modifier,
                      const OtpFieldOptions& options, CallSite site) {
    KompozableScope scope(site);
    const ColorScheme& cs = colorScheme();
    int length = std::max(1, options.length);
    bool digitsOnly = options.keyboardType == KeyboardType::Number || options.keyboardType == KeyboardType::NumberPassword ||
                      options.keyboardType == KeyboardType::Phone;
    std::string code = codeOf(value, digitsOnly, length);
    std::vector<std::string> characters = charactersOf(code);
    auto& own = remember([] { return MutableInteractionSource(); });
    MutableInteractionSource source = options.interactionSource.value_or(own);
    bool focused = source.collectIsFocusedAsState();
    auto latest = rememberUpdatedState(std::make_tuple(std::move(onValueChange), options.onComplete, code));
    // The caret in the box the next character goes in: on half a second, off half a second.
    InfiniteState<float> blink = rememberInfiniteTransition().animateFloat(0.f, 2.f, infiniteRepeatable(tween(1000, 0, LinearEasing)));

    TextFieldOptions f;
    f.singleLine = true;
    f.enabled = options.enabled;
    f.keyboardOptions.keyboardType = options.keyboardType;
    f.keyboardOptions.imeAction = ImeAction::Done;
    f.keyboardOptions.autoCorrect = false;
    f.interactionSource = source;
    f.inputTransformation = InputTransformation::byValue([digitsOnly, length](const std::string&, const std::string& proposed) {
        return codeOf(proposed, digitsOnly, length);
    });
    // The field itself unseen under the boxes (its text, caret and selection clear): it takes the
    // typing, the taps and accessibility services' reading.
    f.colors.focusedTextColor = f.colors.unfocusedTextColor = f.colors.disabledTextColor = colors::Transparent;
    f.colors.cursorColor = f.colors.errorCursorColor = colors::Transparent;
    f.colors.textSelectionColors = TextSelectionColors{colors::Transparent, colors::Transparent};
    TextStyle style = options.textStyle;
    if (!style.font) style.font = typography().headlineSmall;
    if (!style.color) style.color = options.enabled ? cs.onSurface : cs.onSurface.copy(0.38f);
    style.textAlign = TextAlign::Center;
    f.decorator = [characters, length, focused, style, blink, error = options.isError, enabled = options.enabled,
                   obscure = options.obscureText, cs](const Content& innerTextField) {
        detail::Box(Modifier(), [&] {
            detail::Box(Modifier().matchParentSize(), innerTextField);
            detail::Row(Modifier().hideFromAccessibility(), {.horizontalArrangement = Arrangement::spacedBy(8)}, [&] {
                int next = std::min(int(characters.size()), length - 1);  // the box the next character goes in (the last, full)
                for (int i = 0; i < length; ++i) {
                    bool current = focused && i == next;
                    Color border = !enabled ? cs.onSurface.copy(0.12f) : error ? cs.error : current ? cs.primary : cs.outline;
                    float width = current || (error && enabled) ? 2.f : 1.f;
                    detail::Box(Modifier().size(48, 56).border(width, border, RoundedCornerShape(8)), Alignment::Center, [&] {
                        if (i < int(characters.size())) {
                            detail::Text(obscure ? std::string("•") : characters[size_t(i)], Modifier(), style);
                        } else if (current) {
                            detail::Box(Modifier()
                                            .size(2, 24)
                                            .graphicsLayer([blink](GraphicsLayerScope& l) { l.alpha = blink.value() < 1 ? 1.f : 0.f; })
                                            .background(error ? cs.error : cs.primary));
                        }
                    });
                }
            });
        });
    };
    // Each edit told; onComplete too as the last box is filled.
    auto changed = [latest, length](std::string next) {
        const auto& [change, complete, before] = latest.get();
        auto change2 = change;
        auto complete2 = complete;
        bool filled = int(charactersOf(next).size()) == length && int(charactersOf(before).size()) != length;
        if (change2) change2(next);
        if (filled && complete2) complete2(next);
    };
    // As wide as its boxes (a BasicTextField is 280 dp by default), unless the modifier says otherwise.
    BasicTextField(code, std::move(changed), modifier.width(48.f * float(length) + 8.f * float(length - 1)), std::move(f));
}

} // namespace kompoz

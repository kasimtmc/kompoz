#pragma once

// A text field that turns what is typed into chips (tags, recipients, topics). Compose has none;
// this is dokar3's ChipTextField's API (Compose Multiplatform's best known), Material 3's:
//
//   val state = rememberChipTextFieldState<Chip>()
//   ChipTextField(state = state, onSubmit = { text -> Chip(text) }, label = { Text("Etiketler") })
//
//   class AvatarChip(text: String, val avatarUrl: String) : Chip(text)
//   val people = rememberChipTextFieldState<AvatarChip>()
//   OutlinedChipTextField(state = people, value = value, onValueChange = { value = it },
//                         onSubmit = { AvatarChip(it, urlOf(it)) }, chipLeadingIcon = { chip -> Avatar(chip) })
//
// Enter (Done) gives onSubmit what was typed (nothing typed: nothing); the chip it returns is added
// and the text cleared (none returned, std::nullopt: nothing added). Backspace in the empty text
// removes the last chip. A chip's text is edited where it is (unless readOnlyChips): tapped, it
// takes the keyboard; emptied, Backspace removes it; Enter goes on to the next chip or the text.
// Each chip ends with a button that removes it (chipTrailingIcon; CloseButton by default) and may
// start with an icon of its own (chipLeadingIcon). The chips wrap over lines before the text, in
// a TextField's or an OutlinedTextField's frame (label, placeholder, icons, colors, shape), or in
// none (BasicChipTextField, its decorationBox around them).

#include "material.hpp"
#include "named.hpp"
#include "state.hpp"
#include "widgets.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

namespace kompoz {

// A chip: its text (observable: edited where it is), and its identity, which copies share (a
// class of your own derives from it: class AvatarChip(text: String, val url: String) : Chip(text)).
class Chip {
public:
    explicit Chip(std::string text = {});
    virtual ~Chip() = default;
    std::string text() const;
    friend bool operator==(const Chip& a, const Chip& b) { return a.data_ == b.data_; }

    struct Data;
    std::shared_ptr<Data> data_;
};

namespace detail {
// What a chip field's state holds whatever its chips' class: which has the keyboard.
struct ChipFieldFocus {
    MutableState<int> focusedChip = mutableStateOf(-1);
    MutableState<bool> textFieldFocused = mutableStateOf(false);
    FocusRequester textField;
};
void focusChipData(const Chip& chip);
void freeChipFocus(const Chip& chip);
template <class T>
void focusChip(const std::vector<T>& chips, int index) {
    if (index >= 0 && index < int(chips.size())) focusChipData(chips[size_t(index)]);
}
template <class T>
void clearChipFocus(const std::vector<T>& chips, int index) {
    if (index >= 0 && index < int(chips.size())) freeChipFocus(chips[size_t(index)]);
}
} // namespace detail

// The chips of a ChipTextField (dokar3's ChipTextFieldState<T>): observable, changed from code
// too; which one has the keyboard, moved from code.
template <class T = Chip>
class ChipTextFieldState {
    static_assert(std::is_base_of_v<Chip, T>, "kompoz: a ChipTextFieldState's chips are Chips (class MyChip(…) : Chip(text))");

public:
    explicit ChipTextFieldState(std::vector<T> chips = {}) : data_(std::make_shared<Data>()) { data_->chips.set(std::move(chips)); }
    std::vector<T> chips() const { return data_->chips.get(); }
    void setChips(std::vector<T> chips) const { data_->chips.set(std::move(chips)); }
    void addChip(T chip) const {
        std::vector<T> now = data_->chips.peek();
        now.push_back(std::move(chip));
        data_->chips.set(std::move(now));
    }
    void removeChip(const T& chip) const {
        std::vector<T> now = data_->chips.peek();
        std::erase_if(now, [&](const T& c) { return c == chip; });
        data_->chips.set(std::move(now));
    }
    int focusedChipIndex() const { return data_->focusedChip.get(); }
    bool isTextFieldFocused() const { return data_->textFieldFocused.get(); }
    void focusChip(int index) const { detail::focusChip(data_->chips.peek(), index); }
    void clearChipFocus(int index) const { detail::clearChipFocus(data_->chips.peek(), index); }
    void focusTextField() const { data_->textField.requestFocus(); }
    void clearTextFieldFocus() const { data_->textField.freeFocus(); }
    friend bool operator==(const ChipTextFieldState& a, const ChipTextFieldState& b) { return a.data_ == b.data_; }

    struct Data : detail::ChipFieldFocus {
        MutableState<std::vector<T>> chips = mutableStateOf(std::vector<T>());
    };
    std::shared_ptr<Data> data_;
};

// rememberChipTextFieldState<Chip>(), rememberChipTextFieldState(chips = listOf(…)): its chips
// the ones given at first.
template <class T = Chip>
ChipTextFieldState<T> rememberChipTextFieldState(std::vector<T> chips = {}, CallSite site = CallSite::current()) {
    return remember([&] { return ChipTextFieldState<T>(std::move(chips)); }, site);
}
template <class T = void, class N>
    requires(detail::anyNamedArgument<N>)
auto rememberChipTextFieldState(N&& chips, CallSite site = CallSite::current()) {
    using P = detail::Params<detail::names::Chips>;
    static_assert(P::check<N>());
    auto given = P::arg<detail::names::Chips>(chips);
    using E = typename std::remove_cvref_t<decltype(given)>::value_type;
    using C = std::conditional_t<std::is_void_v<T>, E, T>;
    return rememberChipTextFieldState<C>(std::vector<C>(given.begin(), given.end()), site);
}

// How chips look (dokar3's ChipStyle): their shape, caret, border, text and background, focused,
// not focused and disabled.
struct ChipStyle {
    Shape shape = RoundedCornerShape(8);
    Color cursorColor;
    float focusedBorderWidth = 1, unfocusedBorderWidth = 1, disabledBorderWidth = 1;
    Color focusedBorderColor, unfocusedBorderColor, disabledBorderColor;
    Color focusedTextColor, unfocusedTextColor, disabledTextColor;
    Color focusedBackgroundColor, unfocusedBackgroundColor, disabledBackgroundColor;
    friend bool operator==(const ChipStyle&, const ChipStyle&) = default;
};

namespace detail {
ChipStyle defaultChipStyle();  // MaterialTheme's: shapes.small, primary caret, outline borders, onSurface text, no background
struct ChipStyleImpl {
    using P = Params<names::Shape, names::CursorColor, names::FocusedBorderWidth, names::UnfocusedBorderWidth, names::DisabledBorderWidth,
                     names::FocusedBorderColor, names::UnfocusedBorderColor, names::DisabledBorderColor, names::FocusedTextColor,
                     names::UnfocusedTextColor, names::DisabledTextColor, names::FocusedBackgroundColor, names::UnfocusedBackgroundColor,
                     names::DisabledBackgroundColor>;
    template <class... A>
    static ChipStyle call(CallSite, A&&... args) {
        static_assert(P::check<A...>());
        ChipStyle s = defaultChipStyle();
        // (the unfocused and disabled ones follow the focused one given, as dokar3's defaults do)
        P::set<names::Shape>(s.shape, args...);
        P::set<names::CursorColor>(s.cursorColor, args...);
        P::set<names::FocusedBorderWidth>(s.focusedBorderWidth, args...);
        P::set<names::UnfocusedBorderWidth>(s.unfocusedBorderWidth, args...);
        P::set<names::DisabledBorderWidth>(s.disabledBorderWidth, args...);
        if constexpr (P::given<names::FocusedBorderColor, A...>()) {
            s.focusedBorderColor = s.unfocusedBorderColor = Color(P::arg<names::FocusedBorderColor>(args...));
            s.disabledBorderColor = s.focusedBorderColor.copy(0.38f);
        }
        P::set<names::UnfocusedBorderColor>(s.unfocusedBorderColor, args...);
        P::set<names::DisabledBorderColor>(s.disabledBorderColor, args...);
        if constexpr (P::given<names::FocusedTextColor, A...>()) {
            s.focusedTextColor = s.unfocusedTextColor = Color(P::arg<names::FocusedTextColor>(args...));
            s.disabledTextColor = s.focusedTextColor.copy(0.38f);
        }
        P::set<names::UnfocusedTextColor>(s.unfocusedTextColor, args...);
        P::set<names::DisabledTextColor>(s.disabledTextColor, args...);
        if constexpr (P::given<names::FocusedBackgroundColor, A...>())
            s.focusedBackgroundColor = s.unfocusedBackgroundColor = s.disabledBackgroundColor = Color(P::arg<names::FocusedBackgroundColor>(args...));
        P::set<names::UnfocusedBackgroundColor>(s.unfocusedBackgroundColor, args...);
        P::set<names::DisabledBackgroundColor>(s.disabledBackgroundColor, args...);
        return s;
    }
};
} // namespace detail
namespace ChipTextFieldDefaults {
// ChipTextFieldDefaults.chipStyle(shape = …, focusedBorderColor = …, …).
inline constexpr Composable<detail::ChipStyleImpl> chipStyle;
} // namespace ChipTextFieldDefaults

namespace detail {
// What a chip field draws and does, whatever its chips' class (the state's typed parts reached
// through these).
struct ChipFieldOptions {
    std::shared_ptr<ChipFieldFocus> focus;
    std::function<std::vector<Chip>()> chips;          // (as Chips: their texts and identities)
    std::function<void(size_t)> removeAt;
    std::function<bool(const std::string&)> submit;  // onSubmit; true: a chip was added
    std::function<void(size_t)> chipLeadingIcon, chipTrailingIcon;  // composed for the chip at an index
    bool defaultTrailingIcon = true;                                // CloseButton
    std::function<void(size_t)> onChipClick, onChipLongClick;
    bool readOnly = false, readOnlyChips = false;
    float chipVerticalSpacing = 4, chipHorizontalSpacing = 4;
    std::optional<ChipStyle> chipStyle;
    std::optional<PaddingValues> contentPadding;
    Modifier innerModifier;
    std::function<void(const Content& innerTextField)> decorationBox;  // BasicChipTextField's
    TextFieldOptions field;  // label, placeholder, icons, error, enabled, keyboard, text style, colors, shape, interaction source
};
enum class ChipFieldKind { Basic, Filled, Outlined };
void ChipTextField(ChipFieldKind kind, const std::optional<std::string>& value, std::function<void(std::string)> onValueChange,
                   const Modifier& modifier, ChipFieldOptions options, CallSite site);
// A chip's button that removes it (dokar3's CloseButton): a small ×.
void ChipCloseButton(std::function<void()> remove, bool enabled, CallSite site = CallSite::current());

template <ChipFieldKind Kind>
struct ChipTextFieldImpl {
    template <class... A>
    static void call(CallSite site, A&&... args) {
        using P = Params<names::State, names::Value, names::OnValueChange, names::OnSubmit, names::Modifier, names::InnerModifier, names::Enabled,
                         names::ReadOnly, names::ReadOnlyChips, names::IsError, names::KeyboardOptions, names::TextStyle, names::ChipStyle,
                         names::Label, names::Placeholder, names::LeadingIcon, names::TrailingIcon, names::ChipVerticalSpacing,
                         names::ChipHorizontalSpacing, names::ChipLeadingIcon, names::ChipTrailingIcon, names::OnChipClick, names::OnChipLongClick,
                         names::InteractionSource, names::Shape, names::Colors, names::TextFieldColors, names::ContentPadding, names::DecorationBox>;
        static_assert(P::check<A...>());
        auto state = P::arg<names::State>(args...);
        using S = std::remove_cvref_t<decltype(state)>;
        using T = std::remove_cvref_t<decltype(std::declval<S>().chips())>::value_type;
        ChipFieldOptions o;
        auto data = state.data_;
        o.focus = data;
        o.chips = [data] {
            std::vector<Chip> out;
            for (const T& c : data->chips.get()) out.push_back(static_cast<const Chip&>(c));
            return out;
        };
        o.removeAt = [state](size_t i) {
            std::vector<T> now = state.data_->chips.peek();
            if (i < now.size()) state.removeChip(now[i]);
        };
        auto onSubmit = P::arg<names::OnSubmit>(args...);
        o.submit = [state, onSubmit](const std::string& text) {
            std::optional<T> made;
            auto result = onSubmit(text);
            if constexpr (requires { result.has_value(); }) {  // (std::optional: a nullable's, none made)
                if (result.has_value()) made.emplace(std::move(*result));
            } else {
                made.emplace(std::move(result));
            }
            if (!made) return false;
            state.addChip(std::move(*made));
            return true;
        };
        if constexpr (P::given<names::ChipLeadingIcon, A...>()) {
            auto icon = P::arg<names::ChipLeadingIcon>(args...);
            o.chipLeadingIcon = [state, icon](size_t i) {
                std::vector<T> now = state.data_->chips.peek();
                if (i < now.size()) icon(now[i]);
            };
        }
        if constexpr (P::given<names::ChipTrailingIcon, A...>()) {
            auto icon = P::arg<names::ChipTrailingIcon>(args...);
            o.defaultTrailingIcon = false;
            o.chipTrailingIcon = [state, icon](size_t i) {
                std::vector<T> now = state.data_->chips.peek();
                if (i < now.size()) icon(now[i]);
            };
        }
        if constexpr (P::given<names::OnChipClick, A...>()) {
            auto click = P::arg<names::OnChipClick>(args...);
            o.onChipClick = [state, click](size_t i) {
                std::vector<T> now = state.data_->chips.peek();
                if (i < now.size()) click(now[i]);
            };
        }
        if constexpr (P::given<names::OnChipLongClick, A...>()) {
            auto click = P::arg<names::OnChipLongClick>(args...);
            o.onChipLongClick = [state, click](size_t i) {
                std::vector<T> now = state.data_->chips.peek();
                if (i < now.size()) click(now[i]);
            };
        }
        P::set<names::ReadOnly>(o.readOnly, args...);
        o.readOnlyChips = o.readOnly;
        P::set<names::ReadOnlyChips>(o.readOnlyChips, args...);
        P::set<names::ChipVerticalSpacing>(o.chipVerticalSpacing, args...);
        P::set<names::ChipHorizontalSpacing>(o.chipHorizontalSpacing, args...);
        P::set<names::ChipStyle>(o.chipStyle, args...);
        P::set<names::ContentPadding>(o.contentPadding, args...);
        P::set<names::InnerModifier>(o.innerModifier, args...);
        P::set<names::DecorationBox>(o.decorationBox, args...);
        TextFieldOptions& f = o.field;
        P::set<names::Enabled>(f.enabled, args...);
        P::set<names::IsError>(f.isError, args...);
        P::set<names::KeyboardOptions>(f.keyboardOptions, args...);
        P::set<names::TextStyle>(f.textStyle, args...);
        detail::textOrContent<names::Label>(f.label, f.labelContent, args...);
        detail::textOrContent<names::Placeholder>(f.placeholder, f.placeholderContent, args...);
        P::set<names::LeadingIcon>(f.leadingIcon, args...);
        P::set<names::TrailingIcon>(f.trailingIcon, args...);
        P::set<names::InteractionSource>(f.interactionSource, args...);
        P::set<names::Shape>(f.shape, args...);
        P::set<names::Colors>(f.colors, args...);
        P::set<names::TextFieldColors>(f.colors, args...);
        // The text typed: the caller's (value, onValueChange), else the field's own (none given).
        std::optional<std::string> value;
        std::function<void(std::string)> onValueChange;
        if constexpr (P::given<names::Value, A...>()) {
            value = std::string(P::arg<names::Value>(args...));
            onValueChange = P::arg<names::OnValueChange>(args...);
        }
        ChipTextField(Kind, value, std::move(onValueChange), P::get<names::Modifier>(Modifier{}, args...), std::move(o), site);
    }
};
} // namespace detail
inline constexpr Composable<detail::ChipTextFieldImpl<detail::ChipFieldKind::Filled>> ChipTextField;
inline constexpr Composable<detail::ChipTextFieldImpl<detail::ChipFieldKind::Outlined>> OutlinedChipTextField;
inline constexpr Composable<detail::ChipTextFieldImpl<detail::ChipFieldKind::Basic>> BasicChipTextField;

// The button that removes `chip` from `state` (dokar3's CloseButton(state, chip)): a chip's
// trailing icon by default; written as one's own trailing icon, it comes back after others.
template <class T>
void CloseButton(const ChipTextFieldState<T>& state, const T& chip, CallSite site = CallSite::current()) {
    detail::ChipCloseButton([state, chip] { state.removeChip(chip); }, true, site);
}

} // namespace kompoz

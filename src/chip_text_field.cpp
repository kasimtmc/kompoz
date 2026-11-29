// A text field that turns what is typed into chips (chip_text_field.hpp).

#include <kompoz/chip_text_field.hpp>
#include <kompoz/icons.hpp>
#include <kompoz/state.hpp>
#include <kompoz/text_measure.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace kompoz {

struct Chip::Data {
    MutableState<std::string> text;
    FocusRequester focus;
};

Chip::Chip(std::string text) : data_(std::make_shared<Data>(Data{mutableStateOf(std::move(text)), FocusRequester()})) {}
std::string Chip::text() const { return data_->text.get(); }

void detail::focusChipData(const Chip& chip) { chip.data_->focus.requestFocus(); }
void detail::freeChipFocus(const Chip& chip) { chip.data_->focus.freeFocus(); }

ChipStyle detail::defaultChipStyle() {
    const ColorScheme& cs = colorScheme();
    return {.shape = RoundedCornerShape(8),  // (Material 3's shapes.small)
            .cursorColor = cs.primary,
            .focusedBorderColor = cs.outline,
            .unfocusedBorderColor = cs.outline,
            .disabledBorderColor = cs.outline.copy(0.38f),
            .focusedTextColor = cs.onSurface,
            .unfocusedTextColor = cs.onSurface,
            .disabledTextColor = cs.onSurface.copy(0.38f),
            .focusedBackgroundColor = colors::Transparent,
            .unfocusedBackgroundColor = colors::Transparent,
            .disabledBackgroundColor = colors::Transparent};
}

void detail::ChipCloseButton(std::function<void()> remove, bool enabled, CallSite site) {
    KompozableScope scope(site);
    detail::Box(Modifier().size(24).clip(CircleShape).clickable(std::move(remove), enabled), Alignment::Center,
                [&] { detail::Icon(Icons::Filled::Close, LocalStrings.current().remove, Modifier().size(16)); });
}

namespace {

constexpr float kMinTextWidth = 64;  // the text typed after the chips: on their last line if this much is left

// The chips, and the text field last: the chips along lines (wrapping), the text field on the
// last one's line if there is room for it, else a line of its own, as wide as what is left.
LayoutMeasurePolicy chipsPolicy(float horizontal, float vertical) {
    return [horizontal, vertical](const std::vector<Measurable>& children, const Constraints& c) {
        float maxWidth = c.hasBoundedWidth() ? c.maxWidth : 480;
        struct Item {
            Placeable p;
            float x;
            int line;
        };
        std::vector<Item> items;
        std::vector<float> lineHeights{0};
        float x = 0;
        for (size_t i = 0; i < children.size(); ++i) {
            bool text = i + 1 == children.size();
            Placeable p{};
            if (text) {
                float left = maxWidth - x;
                if (x > 0 && left < kMinTextWidth) {
                    lineHeights.push_back(0);
                    x = 0, left = maxWidth;
                }
                p = children[i].measure({left, left, 0, kInfinity});
            } else {
                p = children[i].measure({0, maxWidth, 0, kInfinity});
                if (x > 0 && x + p.width > maxWidth) {
                    lineHeights.push_back(0);
                    x = 0;
                }
            }
            items.push_back({p, x, int(lineHeights.size()) - 1});
            lineHeights.back() = std::max(lineHeights.back(), p.height);
            x += p.width + horizontal;
        }
        std::vector<float> lineTops(lineHeights.size(), 0);
        float height = 0;
        for (size_t l = 0; l < lineHeights.size(); ++l) {
            lineTops[l] = height;
            height += lineHeights[l] + (l + 1 < lineHeights.size() ? vertical : 0);
        }
        for (Item& item : items)  // (each centered in its line)
            item.p.place(item.x, lineTops[size_t(item.line)] + (lineHeights[size_t(item.line)] - item.p.height) / 2);
        return c.constrain({maxWidth, height});
    };
}

} // namespace

void detail::ChipTextField(ChipFieldKind kind, const std::optional<std::string>& value, std::function<void(std::string)> onValueChange,
                           const Modifier& modifier, ChipFieldOptions o, CallSite site) {
    KompozableScope scope(site);
    auto own = remember([] { return mutableStateOf(std::string()); });  // (the text typed, when the caller keeps none)
    std::string text = value ? *value : own.get();
    std::function<void(std::string)> setText = value ? std::move(onValueChange) : std::function<void(std::string)>([own](std::string v) {
        own.set(std::move(v));
    });
    std::vector<Chip> chips = o.chips();
    ChipStyle style = o.chipStyle.value_or(defaultChipStyle());
    bool enabled = o.field.enabled;
    std::shared_ptr<ChipFieldFocus> focus = o.focus;
    // The text as last edited (not as last composed: Enter may come in the same frame as the
    // typing, an input method's commit and its Enter together).
    auto& lastEdit = remember([] { return std::make_shared<std::string>(); });
    *lastEdit = text;
    std::shared_ptr<std::string> edited = lastEdit;
    setText = [edited, set = std::move(setText)](std::string v) {
        *edited = v;
        if (set) set(std::move(v));
    };
    auto latest = rememberUpdatedState(std::make_pair(edited, setText));
    auto measurer = rememberTextMeasurer();
    TextStyle chipText{.font = typography().bodyMedium};

    // Enter (Done): what was typed becomes a chip, if onSubmit makes one; the text is cleared.
    auto submit = o.submit;
    TextFieldOptions f = o.field;
    f.singleLine = true;
    f.lineLimits.reset();
    f.readOnly = o.readOnly;
    f.keyboardOptions.imeAction = ImeAction::Done;
    f.onSubmit = [latest, submit] {
        const auto& [edited, set] = latest.get();
        std::string typed = *edited;
        if (typed.empty() || !submit) return;
        std::function<void(std::string)> clear = set;
        if (submit(typed) && clear) clear("");
    };
    if (!chips.empty()) {  // (the label up and the placeholder gone over the chips)
        f.labelPosition.alwaysMinimize = true;
        f.placeholder.clear();
        f.placeholderContent = {};
    }

    // A chip: its text (edited where it is, unless readOnlyChips), its icons, its border.
    auto chipView = [=](size_t i, const Chip& chip) {
        int index = int(i);
        bool focused = focus->focusedChip.get() == index;
        Color border = !enabled ? style.disabledBorderColor : focused ? style.focusedBorderColor : style.unfocusedBorderColor;
        Color background = !enabled ? style.disabledBackgroundColor : focused ? style.focusedBackgroundColor : style.unfocusedBackgroundColor;
        Color textColor = !enabled ? style.disabledTextColor : focused ? style.focusedTextColor : style.unfocusedTextColor;
        float width = !enabled ? style.disabledBorderWidth : focused ? style.focusedBorderWidth : style.unfocusedBorderWidth;
        Modifier m = Modifier().heightIn(32).border(width, border, style.shape).background(background, style.shape).clip(style.shape);
        if (o.onChipClick || o.onChipLongClick)
            m = m.combinedClickable([click = o.onChipClick, i] { if (click) click(i); },
                                    [click = o.onChipLongClick, i] { if (click) click(i); }, {}, enabled);
        bool hasTrailing = o.defaultTrailingIcon || bool(o.chipTrailingIcon);
        detail::Row(m.padding(o.chipLeadingIcon ? 4.f : 8.f, 0, hasTrailing ? 4.f : 8.f, 0), {.verticalAlignment = Alignment::CenterVertically}, [&] {
            if (o.chipLeadingIcon) detail::Box(Modifier().padding(0, 0, 4, 0), [&] { o.chipLeadingIcon(i); });
            TextStyle look = chipText;
            look.color = textColor;
            std::string label = chip.text();
            if (o.readOnlyChips || !enabled) {
                detail::Text(label, Modifier(), look);
            } else {
                // Edited where it is: as wide as its text and the caret.
                float w = std::ceil(measurer.measure(label.empty() ? std::string(" ") : label, look).size().width) + 2;
                TextFieldOptions edit;
                edit.singleLine = true;
                edit.textStyle = look;
                edit.colors.cursorColor = style.cursorColor;
                edit.keyboardOptions.imeAction = ImeAction::Done;
                std::vector<Chip> all = chips;
                edit.onSubmit = [focus, all, i] {  // on to the next chip, or the text
                    if (i + 1 < all.size()) focusChipData(all[i + 1]);
                    else focus->textField.requestFocus();
                };
                auto data = chip.data_;
                auto remove = o.removeAt;
                detail::BasicTextField(label, [data](std::string v) { data->text.set(std::move(v)); },
                                       Modifier()
                                           .width(w)
                                           .focusRequester(data->focus)
                                           .onFocusChanged([focus, index](FocusState s) {
                                               if (s.hasFocus) focus->focusedChip.set(index);  // (its text inside has it)
                                               else if (focus->focusedChip.peek() == index) focus->focusedChip.set(-1);
                                           })
                                           .onPreviewKeyEvent([data, remove, focus, all, i](const KeyEvent& e) {
                                               // Emptied: Backspace removes it, the keyboard going to the one before (or the text).
                                               if (e.type != KeyEventType::KeyDown || e.key != Key::Backspace || !data->text.peek().empty()) return false;
                                               if (i > 0) focusChipData(all[i - 1]);
                                               else focus->textField.requestFocus();
                                               if (remove) remove(i);
                                               return true;
                                           }),
                                       std::move(edit));
            }
            if (o.defaultTrailingIcon) {
                auto remove = o.removeAt;
                detail::ChipCloseButton([remove, i] { if (remove) remove(i); }, enabled && !o.readOnly);
            } else if (o.chipTrailingIcon) {
                o.chipTrailingIcon(i);
            }
        });
    };
    // The chips and, after them, the text (all values: the field composes them again later on its own).
    auto chipsArea = [=](const Content& innerTextField, PaddingValues padding) {
        auto removeLast = o.removeAt;
        size_t count = chips.size();
        detail::Layout(
            Modifier().padding(padding).then(o.innerModifier),
            [&] {
                for (size_t i = 0; i < chips.size(); ++i) key(chips[i].data_.get(), [&] { chipView(i, chips[i]); });
                detail::Box(Modifier()
                                .focusRequester(focus->textField)
                                .onFocusChanged([focus](FocusState s) { focus->textFieldFocused.set(s.hasFocus); })
                                .onPreviewKeyEvent([latest, removeLast, count](const KeyEvent& e) {
                                    // Nothing typed: Backspace removes the last chip.
                                    if (e.type != KeyEventType::KeyDown || e.key != Key::Backspace || count == 0) return false;
                                    if (!latest.get().first->empty() || !removeLast) return false;
                                    removeLast(count - 1);
                                    return true;
                                }),
                            innerTextField);
            },
            chipsPolicy(o.chipHorizontalSpacing, o.chipVerticalSpacing), CallSite::current());
    };
    if (kind == ChipFieldKind::Basic) {
        PaddingValues padding = o.contentPadding.value_or(PaddingValues{});
        auto box = o.decorationBox;
        f.decorator = [chipsArea, padding, box](const Content& innerTextField) {
            Content area = [chipsArea, padding, innerTextField] { chipsArea(innerTextField, padding); };
            if (box) box(area);
            else area();
        };
        detail::BasicTextField(text, setText, modifier, std::move(f));
        return;
    }
    std::optional<PaddingValues> given = o.contentPadding;
    f.innerDecorator = [chipsArea, given](const Content& innerTextField, PaddingValues padding) { chipsArea(innerTextField, given.value_or(padding)); };
    if (kind == ChipFieldKind::Outlined) detail::OutlinedTextField(text, setText, modifier, std::move(f));
    else detail::TextField(text, setText, modifier, std::move(f));
}

} // namespace kompoz

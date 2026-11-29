#pragma once

// A part of the screen that opens and closes (an accordion's section, "show details"): Compose has
// none; this is Compose Unstyled's Disclosure, which leaves the look to you:
//
//   var expanded by remember { mutableStateOf(false) }
//   Disclosure(expanded = expanded, onExpandedChange = { expanded = it }) {
//       DisclosureButton { Text(if (expanded) "Ayrıntıları gizle" else "Ayrıntıları göster") }
//       DisclosedContent { Text("…") }
//   }
//
// DisclosureButton opens and closes it (a click, Enter, Space; accessibility services: a button,
// expanded or collapsed, with an expand or collapse action); DisclosedContent is composed while it
// is open, coming in with `enter` and going with `exit` (by default fading as it grows and
// shrinks). An accordion is disclosures one under another, the one open the app's state (only
// one at a time, or several). UnstyledDisclosure, UnstyledDisclosureButton and
// UnstyledDisclosedContent are the same (Compose Unstyled 2's names).

#include "animated.hpp"
#include "interaction.hpp"
#include "layout.hpp"
#include "named.hpp"

#include <functional>
#include <optional>

namespace kompoz {

namespace detail {
void Disclosure(bool expanded, std::function<void(bool)> onExpandedChange, const Modifier& modifier, const Content& content,
                CallSite site = CallSite::current());
struct DisclosureImpl {
    using P = Params<names::Expanded, names::OnExpandedChange, names::Modifier, Block>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        static_assert(P::blockGiven<A...>(), "kompoz: Disclosure takes a block: its button and content");
        Disclosure(bool(P::arg<names::Expanded>(args...)), std::function<void(bool)>(P::arg<names::OnExpandedChange>(args...)),
                   P::get<names::Modifier>(Modifier{}, args...), P::block(std::forward<A>(args)...), site);
    }
};

struct DisclosureButtonOptions {
    bool enabled = true;
    PaddingValues contentPadding;
    std::optional<Indication> indication;  // unset: LocalIndication's; Indication(false): none (indication = null)
    std::optional<MutableInteractionSource> interactionSource;
    Alignment contentAlignment = Alignment::CenterStart;
};
void DisclosureButton(const Modifier& modifier, const DisclosureButtonOptions& options, const Content& content,
                      CallSite site = CallSite::current());
struct DisclosureButtonImpl {
    using P = Params<names::Modifier, names::Enabled, names::ContentPadding, names::Indication, names::InteractionSource,
                     names::ContentAlignment, Block>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        static_assert(P::blockGiven<A...>(), "kompoz: DisclosureButton takes a block: its content");
        DisclosureButtonOptions o;
        P::set<names::Enabled>(o.enabled, args...);
        P::set<names::ContentPadding>(o.contentPadding, args...);
        if constexpr (P::given<names::Indication, A...>()) {
            auto&& given = P::arg<names::Indication>(args...);
            if constexpr (requires { std::remove_cvref_t<decltype(given)>::kompozNull; }) o.indication = Indication(false);
            else o.indication = Indication(given);
        }
        if constexpr (P::given<names::InteractionSource, A...>()) {
            auto&& source = P::arg<names::InteractionSource>(args...);
            if constexpr (!requires { std::remove_cvref_t<decltype(source)>::kompozNull; }) o.interactionSource = source;
        }
        P::set<names::ContentAlignment>(o.contentAlignment, args...);
        DisclosureButton(P::get<names::Modifier>(Modifier{}, args...), o, P::block(std::forward<A>(args)...), site);
    }
};

void DisclosedContent(const Modifier& modifier, const EnterTransition& enter, const ExitTransition& exit, const Content& content,
                      CallSite site = CallSite::current());
struct DisclosedContentImpl {
    using P = Params<names::Modifier, names::Enter, names::Exit, Block>;
    template <class... A>
    static void call(CallSite site, A&&... args) {
        static_assert(P::check<A...>());
        static_assert(P::blockGiven<A...>(), "kompoz: DisclosedContent takes a block: its content");
        DisclosedContent(P::get<names::Modifier>(Modifier{}, args...), P::get<names::Enter>(fadeIn() + expandVertically(), args...),
                         P::get<names::Exit>(fadeOut() + shrinkVertically(), args...), P::block(std::forward<A>(args)...), site);
    }
};
} // namespace detail
inline constexpr Composable<detail::DisclosureImpl> Disclosure;
inline constexpr Composable<detail::DisclosureButtonImpl> DisclosureButton;
inline constexpr Composable<detail::DisclosedContentImpl> DisclosedContent;
inline constexpr Composable<detail::DisclosureImpl> UnstyledDisclosure;
inline constexpr Composable<detail::DisclosureButtonImpl> UnstyledDisclosureButton;
inline constexpr Composable<detail::DisclosedContentImpl> UnstyledDisclosedContent;

} // namespace kompoz

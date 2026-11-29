// A part of the screen that opens and closes (disclosure.hpp).

#include <kompoz/disclosure.hpp>
#include <kompoz/strings.hpp>
#include <kompoz/widgets.hpp>

#include <cstdio>
#include <cstdlib>
#include <memory>

namespace kompoz {

namespace {

struct DisclosureData {
    bool expanded = false;
    std::function<void(bool)> onExpandedChange;
    void toggle() const {
        if (onExpandedChange) onExpandedChange(!expanded);
    }
};

// The disclosure its button and content are in.
const KompozitionLocal<std::shared_ptr<DisclosureData>> LocalDisclosure{nullptr};

std::shared_ptr<DisclosureData> disclosureFor(const char* what) {
    std::shared_ptr<DisclosureData> d = LocalDisclosure.current();
    if (!d) {
        std::fprintf(stderr, "kompoz: %s outside a Disclosure's content\n", what);
        std::abort();
    }
    return d;
}

} // namespace

void detail::Disclosure(bool expanded, std::function<void(bool)> onExpandedChange, const Modifier& modifier, const Content& content,
                        CallSite site) {
    KompozableScope scope(site);
    auto data = std::make_shared<DisclosureData>(DisclosureData{expanded, std::move(onExpandedChange)});
    detail::Column(modifier, [&] { KompozitionLocalProvider({LocalDisclosure.provides(data)}, content); });
}

void detail::DisclosureButton(const Modifier& modifier, const DisclosureButtonOptions& o, const Content& content, CallSite site) {
    KompozableScope scope(site);
    std::shared_ptr<DisclosureData> d = disclosureFor("DisclosureButton");
    const Strings& strings = LocalStrings.current();
    // To accessibility services: a button, expanded or collapsed, that expands or collapses it.
    SemanticsProperties semantics{.stateDescription = d->expanded ? strings.expanded : strings.collapsed};
    semantics.role = SemanticsRole::Button;
    if (o.enabled) semantics.customActions.push_back({d->expanded ? strings.collapse : strings.expand, [d] {
                                                          d->toggle();
                                                          return true;
                                                      }});
    detail::Box(modifier.semantics(semantics)
                    .clickable([d] { d->toggle(); }, ClickableOptions{.enabled = o.enabled, .interactionSource = o.interactionSource,
                                                                      .indication = o.indication})
                    .padding(o.contentPadding),
                o.contentAlignment, content);
}

void detail::DisclosedContent(const Modifier& modifier, const EnterTransition& enter, const ExitTransition& exit, const Content& content,
                              CallSite site) {
    KompozableScope scope(site);
    std::shared_ptr<DisclosureData> d = disclosureFor("DisclosedContent");
    detail::AnimatedVisibility(d->expanded, modifier, enter, exit, content);
}

} // namespace kompoz

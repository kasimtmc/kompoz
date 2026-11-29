// Masks shown over a field's text (widgets.hpp's MaskVisualTransformation, MaskOutputTransformation).

#include <kompoz/widgets.hpp>

#include <string>
#include <vector>

namespace kompoz {

namespace {

// The mask in code points: each one's bytes, and whether it is a place for a character typed.
struct MaskPart {
    std::string text;
    bool place = false;
};

std::vector<MaskPart> partsOf(const std::string& mask, char32_t maskChar) {
    std::vector<MaskPart> parts;
    for (size_t i = 0; i < mask.size();) {
        size_t start = i;
        char32_t c = utf8::next(mask, i);
        parts.push_back({mask.substr(start, i - start), c == maskChar});
    }
    return parts;
}

// The code points' starts in `text`, its length last.
std::vector<int> starts(const std::string& text) {
    std::vector<int> out;
    for (size_t i = 0; i < text.size();) {
        out.push_back(int(i));
        utf8::next(text, i);
    }
    out.push_back(int(text.size()));
    return out;
}

} // namespace

VisualTransformation MaskVisualTransformation(std::string mask, char32_t maskChar) {
    std::vector<MaskPart> parts = partsOf(mask, maskChar);
    return VisualTransformation([parts](const AnnotatedString& typed) {
        const std::string& text = typed.text();
        std::vector<int> from = starts(text);  // the characters typed (from.back(): the end)
        size_t count = from.size() - 1;
        // Shown: the mask's own parts before each character it has a place for (not after the
        // last one typed), the character, then those beyond its places as they are.
        std::string shown;
        std::vector<int> at(count + 1);  // where each character typed is shown
        size_t next = 0;                 // the next character typed
        for (const MaskPart& part : parts) {
            if (next == count) break;
            if (!part.place) {
                shown += part.text;
                continue;
            }
            at[next] = int(shown.size());
            shown.append(text, size_t(from[next]), size_t(from[next + 1] - from[next]));
            ++next;
        }
        for (; next < count; ++next) {
            at[next] = int(shown.size());
            shown.append(text, size_t(from[next]), size_t(from[next + 1] - from[next]));
        }
        at[count] = int(shown.size());
        int shownLength = int(shown.size());
        OffsetMapping mapping{
            [from, at](int offset) {  // a character's start: where it is shown; the end: the shown text's
                for (size_t k = 0; k < from.size(); ++k)
                    if (from[k] >= offset) return at[k];
                return at.back();
            },
            [from, at, shownLength](int offset) {  // in the mask's own parts: before the character they lead to
                if (offset >= shownLength) return from.back();
                for (size_t k = 0; k + 1 < at.size(); ++k)
                    if (at[k] >= offset) return from[k];
                return from.back();
            }};
        return TransformedText{AnnotatedString(shown), mapping};
    });
}

OutputTransformation MaskOutputTransformation(std::string mask, char32_t maskChar) {
    std::vector<MaskPart> parts = partsOf(mask, maskChar);
    return OutputTransformation{[parts](TextFieldBuffer& buffer) {
        int at = 0;  // in the buffer, as it grows
        for (const MaskPart& part : parts) {
            if (at >= buffer.length()) break;  // (nothing typed beyond: no more of the mask)
            if (!part.place) {
                buffer.insert(at, part.text);
                at += int(part.text.size());
                continue;
            }
            size_t i = size_t(at);
            utf8::next(buffer.text(), i);  // over the character typed in this place
            at = int(i);
        }
    }};
}

} // namespace kompoz

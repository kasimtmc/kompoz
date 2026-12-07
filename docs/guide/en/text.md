# Text

Showing text, styling it, letting the user select it, and taking text input. Kompoz shapes text with HarfBuzz, lays out right-to-left scripts, and falls back to the system's fonts for characters the bundled font lacks.

## Showing text

`Text` shows a string with the current style (`LocalTextStyle`) in the current content color:

```kotlin body
Text("Hello, world")
Text("A title", style = MaterialTheme.typography.titleLarge)
Text("A note", modifier = Modifier.padding(8.dp), color = MaterialTheme.colorScheme.onSurfaceVariant)
```

It takes the text, then Compose's parameters, by place or by name: `modifier`, `color`, `fontSize`, `fontStyle`, `fontWeight`, `fontFamily`, `letterSpacing`, `textDecoration`, `textAlign`, `lineHeight`, `overflow`, `softWrap`, `maxLines`, `minLines`, `onTextLayout`, `style`, `autoSize`. Text sizes are in sp, scaled by the system's font size.

## Styling text

A `TextStyle` holds a text's look: `style = …` gives a whole one (a theme's type style, `typography().titleLarge`, too), and what is given by name goes over it. Its fields, which Text also takes by name unless said otherwise:

| Field | What it does |
|---|---|
| `font` | A whole `Font`: Material's type styles (`typography().bodyLarge`) are fonts (only in a `TextStyle`). |
| `fontSize` | The size: a number of sp, or `1.2.em` relative to the current size. |
| `fontWeight` | `FontWeight.Normal`, `Medium`, `Bold`, or `W100` … `W900`. |
| `color` | The color; unset, `LocalContentColor`. |
| `textAlign` | `TextAlign.Start`, `Center`, `End`, `Justify`. |
| `textDecoration` | `TextDecoration.Underline`, `LineThrough`. |
| `maxLines`, `minLines` | How many lines it may take (0: no limit), and at least. |
| `fontStyle` | `FontStyle.Italic`. |
| `fontFamily` | `FontFamily.Serif`, `Monospace`, or one made from files. |
| `letterSpacing` | Extra space after each character. |
| `fontFeatureSettings` | OpenType features as CSS writes them: `"tnum"`, `"smcp"` (only in a `TextStyle`). |
| `overflow` | What the last line shows when cut off: `TextOverflow.Clip`, `Ellipsis`, `StartEllipsis`, `MiddleEllipsis`. |
| `softWrap` | `false`: one line per paragraph. |
| `autoSize` | The font size that fits the space: `TextAutoSize.StepBased(12.sp, 48.sp)`. |
| `lineHeight` | sp from one baseline to the next. |

Give only the ones you need, in any order:

```kotlin body
#! val article = ""
Text(article, modifier = Modifier.fillMaxWidth(), fontWeight = FontWeight.Medium, textAlign = TextAlign.Justify, maxLines = 3, overflow = TextOverflow.Ellipsis)
```

## Several styles in one text

An `AnnotatedString` carries styles over parts of its text, as Compose's does. Build one with `buildAnnotatedString`:

```kotlin
#! fun openTerms() {}
@Kompozable
fun Terms() {
    Text(buildAnnotatedString {
        append("By continuing you accept the ")
        withLink(LinkAnnotation.Clickable("terms") { openTerms() }) { append("terms") }
        append(". ")
        withStyle(SpanStyle(fontWeight = FontWeight.Bold)) { append("No refunds.") }
    })
}
```

- `withStyle(SpanStyle, content)` styles what `content` appends; spans nest, inner ones win. `SpanStyle` has `fontSize`, `fontWeight`, `fontStyle`, `fontFamily`, `color`, `textDecoration`, `background`, `letterSpacing`, `brush`…
- `withStyle(ParagraphStyle, content)` makes a paragraph with its own alignment, indent and line height.
- `withLink(LinkAnnotation.Clickable(tag) { … }) { … }` makes what the block appends clickable, underlined in the primary color; `LinkAnnotation.Url(url)` opens a web address. Kompoz's `withLink({ … }) { … }` takes the click alone.
- `pushStyle`/`pop`, `addStyle(style, start, end)` and string annotations work as in Compose.

`AnnotatedString.fromHtml` turns simple HTML (`<b>`, `<i>`, `<u>`, `<a href>`, `<br>`, `<p>`, lists) into an annotated string.

## Fonts

Kompoz bundles Noto Sans in three weights (regular, medium and bold) and uses the system's fonts for everything it lacks: symbols, emoji, CJK, other scripts. `FontFamily.Serif` and `FontFamily.Monospace` use the system's where it has them. `FontFamily.fromFiles` makes a family from font files (Kompoz's; Compose's `FontFamily(Font(…))` names resources).

Your own fonts are asset files:

```kotlin
val Lora = FontFamily.fromFiles(listOf(FontFile("fonts/Lora-Regular.ttf"), FontFile("fonts/Lora-Bold.ttf", FontWeight.Bold)))

@Kompozable
fun Quote(text: String) {
    Text(text, fontSize = 20.sp, fontStyle = FontStyle.Italic, fontFamily = Lora)
}
```

A weight without a file of its own is made from the nearest one (bold ones emboldened); a missing italic is slanted. A variable font can be listed several times with `FontVariation` settings for each weight. See [Resources](resources.md) for where asset files go.

## Selecting text

Text isn't selectable by default. Inside a `SelectionContainer`, it is: one selection across all its texts, with handles on touch screens, a Copy action, mouse dragging and Ctrl+C:

```kotlin body
SelectionContainer {
    Column {
        Text("Order number")
        Text("KMP-2026-0042", fontWeight = FontWeight.Bold)
        DisableSelection { Text("(not selectable)") }
    }
}
```

## Text fields

`TextField` (filled) and `OutlinedTextField` are Material's text fields. As in Compose, their text is either hoisted, with a value and a callback, or kept in a `TextFieldState`.

### With a value and a callback

```kotlin
@Kompozable
fun EmailField() {
    var email by rememberSaveable { mutableStateOf("") }
    OutlinedTextField(
        value = email,
        onValueChange = { email = it },
        modifier = Modifier.fillMaxWidth(),
        singleLine = true,
        label = { Text("Email") },
        supportingText = { Text("We never share it") },
        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Email, imeAction = ImeAction.Next),
    )
}
```

### With a TextFieldState

A `TextFieldState` keeps the text and its selection, and an undo history:

```kotlin
#! fun send(text: String) {}
@Kompozable
fun Kompozer() {
    val message = rememberTextFieldState()
    Row(modifier = Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        OutlinedTextField(
            state = message,
            modifier = Modifier.weight(1f),
            lineLimits = TextFieldLineLimits.MultiLine(maxHeightInLines = 4),
            placeholder = { Text("Message") },
        )
        IconButton(onClick = { send(message.text.toString()); message.clearText() }) {
            Icon(Icons.AutoMirrored.Filled.Send, contentDescription = "Send")
        }
    }
}
```

`text` and `selection` are observable. `edit { … }` changes both at once (its block on a `TextFieldBuffer`); `undoState.undo()` undoes, and the field also undoes with Ctrl+Z. `InputTransformation.maxLength(10)` limits what can be typed, and an `OutputTransformation` changes how the text is shown without changing it.

### Options

| Option | What it does |
|---|---|
| `singleLine`, `minLines`, `maxLines`; `lineLimits` | One line (Enter runs the keyboard action), or how many lines it shows before scrolling; `TextFieldLineLimits.SingleLine` or `MultiLine(min, max)` with a state. |
| `label`, `placeholder` | A label that floats above the text, and a hint shown while it is empty: composables, `label = { Text("…") }`, as in Compose (a string will do too). |
| `prefix`, `suffix` | Text before and after the input, such as a currency or a unit (strings here, where Compose takes composables). |
| `leadingIcon`, `trailingIcon` | Composables at the ends. |
| `supportingText`, `isError` | A line under the field (a composable, or a string), and the error colors. |
| `keyboardOptions` | The keyboard's type (`Email`, `Number`, `Password`…), its action key (`Next`, `Done`, `Search`…), capitalization and autocorrect. |
| `keyboardActions`, `onSubmit` | What the action key does. |
| `visualTransformation` | How the text is shown, not what it is, as Compose's: `PasswordVisualTransformation()` (or `VisualTransformation.Password`) shows dots; `VisualTransformation { text -> TransformedText(styled, offsetMapping) }` styles it (syntax colors, a rich text's spans, paragraph styles), its lines as tall as their own text, or adds characters with an `OffsetMapping` (`OffsetMapping.Identity` where none are added). |
| `enabled`, `readOnly` | Disabled, or focusable and selectable but not editable. |

`BasicTextField` is a field with no decoration, for designs of your own; its `decorator` option draws around the text.

On Android, the soft keyboard shows suggestions and autocorrects, and its type and action key follow `keyboardOptions`. On desktops, fields have the usual keyboard editing: Ctrl+arrows by word, Home and End, Shift to select, double click for a word.

### Number fields

A field for a number, with − and + at its end, is a `NumberField` (or `OutlinedNumberField`). Compose has none; Kompoz's is written as its text fields are, its value an `Int`, a `Float` or a `Double`:

```kotlin
@Kompozable
fun Order() {
    var quantity by remember { mutableStateOf(1) }
    var weight by remember { mutableStateOf(2.5) }
    Column {
        NumberField(value = quantity, onValueChange = { quantity = it }, valueRange = 1..99, label = { Text("Quantity") })
        OutlinedNumberField(value = weight, onValueChange = { weight = it }, valueRange = 0.0..20.0, step = 0.5,
                            suffix = "kg", label = { Text("Weight") })
    }
}
```

The text is typed freely: digits, the language's decimal separator (`Strings`' `decimalSeparator`: "." in English, "," in Turkish; the other one typed becomes it), and a minus where `valueRange` goes below 0; anything else typed or pasted is dropped. It becomes the value when the field loses the focus or Enter is pressed: read, kept in `valueRange` and rounded to `decimals` places (by default as many as `step` has; an `Int`'s to whole numbers). The buttons step it by `step` at once (held, they repeat) and stop at the range's ends; Up and Down step it from the keyboard, Page Up and Page Down ten steps. While the field isn't being edited, its text follows the value. Its label, placeholder, supporting text, prefix, suffix, leading icon, error and colors are a text field's; accessibility services see its range and value and can set it.

### Masks

A phone number, a card, an IBAN or a date is easier to read in its usual shape. `MaskVisualTransformation(mask)` shows the text typed in the mask's `#` places, its other characters between them as far as the text goes; the value stays the characters typed, and the caret steps over what the mask adds. Compose has none (apps write this one themselves); `MaskOutputTransformation(mask)` is the same for a field with a `TextFieldState`. What may be typed is the field's to say:

```kotlin
@Kompozable
fun Phone() {
    var phone by remember { mutableStateOf("") }
    TextField(
        value = phone,
        onValueChange = { phone = it },   // 5551234567
        visualTransformation = MaskVisualTransformation("(###) ### ## ##"),   // shown (555) 123 45 67
        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Phone),
        label = { Text("Phone") },
    )
}
```

`maskChar` names another character for the places. Characters typed beyond the mask's places follow it as they are.

### One-time codes

A verification code or a PIN typed in boxes, a character each, is an `OtpField`. Compose has none; Kompoz's is written as its text fields are:

```kotlin
@Kompozable
fun Verify(onCode: (String) -> Unit) {
    var code by remember { mutableStateOf("") }
    OtpField(value = code, onValueChange = { code = it }, length = 6, onComplete = { onCode(it) })
}
```

Typing fills the next box and Backspace empties the last one; a code pasted fills them all at once. Only the characters `keyboardType` takes are kept (digits for `Number`, the default, and `NumberPassword`; letters and digits otherwise), as many as there are boxes. The box the next character goes in is outlined in the primary color, the caret blinking in it; `isError` outlines them in the error color, `obscureText` shows dots (a PIN). `onComplete` is told the code as the last box fills. Accessibility services read it as one text field.

### Chips typed in a field

Tags, recipients or topics typed one after another and shown as chips are a `ChipTextField` (or `OutlinedChipTextField`, or `BasicChipTextField` without a frame). Compose has none; Kompoz has the API of dokar3's ChipTextField, Compose Multiplatform's best known:

```kotlin
class Person(name: String, val initial: String) : Chip(name)

@Kompozable
fun Recipients() {
    val state = rememberChipTextFieldState<Person>()
    OutlinedChipTextField(
        state = state,
        onSubmit = { name -> Person(name, name.take(1)) },
        label = { Text("To") },
        chipLeadingIcon = { person -> Text(person.initial, modifier = Modifier.padding(4.dp)) },
    )
}
```

Enter gives `onSubmit` what was typed; the chip it returns is added and the text cleared (nothing typed: nothing; written in C++, `onSubmit` may return `std::nullopt` to add none). Backspace with nothing typed removes the last chip. A chip's text is edited where it is (tap it; `readOnlyChips = true` keeps chips as they are): emptied, Backspace removes it, and Enter goes on to the next chip or the text. Each chip ends with a × that removes it (`chipTrailingIcon` puts something else there; `CloseButton(state, chip)` is the ×) and may start with `chipLeadingIcon`; `onChipClick` and `onChipLongClick` hear taps on them. The chips wrap over lines before the text, in a text field's frame: `label`, `placeholder`, `leadingIcon`, `trailingIcon`, `isError`, `colors`, `shape`. A class of one's own derived from `Chip` carries what a chip needs (an avatar, a color). `ChipTextFieldState` holds the chips (`chips`, `addChip`, `removeChip`, which one has the keyboard: `focusedChipIndex`, `focusChip`, `focusTextField`); `ChipTextFieldDefaults.chipStyle(…)` sets their shape, border, text and background colors. `value` and `onValueChange` keep the text typed, as a `TextField`'s, when you need it.

### Focus

A `FocusRequester` moves focus to a field from code, and `focusManager()` clears it:

```kotlin
@Kompozable
fun Search() {
    val query = rememberTextFieldState()
    val focus = remember { FocusRequester() }
    LaunchedEffect(Unit) {
        focus.requestFocus()   // focus the field when the screen opens
    }
    OutlinedTextField(state = query, modifier = Modifier.fillMaxWidth().focusRequester(focus), lineLimits = TextFieldLineLimits.SingleLine, label = { Text("Search") })
}
```

## Rich text

A text field with bold, italic, colored and linked text, headings and lists is a `RichTextEditor`: Compose has none; Kompoz has the API of Compose Rich Editor. A `RichTextState` holds the text and its styles; its functions change the selection's text, or with no selection what is typed next, and its properties tell the selection's style, for a toolbar:

```kotlin
@Kompozable
fun Notes() {
    val state = rememberRichTextState { setHtml("<p>Merhaba <b>dünya</b></p>") }
    Column {
        Row {
            IconToggleButton(checked = state.currentSpanStyle.fontWeight == FontWeight.Bold,
                             onCheckedChange = { state.toggleSpanStyle(SpanStyle(fontWeight = FontWeight.Bold)) }) {
                Icon(Icons.Filled.FormatBold, "Bold")
            }
            IconToggleButton(checked = state.isUnorderedList, onCheckedChange = { state.toggleUnorderedList() }) {
                Icon(Icons.Filled.FormatListBulleted, "List")
            }
            IconButton(onClick = { state.history.undo() }, enabled = state.history.canUndo) { Icon(Icons.Filled.Undo, "Undo") }
        }
        RichTextEditor(state = state, modifier = Modifier.fillMaxWidth())
        Text(state.toMarkdown())
    }
}
```

- Character styles: `toggleSpanStyle(SpanStyle(…))`, `addSpanStyle`, `removeSpanStyle` (with a `TextRange` too), `currentSpanStyle`, `getSpanStyle(range)`.
- Paragraphs: `toggleParagraphStyle(ParagraphStyle(textAlign = …))`, `currentParagraphStyle`; `setHeadingStyle(HeadingStyle.H2)`, `currentHeadingStyle`.
- Links: `addLink(text = …, url = …)`, `addLinkToSelection(url = …)`, `updateLink(url = …)`, `removeLink()`, `isLink`, `selectedLinkText`, `selectedLinkUrl`. Code spans: `toggleCodeSpan()`, `isCodeSpan`.
- Lists: `toggleUnorderedList()`, `toggleOrderedList()`, `isUnorderedList`, `isOrderedList`, `increaseListLevel()`, `decreaseListLevel()`.
- Text: `setText`, `addTextAtIndex`, `addTextAfterSelection`, `replaceSelectedText`, `removeTextRange`, `clear()`, `toText()`.
- HTML and Markdown: `setHtml(…)`, `toHtml()`, `insertHtml(html, position = …)`, `setMarkdown(…)`, `toMarkdown()`, `insertMarkdown(…)`; `setAnnotatedString(…)`.
- History: `state.history.undo()`, `redo()`, `canUndo`, `canRedo` (typing within `coalesceWindowMs` is one step).

Typed text takes the style before it. Enter continues a list, Enter on an empty item leaves it, Backspace at an item's start takes it out of the list, Tab and Shift+Tab nest it. "- " and "1. " at a paragraph's start make lists; with `state.config.headingTypingShortcutsEnabled`, "# " makes a heading, and with `inlineTypingShortcutsEnabled`, `**bold**`, `*italic*`, `` `code` `` and `~~struck~~` are styled as they close. Ctrl+B, Ctrl+I and Ctrl+U toggle styles; Ctrl+Z and Ctrl+Shift+Z undo and redo. `state.config` sets links', code spans' and lists' looks (`linkColor`, `codeSpanBackgroundColor`, `listIndent`, …). `OutlinedRichTextEditor` and `BasicRichTextEditor` are the outlined and undecorated forms; `RichText(state)` shows the text as a `Text`, its links opened with `LocalUriHandler`. `rememberRichTextState()` is saved with its HTML.

## Markdown

Markdown shown as composables is `Markdown(content)`, with the API of multiplatform-markdown-renderer: CommonMark and GitHub's Markdown, its headings, paragraphs, emphasis, code, block quotes, lists (task items with checkboxes), tables, thematic breaks, links (opened with `LocalUriHandler`) and images (`AsyncImage`: files, assets, http(s)):

```kotlin
@Kompozable
fun Readme(text: String) {
    Markdown(
        content = text,
        colors = markdownColor(linkText = Color.Blue),
        typography = markdownTypography(h1 = MaterialTheme.typography.displaySmall),
        components = markdownComponents(codeFence = { model -> Text(model.content) }),
        modifier = Modifier.fillMaxWidth().verticalScroll(rememberScrollState()),
    )
}
```

`markdownColor(…)`, `markdownTypography(…)` and `markdownPadding(…)` change its looks, the theme's where not given; `markdownComponents(…)` draws kinds of blocks (`paragraph`, `heading1`…`heading6`, `blockQuote`, `codeFence`, `codeBlock`, `orderedList`, `unorderedList`, `image`, `horizontalRule`, `table`, `checkbox`) with composables of your own, each given the block and its source (`MarkdownComponentModel`); `MarkdownBlocks(model)` draws a block's children inside one, `buildMarkdownAnnotatedString(inlines)` its text. `kompoz/markdown_parser.hpp` reads Markdown into blocks and inlines for code of your own.

## Measuring text

To draw text on a `Canvas`, or to know how a text was laid out, use a text measurer:

```kotlin
@Kompozable
fun Gauge(percent: Int) {
    val measurer = rememberTextMeasurer()
    val primary = MaterialTheme.colorScheme.primary   // the theme is read in composition, not while drawing
    Canvas(modifier = Modifier.size(120.dp)) {
        drawCircle(primary.copy(alpha = 0.2f))
        val label = measurer.measure("$percent%", style = TextStyle(fontSize = 24.sp))
        drawText(label, topLeft = Offset(center.x - label.size.width / 2, center.y - label.size.height / 2))
    }
}
```

`Text` can also tell you how it was laid out, through an `onTextLayout` callback: how many lines it took, whether it was cut off.

```kotlin
@Kompozable
fun Excerpt(article: String) {
    var cut by remember { mutableStateOf(false) }
    Column {
        Text(article, maxLines = 3, overflow = TextOverflow.Ellipsis, onTextLayout = { cut = it.hasVisualOverflow })
        if (cut) TextButton(onClick = { }) { Text("Read more") }
    }
}
```

Offsets into text are UTF-8 byte offsets everywhere in Kompoz.

## Right-to-left and mixed text

Text in Arabic, Hebrew or Persian is laid out right to left, and mixed text is ordered by the Unicode bidirectional algorithm. A paragraph's direction comes from its first letter that has one; text without one (digits, punctuation) goes the layout's way.

## See also

- [Resources](resources.md): font files and the framework's own texts.
- [Theming](theming.md): the type scale.
- [Accessibility](accessibility.md): how text is read out.

# Material components

Kompoz implements Material 3 as Compose Material 3 1.4 does, Expressive components included: the same components, the same measurements and the same defaults. This page is a tour of the main ones; [the API page](api.md) lists them all with their status.

![The showcase's Material screen in the dark theme](../../screenshots/material-dark.png)

Material components read their colors, type and motion from `MaterialTheme`, so wrap your app in one. See [Theming](theming.md).

## Scaffold and app bars

`Scaffold` lays out a screen: a top bar, a bottom bar, a floating action button and a snackbar host around the content. The content gets the padding that keeps it clear of the bars and the system's insets.

```kotlin
@Kompozable
fun Inbox() {
    val snackbars = remember { SnackbarHostState() }
    val scope = rememberCoroutineScope()
    Scaffold(
        topBar = {
            TopAppBar(
                title = { Text("Inbox") },
                navigationIcon = { IconButton(onClick = { }) { Icon(Icons.Filled.Menu, contentDescription = "Menu") } },
                actions = { IconButton(onClick = { }) { Icon(Icons.Filled.Search, contentDescription = "Search") } },
            )
        },
        floatingActionButton = {
            FloatingActionButton(onClick = { scope.launch { snackbars.showSnackbar("Draft saved") } }) {
                Icon(Icons.Filled.Edit, contentDescription = "Compose")
            }
        },
        snackbarHost = { SnackbarHost(snackbars) },
    ) { padding ->
        LazyColumn(modifier = Modifier.fillMaxSize(), contentPadding = padding) {
            items(30) { i -> ListItem(headlineContent = { Text("Message $i") }) }
        }
    }
}
```

Top app bars come in the sizes Material defines: `TopAppBar`, `CenterAlignedTopAppBar`, `MediumTopAppBar` and `LargeTopAppBar`. With a scroll behavior (`TopAppBarDefaults.enterAlwaysScrollBehavior()`, `exitUntilCollapsedScrollBehavior()`, `pinnedScrollBehavior()`) and the behavior's `nestedScrollConnection` on the `Scaffold`, they collapse and change color as the content scrolls (see [Lists and grids](lists.md#nested-scrolling)). `BottomAppBar` and `BottomSheetScaffold` exist too.

`AppBarRow` puts a bar's actions in the room there is and the rest behind an overflow menu (`AppBarColumn` does the same down a rail), with the `AppBarScope`'s `clickableItem` and `toggleableItem`:

```kotlin
@Kompozable
fun DocumentBar() {
    TopAppBar(title = { Text("Document") }, actions = {
        AppBarRow(maxItemCount = 3) {
            clickableItem(onClick = { }, icon = { Icon(Icons.Filled.Share, contentDescription = "Share") }, label = "Share")
            clickableItem(onClick = { }, icon = { Icon(Icons.Filled.Edit, contentDescription = "Edit") }, label = "Edit")
            clickableItem(onClick = { }, icon = { Icon(Icons.Filled.Delete, contentDescription = "Delete") }, label = "Delete")
            clickableItem(onClick = { }, icon = { Icon(Icons.Filled.Info, contentDescription = "About") }, label = "About")
        }
    })
}
```

The content's padding follows the bars as they change size, a top bar collapsing as the list scrolls, without composing the content again: `Modifier.padding`, `consumeWindowInsets` and the `contentPadding` of lists, pagers and carousels read it as they lay out, as in Compose. To read a side yourself, call `calculateTopPadding()` (and `calculateStartPadding()`, `calculateEndPadding()`, `calculateBottomPadding()`; Kompoz's take no layout direction, the padding knows its own): read in a composable, it composes that composable again when the padding changes; read in a layout, it lays that layout out again.

## Navigation

| Component | Use |
|---|---|
| `NavigationBar` + `NavigationBarItem` | Three to five destinations at the bottom of a phone screen. |
| `ShortNavigationBar` | M3 Expressive's shorter bar. |
| `NavigationRail`, `WideNavigationRail` | Destinations at the side of a wider window. |
| `ModalNavigationDrawer`, `DismissibleNavigationDrawer`, `PermanentNavigationDrawer` | A drawer of destinations. |
| `NavigationSuiteScaffold` | Picks a bar, a rail or a drawer by the window's size. |
| `PrimaryTabRow`, `SecondaryTabRow`, `PrimaryScrollableTabRow` + `Tab` | Tabs. |

`NavigationSuiteScaffold` is usually the one you want: it shows a bar on a phone and a rail on a tablet or desktop window, as Compose's adaptive navigation suite does. Its `navigationSuiteItems` block adds an `item` per destination:

```kotlin
@Kompozable
fun App() {
    var tab by rememberSaveable { mutableStateOf(0) }
    NavigationSuiteScaffold(
        navigationSuiteItems = {
            item(selected = tab == 0, onClick = { tab = 0 }, icon = { Icon(Icons.Filled.Home, contentDescription = null) }, label = { Text("Home") })
            item(selected = tab == 1, onClick = { tab = 1 }, icon = { Icon(Icons.Filled.Search, contentDescription = null) }, label = { Text("Search") })
            item(selected = tab == 2, onClick = { tab = 2 }, icon = { Icon(Icons.Filled.Settings, contentDescription = null) }, label = { Text("Settings") })
        },
    ) {
        Text("Tab $tab")
    }
}
```

Compose 1.4's form takes plain content instead, `NavigationSuiteItem` calls, and by default M3 Expressive's navigation for the window (a short bar on a phone, its labels beside the icons when it lies on its side, a wide rail on a wider window); `navigationSuiteType` picks one:

```kotlin
@Kompozable
fun ExpressiveApp() {
    var tab by rememberSaveable { mutableStateOf(0) }
    NavigationSuiteScaffold(
        navigationItems = {
            NavigationSuiteItem(selected = tab == 0, onClick = { tab = 0 }, icon = { Icon(Icons.Filled.Home, contentDescription = null) }, label = { Text("Home") })
            NavigationSuiteItem(selected = tab == 1, onClick = { tab = 1 }, icon = { Icon(Icons.Filled.Settings, contentDescription = null) },
                                label = { Text("Settings") }, badge = { Badge { Text("2") } })
        },
    ) {
        Text("Tab $tab")
    }
}
```

For moving between screens with a back stack, see [Navigation](navigation.md).

### Breadcrumbs

A breadcrumb bar shows the path to where the user is, each crumb a way back up. Material has none; Kompoz has compose-fluent-ui's `BreadcrumbBar` (the one Compose library with one), in Material's colors, type and menus. What doesn't fit is folded into a "…" tag at the start (`overflow = OverflowPosition.Start`; `End` or `Center` too), which opens the folded crumbs in a menu; each item is composed in the bar or in that menu, `isOverflow` saying which:

```kotlin
@Kompozable
fun Path(folders: List<String>, open: (Int) -> Unit) {
    BreadcrumbBar {
        items(folders.size) { index ->
            if (isOverflow) OverflowBreadcrumbBarItem(onClick = { open(index) }) { Text(folders[index]) }
            else BreadcrumbBarItem(onClick = { open(index) }, chevronVisible = index < folders.lastIndex) { Text(folders[index]) }
        }
    }
}
```

`BreadcrumbBarItem` puts a chevron after its content (`chevronVisible`), colored by its state (`colorScheme`: `BreadcrumbBarDefaults.breadcrumbItemColors(default, hovered, pressed, disabled)`; `inactive` for the parent crumbs); `LargeBreadcrumbBarItem` is the same in headline text. `overflowAction` replaces the "…": `OverflowFlyoutContainer { BreadcrumbBarDefaults.LargeOverflowTag { isFlyoutVisible = true } }` (or `LazyOverflowFlyoutContainer`, its menu a lazy column).

## Buttons

| Component | Emphasis |
|---|---|
| `Button` | Filled: the main action. |
| `FilledTonalButton` | Tonal: an important action that isn't the main one. |
| `ElevatedButton`, `OutlinedButton` | Medium emphasis. |
| `TextButton` | Low emphasis, in dialogs and cards. |
| `IconButton`, `FilledIconButton`, `OutlinedIconButton`, `IconToggleButton`… | An icon on its own. |
| `FloatingActionButton`, `SmallFloatingActionButton`, `LargeFloatingActionButton`, `ExtendedFloatingActionButton` | The screen's primary action. |
| `SingleChoiceSegmentedButtonRow` + `SegmentedButton` | A choice among a few options. |
| `ButtonGroup`, `SplitButtonLayout`, `ToggleButton` | M3 Expressive's groups, split buttons and toggles. |

```kotlin body
var view by remember { mutableStateOf(0) }
Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
    Button(onClick = { }) { Text("Save") }
    OutlinedButton(onClick = { }) { Text("Cancel") }
    IconButton(onClick = { }) { Icon(Icons.Filled.Favorite, contentDescription = "Like") }
}
SingleChoiceSegmentedButtonRow {
    val labels = listOf("Day", "Week", "Month")
    for (i in 0 until 3) {
        SegmentedButton(selected = view == i, onClick = { view = i }, shape = SegmentedButtonDefaults.itemShape(i, 3)) { Text(labels[i]) }
    }
}
```

M3 Expressive's toggle buttons, button groups and split buttons take Compose's names too: `ToggleButton(checked = …, onCheckedChange = …) { }`, a connected `ButtonGroup { Button(modifier = Modifier.animateWidth(interactionSource)) { } }`, a group from items whose rest goes into a menu, and `SplitButtonLayout(leadingButton = { }, trailingButton = { })`:

```kotlin body
var bold by remember { mutableStateOf(false) }
ButtonGroup(overflowIndicator = { menu -> IconButton(onClick = { if (menu.isExpanded) menu.dismiss() else menu.show() }) { Icon(Icons.Filled.MoreVert, contentDescription = "More") } }) {
    clickableItem(onClick = { }, label = "Copy")
    toggleableItem(checked = bold, onCheckedChange = { bold = it }, label = "Bold")
    clickableItem(onClick = { }, label = "Share", icon = { Icon(Icons.Filled.Share, contentDescription = null) })
}
```

## Cards and lists

`Card`, `ElevatedCard` and `OutlinedCard` group related content; each also comes in a clickable form with `onClick`. `ListItem` is a one-, two- or three-line row with optional leading and trailing content:

```kotlin body
OutlinedCard(modifier = Modifier.fillMaxWidth()) {
    ListItem(
        headlineContent = { Text("Wi-Fi") },
        supportingContent = { Text("Connected") },
        leadingContent = { Icon(Icons.Filled.Settings, contentDescription = null) },
        trailingContent = { Switch(checked = true, onCheckedChange = { }) },
    )
}
```

`Surface` is what they are made of: a shape in a color, its content's color and the content clipped to it. `tonalElevation` tints a surface-colored one with the scheme's `surfaceTint`, more the higher it is (and the Surfaces around it, added up: `LocalAbsoluteTonalElevation`; `MaterialTheme.colorScheme.surfaceColorAtElevation(…)` gives that color); `shadowElevation` casts a shadow; `border = BorderStroke(…)` outlines it. A Surface takes the touches on it from what is under it; `Surface(onClick = …)`, `Surface(selected = …, onClick = …)` and `Surface(checked = …, onCheckedChange = …)` are clicked, selected and toggled, with `enabled` and `interactionSource`:

```kotlin body
var on by remember { mutableStateOf(false) }
Surface(checked = on, onCheckedChange = { on = it }, shape = RoundedCornerShape(12.dp), tonalElevation = 3.dp, shadowElevation = 2.dp) {
    Text(if (on) "On" else "Off", modifier = Modifier.padding(16.dp))
}
```

## Selection controls

`Checkbox`, `TriStateCheckbox`, `RadioButton`, `Switch`, `Slider` and `RangeSlider`. They are stateless: they show the value you pass and report changes through a callback.

```kotlin
@Kompozable
fun Volume() {
    var volume by remember { mutableStateOf(0.5f) }
    var muted by remember { mutableStateOf(false) }
    Column {
        Slider(value = volume, onValueChange = { volume = it })
        Row(
            modifier = Modifier.toggleable(value = muted, onValueChange = { muted = it }, role = Role.Checkbox),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Checkbox(checked = muted, onCheckedChange = null)   // the whole row toggles it
            Text("Mute")
        }
    }
}
```

Pass `null` as the callback of a control inside a row that handles the click itself, as above, so that the row is one touch target and one item for accessibility.

### Rating bars

Material has no rating bar; Kompoz has compose-ratingbar's (a914-gowtham's), the one Compose apps use. A press sets the rating at once, a drag across the stars changes it (`onValueChange`); when the finger is let go, `onRatingChanged` has the rating it ended on:

```kotlin
@Kompozable
fun Review() {
    var rating by remember { mutableStateOf(0f) }
    RatingBar(value = rating, stepSize = StepSize.HALF, style = RatingBarStyle.Fill(),
              onValueChange = { rating = it }) { /* save it */ }
}
```

`numOfStars` (5), `size` (32 dp) and `spaceBetween` (6 dp on each side) shape it; `stepSize` is `StepSize.ONE` or `StepSize.HALF`; `RatingBarStyle.Stroke(width, activeColor, strokeColor)` (the default) outlines the stars, `RatingBarStyle.Fill(activeColor, inActiveColor)` fills them; `painterEmpty` and `painterFilled` draw your own. `isIndicator = true` only shows a rating, filling a fraction of a star (3.3); `hideInactiveStars` leaves out the stars after it. Accessibility services see a slider of 0 to the number of stars, and can set it.

## Chips

`AssistChip`, `FilterChip`, `InputChip` and `SuggestionChip`, with `label`, `leadingIcon`, `trailingIcon` and `enabled` as in Compose (and the elevated ones):

```kotlin body
var unread by remember { mutableStateOf(false) }
FilterChip(selected = unread, onClick = { unread = !unread }, label = { Text("Unread") })
AssistChip(onClick = { }, label = { Text("Help") }, leadingIcon = { Icon(Icons.Filled.Info, contentDescription = null, modifier = Modifier.size(18.dp)) })
```

Chips typed in a field (tags, recipients) are a `ChipTextField`: see [Text](text.md#chips-typed-in-a-field).

## Text fields

`TextField` and `OutlinedTextField`, with labels, placeholders, icons, prefixes, suffixes, supporting text and errors; `SearchBar` and `DockedSearchBar` for search; `NumberField` and `OutlinedNumberField` for a number; `MaskVisualTransformation` for a phone number or a card; `OtpField` for a one-time code. See [Text](text.md#text-fields).

## Dialogs, sheets and menus

These show above the rest of the UI. Each is composed where you call it, so it keeps its state and composition locals, and Kompoz places it on top. Show one by calling it while a state says so:

```kotlin
@Kompozable
fun DeleteButton(onDelete: () -> Unit) {
    var open by remember { mutableStateOf(false) }
    TextButton(onClick = { open = true }) { Text("Delete") }
    if (open) {
        AlertDialog(
            onDismissRequest = { open = false },
            confirmButton = { TextButton(onClick = { open = false; onDelete() }) { Text("Delete") } },
            dismissButton = { TextButton(onClick = { open = false }) { Text("Cancel") } },
            title = { Text("Delete this message?") },
            text = { Text("It will be gone for good.") },
        )
    }
}
```

| Component | Use |
|---|---|
| `AlertDialog`, `BasicAlertDialog`, `Dialog` | Asks for a decision. |
| `ModalBottomSheet` | Content that slides up from the bottom, dismissed by dragging it down. |
| `DropdownMenu` + `DropdownMenuItem` | A menu anchored to what opened it. |
| `ExposedDropdownMenuBox` | A text field with a menu of choices; an autocomplete (below). |
| `DatePicker`, `DateRangePicker`, `TimePicker`, `TimeInput` | Dates and times, alone or in `DatePickerDialog` / `TimePickerDialog`. |
| `TooltipBox` + `PlainTooltip` / `RichTooltip` | A hint on long press or hover. |

### Autocomplete

`ExposedDropdownMenuBox` is also Compose's autocomplete: a field the user types in, marked `Modifier.menuAnchor(ExposedDropdownMenuAnchorType.PrimaryEditable)`, keeps the keyboard while its menu is open, and the menu shows what matches. The field's arrow can be an anchor of its own (`SecondaryEditable`) that opens and closes the menu. While the field has the focus, Down and Up move through the menu's enabled items (Down opens it), Enter picks the one marked and Escape closes it; a click outside closes it and still reaches what is there. A read-only field (`PrimaryNotEditable`) opens with Enter or Space too.

```kotlin
@Kompozable
fun CityField(cities: List<String>) {
    var expanded by remember { mutableStateOf(false) }
    var text by remember { mutableStateOf("") }
    val matches = cities.filter { it.startsWith(text) }
    ExposedDropdownMenuBox(expanded = expanded, onExpandedChange = { expanded = it }) {
        TextField(
            value = text,
            onValueChange = { text = it; expanded = true },
            singleLine = true,
            label = { Text("City") },
            trailingIcon = {
                ExposedDropdownMenuDefaults.TrailingIcon(
                    expanded = expanded,
                    modifier = Modifier.menuAnchor(ExposedDropdownMenuAnchorType.SecondaryEditable))
            },
            modifier = Modifier.menuAnchor(ExposedDropdownMenuAnchorType.PrimaryEditable).fillMaxWidth(),
        )
        ExposedDropdownMenu(expanded = expanded && matches.isNotEmpty(), onDismissRequest = { expanded = false }) {
            matches.forEach { city ->
                DropdownMenuItem(
                    text = { Text(city) },
                    onClick = { text = city; expanded = false },
                    contentPadding = ExposedDropdownMenuDefaults.ItemContentPadding,
                )
            }
        }
    }
}
```

The menu hangs from the anchor at its width (`matchAnchorWidth = false`: as wide as its items) and is no taller than the room under or above it; `scrollState`, `shape`, `containerColor`, `tonalElevation`, `shadowElevation` and `border` are Compose's. To accessibility services the anchor is a dropdown list (a combo box), expanded or collapsed.

### Popups

`Popup` is what dialogs and menus are built on: content above everything else, placed by its anchor (the node it is composed in). As Compose's it takes `alignment` and `offset`, or a `PopupPositionProvider` of your own, `onDismissRequest` for back, Escape and clicks outside, and `PopupProperties` (`focusable = false` lets input outside it through; a click outside still calls `onDismissRequest` unless `dismissOnClickOutside = false`):

```kotlin
@Kompozable
fun Above(shown: Boolean, onClose: () -> Unit) {
    if (shown) {
        Popup(popupPositionProvider = object : PopupPositionProvider {
            override fun calculatePosition(anchorBounds: IntRect, windowSize: IntSize, layoutDirection: LayoutDirection, popupContentSize: IntSize): IntOffset {
                return IntOffset(anchorBounds.left, anchorBounds.top - popupContentSize.height - 8)
            }
        }, onDismissRequest = onClose, properties = PopupProperties(focusable = false)) {
            Text("Above its anchor", modifier = Modifier.background(MaterialTheme.colorScheme.inverseSurface).padding(8.dp))
        }
    }
}
```

## Snackbars

A `SnackbarHost` shows the messages of a `SnackbarHostState`. `showSnackbar` suspends until the snackbar is gone and tells how it went, so call it in a coroutine, as in Compose (from a plain callback it only shows the message):

```kotlin body
#! fun undo() {}
val snackbars = remember { SnackbarHostState() }
val scope = rememberCoroutineScope()
Button(onClick = {
    scope.launch {
        if (snackbars.showSnackbar("Message deleted", actionLabel = "Undo") == SnackbarResult.ActionPerformed) undo()
    }
}) { Text("Delete") }
SnackbarHost(hostState = snackbars)
```

### Toasts

Short messages that stack at the window's edge and go by themselves are toasts (Sonner's, the web's best known). Compose has none; Kompoz has compose-sonner's API, its port to Compose: `rememberToasterState()` to show them from anywhere, a `Toaster` to draw them.

```kotlin
@Kompozable
fun Save() {
    val toaster = rememberToasterState()
    Button(onClick = {
        toaster.show("Saved", type = ToastType.Success, action = TextToastAction("Undo") { /* … */ })
    }) { Text("Save") }
    Toaster(state = toaster, richColors = true)
}
```

A toast stays for its `duration` (4 s; `ToasterDefaults.DurationShort` 2 s, `DurationLong` 8 s, or `6.seconds`), then goes; `onToastDismissed` hears each one go. The newest is in front, up to `maxVisibleToasts` (3) behind it, smaller and peeking out (`expanded = true`: one under another); their time stops while they are out of sight (`dismissPause`). A toast with the same `id` updates the one shown ("Uploading…" to "Uploaded"). Its `type` gives it an icon and, with `richColors`, colors of its own (Sonner's, light or `darkTheme`); `action` puts a button in it; `showCloseButton` a ×; it is swiped away (`swipeDirections`: down by default; `ToastSwipeDirections.Down + ToastSwipeDirections.Horizontal`). `alignment` places them (bottom center by default), `offset` and `containerPadding` move them; `iconSlot`, `messageSlot`, `actionSlot`, `closeButton` and `toastBox` replace its parts, `contentColor`, `border`, `background`, `shape`, `contentPadding` and `widthPolicy` its look. Accessibility services read each toast out as it comes. `dismiss(toast)`, `dismiss(id)` and `dismissAll()` take them away from code.

## Progress

`CircularProgressIndicator` and `LinearProgressIndicator`, with a `progress` lambda or without one (indeterminate); M3 Expressive's `LoadingIndicator`, `ContainedLoadingIndicator` and the wavy indicators. Indeterminate indicators animate in the draw phase, so they don't recompose anything.

```kotlin body
#! val progress = 0.4f
CircularProgressIndicator()                      // indeterminate
LinearProgressIndicator(progress = { progress }) // 40 %
LinearWavyProgressIndicator(progress = { progress }, amplitude = { 0.5f })  // a lower wave
ContainedLoadingIndicator(progress = { progress }, containerColor = MaterialTheme.colorScheme.tertiaryContainer)
```

### Steppers

The steps of a flow (a checkout, a sign-up, an order's delivery) and how far along it is: Material has no stepper; Kompoz has KotStep's (binayshaw7777's library, its version 3 API). `currentStep` is a lambda: the steps before its whole part are done (a check mark), the one at it is the current one, and its fraction is how far that step's line has filled:

```kotlin
@Kompozable
fun Checkout() {
    var currentStep by remember { mutableStateOf(0f) }
    KotStep(currentStep = { currentStep }, style = KotStepStyle(stepLayoutStyle = StepLayoutStyle.Horizontal)) {
        step(title = "1", trailingLabel = { Text("Cart") }, onClick = { currentStep = 0f })
        step(icon = Icons.Default.Home, trailingLabel = { Text("Address") }, onClick = { currentStep = 1f })
        step(trailingLabel = { Text("Payment") }, onClick = { currentStep = 2f })
    }
}
```

A step shows its `title`, its `icon`, `content` of its own, or (none of them) a ring with a dot. Its `leadingLabel` and `trailingLabel` go before and after it (left and right of a vertical stepper's steps, above and below a horizontal one's), lined up with the other steps' labels, and a long trailing label stretches the line; an `isCollapsible` step folds its labels and line away when clicked. `KotStepStyle` has the layout (`StepLayoutStyle.Vertical` by default), `showCheckMarkOnDone`, `ignoreCurrentState` (a timeline: done up to and at `currentStep`), and a style per state: `StepStyles(onTodo, onCurrent, onDone)` of `StepStyle(stepColor, stepSize, stepShape, textStyle, iconStyle, borderStyle)`, `LineStyles` of `LineStyle(lineColor, progressColor, lineLength, lineThickness, linePadding, lineStrokeCap, progressStrokeCap, lineType, progressType)`, the lines `LineType.Solid`, `LineType.Dashed(dashLength, gapLength)` or `LineType.Dotted(gapLength)`; `StepStyles.default(onCurrent = …)` keeps the defaults of the others. Colors and sizes change with the state, and lines fill, animated. Accessibility services read each step and its state.

### Placeholders while loading

While content loads, its place can show a placeholder (a skeleton). Compose has none since Accompanist's was retired; Kompoz has the two APIs Compose apps took up. `Modifier.placeholder` (eygraber's compose-placeholder, Accompanist's API with Material 3's defaults) draws the node as a shape of one color while `visible`, its content faded out, with a highlight moving over it; `Modifier.shimmer` (valentinilk's compose-shimmer) masks the content, a skeleton's grey boxes, with a band sweeping across it:

```kotlin
@Kompozable
fun Profile(loading: Boolean) {
    Column {
        Text("Ada Lovelace", modifier = Modifier.placeholder(visible = loading, highlight = PlaceholderHighlight.shimmer()))
        Text("Mathematician", modifier = Modifier.placeholder(visible = loading, highlight = PlaceholderHighlight.fade()))
    }
}

@Kompozable
fun Skeleton() {
    val shimmer = rememberShimmer(shimmerBounds = ShimmerBounds.Window)   // all in step
    Row(modifier = Modifier.shimmer(shimmer)) {
        Box(modifier = Modifier.size(48.dp).background(Color.LightGray, CircleShape))
        Box(modifier = Modifier.size(160.dp, 16.dp).background(Color.LightGray))
    }
}
```

A placeholder's `color` is the surface's content at 10% over the surface unless given, its `shape` Material 3's small (8 dp); the placeholder and the content cross-fade (`placeholderFadeAnimationSpec`, `contentFadeAnimationSpec`). `PlaceholderHighlight.fade()` fades a color in and out over it; `PlaceholderHighlight.shimmer()` grows a glow from its top start corner (`progressForMaxAlpha`); both take `highlightColor` and `animationSpec`, and `PlaceholderDefaults` has the defaults. A shimmer's band sweeps over each node on its own (`ShimmerBounds.View`, `Modifier.shimmer()`), over the window (`Window`: every node of one `rememberShimmer` in step) or over a rect you give (`Custom`, `shimmer.updateBounds(rect)`: nothing drawn until then). `ShimmerTheme` (`LocalShimmerTheme`, `defaultShimmerTheme`) has its animation (`shimmerSpec`: 800 ms across, 1.5 s still), blend mode (DstIn), rotation (15°), colors and width (400 dp).

### Color pickers

Material has no color picker; Kompoz has skydoves' colorpicker-compose, the one Compose apps use. A controller is shared by an HSV wheel (or a palette image), sliders and a tile that shows the color:

```kotlin
@Kompozable
fun PickColor(onPicked: (Color) -> Unit) {
    val controller = rememberColorPickerController()
    Column {
        HsvColorPicker(modifier = Modifier.size(240.dp), controller = controller,
                       onColorChanged = { envelope -> onPicked(envelope.color) })
        BrightnessSlider(modifier = Modifier.fillMaxWidth().height(32.dp), controller = controller)
        AlphaSlider(modifier = Modifier.fillMaxWidth().height(32.dp), controller = controller)
        AlphaTile(modifier = Modifier.size(48.dp), controller = controller)
    }
}
```

A tap picks where it lands and a drag follows the finger (`onStart`, `onFinish`); `onColorPickingFinished` has the color once it is let go, `onColorChanged` every change (its `ColorEnvelope`: the color, its `hexCode` and whether the user picked it, by a tap or a drag), debounced by the controller's `debounceDuration`. `HueSlider`, `SaturationSlider`, `BrightnessSlider` and `AlphaSlider` set their part of the color (horizontal or `orientation = SliderOrientation.Vertical`); `ImageColorPicker(paletteImageBitmap = …)` picks from an image's pixels. From code: `selectByColor`, `selectByHsv`, `setHue`, `setBrightness`, `setAlpha`; `wheelColor`, `wheelRadius` or a `wheelImageBitmap` change the selector, `enabled = false` stops it.

### Web pages

Compose has no web view; Kompoz has KevinnZou's compose-webview-multiplatform, the one Compose apps use. A state says what to show and how loading goes, a navigator moves it:

```kotlin
@Kompozable
fun Browser() {
    val state = rememberWebViewState("https://kotlinlang.org")
    val navigator = rememberWebViewNavigator()
    Column {
        val loadingState = state.loadingState
        if (loadingState is LoadingState.Loading) {
            LinearProgressIndicator(progress = { loadingState.progress }, modifier = Modifier.fillMaxWidth())
        }
        Text(state.pageTitle ?: "")
        Button(onClick = { navigator.navigateBack() }, enabled = navigator.canGoBack) { Text("Back") }
        WebView(state = state, navigator = navigator, modifier = Modifier.fillMaxSize())
    }
}
```

`rememberWebViewStateWithHTMLData` shows HTML of your own (`baseUrl` for its links), `rememberWebViewStateWithHTMLFile` a file of your assets; setting `state.content` loads something else, and a new URL given to `rememberWebViewState` does too. The state has the `lastLoadedUrl`, the `pageTitle`, `loadingState` (`Initializing`, `Loading` with its `progress`, `Finished`), `isLoading` and the `errorsForCurrentRequest`. The navigator goes back and forward (`canGoBack`, `canGoForward`), reloads, stops, loads a URL (with headers), HTML, a file or a POST, and runs JavaScript (`evaluateJavaScript(script) { result -> }`, the result as JSON); what it is asked before a WebView uses it waits for one. `state.webSettings` (or `extraSettings = { … }`): JavaScript, the user agent, the zoom level, file URLs' access, the background color. The system's back goes back in the page while it can (`captureBackPresses`); `onCreated` and `onDispose` come with the page's engine.

The page is drawn as anything else here (clipped, turned, drawn over; on macOS and the web, below, laid over the window), and takes the mouse, the wheel and the keys while it has the focus (a press gives it the focus). The engine is the platform's: on Linux WPE WebKit, when Kompoz is built with it (`KOMPOZ_WITH_WPE`, on by default when `wpe-webkit-2.0` is installed); on Android the system's WebView, which takes the touches and the keyboard as well (a field typed in is scrolled above the keyboard); on Windows Edge WebView2, its page captured into the image Kompoz draws, when Kompoz is built with its headers (`KOMPOZ_WITH_WEBVIEW2`: `scripts/fetch-deps.sh` gets them, or vcpkg's `webview2-sdk`) and its loader, `WebView2Loader.dll`, is beside the program (the WebView2 runtime comes with Windows 11 and with updated Windows 10), its own window taking the keyboard and the input method while the page has the focus; on macOS WebKit's WKWebView, a view laid on the window where the WebView is and cut to its part shown, which takes the mouse, the keyboard and the input method itself as any Mac app's web view does (what Kompoz draws over that place in the same window, a menu, is under it; popups in windows of their own are over it); on the web an `<iframe>` laid over the canvas the same way, the browser giving it its own input. The browser keeps a page of another origin from the app: on the web the title, the address, scripts, the JS bridge, the console, the scroll and the history are for pages of the app's own origin (HTML given to the WebView, the app's own files), the history being the pages the WebView loaded, its cookies the app's own (`document.cookie`), and the interceptor isn't asked (a page can't stop an iframe's navigations); `wasmJSWebSettings` sets the iframe's background, border, sandbox, fullscreen and its box's style. The mouse pointer takes the look the page asks for. Where there is none yet, the WebView says so where the page would be.

The page calls the app through a JS bridge: `window.kmpJsBridge.callNative(methodName, params, callback)` in every page reaches the handler registered for its method, and what the handler gives `callback` comes back to the page's callback. `processParams` reads the params as a `@Serializable` class, `dataToJsonString` writes one:

```kotlin
@Serializable
data class Greeting(val message: String)

@Kompozable
fun BridgedPage() {
    val state = rememberWebViewStateWithHTMLData(data = "<button onclick=\"window.kmpJsBridge.callNative('Greet', JSON.stringify({message: 'hi'}), function (r) { document.title = r })\">Greet</button>")
    val navigator = rememberWebViewNavigator(requestInterceptor = object : RequestInterceptor {
        override fun onInterceptUrlRequest(request: WebRequest, navigator: WebViewNavigator): WebRequestInterceptResult {
            return if (request.url.contains("ads")) WebRequestInterceptResult.Reject else WebRequestInterceptResult.Allow
        }
    })
    val jsBridge = rememberWebViewJsBridge(navigator)
    LaunchedEffect(jsBridge) {
        jsBridge.register(object : IJsMessageHandler {
            override fun methodName(): String = "Greet"
            override fun handle(message: JsMessage, navigator: WebViewNavigator?, callback: (String) -> Unit) {
                val greeting = processParams<Greeting>(message)
                callback(dataToJsonString(Greeting("Kompoz got ${greeting.message}")))
            }
        })
    }
    WebView(state = state, navigator = navigator, webViewJsBridge = jsBridge,
            consoleBridge = ConsoleBridge(onLog = { println(it) }), modifier = Modifier.fillMaxSize())
}
```

The navigator's `requestInterceptor` is asked of the main frame's pages before they show (on Linux as each one's response comes, on Android, Windows and macOS before each starts): `Allow`, `Reject`, or `Modify(request)` to load another request instead. A `ConsoleBridge` hears the page's `console.log`, `info`, `warn`, `error` and `debug` (and its uncaught errors) as JSON: the level, the content, the file and line. `state.cookieManager` sets, reads and removes the WebViews' cookies (`Cookie(name, value, domain, path, expiresDate, …)`), its calls suspending in a coroutine: `state.cookieManager.getCookies("https://kotlinlang.org")`. `webSettings.logSeverity` sets what the WebView logs; each platform's settings are in `androidWebSettings`, `desktopWebSettings` (on Linux `disablePopupWindows`: a popup's page opens in the WebView itself; otherwise popups don't open), `iOSWebSettings` and `wasmJSWebSettings`.

`rememberSaveableWebViewState` keeps the page with the app's saved state (Android ends apps in the background): the WebView's history, page and scroll, its title and URL, shown again by the next WebView (on Windows its page and scroll: WebView2 gives no history to keep; on macOS from macOS 12). It shows nothing of its own, so the page is loaded through the navigator when there is nothing saved:

```kotlin
@Kompozable
fun SavedBrowser() {
    val state = rememberSaveableWebViewState("https://kotlinlang.org")
    val navigator = rememberWebViewNavigator()
    LaunchedEffect(navigator) {
        if (state.viewState == null) navigator.loadUrl("https://kotlinlang.org")
    }
    WebView(state = state, navigator = navigator, modifier = Modifier.fillMaxSize())
}
```

A WebView that goes and comes back (a tab, a screen of the back stack) shows its page again the same way: `state.viewState` and `state.scrollOffset` are what it was when it went.

### Video

Compose has no video player; Kompoz has Nucleus's (`nucleus.media-player`, which kdroidFilter's ComposeMediaPlayer, the one Compose Multiplatform apps use, became). A state plays the media and says how playback goes, a surface shows the picture with your controls over it:

```kotlin
@Kompozable
fun Player() {
    val playerState = rememberVideoPlayerState()
    LaunchedEffect(playerState) {
        playerState.openUri("https://media.w3.org/2010/05/sintel/trailer.mp4", initializeplayerState = InitialPlayerState.PAUSE)
    }
    Column {
        VideoPlayerSurface(
            playerState = playerState,
            modifier = Modifier.fillMaxWidth().height(240.dp),
            overlay = {
                if (playerState.isLoading) CircularProgressIndicator()
            },
        )
        Slider(value = playerState.sliderPos, onValueChange = { playerState.seekStart(it) },
               onValueChangeFinished = { playerState.seekFinished() }, valueRange = 0f..1000f)
        Text("${playerState.positionText} / ${playerState.durationText}")
        Button(onClick = { if (playerState.isPlaying) playerState.pause() else playerState.play() }) {
            Text(if (playerState.isPlaying) "Pause" else "Play")
        }
    }
}
```

`openUri` takes a path or a URL (`file://`, `http(s)://` and whatever else the platform's player reads), `openFile` a file the [file dialogs](resources.md#files) gave, `openAsset` one of your assets; `InitialPlayerState.PAUSE` opens it paused on its first frame. The state has `hasMedia`, `isPlaying`, `isLoading` (while it opens, seeks or waits for the network), `currentTime` and `duration` in seconds, `positionText` and `durationText` ("01:05", "1:02:03" past an hour), `aspectRatio`, the `metadata` (the size, the duration, the frame rate, the bitrate, the container's type, the title, the sound's channels and rate, filled in as the player finds them out) and the `error` (`SourceError` for a source that isn't there, isn't recognised or that its server refused, `NetworkError` when the connection failed, `CodecError` for one recognised that can't be decoded, `UnknownError` otherwise, each with its `message`; `clearError()`). `play`, `pause`, `stop`, `restart`, `seekTo(0..1000)`; `volume` (0 to 1), `playbackSpeed` (0.25 to 2, the sound's pitch kept) and `loop` are set as properties, `onPlaybackEnded` and `onRestart` heard. The slider's position is `sliderPos`, 0 to 1000: `seekStart` moves it while a finger drags it (`userDragging`, the player's position not taking it back) and `seekFinished` seeks there. `rememberVideoPlayerState` lets the player go as it leaves the composition; one made with `createVideoPlayerState` is let go with `dispose()`. `PreviewableVideoPlayerState(isPlaying = false, …)` only says what it is given, for previews and tests of your controls.

A playlist plays its items one after another, the next one opened a few seconds before this one ends so that it goes on without a gap:

```kotlin body
#! val playerState = rememberVideoPlayerState()
playerState.setPlaylist(listOf(
    MediaItem(uri = "https://example.com/one.mp4", title = "One"),
    MediaItem(uri = "https://example.com/two.mp4", title = "Two", headers = mapOf("Authorization" to "Bearer …")),
))
```

`setPlaylist` takes a `startIndex` and `initializeplayerState` too. `next()` and `skipTo(index)` move in it, `previous()` goes to the item before within an item's first 3 seconds and to this one's start after them; `playlist` and `currentIndex` say where it is, `onItemChanged` hears it move. `repeatMode` is `RepeatMode.OFF` (the default: it stops after the last), `ONE` (this item again, what `loop = true` sets) or `ALL` (the first after the last); `shuffle = true` plays them in an order of its own. A `MediaItem`'s `headers`, and `openUri(uri, headers = …)`'s, are sent with each request over HTTP, `User-Agent` among them (on Windows and macOS, whose players send none of an app's, through a little proxy of Kompoz's on the machine itself, 127.0.0.1, that adds them; an HLS playlist's segments beside it get them too); `artist` and `artworkUri` describe it.

`tracks` lists the media's sound, picture and subtitle tracks, each a `MediaTrack` (`id`, `type`: `TrackType.AUDIO`, `VIDEO` or `TEXT`, `label`, `language`, the picture's `width` and `height`, `bitrate`, and whether it is `selected`). `selectTrack(track)` chooses one; `clearTrackSelection(TrackType.TEXT)` turns the media's subtitles off, and for the other two gives the choice back to the player. The subtitles of a track the media has are drawn over the picture as subtitle files are, their text in `cues`. On Windows, Media Foundation lists the sound's tracks only: the picture is one track there and a media's subtitles aren't offered.

`seekMode` says how a seek lands: `SeekMode.EXACT` (the default) on that very moment, `CLOSEST_SYNC` on the nearest key frame, quicker for scrubbing. `seekToMillis` seeks to a time. A live stream has `isLive`, no `duration`, and the window it can be sought in from `seekableStartMs` to `seekableEndMs`, which `seekTo` and the slider then move in. `stats` (`renderedFrames`, `droppedFrames`, `bufferedAheadMs`) says how playback goes since the media opened, read when asked, not observed. The state's `playback`, a `MediaPlaybackState`, plays it all and has the rest: `hasNext`, `positionMs` and `durationMs`, `videoWidth` and `videoHeight`, `preservesPitch` (`false` lets the speed change the pitch too), `onError` hearing each error as it comes, `onTimedMetadata` a stream's timed metadata at its time (`TimedMetadata`: DASH's events and HLS's ID3 frames, `schemeIdUri` `ID3_SCHEME`; on Android). The sound can be made louder and shaped: `playback.loudnessGainDb` (0 to `MAX_LOUDNESS_GAIN_DB`, 20, a gain past `volume`'s 1) and `playback.equalizer` (a list of `EqualizerBand(frequencyHz, gainDb)`: a peaking filter about an octave wide at each frequency, up or down by at most `MAX_EQUALIZER_GAIN_DB`, 15), the same processing on every platform, and `outputLevelDb` the level of what comes out after them (dBFS, read when asked). On macOS they apply to files, not to HLS streams. `playback.skipSilence = true` skips silent passages, on Android (ExoPlayer's; the other platforms' players don't). `createMediaPlaybackState()` makes one without a surface (`audioOnly = true`: only the sound of whatever it plays), let go with `dispose()`.

`contentScale` says how the picture fits the surface (`Fit` by default, `Crop`, `FillWidth`, `FillHeight`, `FillBounds`, `None`); the frames are scaled down to the surface's size before they are drawn. `toggleFullscreen()` (or `isFullscreen = true`) shows the picture and the overlay in a window of their own filling the screen on the desktops (a dialog filling the app on the phones and the web); Escape, or closing it, ends it.

Picture-in-picture is the phones' (Android 8 and later, where the phone has it: `isPipSupported`). With `isPipEnabled = true`, `enterPip()` (a suspend function: call it from a coroutine) shows the picture filling the app, then puts the app's window into a small one shaped as the picture, and says how it went (`PipResult.Success`, `NotSupported`, `NotEnabled`, `NotPossible`); the app also goes in by itself as the user leaves it. `isPipActive` says when it is in; out of it, the picture is back in its place. The app's activity must allow it: `android:supportsPictureInPicture="true"` in its manifest.

`rememberVideoPlayerState(audioMode = AudioMode(interruptionMode = InterruptionMode.MixWithOthers), cacheConfig = CacheConfig(enabled = true))` says how its sound goes with other apps' (`DoNotMix`, the default, takes the sound from them and pauses when another app takes it or the headphones come out) and keeps what it reads from the network on disk for the next time (`maxCacheSizeBytes`, 100 MB by default; `clearCache()` empties it), on the phones. On Android it also pauses while the screen is locked and goes on once it is unlocked.

Subtitles are SubRip (`.srt`) or WebVTT files, a path, an asset or a URL, drawn over the picture at the player's time: `playerState.selectSubtitleTrack(SubtitleTrack(label = "Türkçe", language = "tr", src = "subtitles/movie.tr.srt"))`, `disableSubtitles()`, their look in `subtitleTextStyle` and `subtitleBackgroundColor`. `SrtParser.parse` and `WebVttParser.parse` read them into cues, `SubtitleDisplay` and `ComposeSubtitleLayer` show them anywhere.

The player is the platform's: on Linux GStreamer, when Kompoz is built with it (`KOMPOZ_WITH_GSTREAMER`, on by default when `gstreamer-1.0`, `gstreamer-app-1.0`, `gstreamer-video-1.0` and `gstreamer-audio-1.0` are installed), which plays what its installed plugins decode (`gst-plugins-good` and `gst-libav` for the usual MP4 and WebM) and its sound goes to the desktop's sound server (through `gst-plugins-good`'s `autoaudiosink`: without it the video plays silent). On Windows it is Media Foundation's Media Engine and on macOS AVFoundation's AVPlayer, which play what the system's decoders do (MP4 with H.264 or HEVC and AAC everywhere). On Android it is Media3's ExoPlayer, which plays what the phone's decoders do: an app that plays videos adds Kompoz's `platform/android/java-media3` folder to its Java sources, Media3's `media3-exoplayer`, `media3-datasource` and `media3-database` to its dependencies and the `WAKE_LOCK` permission to its manifest (the showcase's `build.gradle.kts` and manifest show how); an app without them has no player. On the web it is the browser's `<video>`, its pictures drawn into the app as everywhere else: a video of another site plays only where its server allows other sites to read it (CORS; the error says so otherwise), and the frame rate and the sound's channels aren't known there; a file opened with request headers is fetched with them first and played from memory (an element sends none of an app's), and `CLOSEST_SYNC` seeks to a key frame where the browser can (Firefox's and Safari's `fastSeek`; Chrome seeks exactly). Where there is no player (iOS as yet), the surface says so where the picture would be.

Streams: HLS (`.m3u8`), DASH (`.mpd`) and Smooth Streaming (`<name>.ism/Manifest`) play as files do, their variants, sound tracks and subtitles in `tracks`, a live stream's window in `seekableStartMs`..`seekableEndMs`, their timed metadata (DASH's events, HLS's ID3) in `onTimedMetadata`. As with Nucleus's `media-hls`, `media-dash` and `media-smoothstreaming`, an app takes the formats it plays: on the web it links `kompoz::media_hls`, `kompoz::media_dash` or `kompoz::media_smoothstreaming` (hls.js and dash.js over the browser's Media Source Extensions, from `scripts/fetch-deps.sh`; the element itself where the browser has no MSE), on Android it adds Media3's `media3-exoplayer-hls`, `-dash` or `-smoothstreaming` to its dependencies (the showcase's `build.gradle.kts` shows how). GStreamer plays them on Linux (`gst-plugins-good`'s adaptive demuxers, `gst-plugins-bad` HLS's MPEG-TS segments, `gst-libav` their usual H.264 and AAC; Ubuntu 24.04's `gst-plugins-base` 1.24.2 and `gst-libav` 1.24.1 leak memory with each stream and each decoded frame, fixed in 1.24.5 and 1.24.2: Kompoz's CI builds both at 1.24.13), Media Foundation HLS and DASH on Windows (an HLS stream's picture said to be the size its decoder is made, its variants' own not told), AVPlayer HLS on macOS (no DASH or Smooth Streaming there: such a stream fails at once). A request the server refuses (HTTP 4xx) isn't tried again: the source's error.

Offline playback, as Nucleus's `MediaDownloads`: `MediaDownloads.download(uri, headers)` stores a media on the device (a file, or an HLS stream with every variant, rendition, key and segment its playlists name), and from then on a player opening the same URI plays the stored copy, network or not, until `MediaDownloads.remove(uri)`. `MediaDownloads.downloads` is a `StateFlow` of `MediaDownload`s (`uri`, `state`: `DownloadState.QUEUED`, `DOWNLOADING`, `COMPLETED` or `FAILED`; `bytesDownloaded`, `totalBytes`, -1 while unknown, a stream's until it completes; `error`), read with `collectAsState()`; the next run of the app lists them again (one it quit during as failed). Downloading what is stored or in progress does nothing; a failed one starts over. On Linux, Windows and macOS Kompoz downloads them itself, two at a time, with the platform's HTTP client (libcurl, WinINet, NSURLSession) into the app's data directory (`$XDG_DATA_HOME/kompoz/<app>`, `%LOCALAPPDATA%\Kompoz\<app>`, `~/Library/Application Support/<app>`, under `media-downloads`; the `KOMPOZ_MEDIA_DOWNLOADS` environment variable names another); a stored file plays from its path, a stored stream from the little server on 127.0.0.1. DASH and Smooth Streaming aren't downloaded there (as with Nucleus on the desktop: such a download fails saying so). On Android Media3's `DownloadManager` downloads them, two at a time, into the app's files directory (`kompoz_media_downloads`, a cache nothing evicts), DASH and Smooth Streaming too (with Media3's modules for them, as for playing them), and the players read through it: a stored URI's playlists and segments come from the device. On the web the page downloads them (two at a time, with `fetch`, so a server of another site must allow it: CORS) into Cache Storage (the cache `kompoz-media-downloads`), the list in `localStorage`, and a stored media plays from object URLs (a stream's playlists rewritten to those of what they name); DASH and Smooth Streaming aren't downloaded there either.

Thumbnails, as Nucleus's `loadVideoThumbnail`: `loadVideoThumbnail(uri, positionMs, maxSize = 320, headers = …)`, a suspend function, gives the frame of the media containing that time (the one a paused player would show there; past the end, the last one) as an `ImageBitmap` fitted to `maxSize` × `maxSize` with its aspect ratio kept, never scaled up, decoded apart from any player, for a seek bar's previews or chapters' pictures; null when the media can't be read. A stored download is read from the device. Linux decodes it with a GStreamer pipeline of its own, Windows with a Media Foundation source reader, macOS with `AVAssetImageGenerator` (no time tolerance), Android with `MediaMetadataRetriever`, the web with a `<video>` of its own drawn into a canvas (files the browser plays, not HLS or DASH; another site's needs CORS).

The system's media controls, as Nucleus's `media-session`: `MediaSessionEffect(playerState.playback)` shows a player where the system shows what plays while it is in the composition (or `MediaSessionBinding(playback)` until its `close()`): the item's title (else the media's, else its URI's last part), artist and artwork, whether it plays, its position and duration, whether there is an item after and before; and the media keys, a headset's buttons, the notification's and the lock screen's controls come back to it (`SessionCommand`: `Play`, `Pause`, `Toggle`, `Stop`, `Next`, `Previous`, `SeekTo`, `SeekBy`). Linux shows it through MPRIS (`org.mpris.MediaPlayer2.<app>.instance<pid>_<n>` on the session bus: the desktop's media applet, `playerctl`), Windows through the System Media Transport Controls (the volume flyout, the lock screen), macOS in Now Playing (`MPNowPlayingInfoCenter`, `MPRemoteCommandCenter`), Android through a Media3 `MediaSession` (the app adds `platform/android/java-media3-session` and `media3-session`, and declares `dev.kompoz.KompozPlaybackService` with the `mediaPlayback` foreground service type for the notification and playback in the background: the showcase's `build.gradle.kts` and manifest show how), the web through `navigator.mediaSession`. `platformMediaSession()` is the platform's `PlatformMediaSession` (`update`, `start`, `release`), an app's own for anything else.

Sound only, as Nucleus's `audio-player`: `AudioPlayer()` plays audio with the same engines as the video player (on a sound-only `MediaPlaybackState`, `player.playback`), so it opens the same sources and behaves the same way; MP3, AAC (M4A), WAV and FLAC play everywhere. `play(url, loop = false)` opens and plays a URL or a path, `play(items, startIndex)` a playlist; `play()`, `pause()`, `stop()`, `seekTo(ms)`, `next()`, `previous()`, `skipTo(i)`, `setVolume` (0..1, not the system's) and `setRate` (0.25..2, both clamped) drive it, `repeatMode`, `shuffle`, `onItemChanged`, `tracks` and `selectTrack` are the playback's. `state` is an `AudioPlayerState` (`PLAYING`, `PAUSED`: loaded and still, `BUFFERING`: opening or waiting for data, `IDLE`: no media), with `isPlaying`, `positionMs`, `durationMs`, `error`, `volume`, `rate`, `isLive` observed; `currentPosition()` and `currentDuration()` are null without media. `setOnErrorListener` hears each failure's message; `release()` lets it go. `rememberAudioPlayerLiveState()` makes one released as the caller leaves the composition and gives its `state`, `volume`, `position` and `duration` (`ComposeAudioPlayerLiveState`, the `player` in it).

### Charts

Compose has no charts; Kompoz has Vico's (patrykandpatrick's `vico`, its Compose Multiplatform module), in `<kompoz/vico.hpp>`, in the namespace `kompoz::vico` (Vico's package). A `CartesianChartModelProducer` holds a chart's data: `runTransaction` (a suspend function) sets it, and every `CartesianChartHost` showing it follows. The chart is its layers between its axes:

```kotlin
#! #include <kompoz/vico.hpp>
#! using namespace kompoz::vico;
@Kompozable
fun Temperatures() {
    val modelProducer = remember { CartesianChartModelProducer() }
    LaunchedEffect(Unit) {
        modelProducer.runTransaction { lineModel { series(0, 2, 6, 11, 16, 20, 24, 24, 19, 13, 7, 2) } }
    }
    CartesianChartHost(
        rememberCartesianChart(
            rememberLineCartesianLayer(),
            startAxis = VerticalAxis.rememberStart(),
            bottomAxis = HorizontalAxis.rememberBottom(),
        ),
        modelProducer,
    )
}
```

In a transaction, `lineModel { … }` gives a line layer its series: `series(y…)` (the x-values 0, 1, 2…), `series(y)` a list of them, `series(x, y)` two lists; one `series` a line. `extras { it[key] = value }` keeps values beside the data (an `ExtraStore.Key<T>()` each) for the chart's lambdas, which get the `ExtraStore`. A transaction the same as the last changes nothing. `CartesianChartHost(chart, model)` shows a `CartesianChartModel` given directly instead. Where its height isn't set, the host is `chartAreaHeight` (192 dp) for the layer area and the room the axes need on top; `placeholder` shows until the first transaction. The host fits the content to its width where it is narrower (Vico's default zoom); scrolling, zooming and their animation come later.

A line layer draws each series as a `Line`, the provider's lines taken in turn (the theme's three colors by default):

```kotlin body
#! #include <kompoz/vico.hpp>
#! using namespace kompoz::vico;
#! val modelProducer = remember { CartesianChartModelProducer() }
val primary = MaterialTheme.colorScheme.primary
val dot = rememberShapeComponent(fill = Fill(primary), shape = CircleShape)
CartesianChartHost(
    rememberCartesianChart(
        rememberLineCartesianLayer(
            LineCartesianLayer.LineProvider.series(
                LineCartesianLayer.rememberLine(
                    fill = LineCartesianLayer.LineFill.single(Fill(primary)),
                    areaFill = LineCartesianLayer.AreaFill.single(
                        Fill(Brush.verticalGradient(listOf(primary.copy(alpha = 0.4f), Color.Transparent)))
                    ),
                    pointProvider = LineCartesianLayer.PointProvider.single(LineCartesianLayer.Point(dot, size = 6.dp)),
                    interpolator = LineCartesianLayer.Interpolator.cubic(),
                    dataLabel = rememberTextComponent(),
                ),
                LineCartesianLayer.rememberLine(stroke = LineCartesianLayer.LineStroke.Dashed(thickness = 2.dp)),
            ),
            rangeProvider = CartesianLayerRangeProvider.fixed(minY = 0.0, maxY = 30.0),
        ),
        startAxis = VerticalAxis.rememberStart(valueFormatter = CartesianValueFormatter.decimal(decimalCount = 0, suffix = " °C")),
        bottomAxis = HorizontalAxis.rememberBottom(itemPlacer = HorizontalAxis.ItemPlacer.aligned(spacing = { 2 })),
    ),
    modelProducer,
)
```

A `Line`'s `fill` paints the line (`LineFill.single(fill)`, or `LineFill.double(topFill, bottomFill, splitY)` above and below a y), its `stroke` is `LineStroke.Continuous(thickness, cap)` or `LineStroke.Dashed(thickness, cap, dashLength, gapLength)`, its `areaFill` fills between it and y = 0 (`AreaFill.single(fill, splitY)`, `AreaFill.double(…)`), its `pointProvider` puts a `Point` (a component, `size` across) on each value, its `interpolator` joins the values (`Interpolator.Sharp`, `cubic(curvature)`, `catmullRom(alpha)`), its `dataLabel` writes each value over its point (`dataLabelPosition`, `dataLabelValueFormatter`, `dataLabelRotationDegrees`). A `Fill` is a color or a brush. Kompoz has a `Fill` of its own too, the DrawScope's style, a value that is never called: kompozc writes `Fill(…)`, `Fill.Black` and `Fill.Transparent` as Vico's, and C++ says `vico::Fill`. The layer's `pointSpacing` is the room between two x-values (32 dp, the points' size added), its `rangeProvider` the y-range it shows: `CartesianLayerRangeProvider.auto()` (the default: from 0, or below it, to the largest value rounded up), `fixed(minX, maxX, minY, maxY)` or `Intrinsic`; `verticalAxisPosition = Axis.Position.Vertical.End` puts it on the end axis's scale.

Columns: `columnModel { … }` in a transaction, `rememberColumnCartesianLayer()` in the chart. Each x's columns stand side by side in stacks, the stacks `stackSpacing` apart (8 dp) and the groups of them `groupSpacing` apart (16 dp); `stackKeyProvider` says which series share a stack: `StackKeyProvider.Grouped` (the default: each its own), `StackKeyProvider.Stacked` (all in one, one on another), or your own from the series' keys (`series(…, key = "Ankara")`; by default a series' index):

```kotlin body
#! #include <kompoz/vico.hpp>
#! using namespace kompoz::vico;
#! val modelProducer = remember { CartesianChartModelProducer() }
LaunchedEffect(Unit) {
    modelProducer.runTransaction {
        columnModel {
            series(40, 36, 38, 40, key = "Ankara")
            series(250, 160, 100, 50, key = "Antalya")
        }
    }
}
CartesianChartHost(
    rememberCartesianChart(
        rememberColumnCartesianLayer(
            ColumnCartesianLayer.ColumnProvider.series(
                rememberLineComponent(fill = Fill(MaterialTheme.colorScheme.primary), thickness = 8.dp),
                rememberLineComponent(fill = Fill(MaterialTheme.colorScheme.tertiary), thickness = 8.dp),
            ),
            stackKeyProvider = ColumnCartesianLayer.StackKeyProvider.Stacked,
            dataLabel = rememberTextComponent(),
        ),
        startAxis = VerticalAxis.rememberStart(),
        bottomAxis = HorizontalAxis.rememberBottom(),
    ),
    modelProducer,
)
```

A column is a `LineComponent` (`thickness` its width, `shape` its corners), the `ColumnProvider`'s in turn by series (the theme's colors, 16 dp, by default). `dataLabel` writes each stack's total over it (under it where it is negative: `dataLabelPosition`, `dataLabelValueFormatter`, `dataLabelRotationDegrees`); `rangeProvider` and `verticalAxisPosition` are as a line layer's, the range reaching the stacks' sums. A chart can have both kinds of layers: `rememberCartesianChart(rememberColumnCartesianLayer(), rememberLineCartesianLayer(), …)` with `columnModel` and `lineModel` in one transaction.

Candles: `candlestickModel(x, opening, closing, low, high)` in a transaction (without `x`: 0, 1, 2…), `rememberCandlestickCartesianLayer()` in the chart. Each candle's body reaches from its opening to its closing price, its wicks to its low and its high:

```kotlin body
#! #include <kompoz/vico.hpp>
#! using namespace kompoz::vico;
#! val modelProducer = remember { CartesianChartModelProducer() }
LaunchedEffect(Unit) {
    modelProducer.runTransaction {
        candlestickModel(
            opening = listOf(100, 104, 103, 107),
            closing = listOf(104, 103, 107, 106),
            low = listOf(98, 101, 102, 104),
            high = listOf(106, 106, 109, 109),
        )
    }
}
CartesianChartHost(
    rememberCartesianChart(
        rememberCandlestickCartesianLayer(CandlestickCartesianLayer.CandleProvider.absoluteRelative()),
        startAxis = VerticalAxis.rememberStart(),
        bottomAxis = HorizontalAxis.rememberBottom(),
    ),
    modelProducer,
)
```

Each entry says how its price changed: `absoluteChange` from its opening, `relativeChange` from the closing before (`Change.Bullish`, `Bearish`, `Neutral`). The `CandleProvider` chooses a `Candle` (a `body` and its `topWick` and `bottomWick`, `LineComponent`s; the wicks by default the body's color, 1 dp) by them: `CandleProvider.absolute(bullish, neutral, bearish)` (the default: the theme's green, its text color and its red, filled, 8 dp) or `CandleProvider.absoluteRelative(…)` (hollow where the price rose from the opening or held, filled where it fell, colored by the change from the day before). `minCandleBodyHeight` keeps a body that held visible (1 dp), `candleSpacing` is the room between two candles (4 dp), `scaleCandleWicks` widens the wicks with the zoom too; `rangeProvider` and `verticalAxisPosition` are as the other layers'.

Markers, legends and decorations:

```kotlin body
#! #include <kompoz/vico.hpp>
#! using namespace kompoz::vico;
#! val modelProducer = remember { CartesianChartModelProducer() }
val colors = MaterialTheme.colorScheme
val label = rememberTextComponent(
    padding = Insets(8.dp, 4.dp),
    background = rememberShapeComponent(fill = Fill(colors.surfaceContainerHighest), shape = MarkerCornerBasedShape(RoundedCornerShape(6.dp))),
)
val marker = rememberDefaultCartesianMarker(
    label = label,
    valueFormatter = DefaultCartesianMarker.ValueFormatter.default(decimalCount = 0, suffix = " °C"),
    indicator = { color -> ShapeComponent(fill = Fill(color), shape = CircleShape) },
    guideline = rememberAxisGuidelineComponent(),
)
CartesianChartHost(
    rememberCartesianChart(
        rememberLineCartesianLayer(
            LineCartesianLayer.LineProvider.series(
                LineCartesianLayer.rememberLine(fill = LineCartesianLayer.LineFill.colorScale { Color.Red at 30; Color.Blue at 10 })
            )
        ),
        startAxis = VerticalAxis.rememberStart(),
        bottomAxis = HorizontalAxis.rememberBottom(),
        marker = marker,
        persistentMarkers = { _ -> marker at 6 },
        decorations = listOf(
            HorizontalLine(y = { 25.0 }, line = rememberLineComponent(fill = Fill(Color.Red)), labelComponent = rememberTextComponent()),
            HorizontalBox(y = { 18.0..24.0 }, box = rememberShapeComponent(fill = Fill(colors.secondary.copy(alpha = 0.12f)))),
        ),
        legend = rememberHorizontalLegend(
            items = { _ -> add(LegendItem(ShapeComponent(fill = Fill(colors.primary), shape = CircleShape), rememberTextComponent(), "Antalya")) },
        ),
        fadingEdges = rememberFadingEdges(),
    ),
    modelProducer,
)
```

The `marker` shows the values at the x touched; the `markerController` says when: `CartesianMarkerController.rememberShowOnPress()` (the default: while pressed), `rememberShowOnHover()` (where a mouse is) or `rememberToggleOnTap()` (a tap shows it, a tap at the same x hides it). `DefaultCartesianMarker` writes the values in its `label` (`ValueFormatter.default(decimalCount, decimalSeparator, thousandsSeparator, prefix, suffix, colorCode)`: each value in its line's, column's or candle's color, a stack's sum first, a candle's prices as "O …, C …, L …, H …"; or your own) at the `labelPosition` (`Top`, `Bottom`, `AroundPoint`, `AbovePoint`, `BelowPoint`), with an `indicator` (made for each point's color, `indicatorSize` across) on each point and a `guideline` down the x. A label's background shaped by a `MarkerCornerBasedShape` points a tick at the values. `markerVisibilityListener` hears it shown, moved and hidden (`onShown`, `onUpdated`, `onHidden`); `persistentMarkers` keeps markers at x-values (`marker at x`), drawn without a touch.

`decorations` draw over the layers: `HorizontalLine(y, line, labelComponent, label, …)` a line across at a y, `HorizontalBox(y, box, labelComponent, label, …)` a band between two (their labels by default the value, "18–24"; `horizontalLabelPosition`, `verticalLabelPosition`, `labelRotationDegrees`, `verticalAxisPosition`). A `Decoration` of your own draws with `drawUnderLayers` and `drawOverLayers`. A `legend` goes under the chart: `rememberHorizontalLegend` puts its items in rows, wrapping where they don't fit, `rememberVerticalLegend` one under another; each `LegendItem` is an `icon`, a `labelComponent` and a `label` (`iconSize`, `iconLabelSpacing`, `rowSpacing`, `columnSpacing`, `padding`). `fadingEdges` fade the content out at the edges it can be scrolled past (`rememberFadingEdges(width)` or `(startWidth, endWidth)`, with scrolling). `LineFill.colorScale { color at y; … }` and `AreaFill.colorScale { … }` color a line and the area under it by its values, the colors between the y's given blended.

The axes, `VerticalAxis.rememberStart()` and `rememberEnd()`, `HorizontalAxis.rememberTop()` and `rememberBottom()`, are drawn with the theme's components by default (`rememberAxisLineComponent()`, `rememberAxisTickComponent()`, `rememberAxisGuidelineComponent()`: dashed, `rememberAxisLabelComponent()`); `line`, `tick`, `guideline` and `label` take others or `null`. `valueFormatter` writes the labels (`CartesianValueFormatter.decimal(decimalCount, decimalSeparator, thousandsSeparator, prefix, suffix)`, `yPercent()`, or your own: `CartesianValueFormatter { context, value, verticalAxisPosition -> … }`), `itemPlacer` says which values have one: `VerticalAxis.ItemPlacer.step(step)` and `count(count)`, `HorizontalAxis.ItemPlacer.aligned(spacing, offset)`, `segmented()` (labels between the x-values) and `extremes()`. `size` (`BaseAxis.Size.Auto(min, max)`, `Fixed`, `Text`), `labelRotationDegrees`, `tickLength`, `tickPosition`, `lineDrawingOrder`, `titleComponent` and `title` (with `titlePosition`), and the vertical axes' `horizontalLabelPosition` and `verticalLabelPosition`, are Vico's too. Components: `rememberLineComponent`, `rememberShapeComponent` (`fill`, `shape`, `margins`, `strokeFill`, `strokeThickness`) and `rememberTextComponent` (`style`, `lineCount`, `overflow`, `margins`, `padding`, `background`, `minWidth`). `ProvideVicoTheme(VicoTheme(…))` sets the colors the defaults take (`VicoTheme.Light()` and `Dark()`: the system's, by default).

## Other components

Badges (`BadgedBox`, `Badge`), dividers (`HorizontalDivider`, `VerticalDivider`), carousels (see [Lists and grids](lists.md#carousels)), pull to refresh, swipe to dismiss (`SwipeToDismissBox`), floating toolbars, and more. The [API page](api.md) has the complete list.

## See also

- [Theming](theming.md): colors, typography and dark theme.
- [Navigation](navigation.md): screens and the back stack.
- [Text](text.md): text fields in depth.

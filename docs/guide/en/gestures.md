# Gestures and input

Handling taps, clicks, drags, swipes, pinches, the keyboard, focus, hover and drag and drop. Kompoz takes touch, mouse, touchpad and keyboard input on every platform.

## Clicks

`Modifier.clickable(onClick)` is the simplest gesture: a tap or a click, with Material's ripple, keyboard activation (Enter and Space when focused) and an accessibility action.

```kotlin body
Text("Open", modifier = Modifier.clickable { /* … */ }.padding(16.dp))
```

`combinedClickable(onClick, onLongClick)` also takes a long press (and, through its options, a double tap). `ClickableOptions` turns the click off (`enabled`), shares an `interactionSource`, or changes the `indication`: `false` for none, `ripple(false, 24)` for an unbounded ripple.

Components that act on clicks (`Button`, `Card`, `ListItem`) take an `onClick` of their own; you don't add `clickable` to them.

## Scrolling and dragging

For scrolling content, use the scroll modifiers or a lazy list (see [Lists and grids](lists.md)): they handle drags, flings with Android's curve, the overscroll stretch, the mouse wheel and touchpads.

`Modifier.draggable(state, orientation)` reports drags along one axis, as deltas in dp. It doesn't move anything itself: move what you want, typically with an offset read during layout:

```kotlin
@Kompozable
fun Slider1D() {
    var x by remember { mutableStateOf(0f) }
    Box(modifier = Modifier.fillMaxWidth().height(56.dp)) {
        Box(modifier = Modifier
                .offset { IntOffset(x.roundToInt(), 0) }
                .draggable(orientation = Orientation.Horizontal, state = rememberDraggableState { delta -> x = maxOf(0f, x + delta) })
                .size(56.dp)
                .background(MaterialTheme.colorScheme.primary, CircleShape))
    }
}
```

`draggable2D` reports drags in both directions. `scrollable(state, orientation)` is lower level than the scroll modifiers: it reports scroll deltas and flings, and you decide how much of each you consume.

### Snapping between positions

`anchoredDraggable` drags something between named positions and settles at one of them when let go, with a fling's velocity: the building block of bottom sheets, drawers and swipe-to-reveal.

```kotlin
enum class DragValue { Start, End }

@Kompozable
fun Toggle() {
    val state = rememberAnchoredDraggableState(DragValue.Start)
    state.updateAnchors(DraggableAnchors {
        DragValue.Start at 0f
        DragValue.End at 120f
    })
    Box(modifier = Modifier.width(176.dp).height(56.dp).background(MaterialTheme.colorScheme.surfaceContainerHigh, CircleShape)) {
        Box(modifier = Modifier
                .offset { IntOffset(state.requireOffset().roundToInt(), 0) }
                .anchoredDraggable(state, Orientation.Horizontal)
                .size(56.dp)
                .background(MaterialTheme.colorScheme.primary, CircleShape))
    }
}
```

`SwipeToDismissBox` builds on it for list items that are swiped away.

## Pinch, zoom and rotate

`transformable` turns multi-touch gestures into zoom, pan and rotation changes. Ctrl+wheel and touchpad pinches zoom too:

```kotlin
@Kompozable
fun ZoomableImage() {
    var scale by remember { mutableStateOf(1f) }
    val state = rememberTransformableState { zoom, _, _ -> scale = (scale * zoom).coerceIn(1f, 5f) }
    Image(imageResource("images/map.png"), contentDescription = "Map",
          modifier = Modifier.fillMaxSize()
              .graphicsLayer { scaleX = scale; scaleY = scale }
              .transformable(state))
}
```

### Zoomable content

For a photo viewer, a map or a document, `Modifier.zoomable` does the rest: telephoto's API (saket's library for it in Compose). It keeps the content within its bounds, zooms within limits (stretching a little past them and springing back), flings, zooms in and back out on a double tap, zooms with one finger on a double tap held and dragged up or down, and buzzes at the limits. One finger only pans once zoomed in: not zoomed, its drag is left to a pager or a list around it.

```kotlin
@Kompozable
fun PhotoViewer(onTap: () -> Unit) {
    val painter = BitmapPainter(imageResource("images/map.png"))
    val zoomableState = rememberZoomableState(zoomSpec = ZoomSpec(maxZoomFactor = 4f))
    zoomableState.setContentLocation(ZoomableContentLocation.scaledInsideAndCenterAligned(painter.intrinsicSize))
    Image(painter, contentDescription = "Map", contentScale = ContentScale.Inside,
          modifier = Modifier.fillMaxSize().zoomable(zoomableState, onClick = { offset -> onTap() }))
}
```

The content location tells it where the image is in the layout (`SameAsLayoutBounds` by default); the state's `contentScale` (Fit) and `contentAlignment` (Center) then place it, so the `Image` draws it `Inside`. `ZoomSpec(maxZoomFactor, minZoomFactor, overzoomEffect)` sets the limits (`OverzoomEffect.RubberBanding`, `NoLimits`, `Disabled`). `gestures = EnabledZoomGestures(zoom = …, pan = …)` turns gestures off; `onClick` and `onLongClick` take the place of `clickable`, which zoomable's gestures leave no room for; `onDoubleClick` is `DoubleClickToZoomListener.cycle(maxZoomFactor)` or `null`. While it has the focus, Ctrl and `=` or `-` zoom and the arrows pan (`hardwareShortcutsSpec`); Alt and the wheel, Ctrl and the wheel and touchpad pinches zoom around the pointer. From code, in a coroutine: `zoomTo`, `zoomBy`, `panBy`, `resetZoom`; `zoomFraction` says how far in it is, `contentTransformation` how it is drawn (for content that applies it itself: `autoApplyTransformations = false`). The zoom and pan are saved with `rememberSaveable`'s state.

## pointerInput

For gestures of your own, `Modifier.pointerInput(key) { }` runs a coroutine that receives the node's pointer events. The gesture detectors run inside it:

```kotlin
@Kompozable
fun TapTarget() {
    var last by remember { mutableStateOf("Nothing yet") }
    Box(modifier = Modifier.size(200.dp).background(MaterialTheme.colorScheme.secondaryContainer)
            .pointerInput(Unit) {
                detectTapGestures(onTap = { last = "Tap" }, onDoubleTap = { last = "Double tap" }, onLongPress = { last = "Long press" })
            },
        contentAlignment = Alignment.Center) { Text(last) }
}
```

| Detector | Recognizes |
|---|---|
| `detectTapGestures(s, {.onPress, .onTap, .onDoubleTap, .onLongPress})` | Taps, double taps, long presses. |
| `detectDragGestures(s, {.onDragStart, .onDrag, .onDragEnd})` | Drags in any direction, after the touch slop. |
| `detectHorizontalDragGestures`, `detectVerticalDragGestures` | Drags along one axis. |
| `detectDragGesturesAfterLongPress` | A drag that starts with a long press, to pick something up. |
| `detectTransformGestures(s, onGesture)` | Pinch, pan and rotate with several fingers. |

The block restarts when `key` changes, so give it a key that captures what it depends on. For lower-level work, `awaitPointerEvent()` (in the block: Compose's `awaitPointerEventScope { }` is implicit here) gives each event with every pointer's change; consume a change (`change.consume()`) so that scrolling and clicks around it leave it alone. `awaitEachGesture` and `waitForUpOrCancellation` help structure a gesture, and `VelocityTracker` measures how fast a finger moved when it lifted, for a fling.

```kotlin
@Kompozable
fun Drawing() {
    val points = remember { mutableStateListOf<Offset>() }
    val ink = MaterialTheme.colorScheme.onSurface
    Canvas(modifier = Modifier.fillMaxSize().pointerInput(Unit) {
        detectDragGestures(onDragStart = { at -> points.clear(); points.add(at) }, onDrag = { change, _ -> points.add(change.position) })
    }) {
        drawPoints(points.toList(), PointMode.Polygon, ink, strokeWidth = 3f)
    }
}
```

## Keyboard

`onKeyEvent` handles keys on a focused node; return `true` when you handled one. `onPreviewKeyEvent` sees keys before the focused node does.

```kotlin body
#! fun submit() {}
Box(modifier = Modifier
        .onKeyEvent { e ->
            if (e.type == KeyEventType.KeyDown && e.key == Key.Enter && e.isCtrlPressed) {
                submit()
                true
            } else {
                false
            }
        }
        .focusable())
```

What a key types where no text field takes it comes after its `KeyDown` as an event of its own, as Compose Desktop's typed keys do: `type` is `KeyEventType.Unknown`, `text` what it typed (UTF-8, as the keyboard's layout makes it: `ğ`, AltGr's `@`, a dead key's accent put on the next letter) and `utf16CodePoint` its first character. A focused node reads typing so, with no field in it; a field takes the typing itself, and its handlers don't hear of it. Every key event has `nativeKeyCode`, the platform's code of the key, for keys Kompoz's `Key` doesn't name (media keys, a keyboard's own).

```kotlin body
#! var typed by remember { mutableStateOf("") }
Box(modifier = Modifier
        .onKeyEvent { e ->
            if (e.type == KeyEventType.Unknown) {
                typed += e.text
                true
            } else {
                false
            }
        }
        .focusable())
```

## Focus

Tab and Shift+Tab move keyboard focus between focusable nodes, and the arrow keys move it in a direction. Clickable components and text fields are focusable already; `Modifier.focusable()` makes any node so.

- `FocusRequester` moves focus from code: remember one, attach it with `Modifier.focusRequester(r)`, call `r.requestFocus()`.
- `LocalFocusManager.current.clearFocus()` takes focus away, which also hides the soft keyboard.
- `onFocusChanged([](FocusState s) { … })` says when a node gains or loses focus.
- `focusProperties({.canFocus = false})` takes a node out of the order; its `next` and the other directions change where focus goes.
- `focusGroup()` and `focusRestorer()` keep focus moving sensibly through groups, such as a row of chips.

Keyboard focus is shown, as in Compose Material 3, by the component's focus state layer.

## Hover and the mouse

```kotlin
@Kompozable
fun HoverCard() {
    val source = remember { MutableInteractionSource() }
    val hovered by source.collectIsHoveredAsState()
    Card(modifier = Modifier.hoverable(source).pointerHoverIcon(PointerIcon.Hand)) {
        Text(if (hovered) "Hovering" else "Point at me", modifier = Modifier.padding(24.dp))
    }
}
```

`hoverable(source)` reports the mouse coming over a node and leaving. `pointerHoverIcon(PointerIcon.Hand)` changes the cursor. Text fields and selections show a context menu on a right click.

Compose Multiplatform's desktop APIs are here with their names: `onPointerEvent(type) { event -> }` for the mouse coming in and out, moving, pressing and the wheel (`event.changes.first().consume()` keeps the wheel from scrolling the page), `onClick(matcher = PointerMatcher.mouse(PointerButton.Secondary)) { }` and `onClick(keyboardModifiers = { it.isCtrlPressed }) { }` for clicks by button or with keys held, `ContextMenuArea` for a menu of your own on a right click, and `TooltipArea` for a tooltip that follows the mouse:

```kotlin
@Kompozable
fun DesktopMouse() {
    var last by remember { mutableStateOf("-") }
    Column {
        ContextMenuArea(items = { listOf(ContextMenuItem("Refresh") { last = "Refresh" }, ContextMenuItem("Copy name") { last = "Copy name" }) }) {
            Box(modifier = Modifier.size(200.dp, 80.dp).background(MaterialTheme.colorScheme.secondaryContainer))
        }
        TooltipArea(tooltip = { Text("Shown under the pointer") }, delayMillis = 300) {
            Box(modifier = Modifier.size(200.dp, 40.dp).onClick(matcher = PointerMatcher.mouse(PointerButton.Secondary)) { last = "right click" })
        }
        Text(last)
    }
}
```

A window's menus are Compose Multiplatform's `MenuBar { Menu("…") { … } }`, drawn as a strip at the top of the content: `Item`, `CheckboxItem`, `RadioButtonItem`, `Separator` and submenus, each with a `KeyShortcut` that works while the window has the keys (key names as Compose's: `Key.DirectionLeft`):

```kotlin
@Kompozable
fun Menus() {
    var dark by remember { mutableStateOf(false) }
    var size by remember { mutableStateOf(1) }
    Column {
        MenuBar {
            Menu("File") {
                Item("Open", shortcut = KeyShortcut(Key.O, ctrl = true)) { }
                Menu("Recent") { Item("notes.txt") { } }
            }
            Menu("View") {
                CheckboxItem("Dark theme", checked = dark, shortcut = KeyShortcut(Key.D, ctrl = true), onCheckedChange = { dark = it })
                Separator()
                RadioButtonItem("Small", selected = size == 1, onClick = { size = 1 })
                RadioButtonItem("Large", selected = size == 2, onClick = { size = 2 })
            }
        }
        Text("Size $size")
    }
}
```

## Interactions

A `MutableInteractionSource` is told of the presses, hovers, focus and drags of the components it is given to. Read whether one is going on with `collectIsPressedAsState()`, `collectIsHoveredAsState()`, `collectIsFocusedAsState()` and `collectIsDraggedAsState()` (read with `by`); they recompose when it changes.

```kotlin
@Kompozable
fun PressToRecord() {
    val source = remember { MutableInteractionSource() }
    val pressed by source.collectIsPressedAsState()
    Button(onClick = {}, interactionSource = source) { Text(if (pressed) "Recording…" else "Hold to record") }
}
```

`interactions()` gives the stream of interactions as a flow. `Modifier.indication(source, ripple())` draws an indication for interactions that happen somewhere else.

## Drag and drop

`dragAndDropSource` starts a drag with data; `dragAndDropTarget` accepts drops, from inside the app or from other apps (files from a file manager, text, HTML or an image from a browser; on Android, from an app beside it in split screen):

```kotlin
@Kompozable
fun DropZone() {
    var dropped by remember { mutableStateOf("Drop text here") }
    Column {
        Text("Drag me", modifier = Modifier.padding(16.dp).dragAndDropSource { DragAndDropTransferData(text = "Hello") })
        Box(modifier = Modifier.size(200.dp).border(2.dp, MaterialTheme.colorScheme.outline, RoundedCornerShape(12.dp))
                .dragAndDropTarget(shouldStartDragAndDrop = { it.hasMimeType("text/plain") },
                                   target = DragAndDropTarget(onDrop = { e -> dropped = e.text(); true })),
            contentAlignment = Alignment.Center) { Text(dropped) }
    }
}
```

## Receiving content

`Modifier.contentReceiver` takes what is pasted, dropped or sent by the soft keyboard (an image or GIF from Gboard) on it or inside it, as Compose foundation's does. Its listener gets a `TransferableContent`: the `clipEntry`'s items (each text, HTML, a URI, or an image's bytes where a desktop clipboard holds one as such), what it holds (`hasMediaType(MediaType.Image)`) and where it came from (`source`). It gives back what it didn't take (`consume { item -> … }` takes the items it handles), which goes on to the `contentReceiver` around it, then to where it was going: a `TextFieldState` field inside it inserts its text.

```kotlin
@Kompozable
fun Composer() {
    val state = rememberTextFieldState()
    var images by remember { mutableStateOf(listOf<String>()) }
    Column(modifier = Modifier.contentReceiver { content ->
        if (!content.hasMediaType(MediaType.Image)) return@contentReceiver content
        content.consume { item ->
            val uri = item.uri
            if (uri != null) images = images + uri
            uri != null
        }
    }) {
        TextField(state, label = { Text("Message") })
        Row { for (image in images) AsyncImage(model = image, contentDescription = null, modifier = Modifier.size(64.dp)) }
    }
}
```

A `ReceiveContentListener` object hears of drags too: `onDragStart` and `onDragEnd` as one begins and ends anywhere, `onDragEnter` and `onDragExit` as it comes over the receiver and leaves it (a field or another receiver inside it is part of it: going over them is not leaving). An image as bytes becomes an `ImageBitmap` with `item.data.decodeToImageBitmap()`; `AsyncImage` shows a `file://` URI, and a `content://` one on Android.

The clipboard holds the same: `clipboard().getClipEntry()` gives all it holds and `setClipEntry` puts text, HTML (`ClipEntry.withHtmlText`), files' URIs and images on it, as each platform's clipboard takes them (an image goes on Android's by its content URI).

## See also

- [Lists and grids](lists.md): scrolling, flinging and nested scrolling.
- [Animation](animation.md): `Animatable` for gestures that animate when let go.
- [Accessibility](accessibility.md): making custom gestures reachable without them.

// Material screen: search, tooltips, menus, interactions, swipes, ripples, semantics, focus, pickers, dynamic color, insets.

#include "showcase.hpp"

// One task row that can be swiped away (left: delete, right: done).
@Kompozable
fun SwipeableTask(id: Int, tasks: SnapshotStateList<Int>) {
    val cs = MaterialTheme.colorScheme
    val state = rememberSwipeToDismissBoxState(confirmValueChange = {
        tasks.remove(id)  // the others glide into place (animateItem)
        true
    })
    SwipeToDismissBox(
        state = state,
        modifier = Modifier.animateItem(),
        backgroundContent = {
            val del = state.dismissDirection == SwipeToDismissBoxValue.EndToStart
            val color = if (state.dismissDirection == SwipeToDismissBoxValue.Settled) cs.surfaceContainerHigh else if (del) cs.error else Color(0xFF2E7D32)
            Box(modifier = Modifier.fillMaxSize().background(color, RoundedCornerShape(12.dp)).padding(20.dp, 0.dp),
                contentAlignment = if (del) Alignment.CenterEnd else Alignment.CenterStart) {
                Icon(if (del) Icons.Filled.Delete else Icons.Filled.Check, contentDescription = if (del) "Sil" else "Tamamla", tint = Color.White)
            }
        },
    ) {
        ListItem(headlineContent = { Text("Görev $id") }, supportingContent = { Text("Sola kaydır: sil · sağa: tamamla") },
                 leadingContent = {
                     Box(modifier = Modifier.size(36.dp).background(hueColor(id * 5), CircleShape), contentAlignment = Alignment.Center) {
                         Text("$id", fontWeight = FontWeight.Bold, color = Color.White)
                     }
                 },
                 colors = ListItemDefaults.colors(containerColor = cs.surface), modifier = Modifier.clip(RoundedCornerShape(12.dp)))
    }
}

// Lower case for matching, the Turkish way (İ -> i, I -> ı).
char32_t lowerTr(char32_t c) {
    if (c == U'I') return U'ı';
    if (c == U'İ') return U'i';
    if (c >= U'A' && c <= U'Z') return c + (U'a' - U'A');
    switch (c) {
    case U'Ç': return U'ç';
    case U'Ğ': return U'ğ';
    case U'Ö': return U'ö';
    case U'Ş': return U'ş';
    case U'Ü': return U'ü';
    default: return c;
    }
}

bool startsWithIgnoringCase(std::string_view text, std::string_view prefix) {
    size_t i = 0, j = 0;
    while (j < prefix.size()) {
        if (i >= text.size() || lowerTr(utf8::next(text, i)) != lowerTr(utf8::next(prefix, j))) return false;
    }
    return true;
}

// A date and a time as the pickers' sections show them (the month names LocalStrings' Turkish ones).
std::string formatDate(std::chrono::year_month_day d) {
    static const DatePickerStrings strings = DatePickerStrings::turkish();
    return std::format("{} {} {}", unsigned(d.day()), strings.months[unsigned(d.month()) - 1], int(d.year()));
}

std::string formatTime(int hour, int minute, bool twelveHour) {
    const Strings& strings = LocalStrings.current();  // (ÖÖ / ÖS)
    return twelveHour ? std::format("{:02}:{:02} {}", hour % 12 == 0 ? 12 : hour % 12, minute, hour < 12 ? strings.am : strings.pm)
                      : std::format("{:02}:{:02}", hour, minute);
}

private val cities = listOf("Adana", "Ankara", "Antalya", "Aydın", "Balıkesir", "Bursa", "Denizli", "Diyarbakır", "Edirne", "Erzurum",
                            "Eskişehir", "Gaziantep", "Hatay", "İstanbul", "İzmir", "Kayseri", "Kocaeli", "Konya", "Malatya", "Manisa",
                            "Mardin", "Mersin", "Muğla", "Ordu", "Rize", "Sakarya", "Samsun", "Trabzon", "Van", "Zonguldak")

// The same search, full screen (ExpandedFullScreenSearchBar) or opening in place
// (ExpandedDockedSearchBar), each a SearchBarState with its query in a TextFieldState.
@Kompozable
private fun CitySearchBar(docked: Boolean, state: SearchBarState, query: TextFieldState, chosen: MutableState<String>) {
    val scope = rememberCoroutineScope()
    val close: () -> Unit = { scope.launch { state.animateToCollapsed() } }  // (typed: GCC 16 crashes on a lambda returning the launch's job)
    val expanded = state.targetValue == SearchBarValue.Expanded
    val field: @Kompozable () -> Unit = {
        SearchBarDefaults.InputField(
            searchBarState = state, textFieldState = query,
            onSearch = { chosen.value = it; close() },
            placeholder = { Text(if (docked) "Şehir ara (yerinde)" else "Şehir ara") },
            leadingIcon = {
                if (expanded && !docked) {
                    IconButton(onClick = { close() }) { Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Kapat") }
                } else {
                    Icon(Icons.Filled.Search, contentDescription = "Ara")
                }
            },
            trailingIcon = {
                if (query.text.isNotEmpty()) {
                    IconButton(onClick = { query.clearText() }) { Icon(Icons.Filled.Close, contentDescription = "Temizle") }
                }
            },
        )
    }
    val suggestions: @Kompozable () -> Unit = {
        Column(modifier = Modifier.fillMaxWidth().verticalScroll(rememberScrollState())) {
            val typed = query.text
            for (city in cities) {
                if (!startsWithIgnoringCase(city, typed)) continue
                ListItem(headlineContent = { Text(city) }, leadingContent = { Icon(Icons.Filled.Place, contentDescription = "Şehir") },
                         colors = ListItemDefaults.colors(containerColor = Color.Transparent),
                         modifier = Modifier.clickable {
                             query.setTextAndPlaceCursorAtEnd(city)
                             chosen.value = city
                             close()
                         })
            }
        }
    }
    SearchBar(state = state, inputField = field, modifier = Modifier.fillMaxWidth())
    if (docked) ExpandedDockedSearchBar(state = state, inputField = field) { suggestions() }
    else ExpandedFullScreenSearchBar(state = state, inputField = field) { suggestions() }
}

// A search bar over a list of cities: the suggestions narrow as you type (in either case).
@Kompozable
fun SearchSection() {
    val cs = MaterialTheme.colorScheme
    val chosen = remember { mutableStateOf("") }
    val state = rememberSearchBarState()
    val query = rememberTextFieldState()
    val dockedState = rememberSearchBarState()
    val dockedQuery = rememberTextFieldState()
    Section("SearchBar · SearchBarState") {
        key(0) { CitySearchBar(false, state, query, chosen) }  // the same composables twice: keyed apart
        key(1) { CitySearchBar(true, dockedState, dockedQuery, chosen) }
        Text(if (chosen.value.isEmpty()) "Üstteki tam ekran açılır, alttaki yerinde; yazdıkça öneriler daralır." else "Seçilen: ${chosen.value}",
             color = cs.onSurfaceVariant, style = MaterialTheme.typography.bodyMedium)
    }
}

// TooltipBox: a long press (or a resting mouse) shows the tooltip; the rich one stays. The share
// and info tooltips point at their buttons with a caret.
@Kompozable
fun TooltipSection() {
    val cs = MaterialTheme.colorScheme
    var liked by remember { mutableStateOf(false) }
    var side by remember { mutableStateOf(0) }  // where the share tooltip goes
    val sides = listOf(TooltipAnchorPosition.Above to "Üst", TooltipAnchorPosition.Below to "Alt", TooltipAnchorPosition.Start to "Baş", TooltipAnchorPosition.End to "Son")
    val scope = rememberCoroutineScope()
    Section("TooltipBox · PlainTooltip · RichTooltip · TooltipAnchorPosition") {
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
            TooltipBox(positionProvider = TooltipDefaults.rememberTooltipPositionProvider(), tooltip = { PlainTooltip { Text("Favorilere ekle") } },
                       state = rememberTooltipState()) {
                IconButton(onClick = { liked = !liked }) {
                    Icon(if (liked) Icons.Filled.Favorite else Icons.Filled.FavoriteBorder, contentDescription = "Favori")
                }
            }
            TooltipBox(positionProvider = TooltipDefaults.rememberTooltipPositionProvider(sides[side].first),
                       tooltip = { PlainTooltip(caretSize = TooltipDefaults.caretSize) { Text("Paylaş") } }, state = rememberTooltipState()) {
                IconButton(onClick = { }) { Icon(Icons.Filled.Share, contentDescription = "Paylaş") }
            }
            val rich = rememberTooltipState(false, true)
            TooltipBox(
                positionProvider = TooltipDefaults.rememberTooltipPositionProvider(),
                tooltip = {
                    RichTooltip(title = { Text("Yedekleme") }, action = { TextButton(onClick = { scope.launch { rich.dismiss() } }) { Text("Anladım") } },
                                caretSize = TooltipDefaults.caretSize) {
                        Text("Fotoğraflarınız her gece Wi-Fi'ye bağlıyken yedeklenir.")
                    }
                },
                state = rich,
            ) {
                IconButton(onClick = { scope.launch { rich.show() } }) { Icon(Icons.Filled.Info, contentDescription = "Bilgi") }
            }
        }
        // TooltipAnchorPosition: the share tooltip's side.
        FlowRow(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            for (i in 0 until 4) FilterChip(selected = side == i, onClick = { side = i }, label = { Text(sides[i].second) })
        }
        Text("Telefonda uzun basın, masaüstünde fareyle üzerinde bekleyin; bilgi düğmesi kalıcı ipucunu açar. Paylaş ve bilgi " +
                 "ipuçlarının oku düğmeyi gösterir; paylaş ipucu yukarıda seçilen yanda açılır (yer yoksa karşı yanda).",
             color = cs.onSurfaceVariant, style = MaterialTheme.typography.bodyMedium)
    }
}

private val fruits = listOf("Elma", "Armut", "Kiraz", "Muz", "Çilek", "Karpuz", "Kayısı", "Şeftali", "Üzüm", "İncir", "Nar", "Ayva")

// ExposedDropdownMenuBox as Compose writes it: a read-only field that picks from a menu, and an
// autocomplete that filters as you type (its arrow a second anchor; Down/Up and Enter pick with the
// keyboard).
@Kompozable
fun DropdownSection() {
    var open by remember { mutableStateOf(false) }
    var fruit by remember { mutableStateOf("Elma") }
    var searching by remember { mutableStateOf(false) }
    var query by remember { mutableStateOf("") }
    val matches = fruits.filter { startsWithIgnoringCase(it, query) }
    Section("ExposedDropdownMenuBox") {
        ExposedDropdownMenuBox(expanded = open, onExpandedChange = { open = it }) {
            TextField(value = fruit, onValueChange = { }, label = "Meyve", readOnly = true,
                      trailingIcon = { ExposedDropdownMenuDefaults.TrailingIcon(open) },
                      modifier = Modifier.menuAnchor(ExposedDropdownMenuAnchorType.PrimaryNotEditable).fillMaxWidth())
            ExposedDropdownMenu(expanded = open, onDismissRequest = { open = false }) {
                for (f in fruits) {
                    DropdownMenuItem(text = { Text(f) }, onClick = { fruit = f; open = false },
                                     contentPadding = ExposedDropdownMenuDefaults.ItemContentPadding)
                }
            }
        }
        ExposedDropdownMenuBox(expanded = searching, onExpandedChange = { searching = it }) {
            OutlinedTextField(value = query, onValueChange = { query = it; searching = true }, singleLine = true,
                              label = "Meyve ara (yazdıkça süzülür, ↓ ↑ ve Enter ile seçilir)",
                              trailingIcon = {
                                  ExposedDropdownMenuDefaults.TrailingIcon(expanded = searching,
                                      modifier = Modifier.menuAnchor(ExposedDropdownMenuAnchorType.SecondaryEditable))
                              },
                              modifier = Modifier.menuAnchor(ExposedDropdownMenuAnchorType.PrimaryEditable).fillMaxWidth())
            ExposedDropdownMenu(expanded = searching && matches.isNotEmpty(), onDismissRequest = { searching = false }) {
                for (f in matches) {
                    DropdownMenuItem(text = { Text(f) }, onClick = { query = f; searching = false },
                                     contentPadding = ExposedDropdownMenuDefaults.ItemContentPadding)
                }
            }
        }
    }
}

// NumberField: an Int's within 1..99, and a Double's in half steps with a unit; − and + held step on,
// Up and Down step from the keyboard, the text typed becomes the value as the field is left.
@Kompozable
fun NumberFieldSection() {
    var quantity by remember { mutableStateOf(1) }
    var weight by remember { mutableStateOf(2.5) }
    Section("NumberField") {
        NumberField(value = quantity, onValueChange = { quantity = it }, valueRange = 1..99, label = { Text("Adet") },
                    modifier = Modifier.fillMaxWidth())
        OutlinedNumberField(value = weight, onValueChange = { weight = it }, valueRange = 0.0..20.0, step = 0.5, suffix = "kg",
                            label = { Text("Ağırlık") }, modifier = Modifier.fillMaxWidth())
        Text("$quantity adet, toplam ${quantity * weight} kg", style = MaterialTheme.typography.bodyMedium)
    }
}

// A phone number in a mask, and a one-time code in boxes (a code pasted fills them all).
@Kompozable
fun CodeFieldsSection() {
    var phone by remember { mutableStateOf("") }
    var code by remember { mutableStateOf("") }
    var verified by remember { mutableStateOf("") }
    Section("MaskVisualTransformation, OtpField") {
        TextField(value = phone, onValueChange = { phone = it }, label = { Text("Telefon") },
                  visualTransformation = MaskVisualTransformation("(###) ### ## ##"),
                  keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Phone), modifier = Modifier.fillMaxWidth())
        OtpField(value = code, onValueChange = { code = it; verified = "" }, length = 6, onComplete = { verified = it })
        Text(if (verified.isEmpty()) "Kodu girin" else "Doğrulandı: $verified", style = MaterialTheme.typography.bodyMedium)
    }
}

// ChipTextField: tags typed one after another (Enter), each a chip edited where it is, removed with its × or
// Backspace; chips of a class of one's own with a dot of their color before them.
class TagChip(text: String, val tint: Color) : Chip(text)

@Kompozable
fun ChipTextFieldSection() {
    val cs = MaterialTheme.colorScheme
    val tags = rememberChipTextFieldState(chips = listOf(TagChip("kompoz", cs.primary), TagChip("c++", cs.tertiary)))
    Section("ChipTextField") {
        OutlinedChipTextField(state = tags, onSubmit = { text -> TagChip(text, cs.secondary) }, label = { Text("Etiketler") },
                              chipLeadingIcon = { chip -> Box(modifier = Modifier.padding(4.dp).size(8.dp).background(chip.tint, CircleShape)) },
                              modifier = Modifier.fillMaxWidth())
        Text("${tags.chips.size} etiket", style = MaterialTheme.typography.bodyMedium)
    }
}

// Disclosure: an accordion, one section open at a time, its arrow turning as it opens.
private val faq = listOf(
    "Kompoz nedir?" to "Jetpack Compose gibi yazılan, C++ için bir UI kütüphanesi.",
    "Hangi platformlarda çalışır?" to "Linux, Windows, macOS, Android ve web.",
    "Kotlin mi, C++ mı?" to "İkisi de: @Kompozable işlevler Kotlin'in sözdizimiyle, geri kalanı C++.")

@Kompozable
fun DisclosureSection() {
    var open by remember { mutableStateOf(0) }
    Section("Disclosure") {
        faq.forEachIndexed { i, qa ->
            val turn by animateFloatAsState(if (open == i) 180f else 0f)
            Disclosure(expanded = open == i, onExpandedChange = { open = if (it) i else -1 }) {
                DisclosureButton(modifier = Modifier.fillMaxWidth(), contentPadding = PaddingValues(12.dp)) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Text(qa.first, style = MaterialTheme.typography.titleSmall, modifier = Modifier.weight(1f))
                        Icon(Icons.Filled.KeyboardArrowDown, contentDescription = null, modifier = Modifier.rotate(turn))
                    }
                }
                DisclosedContent {
                    Text(qa.second, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.padding(12.dp, 0.dp, 12.dp, 12.dp))
                }
            }
            HorizontalDivider()
        }
    }
}

// Placeholders while a profile "loads" (a button reloads it), and a shimmering skeleton list in step.
@Kompozable
fun PlaceholderSection() {
    var loading by remember { mutableStateOf(true) }
    LaunchedEffect(loading) {
        if (loading) {
            delay(2500)
            loading = false
        }
    }
    val shimmer = rememberShimmer(shimmerBounds = ShimmerBounds.Window)
    Section("placeholder, shimmer") {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(modifier = Modifier.size(48.dp).placeholder(visible = loading, shape = CircleShape, highlight = PlaceholderHighlight.shimmer())
                .background(MaterialTheme.colorScheme.primaryContainer, CircleShape))
            Column(modifier = Modifier.padding(12.dp, 0.dp, 0.dp, 0.dp)) {
                Text("Ada Lovelace", style = MaterialTheme.typography.titleMedium,
                     modifier = Modifier.placeholder(visible = loading, highlight = PlaceholderHighlight.shimmer()))
                Text("Matematikçi, ilk programcı", style = MaterialTheme.typography.bodyMedium,
                     modifier = Modifier.padding(0.dp, 4.dp, 0.dp, 0.dp).placeholder(visible = loading, highlight = PlaceholderHighlight.fade()))
            }
        }
        TextButton(onClick = { loading = true }) { Text("Yeniden yükle") }
        for (i in 0 until 3) {
            Row(modifier = Modifier.shimmer(shimmer).padding(0.dp, 4.dp), verticalAlignment = Alignment.CenterVertically) {
                Box(modifier = Modifier.size(40.dp).background(Color.LightGray, CircleShape))
                Column(modifier = Modifier.padding(12.dp, 0.dp, 0.dp, 0.dp)) {
                    Box(modifier = Modifier.size(160.dp, 14.dp).background(Color.LightGray, RoundedCornerShape(4.dp)))
                    Box(modifier = Modifier.padding(0.dp, 6.dp, 0.dp, 0.dp).size(100.dp, 12.dp).background(Color.LightGray, RoundedCornerShape(4.dp)))
                }
            }
        }
    }
}

// Toasts: one of each type (rich colors), one with an action, one updated in place; the toaster at the bottom of
// the window, over everything.
@Kompozable
fun ToastSection() {
    val toaster = rememberToasterState()
    var count by remember { mutableStateOf(0) }
    Section("Toaster") {
        FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            OutlinedButton(onClick = { toaster.show("Kaydedildi", type = ToastType.Success) }) { Text("Başarılı") }
            OutlinedButton(onClick = { toaster.show("Bağlantı yavaş", type = ToastType.Warning) }) { Text("Uyarı") }
            OutlinedButton(onClick = { toaster.show("Yüklenemedi", type = ToastType.Error) }) { Text("Hata") }
            OutlinedButton(onClick = {
                count++
                toaster.show("$count dosya silindi", action = TextToastAction("Geri al") { count = 0 }, duration = 6.seconds)
            }) { Text("Eylemli") }
            OutlinedButton(onClick = {
                toaster.show("Yükleniyor…", id = "yükleme", type = ToastType.Info, duration = 2.seconds)
            }) { Text("Güncellenen") }
        }
    }
    Toaster(state = toaster, richColors = true, showCloseButton = true)
}

// Zoomable (telephoto's Modifier.zoomable): a drawing pinched, panned, flung, double-tapped (in
// and back out) or zoomed with one finger (a double tap held and dragged); Ctrl and = or -, and
// Alt and the wheel, once clicked. How far it is zoomed under it; buttons zoom from code.
@Kompozable
fun ZoomableSection() {
    val zoomableState = rememberZoomableState(zoomSpec = ZoomSpec(maxZoomFactor = 6f))
    val scope = rememberCoroutineScope()
    val focus = remember { FocusRequester() }
    val cs = MaterialTheme.colorScheme
    Section("Zoomable") {
        Box(modifier = Modifier.fillMaxWidth().height(240.dp).clip(RoundedCornerShape(12.dp))) {
            Canvas(modifier = Modifier.fillMaxSize().focusRequester(focus).zoomable(zoomableState, onClick = { offset -> focus.requestFocus() })) {
                drawRect(cs.surfaceContainerHighest)
                drawRect(Color(0x734F8FBF), topLeft = Offset(0f, size.height * 0.62f), size = Size(size.width, size.height * 0.38f))
                drawRoundRect(Color(0x806FAF6F), topLeft = Offset(size.width * 0.55f, size.height * 0.12f),
                              size = Size(size.width * 0.3f, size.height * 0.2f), cornerRadius = CornerRadius(24f))
                for (i in 1 until 6) {
                    drawLine(cs.outlineVariant, start = Offset(size.width * i / 6, 0f), end = Offset(size.width * i / 6 - 40, size.height), strokeWidth = 3f)
                    drawLine(cs.outlineVariant, start = Offset(0f, size.height * i / 8), end = Offset(size.width, size.height * i / 8 + 30), strokeWidth = 2f)
                }
                for (p in listOf(Offset(0.3f, 0.3f), Offset(0.7f, 0.45f), Offset(0.45f, 0.55f), Offset(0.2f, 0.5f))) {
                    drawCircle(cs.error, radius = 6f, center = Offset(size.width * p.x, size.height * p.y))
                    drawCircle(Color.White, radius = 2.5f, center = Offset(size.width * p.x, size.height * p.y))
                }
            }
        }
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Text("Yakınlık %${((zoomableState.zoomFraction ?: 0f) * 100).roundToInt()}", modifier = Modifier.weight(1f))
            OutlinedButton(onClick = { scope.launch { zoomableState.zoomBy(zoomFactor = 2f) } }) { Text("2×") }
            OutlinedButton(onClick = { scope.launch { zoomableState.resetZoom() } }) { Text("Sıfırla") }
        }
    }
}

// RatingBar (compose-ratingbar's): stars pressed or dragged across, by whole stars or halves;
// what was let go on under them; an indicator showing a fraction of a star.
@Kompozable
fun RatingSection() {
    var rating by remember { mutableStateOf(3f) }
    var halves by remember { mutableStateOf(2.5f) }
    var saved by remember { mutableStateOf("—") }
    Section("RatingBar") {
        RatingBar(value = rating, onValueChange = { rating = it }) { saved = "$it" }
        RatingBar(value = halves, stepSize = StepSize.HALF, style = RatingBarStyle.Fill(), onValueChange = { halves = it }) { saved = "$it" }
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            RatingBar(value = 4.3f, isIndicator = true, size = 18.dp, spaceBetween = 1.dp, style = RatingBarStyle.Fill(),
                      onValueChange = {}, onRatingChanged = {})
            Text("4,3 (1.284 değerlendirme)", style = MaterialTheme.typography.bodyMedium)
        }
        Text("Son verilen: $saved", color = MaterialTheme.colorScheme.onSurfaceVariant, style = MaterialTheme.typography.bodyMedium)
    }
}

// KotStep: a checkout's steps across, moved on and back by halves (the line fills as it goes);
// a delivery's timeline down, labels on both sides lined up, dotted lines, a step that folds.
@Kompozable
fun StepperSection() {
    var checkout by remember { mutableStateOf(0f) }
    val cs = MaterialTheme.colorScheme
    val current = StepStyle(stepColor = cs.primary, textStyle = TextStyle(color = cs.onPrimary, fontSize = 14.sp), iconStyle = IconStyle(iconTint = cs.onPrimary))
    val done = StepStyle(stepColor = cs.tertiary, iconStyle = IconStyle(iconTint = cs.onTertiary))
    val todo = StepStyle(stepColor = cs.surfaceContainerHighest, textStyle = TextStyle(color = cs.onSurfaceVariant, fontSize = 14.sp))
    Section("KotStep") {
        KotStep(
            currentStep = { checkout },
            style = KotStepStyle(
                stepLayoutStyle = StepLayoutStyle.Horizontal,
                stepStyle = StepStyles(onTodo = todo, onCurrent = current, onDone = done),
                lineStyle = LineStyles.default(onCurrent = LineStyle(lineLength = 56.dp, progressColor = cs.primary, lineColor = cs.outlineVariant),
                                               onTodo = LineStyle(lineLength = 56.dp, lineColor = cs.outlineVariant, progressColor = cs.outlineVariant),
                                               onDone = LineStyle(lineLength = 56.dp, progressColor = cs.tertiary, lineColor = cs.outlineVariant)),
            ),
        ) {
            step(title = "1", trailingLabel = { Text("Sepet", style = MaterialTheme.typography.labelMedium) }, onClick = { checkout = 0f })
            step(title = "2", trailingLabel = { Text("Adres", style = MaterialTheme.typography.labelMedium) }, onClick = { checkout = 1f })
            step(title = "3", trailingLabel = { Text("Ödeme", style = MaterialTheme.typography.labelMedium) }, onClick = { checkout = 2f })
            step(icon = Icons.Default.Done, trailingLabel = { Text("Onay", style = MaterialTheme.typography.labelMedium) }, onClick = { checkout = 3f })
        }
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            OutlinedButton(onClick = { checkout = (checkout - 0.5f).coerceAtLeast(0f) }) { Text("Geri") }
            Button(onClick = { checkout = (checkout + 0.5f).coerceAtMost(4f) }) { Text("İleri") }
        }
        KotStep(
            currentStep = { 2f },
            style = KotStepStyle(
                ignoreCurrentState = true,
                stepStyle = StepStyles.default(onDone = StepStyle(stepColor = cs.primary, stepSize = 16.dp, iconStyle = IconStyle(iconTint = cs.onPrimary, iconSize = 12.dp)),
                                               onTodo = StepStyle(stepColor = cs.outline, stepSize = 16.dp)),
                lineStyle = LineStyles.default(onDone = LineStyle(lineColor = cs.primary, progressColor = cs.primary, lineLength = 24.dp),
                                               onTodo = LineStyle(lineType = LineType.Dotted(gapLength = 4.dp), lineColor = cs.outline, lineLength = 24.dp)),
            ),
        ) {
            step(leadingLabel = { Text("09:12", style = MaterialTheme.typography.labelSmall) },
                 trailingLabel = { Text("  Sipariş alındı") })
            step(leadingLabel = { Text("11:40", style = MaterialTheme.typography.labelSmall) },
                 trailingLabel = { Column { Text("  Kargoya verildi"); Text("  İstanbul aktarma merkezi", style = MaterialTheme.typography.bodySmall) } },
                 isCollapsible = true)
            step(leadingLabel = { Text("14:05", style = MaterialTheme.typography.labelSmall) },
                 trailingLabel = { Text("  Dağıtımda") })
            step(leadingLabel = { Text("—", style = MaterialTheme.typography.labelSmall) },
                 trailingLabel = { Text("  Teslim edildi") })
        }
    }
}

// BreadcrumbBar (compose-fluent-ui's, in Material's look): a folder's path; narrow it and the first
// crumbs fold behind "…", which opens them in a menu; clicking a crumb goes back up to it.
@Kompozable
fun BreadcrumbSection() {
    var path by remember { mutableStateOf(listOf("Ana sayfa", "Belgeler", "Tasarım", "Kuzeyrüzgârı", "Görseller", "2026", "Kasım")) }
    var narrow by remember { mutableStateOf(true) }
    Section("BreadcrumbBar") {
        BreadcrumbBar(modifier = Modifier.width(if (narrow) 280.dp else 640.dp)) {
            items(path.size) { index ->
                if (isOverflow) {
                    OverflowBreadcrumbBarItem(onClick = { path = path.take(index + 1) }) { Text(path[index]) }
                } else {
                    BreadcrumbBarItem(onClick = { path = path.take(index + 1) }, chevronVisible = index < path.size - 1,
                                      inactive = index < path.size - 1) { Text(path[index]) }
                }
            }
        }
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            OutlinedButton(onClick = { narrow = !narrow }) { Text(if (narrow) "Genişlet" else "Daralt") }
            OutlinedButton(onClick = { path = path + "Klasör ${path.size}" }) { Text("İçeri gir") }
        }
    }
}

// Color pickers (colorpicker-compose's): the HSV wheel, the brightness and alpha sliders and the
// tile sharing a controller; the picked color's hex code; buttons picking by color.
@Kompozable
fun ColorPickerSection() {
    val controller = rememberColorPickerController()
    var hex by remember { mutableStateOf("") }
    Section("ColorPicker") {
        Row(horizontalArrangement = Arrangement.spacedBy(16.dp), verticalAlignment = Alignment.CenterVertically) {
            HsvColorPicker(modifier = Modifier.size(200.dp), controller = controller, initialColor = Color(0xFF6750A4),
                           onColorChanged = { envelope -> hex = envelope.hexCode })
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                AlphaTile(modifier = Modifier.size(64.dp).clip(RoundedCornerShape(12.dp)), controller = controller)
                Text("#$hex", style = MaterialTheme.typography.labelLarge)
            }
        }
        BrightnessSlider(modifier = Modifier.width(280.dp).height(28.dp), controller = controller)
        AlphaSlider(modifier = Modifier.width(280.dp).height(28.dp), controller = controller)
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            OutlinedButton(onClick = { controller.selectByColor(Color(0xFF0B57D0), fromUser = false) }) { Text("Mavi") }
            OutlinedButton(onClick = { controller.selectByColor(Color(0xFF146C2E), fromUser = false) }) { Text("Yeşil") }
        }
    }
}

// Web pages (compose-webview-multiplatform's WebView): a page of its own, its title and loading
// progress from the state, the navigator going back, reloading, loading kotlinlang.org; the page
// calling the app through the JS bridge (its answer shown in the page), its console's last message.
@Kompozable
fun WebViewSection() {
    val state = rememberWebViewStateWithHTMLData(
        "<html><head><title>Kompoz</title></head><body style='font-family:sans-serif'><h2>Merhaba</h2>" +
            "<p>Bu sayfayı WebView gösteriyor.</p><button onclick=\"document.title='Tıklandı'\">Tıkla</button> <input placeholder='Yaz'>" +
            "<p><button onclick=\"window.kmpJsBridge.callNative('Saat', '', function (r) { document.getElementById('cevap').textContent = r; console.log('Uygulama yanıtladı'); })\">Uygulamaya sor</button> <span id=cevap></span></p></body></html>"
    )
    val navigator = rememberWebViewNavigator()
    val jsBridge = rememberWebViewJsBridge(navigator)
    var consoleMessage by remember { mutableStateOf("") }
    LaunchedEffect(jsBridge) {
        jsBridge.register(object : IJsMessageHandler {
            override fun methodName(): String = "Saat"
            override fun handle(message: JsMessage, navigator: WebViewNavigator?, callback: (String) -> Unit) {
                callback("Kompoz'dan merhaba")
            }
        })
    }
    Section("WebView") {
        val loadingState = state.loadingState
        if (loadingState is LoadingState.Loading) {
            LinearProgressIndicator(progress = { loadingState.progress }, modifier = Modifier.width(400.dp))
        }
        Text(state.pageTitle ?: "", style = MaterialTheme.typography.titleSmall)
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            OutlinedButton(onClick = { navigator.navigateBack() }, enabled = navigator.canGoBack) { Text("Geri") }
            OutlinedButton(onClick = { navigator.reload() }) { Text("Yenile") }
            OutlinedButton(onClick = { navigator.loadUrl("https://kotlinlang.org") }) { Text("kotlinlang.org") }
        }
        WebView(state = state, navigator = navigator, webViewJsBridge = jsBridge, consoleBridge = ConsoleBridge(onLog = { consoleMessage = it }),
                modifier = Modifier.width(400.dp).height(300.dp).border(1.dp, MaterialTheme.colorScheme.outlineVariant))
        if (consoleMessage.isNotEmpty()) Text(consoleMessage, style = MaterialTheme.typography.bodySmall, maxLines = 2)
    }
}

// Video (Nucleus's VideoPlayerSurface): a playlist of Sintel's and Big Buck Bunny's trailers and
// Apple's BipBop HLS stream (its variants, two sound tracks and subtitles in four languages) from
// the network, opened paused; the app's controls laid over the picture and under it (play and pause, the
// item before and after, the slider seeking where the finger leaves it, the times, the volume, the
// speed, repeating, the sound tracks the media has, Turkish subtitles from the app's assets; the
// sound louder, its bass, silences skipped where the player can, the output's level measured),
// fullscreen in a window of its own; shown in the system's media controls; pictures of the item playing at four times; the item playing
// downloaded for offline playback; picture-in-picture where the phone has it (going in as the app
// leaves, once enabled); what the player found out, and its errors.
@Kompozable
fun VideoPlayerSection() {
    val playerState = rememberVideoPlayerState()
    val scope = rememberCoroutineScope()
    val subtitles = remember { SubtitleTrack(label = "Türkçe", language = "tr", src = "subtitles/sintel.tr.srt") }
    // (the output's level is read, not observed: four times a second)
    var outputLevel by remember { mutableStateOf<Float?>(null) }
    LaunchedEffect(playerState) {
        while (true) {
            delay(250)
            outputLevel = playerState.playback.outputLevelDb
        }
    }
    LaunchedEffect(playerState) {
        playerState.availableSubtitleTracks.add(subtitles)
        // (in the browser Wikimedia Commons' copy, whose server lets other sites read its pictures; WebM, which
        // macOS' AVPlayer doesn't play: elsewhere the W3C's MP4)
        val sintel = if (kOnWeb) "https://upload.wikimedia.org/wikipedia/commons/transcoded/0/06/Sintel_trailer-1080p.ogv/Sintel_trailer-1080p.ogv.480p.vp9.webm"
                     else "https://media.w3.org/2010/05/sintel/trailer.mp4"
        val bunny = if (kOnWeb) "https://upload.wikimedia.org/wikipedia/commons/transcoded/c/c0/Big_Buck_Bunny_4K.webm/Big_Buck_Bunny_4K.webm.480p.vp9.webm"
                    else "https://media.w3.org/2010/05/bunny/trailer.mp4"
        val bipbop = "https://devstreaming-cdn.apple.com/videos/streaming/examples/bipbop_16x9/bipbop_16x9_variant.m3u8"
        // (their posters, from Wikimedia Commons: what the system's media controls show)
        val sintelPoster = "https://upload.wikimedia.org/wikipedia/commons/thumb/8/8f/Sintel_poster.jpg/500px-Sintel_poster.jpg"
        val bunnyPoster = "https://upload.wikimedia.org/wikipedia/commons/thumb/c/c5/Big_buck_bunny_poster_big.jpg/500px-Big_buck_bunny_poster_big.jpg"
        playerState.setPlaylist(listOf(MediaItem(uri = sintel, title = "Sintel", artist = "Blender Foundation", artworkUri = sintelPoster),
                                       MediaItem(uri = bunny, title = "Big Buck Bunny", artist = "Blender Foundation", artworkUri = bunnyPoster),
                                       MediaItem(uri = bipbop, title = "BipBop (HLS)")),
                                initializeplayerState = InitialPlayerState.PAUSE)
    }
    // (shown in the system's media controls: the notification and lock screen, MPRIS, Now Playing, the
    // media keys)
    MediaSessionEffect(playerState.playback)
    Section("VideoPlayerSurface · rememberVideoPlayerState") {
        VideoPlayerSurface(
            playerState = playerState,
            modifier = Modifier.width(400.dp).height(225.dp).background(Color.Black, RoundedCornerShape(12.dp)).clip(RoundedCornerShape(12.dp)),
            overlay = {
                Box(modifier = Modifier.fillMaxSize()) {
                    if (playerState.isLoading) {
                        CircularProgressIndicator(modifier = Modifier.align(Alignment.Center), color = Color.White)
                    } else if (!playerState.isPlaying && playerState.hasMedia) {
                        FilledIconButton(onClick = { playerState.play() }, modifier = Modifier.align(Alignment.Center).size(56.dp)) {
                            Icon(Icons.Default.PlayArrow, contentDescription = "Oynat")
                        }
                    }
                    TextButton(onClick = { playerState.toggleFullscreen() }, modifier = Modifier.align(Alignment.BottomEnd)) {
                        Text(if (playerState.isFullscreen) "Küçült" else "Tam ekran", color = Color.White)
                    }
                }
            },
        )
        Slider(
            value = playerState.sliderPos,
            onValueChange = { playerState.seekStart(it) },
            onValueChangeFinished = { playerState.seekFinished() },
            valueRange = 0f..1000f,
            modifier = Modifier.width(400.dp),
        )
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            IconButton(onClick = { playerState.previous() }) { Icon(Icons.Default.SkipPrevious, contentDescription = "Önceki") }
            IconButton(onClick = { if (playerState.isPlaying) playerState.pause() else playerState.play() }) {
                Icon(if (playerState.isPlaying) Icons.Default.Pause else Icons.Default.PlayArrow, contentDescription = if (playerState.isPlaying) "Duraklat" else "Oynat")
            }
            IconButton(onClick = { playerState.next() }) { Icon(Icons.Default.SkipNext, contentDescription = "Sonraki") }
            Text("${playerState.positionText} / ${playerState.durationText}", style = MaterialTheme.typography.labelLarge)
            if (playerState.currentIndex >= 0) Text(playerState.playlist[playerState.currentIndex].title ?: "", style = MaterialTheme.typography.labelLarge)
        }
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Text("Ses", style = MaterialTheme.typography.labelMedium)
            Slider(value = playerState.volume, onValueChange = { playerState.volume = it }, modifier = Modifier.width(120.dp))
        }
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            for (speed in listOf(0.5f, 1f, 1.5f, 2f)) {
                FilterChip(selected = playerState.playbackSpeed == speed, onClick = { playerState.playbackSpeed = speed }, label = { Text("${speed}x") })
            }
        }
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Text("Tekrar", style = MaterialTheme.typography.labelMedium)
            FilterChip(selected = playerState.repeatMode == RepeatMode.OFF, onClick = { playerState.repeatMode = RepeatMode.OFF }, label = { Text("Yok") })
            FilterChip(selected = playerState.repeatMode == RepeatMode.ONE, onClick = { playerState.repeatMode = RepeatMode.ONE }, label = { Text("Bu") })
            FilterChip(selected = playerState.repeatMode == RepeatMode.ALL, onClick = { playerState.repeatMode = RepeatMode.ALL }, label = { Text("Hepsi") })
        }
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(16.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Switch(checked = playerState.subtitlesEnabled, onCheckedChange = { if (it) playerState.selectSubtitleTrack(subtitles) else playerState.disableSubtitles() })
                Text("Altyazı", modifier = Modifier.padding(start = 8.dp))
            }
        }
        // (the sound tracks to choose from, where the media has more than one)
        if (playerState.tracks.count { it.type == TrackType.AUDIO } > 1) Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            for (track in playerState.tracks) {
                if (track.type == TrackType.AUDIO) {
                    FilterChip(selected = track.selected, onClick = { playerState.selectTrack(track) },
                               label = { Text(track.label ?: track.language ?: track.id) })
                }
            }
        }
        // (the media's own subtitles, where it has them: off until one is chosen)
        if (playerState.tracks.any { it.type == TrackType.TEXT }) Row(modifier = Modifier.horizontalScroll(rememberScrollState()),
                verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            FilterChip(selected = playerState.tracks.none { it.type == TrackType.TEXT && it.selected },
                       onClick = { playerState.clearTrackSelection(TrackType.TEXT) }, label = { Text("Altyazı yok") })
            for (track in playerState.tracks) {
                if (track.type == TrackType.TEXT) {
                    FilterChip(selected = track.selected, onClick = { playerState.selectTrack(track) },
                               label = { Text(track.label ?: track.language ?: track.id) })
                }
            }
        }
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Text("Yükselt", style = MaterialTheme.typography.labelMedium)
            Slider(value = playerState.playback.loudnessGainDb, onValueChange = { playerState.playback.loudnessGainDb = it },
                   valueRange = 0f..12f, modifier = Modifier.width(120.dp))
            Text(if (outputLevel != null) "${outputLevel!!.roundToInt()} dB" else "", style = MaterialTheme.typography.labelMedium)
        }
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(16.dp)) {
            FilterChip(selected = playerState.playback.equalizer.isNotEmpty(),
                       onClick = { playerState.playback.equalizer = if (playerState.playback.equalizer.isEmpty()) listOf(EqualizerBand(100f, 9f)) else listOf() },
                       label = { Text("Bas") })
            Row(verticalAlignment = Alignment.CenterVertically) {
                Switch(checked = playerState.playback.skipSilence, onCheckedChange = { playerState.playback.skipSilence = it })
                Text("Sessizliği atla", modifier = Modifier.padding(start = 8.dp))
            }
        }
        if (playerState.isPipSupported) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(16.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Switch(checked = playerState.isPipEnabled, onCheckedChange = { playerState.isPipEnabled = it })
                    Text("Resim içinde resim", modifier = Modifier.padding(start = 8.dp))
                }
                TextButton(onClick = { scope.launch { playerState.enterPip() } }, enabled = playerState.isPipEnabled) { Text("Şimdi gir") }
            }
        }
        // (pictures of the item playing at a fifth, two, three and four fifths of it: loadVideoThumbnail,
        // decoded apart from the player)
        var thumbnails by remember { mutableStateOf(listOf<ImageBitmap>()) }
        val thumbnailUri = if (playerState.currentIndex >= 0) playerState.playlist[playerState.currentIndex].uri else ""
        val lengthMs = playerState.playback.durationMs
        LaunchedEffect(thumbnailUri, lengthMs) {
            thumbnails = listOf()
            if (thumbnailUri.isNotEmpty() && lengthMs > 0) {
                val made = mutableListOf<ImageBitmap>()
                for (i in 1..4) {
                    val picture = loadVideoThumbnail(thumbnailUri, lengthMs * i / 5, maxSize = 160)
                    if (picture != null) {
                        made.add(picture)
                        thumbnails = made.toList()
                    }
                }
            }
        }
        if (thumbnails.isNotEmpty()) {
            Row(modifier = Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                for (picture in thumbnails) {
                    Image(bitmap = picture, contentDescription = null, modifier = Modifier.height(54.dp).clip(RoundedCornerShape(6.dp)))
                }
            }
        }
        // (the item playing kept for offline playback: downloaded, its progress, removed; played from
        // the device from then on)
        val downloads by MediaDownloads.downloads.collectAsState()
        if (playerState.currentIndex >= 0) {
            val uri = playerState.playlist[playerState.currentIndex].uri
            val download = downloads.firstOrNull { it.uri == uri }
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                if (download == null || download.state == DownloadState.FAILED) {
                    TextButton(onClick = { MediaDownloads.download(uri) }) { Text("İndir") }
                    if (download?.error != null) {
                        Text(download.error ?: "", color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodySmall)
                    }
                } else if (download.state == DownloadState.COMPLETED) {
                    Text("İndirildi · ${download.bytesDownloaded / 1_000_000} MB", style = MaterialTheme.typography.labelLarge)
                    TextButton(onClick = { MediaDownloads.remove(uri) }) { Text("Sil") }
                } else {
                    if (download.totalBytes > 0) {
                        LinearProgressIndicator(progress = { download.bytesDownloaded.toFloat() / download.totalBytes }, modifier = Modifier.width(160.dp))
                    } else {
                        LinearProgressIndicator(modifier = Modifier.width(160.dp))
                    }
                    Text("${download.bytesDownloaded / 1_000_000} MB", style = MaterialTheme.typography.labelMedium)
                    TextButton(onClick = { MediaDownloads.remove(uri) }) { Text("Durdur") }
                }
            }
        }
        val metadata = playerState.metadata
        if (metadata.width != null) {
            Text("${metadata.width}×${metadata.height} · ${metadata.frameRate ?: 0f} fps · ${metadata.mimeType ?: "?"}",
                 style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        val error = playerState.error
        if (error != null) {
            Text("Oynatılamadı: ${error.message}", color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodySmall)
        }
    }
}

// AudioPlayer (Nucleus's audio-player): a short piece of music from Wikimedia Commons, sound only (the
// platform's decoders, as the video player's): played and paused, what it is doing, where it stands,
// its volume.
@Kompozable
fun AudioPlayerSection() {
    val live = rememberAudioPlayerLiveState()
    val music = "https://upload.wikimedia.org/wikipedia/commons/transcoded/c/c8/Example.ogg/Example.ogg.mp3"
    Section("AudioPlayer · rememberAudioPlayerLiveState") {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            IconButton(onClick = {
                if (live.state == AudioPlayerState.PLAYING) live.player.pause()
                else if (live.state == AudioPlayerState.IDLE) live.player.play(music)
                else live.player.play()
            }) {
                Icon(if (live.state == AudioPlayerState.PLAYING) Icons.Default.Pause else Icons.Default.PlayArrow,
                     contentDescription = if (live.state == AudioPlayerState.PLAYING) "Duraklat" else "Çal")
            }
            Text("${live.position / 1000} / ${live.duration / 1000} sn", style = MaterialTheme.typography.labelLarge)
            val doing = when (live.state) {
                AudioPlayerState.PLAYING -> "Çalıyor"
                AudioPlayerState.PAUSED -> "Duraklatıldı"
                AudioPlayerState.BUFFERING -> "Yükleniyor"
                AudioPlayerState.IDLE -> "Hazır"
            }
            Text(doing, style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Text("Ses", style = MaterialTheme.typography.labelMedium)
            Slider(value = live.volume, onValueChange = { live.player.setVolume(it) }, modifier = Modifier.width(160.dp))
        }
    }
}

// InteractionSource: what the user is doing to a component, read as state (a button that
// shrinks while held, a card with its own pressed and hover looks instead of the overlay) or
// heard one by one (the button's log; a read-only field that opens a date picker when tapped).
// A pager that moves on by itself waits while the user holds it (collectIsDraggedAsState).
@Kompozable
fun InteractionSection() {
    val cs = MaterialTheme.colorScheme
    val button = remember { MutableInteractionSource() }
    val card = remember { MutableInteractionSource() }
    val field = remember { MutableInteractionSource() }
    val log = remember { mutableStateListOf<String>() }
    var pickerOpen by remember { mutableStateOf(false) }
    var date by remember { mutableStateOf<LocalDate?>(null) }
    LaunchedEffect(button) {
        val names = listOf("Press", "Release", "Cancel", "HoverEnter", "HoverExit", "Focus", "Unfocus", "DragStart", "DragStop", "DragCancel")
        button.interactions.collect { i ->
            log.add(names[i.type.ordinal])
            if (log.size > 4) log.removeAt(0)
        }
    }
    LaunchedEffect(field) {
        field.interactions.collect { i -> if (i.type == Interaction.Type.Release) pickerOpen = true }
    }
    val pager = rememberPagerState(pageCount = { 4 })
    val held by pager.interactionSource.collectIsDraggedAsState()
    LaunchedEffect(held) {
        if (!held) {  // waits while held; let go, it starts counting again
            while (true) {
                delay(2500)
                pager.animateScrollToPage((pager.currentPage + 1) % pager.pageCount)
            }
        }
    }
    val pressed by button.collectIsPressedAsState()
    val scale by animateFloatAsState(if (pressed) 0.92f else 1f, animationSpec = tween(120))
    val cardHovered by card.collectIsHoveredAsState()
    val cardPressed by card.collectIsPressedAsState()
    Section("InteractionSource · collectIsPressedAsState · collectIsDraggedAsState") {
        Text("Bileşenler basmayı, fareyle üzerine gelmeyi, odağı ve sürüklemeyi bir MutableInteractionSource'a söyler; " +
                 "ekran bunları durum olarak okur ya da tek tek dinler.",
             color = cs.onSurfaceVariant, style = MaterialTheme.typography.bodyMedium)
        Row(modifier = Modifier.fillMaxWidth().padding(top = 12.dp), horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically) {
            Button(onClick = { }, modifier = Modifier.scale(scale), interactionSource = button) { Text(if (pressed) "Basılı tutuluyor" else "Basılı tut") }
            Text(log.joinToString(" · ").ifEmpty { "olay yok" }, modifier = Modifier.weight(1f), color = cs.onSurfaceVariant, style = MaterialTheme.typography.bodySmall)
        }
        // Its own looks instead of the overlay (indication = null).
        Box(modifier = Modifier.fillMaxWidth().padding(top = 12.dp).height(64.dp)
                .background(if (cardPressed) cs.primaryContainer else cs.surfaceContainerHigh, RoundedCornerShape(16.dp))
                .border(if (cardHovered) 2.dp else 1.dp, if (cardHovered) cs.primary else cs.outlineVariant, RoundedCornerShape(16.dp))
                .clickable(interactionSource = card, indication = null) { },
            contentAlignment = Alignment.Center) {
            Text(if (cardPressed) "Basılı: kendi görünümü, kaplama yok" else if (cardHovered) "Fare üzerinde" else "Üzerine gelin ya da basın",
                 color = if (cardPressed) cs.onPrimaryContainer else cs.onSurface, style = MaterialTheme.typography.bodyMedium)
        }
        OutlinedTextField(value = if (date != null) formatDate(date!!) else "", onValueChange = { }, modifier = Modifier.fillMaxWidth().padding(top = 12.dp),
                          singleLine = true, placeholder = "Seçmek için dokunun", label = "Doğum tarihi",
                          trailingIcon = { Icon(Icons.Filled.DateRange, contentDescription = null) }, readOnly = true, interactionSource = field)
        if (pickerOpen) {
            val state = rememberDatePickerState(date)
            val close = { pickerOpen = false }
            DatePickerDialog(
                onDismissRequest = close,
                confirmButton = { TextButton(onClick = { date = state.selectedDate; close() }) { Text("Tamam") } },
                dismissButton = { TextButton(onClick = close) { Text("İptal") } },
            ) { DatePicker(state = state) }
        }
        val pages = listOf(Color(0xFF6750A4), Color(0xFF7D5260), Color(0xFF386A20), Color(0xFF00639B))
        HorizontalPager(state = pager, modifier = Modifier.fillMaxWidth().padding(top = 12.dp).height(96.dp)) { page ->
            Box(modifier = Modifier.fillMaxSize().padding(4.dp, 0.dp).background(pages[page], RoundedCornerShape(16.dp)), contentAlignment = Alignment.Center) {
                Text(if (held) "tutuluyor: bekliyor" else "Sayfa ${page + 1} · kendiliğinden ilerler", color = Color.White, style = MaterialTheme.typography.titleSmall)
            }
        }
    }
}

// anchoredDraggable: a handle that rests at three places, and rows that swipe open to their
// actions (a row's anchors are known from the start; the handle's come from its track's size).
enum class Spot { Start, Middle, End }

enum class RowReveal { Closed, Open }

@Kompozable
fun RevealRow(title: String, onAction: (String) -> Unit) {
    val cs = MaterialTheme.colorScheme
    val state = remember {
        AnchoredDraggableState<RowReveal>(RowReveal.Closed, DraggableAnchors {
            RowReveal.Closed at 0f
            RowReveal.Open at -144f
        })
    }
    val scope = rememberCoroutineScope()
    val act: (String) -> Unit = { what ->
        onAction("$what: $title")
        scope.launch { state.animateTo(RowReveal.Closed) }
    }
    Box(modifier = Modifier.fillMaxWidth().height(64.dp).clip(RoundedCornerShape(12.dp))) {
        Row(modifier = Modifier.align(Alignment.CenterEnd).fillMaxHeight()) {
            Box(modifier = Modifier.width(72.dp).fillMaxHeight().background(cs.tertiaryContainer).clickable { act("yıldızlandı") }, contentAlignment = Alignment.Center) {
                Icon(Icons.Filled.Star, contentDescription = "Yıldızla", tint = cs.onTertiaryContainer)
            }
            Box(modifier = Modifier.width(72.dp).fillMaxHeight().background(cs.error).clickable { act("silindi") }, contentAlignment = Alignment.Center) {
                Icon(Icons.Filled.Delete, contentDescription = "Sil", tint = cs.surface)
            }
        }
        Box(modifier = Modifier.fillMaxSize().offset { IntOffset(state.requireOffset().roundToInt(), 0) }
                .anchoredDraggable(state, Orientation.Horizontal).background(cs.surfaceContainerHighest).padding(16.dp, 0.dp),
            contentAlignment = Alignment.CenterStart) {
            Text(title + (if (state.targetValue == RowReveal.Open) "  ← açık" else "  ← sola kaydırın"), style = MaterialTheme.typography.bodyLarge)
        }
    }
}

@Kompozable
fun AnchoredDraggableSection() {
    val cs = MaterialTheme.colorScheme
    val names = listOf("Start", "Middle", "End")
    val spot = rememberAnchoredDraggableState(Spot.Start)
    val scope = rememberCoroutineScope()
    var lastAction by remember { mutableStateOf("") }
    Section("anchoredDraggable · AnchoredDraggableState") {
        Text("Tutamak üç yerden birinde durur: yarı yoldan fazla sürüklenir ya da fırlatılırsa sonrakine, yoksa geri gider. " +
                 "Satırlar sola kaydırılınca eylemleri açılır.",
             color = cs.onSurfaceVariant, style = MaterialTheme.typography.bodyMedium)
        Box(modifier = Modifier.fillMaxWidth().padding(top = 12.dp).height(56.dp).background(cs.surfaceContainerHighest, RoundedCornerShape(28.dp)).onSizeChanged { s ->
            spot.updateAnchors(DraggableAnchors {
                Spot.Start at 4f
                Spot.Middle at (s.width - 48) / 2f
                Spot.End at s.width - 52f
            })
        }) {
            Box(modifier = Modifier.offset { IntOffset(spot.requireOffset().roundToInt(), 4) }.anchoredDraggable(spot, Orientation.Horizontal)
                    .size(48.dp).background(cs.primary, CircleShape),
                contentAlignment = Alignment.Center) {
                Icon(Icons.Filled.KeyboardArrowRight, contentDescription = "Tutamak", tint = cs.onPrimary)
            }
        }
        Text("currentValue: ${names[spot.currentValue.ordinal]} · targetValue: ${names[spot.targetValue.ordinal]}",
             modifier = Modifier.padding(top = 8.dp), style = MaterialTheme.typography.bodyMedium)
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            for (target in listOf(Spot.Start, Spot.Middle, Spot.End)) {
                TextButton(onClick = { scope.launch { spot.animateTo(target) } }) { Text(names[target.ordinal]) }
            }
        }
        Column(modifier = Modifier.fillMaxWidth().padding(top = 8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            for (title in listOf("Fatura hatırlatması", "Toplantı notları")) {
                key(title) { RevealRow(title) { what -> lastAction = what } }
            }
        }
        if (lastAction.isNotEmpty()) Text(lastAction, color = cs.onSurfaceVariant, style = MaterialTheme.typography.bodySmall)
    }
}

// A control and its label under it, 76 dp wide (the ripple samples).
@Kompozable
private fun Labelled(label: String, content: @Kompozable () -> Unit) {
    Column(modifier = Modifier.width(76.dp), horizontalAlignment = Alignment.CenterHorizontally) {
        content()
        Text(label, modifier = Modifier.padding(top = 6.dp), color = MaterialTheme.colorScheme.onSurfaceVariant, textAlign = TextAlign.Center,
             style = MaterialTheme.typography.bodySmall)
    }
}

// Ripples (Compose's indication): every clickable has Material's; ripple() makes it unbounded,
// sized or colored, a flat state layer or none instead; LocalIndication sets it for a subtree.
@Kompozable
fun RippleSection() {
    val cs = MaterialTheme.colorScheme
    Section("Ripple · indication · LocalIndication") {
        Text("Her tıklanabilirde Material dalgası var: basılan yerden köşelere yayılır, bırakınca söner. ripple() onu sınırsız, " +
                 "yarıçaplı ya da renkli yapar; LocalIndication bir alt ağaç için değiştirir.",
             color = cs.onSurfaceVariant, style = MaterialTheme.typography.bodyMedium)
        Box(modifier = Modifier.fillMaxWidth().padding(top = 12.dp).height(96.dp).background(cs.surfaceContainerHigh, RoundedCornerShape(16.dp)).clickable { },
            contentAlignment = Alignment.Center) { Text("Bir köşesine basın", style = MaterialTheme.typography.bodyLarge) }
        // indication(source, ...): the row takes the press without a ripple of its own; the icon shows it.
        val rowSource = remember { MutableInteractionSource() }
        Row(modifier = Modifier.fillMaxWidth().padding(top = 12.dp).height(56.dp).background(cs.surfaceContainerHigh, RoundedCornerShape(16.dp))
                .clickable(interactionSource = rowSource, indication = null) { }.padding(12.dp, 0.dp),
            horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically) {
            Box(modifier = Modifier.size(40.dp).clip(CircleShape).indication(rowSource, ripple()), contentAlignment = Alignment.Center) {
                Icon(Icons.Filled.Notifications, contentDescription = "Bildirim")
            }
            Text("Satıra basın: dalga yalnızca simgede (indication)", style = MaterialTheme.typography.bodyMedium)
        }
        Row(modifier = Modifier.fillMaxWidth().padding(top = 12.dp), horizontalArrangement = Arrangement.SpaceBetween) {
            Labelled("sınırsız") {
                Box(modifier = Modifier.size(64.dp).clickable(indication = ripple(false, 28.dp)) { }, contentAlignment = Alignment.Center) {
                    Icon(Icons.Filled.Favorite, contentDescription = "Sınırsız")
                }
            }
            Labelled("renkli") {
                Box(modifier = Modifier.size(64.dp).background(cs.secondaryContainer, RoundedCornerShape(16.dp)).clickable(indication = ripple(true, 0.dp, cs.primary)) { },
                    contentAlignment = Alignment.Center) { Icon(Icons.Filled.Star, contentDescription = "Renkli") }
            }
            Labelled("düz katman") {
                Box(modifier = Modifier.size(64.dp).background(cs.secondaryContainer, RoundedCornerShape(16.dp)).clickable(indication = Indication.Kind.StateLayer) { },
                    contentAlignment = Alignment.Center) { Icon(Icons.Filled.Check, contentDescription = "Düz") }
            }
            Labelled("yok (Local)") {
                KompozitionLocalProvider(LocalIndication provides false) {
                    Box(modifier = Modifier.size(64.dp).background(cs.secondaryContainer, RoundedCornerShape(16.dp)).clickable { }, contentAlignment = Alignment.Center) {
                        Icon(Icons.Filled.Close, contentDescription = "Yok")
                    }
                }
            }
        }
    }
}

// Semantics: what accessibility services (TalkBack) read — a row as one, five star icons as
// one sentence, a decoration not at all.
@Kompozable
fun SemanticsSection() {
    val cs = MaterialTheme.colorScheme
    var unread by remember { mutableStateOf(3) }
    var lastAction by remember { mutableStateOf("—") }
    Section("Erişilebilirlik: merge · clearAndSet · hide · customActions · liveRegion") {
        Row(modifier = Modifier.fillMaxWidth().semantics(mergeDescendants = true) { },
            horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically) {
            Icon(Icons.Filled.Place, contentDescription = "Konum", tint = cs.primary)
            Column(modifier = Modifier.weight(1f)) {
                Text("İstanbul", style = MaterialTheme.typography.titleSmall)
                Text("Parçalı bulutlu, 18°", color = cs.onSurfaceVariant, style = MaterialTheme.typography.bodySmall)
            }
            IconButton(onClick = { }) { Icon(Icons.Filled.Refresh, contentDescription = "Yenile") }  // still on its own
        }
        Row(modifier = Modifier.clearAndSetSemantics { contentDescription = "Puan: 4 / 5" }) {
            for (i in 0 until 5) Icon(Icons.Filled.Star, contentDescription = "yıldız", tint = if (i < 4) cs.primary else cs.outlineVariant)
        }
        Text("• • •", modifier = Modifier.hideFromAccessibility(), color = cs.outlineVariant)
        // customActions: the row's own actions, in TalkBack's actions menu (no buttons for them).
        ListItem(headlineContent = { Text("Ayşe: Toplantı yarın 10'da") }, supportingContent = { Text("Son eylem: $lastAction") },
                 leadingContent = { Icon(Icons.Filled.Email, contentDescription = null) },
                 modifier = Modifier.semantics(mergeDescendants = true) {
                     customActions = listOf(
                         CustomAccessibilityAction("Arşivle") { lastAction = "arşivlendi"; true },
                         CustomAccessibilityAction("Okundu say") {
                             lastAction = "okundu"
                             unread = maxOf(0, unread - 1)
                             true
                         },
                     )
                 })
        // liveRegion: a change to the count is read out without moving the focus there.
        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically) {
            Text("$unread okunmamış ileti", modifier = Modifier.weight(1f).semantics { liveRegion = LiveRegionMode.Polite }, style = MaterialTheme.typography.bodyLarge)
            OutlinedButton(onClick = { unread++ }) { Text("Yeni ileti") }
        }
        Text("TalkBack açıkken: ilk satır tek parça okunur (Yenile ayrı), yıldızlar \"Puan: 4 / 5\" diye, noktalar hiç okunmaz; " +
                 "ileti satırının eylemler menüsünde \"Arşivle\" ve \"Okundu say\" var; \"Yeni ileti\"ye basınca sayı odak değişmeden okunur. " +
                 "Kaydırıcılar ve ilerleme çubukları değerlerini yüzde olarak söyler, kaydırıcının değeri ses tuşlarıyla değişir.",
             color = cs.onSurfaceVariant, style = MaterialTheme.typography.bodySmall)
    }
}

// focusProperties: "Bir" sends Tab straight to "Dört", "İki" never takes the focus. A keyboard's
// Tab moves it; without one, the buttons below do (a tap ends the keyboard focus, so they first
// give it back to the button that had it, then move it a frame later).
@Kompozable
fun FocusPropertiesDemo() {
    val requesters = remember { List(4) { FocusRequester() } }
    var focused by remember { mutableStateOf(-1) }
    var last by remember { mutableStateOf(0) }  // the button that had the focus last
    val scope = rememberCoroutineScope()
    val focus = LocalFocusManager.current
    val names = listOf("Bir", "İki", "Üç", "Dört")
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        for (i in 0 until 4) {
            OutlinedButton(onClick = { }, modifier = Modifier
                               .focusRequester(requesters[i])
                               .focusProperties {
                                   if (i == 0) next = requesters[3]
                                   if (i == 1) canFocus = false
                               }
                               .onFocusChanged { s ->
                                   if (s.isFocused) { focused = i; last = i }
                                   else if (focused == i) focused = -1
                               }) { Text(names[i]) }
        }
    }
    Text("Odakta: ${if (focused >= 0) names[focused] else "—"} · İki odak almaz, Bir'den Tab Dört'e gider",
         color = MaterialTheme.colorScheme.onSurfaceVariant, style = MaterialTheme.typography.bodySmall)
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        TextButton(onClick = { requesters[0].requestFocus() }) { Text("Bir'e odaklan") }
        TextButton(onClick = {
            requesters[last].requestFocus()
            scope.launch { delay(50); focus.moveFocus(FocusDirection.Previous) }
        }) { Text("Önceki") }
        TextButton(onClick = {
            requesters[last].requestFocus()
            scope.launch { delay(50); focus.moveFocus(FocusDirection.Next) }
        }) { Text("Sonraki (Tab)") }
    }
}

// selectable / toggleable rows: the whole row takes the tap (and reads as one radio button or
// switch to accessibility services), the controls in it have no callback of their own.
// matchParentSize: a gradient as big as the text in front of it made the box.
@Kompozable
fun SelectableRowsSection() {
    val cs = MaterialTheme.colorScheme
    var choice by remember { mutableStateOf(1) }
    var notify by remember { mutableStateOf(true) }
    val options = listOf("Sabah", "Öğle", "Akşam")
    Section("selectable · toggleable · selectableGroup · matchParentSize") {
        Column(modifier = Modifier.fillMaxWidth().selectableGroup()) {
            for (i in 0 until 3) {
                Row(modifier = Modifier.fillMaxWidth().height(52.dp).selectable(selected = choice == i, onClick = { choice = i }, role = Role.RadioButton).padding(8.dp, 0.dp),
                    horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                    RadioButton(selected = choice == i, onClick = null)
                    Text(options[i], style = MaterialTheme.typography.bodyLarge)
                }
            }
        }
        Row(modifier = Modifier.fillMaxWidth().height(56.dp).toggleable(value = notify, onValueChange = { notify = it }, role = Role.Switch).padding(8.dp, 0.dp),
            verticalAlignment = Alignment.CenterVertically) {
            Text("Hatırlatmalar", modifier = Modifier.weight(1f), style = MaterialTheme.typography.bodyLarge)
            // An icon in the thumb (a tick on, a cross off); the thumb grows while held.
            Switch(checked = notify, onCheckedChange = null, thumbContent = { Icon(if (notify) Icons.Filled.Check else Icons.Filled.Close, contentDescription = null, modifier = Modifier.size(16.dp)) })
        }
        Box(modifier = Modifier.padding(top = 8.dp)) {
            Box(modifier = Modifier.matchParentSize().background(Brush.horizontalGradient(listOf(cs.primaryContainer, cs.tertiaryContainer)), RoundedCornerShape(12.dp)))
            Text("${options[choice]} · hatırlatma ${if (notify) "açık" else "kapalı"}", modifier = Modifier.padding(16.dp, 10.dp),
                 color = cs.onPrimaryContainer, style = MaterialTheme.typography.titleSmall)
        }
    }
}

// DatePickerDialog: the picked date shows under the button; the dialog opens on it.
@Kompozable
fun DatePickerSection() {
    val cs = MaterialTheme.colorScheme
    var open by remember { mutableStateOf(false) }
    var picked by remember { mutableStateOf<LocalDate?>(null) }
    var rangeOpen by remember { mutableStateOf(false) }
    var range by remember { mutableStateOf<Pair<LocalDate, LocalDate>?>(null) }
    Section("DatePicker · DateRangePicker") {
        Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            Button(onClick = { open = true }) {
                Icon(Icons.Filled.DateRange, contentDescription = null, modifier = Modifier.size(18.dp))
                Text("Tarih seç")
            }
            OutlinedButton(onClick = { rangeOpen = true }) { Text("Aralık seç") }
        }
        var text = "Henüz tarih seçilmedi."
        if (picked != null) text = "Seçilen: ${formatDate(picked!!)}"
        if (range != null) text += "\nAralık: ${formatDate(range!!.first)} – ${formatDate(range!!.second)}"
        Text(text, color = cs.onSurfaceVariant, style = MaterialTheme.typography.bodyMedium)
        if (rangeOpen) {
            val state = rememberDateRangePickerState(range?.first, range?.second)
            val close = { rangeOpen = false }
            DatePickerDialog(
                onDismissRequest = close,
                confirmButton = {
                    val start = state.selectedStartDate
                    val end = state.selectedEndDate
                    TextButton(onClick = { range = Pair(state.selectedStartDate!!, state.selectedEndDate!!); close() }, enabled = start != null && end != null) { Text("Tamam") }
                },
                dismissButton = { TextButton(onClick = close) { Text("İptal") } },
            ) { DateRangePicker(state = state) }
        }
        if (open) {
            val state = rememberDatePickerState(picked)
            val close = { open = false }
            DatePickerDialog(
                onDismissRequest = close,
                confirmButton = { TextButton(onClick = { picked = state.selectedDate; close() }) { Text("Tamam") } },
                dismissButton = { TextButton(onClick = close) { Text("İptal") } },
            ) { DatePicker(state = state) }
        }
    }
}

// TimePickerDialog: the dial or, with the keyboard button, two number fields.
@Kompozable
fun TimePickerSection() {
    val cs = MaterialTheme.colorScheme
    var open by remember { mutableStateOf(false) }
    var picked by remember { mutableStateOf<Pair<Int, Int>?>(null) }
    var twelveHour by remember { mutableStateOf(false) }
    Section("TimePicker") {
        Row(horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically) {
            Button(onClick = { open = true }) {
                Icon(Icons.Filled.Schedule, contentDescription = null, modifier = Modifier.size(18.dp))
                Text("Saat seç")
            }
            FilterChip(selected = twelveHour, onClick = { twelveHour = !twelveHour }, label = { Text("12 saat") })
        }
        Text(if (picked != null) "Seçilen: ${formatTime(picked!!.first, picked!!.second, twelveHour)}" else "Henüz saat seçilmedi.",
             color = cs.onSurfaceVariant, style = MaterialTheme.typography.bodyMedium)
        if (open) {
            val start = picked ?: Pair(12, 0)
            val state = rememberTimePickerState(start.first, start.second, !twelveHour)
            var typing by remember { mutableStateOf(false) }
            val close = { open = false }
            TimePickerDialog(
                onDismissRequest = close,
                title = { Text(if (typing) "Saati girin" else "Saat seçin") },
                confirmButton = { TextButton(onClick = { picked = Pair(state.hour, state.minute); close() }) { Text("Tamam") } },
                dismissButton = { TextButton(onClick = close) { Text("İptal") } },
                modeToggleButton = {
                    IconButton(onClick = { typing = !typing }) {
                        Icon(if (typing) Icons.Filled.Schedule else Icons.Filled.Keyboard, contentDescription = if (typing) "Saat kadranı" else "Klavyeyle gir")
                    }
                },
            ) {
                if (typing) TimeInput(state = state) else TimePicker(state = state)
            }
        }
    }
}

// Material You: the switch and the system's palettes (Android 12+).
@Kompozable
fun DynamicColorSection(source: MutableState<ColorSource>) {
    val cs = MaterialTheme.colorScheme
    val system = LocalDynamicTonalPalette.current
    val wallpaper = LocalWallpaperTonalPalette.current
    Section("Dinamik renk (Material You)") {
        // Three sources, each its own API: which one is the app's (or its user's) choice.
        SingleChoiceSegmentedButtonRow(modifier = Modifier.fillMaxWidth()) {
            val choices = listOf(ColorSource.App to "Uygulama", ColorSource.System to "Sistem", ColorSource.Wallpaper to "Duvar kağıdı")
            for (i in 0 until 3) {
                SegmentedButton(selected = source.value == choices[i].first, onClick = { source.value = choices[i].first },
                                shape = SegmentedButtonDefaults.itemShape(i, 3), modifier = Modifier.weight(1f)) { Text(choices[i].second) }
            }
        }
        val palette: TonalPalette? = if (source.value == ColorSource.System) system else if (source.value == ColorSource.Wallpaper) wallpaper else null
        Text(if (source.value == ColorSource.App) "lightColorScheme / darkColorScheme: uygulamanın kendi renkleri"
             else if (source.value == ColorSource.System) (if (system != null) "dynamicLightColorScheme: sistemin vurgu rengi (Android 12+, Linux, Windows)" else "Bu sistem vurgu rengi vermiyor; uygulamanın renkleri kullanılıyor")
             else if (wallpaper != null) "wallpaperLightColorScheme: duvar kağıdından seçilen renkler"
             else "Duvar kağıdı okunamadı; uygulamanın renkleri kullanılıyor",
             color = cs.onSurfaceVariant, style = MaterialTheme.typography.bodySmall)
        if (palette == null) return
        // The five key colors in their 13 system tones (white .. black).
        val rows = listOf("accent1" to palette.accent1, "accent2" to palette.accent2, "accent3" to palette.accent3, "neutral1" to palette.neutral1, "neutral2" to palette.neutral2)
        for ((name, tones) in rows) {
            Row(modifier = Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                Text(name, modifier = Modifier.width(72.dp), color = cs.onSurfaceVariant, style = MaterialTheme.typography.labelMedium)
                for (c in tones) Box(modifier = Modifier.weight(1f).height(20.dp).background(c))
            }
        }
    }
}

// The section on its own, in the colors of the source picked in it (KOMPOZ_PREVIEW=DynamicColorPreview).
@Preview(widthDp = 420, heightDp = 330)
@Kompozable
fun DynamicColorPreview() {
    val source = remember { mutableStateOf(ColorSource.Wallpaper) }
    val dark = isSystemInDarkTheme()
    val scheme = if (source.value == ColorSource.System && isDynamicColorAvailable()) (if (dark) dynamicDarkColorScheme() else dynamicLightColorScheme())
                 else if (source.value == ColorSource.Wallpaper && isWallpaperColorAvailable()) (if (dark) wallpaperDarkColorScheme() else wallpaperLightColorScheme())
                 else (if (dark) darkColorScheme() else lightColorScheme())
    MaterialTheme(colorScheme = scheme) {
        Box(modifier = Modifier.fillMaxSize().background(MaterialTheme.colorScheme.surface).padding(16.dp)) { DynamicColorSection(source) }
    }
}

// imeNestedScroll: a chat whose keyboard comes up as the messages are pulled on past their end
// (and goes as they are pushed down), with the field focused.
@Kompozable
fun ImeNestedScrollSection() {
    val cs = MaterialTheme.colorScheme
    var draft by remember { mutableStateOf("") }
    val scroll = rememberScrollState()
    Section("Modifier.imeNestedScroll") {
        Column(modifier = Modifier.fillMaxWidth().height(220.dp).background(cs.surfaceContainerHigh, RoundedCornerShape(12.dp)).clip(RoundedCornerShape(12.dp))) {
            Column(modifier = Modifier.weight(1f).fillMaxWidth().imeNestedScroll().verticalScroll(scroll, reverseScrolling = true).padding(12.dp),
                   verticalArrangement = Arrangement.spacedBy(6.dp)) {
                for (i in 1..12) {
                    Box(modifier = Modifier.fillMaxWidth(), contentAlignment = if (i % 2 == 1) Alignment.CenterStart else Alignment.CenterEnd) {
                        Text("Mesaj $i", modifier = Modifier.background(if (i % 2 == 1) cs.secondaryContainer else cs.primaryContainer, RoundedCornerShape(12.dp)).padding(10.dp, 6.dp))
                    }
                }
            }
            TextField(value = draft, onValueChange = { draft = it }, modifier = Modifier.fillMaxWidth(), singleLine = true, placeholder = "Yazın…")
        }
        Text("Alana dokunup klavyeyi kapatın; mesajları sonlarından öteye yukarı çekin: klavye parmakla gelir, aşağı itince gider (Android 11+).",
             color = cs.onSurfaceVariant, style = MaterialTheme.typography.bodyMedium)
    }
}

// preferredFrameRate: the refresh rate asked for while this is laid out (a dot moving across to
// see it by).
@Kompozable
fun FrameRateSection() {
    val cs = MaterialTheme.colorScheme
    var choice by remember { mutableStateOf(0) }
    // (Read while laying out: the dot is placed again, nothing composed again.)
    val x = rememberInfiniteTransition().animateFloat(initialValue = 0f, targetValue = 1f,
                                                      animationSpec = infiniteRepeatable(tween(1600, easing = LinearEasing), RepeatMode.Reverse))
    val labels = listOf("Yok", "30 Hz", "Normal", "En yüksek")
    val wish = when (choice) {
        1 -> Modifier.preferredFrameRate(30f)
        2 -> Modifier.preferredFrameRate(FrameRateCategory.Normal)
        3 -> Modifier.preferredFrameRate(FrameRateCategory.High)
        else -> Modifier
    }
    Section("Modifier.preferredFrameRate") {
        SingleChoiceSegmentedButtonRow(modifier = Modifier.fillMaxWidth()) {
            for (i in 0 until 4) SegmentedButton(selected = choice == i, onClick = { choice = i }, shape = SegmentedButtonDefaults.itemShape(i, 4)) { Text(labels[i]) }
        }
        BoxWithConstraints(modifier = Modifier.fillMaxWidth().height(32.dp).then(wish)) {
            val room = maxWidth - 32
            Box(modifier = Modifier.offset { IntOffset((x.value * room).roundToInt(), 0) }.size(32.dp).background(cs.primary, CircleShape))
        }
        Text("Seçim, bu bölüm ekrandayken ekranın tazeleme hızına istek olarak gider (Android 11+; telefon ayarı ve pil durumu son sözü söyler).",
             color = cs.onSurfaceVariant, style = MaterialTheme.typography.bodyMedium)
    }
}

// What each kind of system UI covers right now (the ime row follows the keyboard).
@Kompozable
fun InsetsSection() {
    val cs = MaterialTheme.colorScheme
    Section("WindowInsets (dp: sol, üst, sağ, alt)") {
        val kinds = listOf(
            "statusBars" to WindowInsets.statusBars, "navigationBars" to WindowInsets.navigationBars,
            "ime" to WindowInsets.ime, "displayCutout" to WindowInsets.displayCutout,
            "systemGestures" to WindowInsets.systemGestures, "captionBar" to WindowInsets.captionBar,
            "mandatorySystemGestures" to WindowInsets.mandatorySystemGestures, "tappableElement" to WindowInsets.tappableElement,
            "waterfall" to WindowInsets.waterfall, "safeGestures" to WindowInsets.safeGestures,
            "safeDrawing" to WindowInsets.safeDrawing, "safeContent" to WindowInsets.safeContent,
            "imeAnimationSource" to WindowInsets.imeAnimationSource, "imeAnimationTarget" to WindowInsets.imeAnimationTarget,
        )
        for ((name, i) in kinds) {
            Row(modifier = Modifier.fillMaxWidth()) {
                Text(name, modifier = Modifier.weight(1f), color = cs.onSurfaceVariant, style = MaterialTheme.typography.bodyMedium)
                Text("%.0f, %.0f, %.0f, %.0f".format(i.left, i.top, i.right, i.bottom), fontSize = 14.sp, fontFamily = FontFamily.Monospace)
            }
        }
        // The keyboard: up (or on its way up)? Android 11+ moves ime() with it as it slides.
        Text("isImeVisible: ${if (WindowInsets.isImeVisible) "evet" else "hayır"} (klavye kayarken ime() onu kare kare izler)", style = MaterialTheme.typography.bodySmall)
        // As tall as the status bar (taken by the screen's padding? then nothing: 0 dp here).
        Text("windowInsetsTopHeight(statusBars): bu sayfanın içinde zaten alınmış, yüksekliği 0", style = MaterialTheme.typography.bodySmall)
        Spacer(modifier = Modifier.fillMaxWidth().windowInsetsTopHeight(WindowInsets.statusBars).background(cs.tertiary))
    }
}

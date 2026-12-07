# Material bileşenleri

Kompoz, Material 3'ü Compose Material 3 1.4'ün yaptığı gibi, Expressive bileşenler dahil uygular: aynı bileşenler, aynı ölçüler ve aynı varsayılanlar. Bu sayfa başlıcalarını gezdiriyor; hepsini durumlarıyla birlikte [API sayfası](api.md) listeliyor.

![Vitrinin Material ekranı, koyu tema](../../screenshots/material-dark.png)

Material bileşenleri renklerini, yazı tiplerini ve hareketlerini `MaterialTheme`'den okur, bu yüzden uygulamanızı bir `MaterialTheme`'e sarın. Bkz. [Tema](theming.md).

## Scaffold ve uygulama çubukları

`Scaffold` bir ekranı yerleştirir: içeriğin çevresinde bir üst çubuk, bir alt çubuk, bir yüzen eylem butonu ve bir snackbar host'u. İçerik, onu çubuklardan ve sistemin kenar boşluklarından uzak tutan iç boşluğu alır.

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

Üst uygulama çubukları Material'ın tanımladığı boyutlarda gelir: `TopAppBar`, `CenterAlignedTopAppBar`, `MediumTopAppBar` ve `LargeTopAppBar`. Bir kaydırma davranışıyla (`TopAppBarDefaults.enterAlwaysScrollBehavior()`, `exitUntilCollapsedScrollBehavior()`, `pinnedScrollBehavior()`) ve bu davranışın `nestedScrollConnection`'ı `Scaffold`'a verildiğinde, içerik kaydıkça daralır ve renk değiştirirler (bkz. [Listeler ve ızgaralar](lists.md#iç-içe-kaydırma)). `BottomAppBar` ve `BottomSheetScaffold` da var.

`AppBarRow` bir çubuğun eylemlerinden sığanları yerleştirir, kalanları bir taşma menüsüne koyar (`AppBarColumn` aynısını bir ray boyunca yapar); öğeleri `AppBarScope`'un `clickableItem` ve `toggleableItem`'ıdır:

```kotlin
@Kompozable
fun DocumentBar() {
    TopAppBar(title = { Text("Belge") }, actions = {
        AppBarRow(maxItemCount = 3) {
            clickableItem(onClick = { }, icon = { Icon(Icons.Filled.Share, contentDescription = "Paylaş") }, label = "Paylaş")
            clickableItem(onClick = { }, icon = { Icon(Icons.Filled.Edit, contentDescription = "Düzenle") }, label = "Düzenle")
            clickableItem(onClick = { }, icon = { Icon(Icons.Filled.Delete, contentDescription = "Sil") }, label = "Sil")
            clickableItem(onClick = { }, icon = { Icon(Icons.Filled.Info, contentDescription = "Hakkında") }, label = "Hakkında")
        }
    })
}
```

İçeriğin iç boşluğu, çubukların boyu değiştikçe (liste kaydıkça daralan bir üst çubuk) içerik yeniden oluşturulmadan onları izler: Compose'taki gibi `Modifier.padding`, `consumeWindowInsets` ve listelerin, pager'ların, carousel'lerin `contentPadding`'i onu yerleşim sırasında okur. Bir kenarı kendiniz okumak için `calculateTopPadding()` (ve `calculateStartPadding()`, `calculateEndPadding()`, `calculateBottomPadding()`; Kompoz'unkiler yerleşim yönü almaz, iç boşluk kendininkini bilir) çağırın. Bir composable'da okunursa iç boşluk değiştiğinde o composable yeniden oluşturulur; bir yerleşimde okunursa o yerleşim yeniden yerleştirilir.

## Gezinme

| Bileşen | Kullanım |
|---|---|
| `NavigationBar` + `NavigationBarItem` | Telefon ekranının altında üç ile beş arası hedef. |
| `ShortNavigationBar` | M3 Expressive'in daha kısa çubuğu. |
| `NavigationRail`, `WideNavigationRail` | Daha geniş bir pencerenin yanında hedefler. |
| `ModalNavigationDrawer`, `DismissibleNavigationDrawer`, `PermanentNavigationDrawer` | Hedeflerden oluşan bir çekmece. |
| `NavigationSuiteScaffold` | Pencerenin boyutuna göre bir çubuk, bir ray ya da bir çekmece seçer. |
| `PrimaryTabRow`, `SecondaryTabRow`, `PrimaryScrollableTabRow` + `Tab` | Sekmeler. |

Çoğu zaman istediğiniz `NavigationSuiteScaffold`'dur: Compose'un adaptive navigation suite'i gibi telefonda bir çubuk, tablet ya da masaüstü penceresinde bir ray gösterir. `navigationSuiteItems` bloğu her hedef için bir `item` ekler:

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

Compose 1.4'ün biçimi bunun yerine düz içerik, `NavigationSuiteItem` çağrıları alır ve varsayılan olarak pencereye göre M3 Expressive'in gezinmesini gösterir (telefonda kısa bir çubuk, yan yattığında etiketleri simgelerin yanında; daha geniş pencerede geniş bir ray); `navigationSuiteType` birini seçer:

```kotlin
@Kompozable
fun ExpressiveApp() {
    var tab by rememberSaveable { mutableStateOf(0) }
    NavigationSuiteScaffold(
        navigationItems = {
            NavigationSuiteItem(selected = tab == 0, onClick = { tab = 0 }, icon = { Icon(Icons.Filled.Home, contentDescription = null) }, label = { Text("Ana sayfa") })
            NavigationSuiteItem(selected = tab == 1, onClick = { tab = 1 }, icon = { Icon(Icons.Filled.Settings, contentDescription = null) },
                                label = { Text("Ayarlar") }, badge = { Badge { Text("2") } })
        },
    ) {
        Text("Sekme $tab")
    }
}
```

Ekranlar arasında bir geri yığınıyla geçiş için bkz. [Gezinme](navigation.md).

### Sayfa yolları

Bir sayfa yolu (breadcrumb) çubuğu, kullanıcının bulunduğu yere giden yolu gösterir; her parça geri dönmenin bir yoludur. Material'da yok; Kompoz'da compose-fluent-ui'nın `BreadcrumbBar`'ı (bunu sunan tek Compose kitaplığı) Material'ın renkleri, yazı tipleri ve menüleriyle var. Sığmayanlar baştaki bir "…" etiketine katlanır (`overflow = OverflowPosition.Start`; `End` ya da `Center` de olur), etiket katlanan parçaları bir menüde açar; her öğe ya çubukta ya o menüde kompoze edilir, hangisi olduğunu `isOverflow` söyler:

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

`BreadcrumbBarItem` içeriğinin ardına bir ok koyar (`chevronVisible`), rengi durumuna göredir (`colorScheme`: `BreadcrumbBarDefaults.breadcrumbItemColors(default, hovered, pressed, disabled)`; üst parçalar için `inactive`); `LargeBreadcrumbBarItem` aynısıdır, başlık boyutunda yazıyla. `overflowAction` "…" yerine geçer: `OverflowFlyoutContainer { BreadcrumbBarDefaults.LargeOverflowTag { isFlyoutVisible = true } }` (ya da menüsü tembel bir sütun olan `LazyOverflowFlyoutContainer`).

## Butonlar

| Bileşen | Vurgu |
|---|---|
| `Button` | Dolgulu: ana eylem. |
| `FilledTonalButton` | Tonal: ana eylem olmayan önemli bir eylem. |
| `ElevatedButton`, `OutlinedButton` | Orta vurgu. |
| `TextButton` | Düşük vurgu, diyaloglarda ve kartlarda. |
| `IconButton`, `FilledIconButton`, `OutlinedIconButton`, `IconToggleButton`… | Tek başına bir ikon. |
| `FloatingActionButton`, `SmallFloatingActionButton`, `LargeFloatingActionButton`, `ExtendedFloatingActionButton` | Ekranın birincil eylemi. |
| `SingleChoiceSegmentedButtonRow` + `SegmentedButton` | Birkaç seçenek arasından bir seçim. |
| `ButtonGroup`, `SplitButtonLayout`, `ToggleButton` | M3 Expressive'in grupları, bölünmüş butonları ve açma/kapama butonları. |

```kotlin body
var view by remember { mutableStateOf(0) }
Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
    Button(onClick = { }) { Text("Save") }
    OutlinedButton(onClick = { }) { Text("Cancel") }
    IconButton(onClick = { }) { Icon(Icons.Filled.Favorite, contentDescription = "Like") }
}
SingleChoiceSegmentedButtonRow {
    val labels = listOf("Gün", "Hafta", "Ay")
    for (i in 0 until 3) {
        SegmentedButton(selected = view == i, onClick = { view = i }, shape = SegmentedButtonDefaults.itemShape(i, 3)) { Text(labels[i]) }
    }
}
```

M3 Expressive'in açma/kapama butonları, buton grupları ve bölünmüş butonları da Compose'un adlarını alır: `ToggleButton(checked = …, onCheckedChange = …) { }`, bağlı bir `ButtonGroup { Button(modifier = Modifier.animateWidth(interactionSource)) { } }`, kalanı bir menüye giden öğelerden bir grup ve `SplitButtonLayout(leadingButton = { }, trailingButton = { })`:

```kotlin body
var bold by remember { mutableStateOf(false) }
ButtonGroup(overflowIndicator = { menu -> IconButton(onClick = { if (menu.isExpanded) menu.dismiss() else menu.show() }) { Icon(Icons.Filled.MoreVert, contentDescription = "Daha") } }) {
    clickableItem(onClick = { }, label = "Kopyala")
    toggleableItem(checked = bold, onCheckedChange = { bold = it }, label = "Kalın")
    clickableItem(onClick = { }, label = "Paylaş", icon = { Icon(Icons.Filled.Share, contentDescription = null) })
}
```

## Kartlar ve listeler

`Card`, `ElevatedCard` ve `OutlinedCard` ilgili içeriği gruplar; her birinin `onClick` alan tıklanabilir bir biçimi de vardır. `ListItem`, isteğe bağlı baş ve son içerikli bir, iki ya da üç satırlık bir satırdır:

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

`Surface` bunların yapıldığı şeydir: bir renkte bir şekil, içeriğinin rengi ve ona kırpılmış içerik. `tonalElevation`, yüzey renginde olanı şemanın `surfaceTint`'iyle renklendirir; ne kadar yüksekse o kadar çok (çevresindeki Surface'lerinkiyle toplanarak: `LocalAbsoluteTonalElevation`; o rengi `MaterialTheme.colorScheme.surfaceColorAtElevation(…)` verir). `shadowElevation` gölge düşürür; `border = BorderStroke(…)` çerçeve çizer. Bir Surface üstüne gelen dokunuşları altındakinden alır; `Surface(onClick = …)`, `Surface(selected = …, onClick = …)` ve `Surface(checked = …, onCheckedChange = …)` tıklanır, seçilir, açılıp kapanır; `enabled` ve `interactionSource` alırlar:

```kotlin body
var on by remember { mutableStateOf(false) }
Surface(checked = on, onCheckedChange = { on = it }, shape = RoundedCornerShape(12.dp), tonalElevation = 3.dp, shadowElevation = 2.dp) {
    Text(if (on) "Açık" else "Kapalı", modifier = Modifier.padding(16.dp))
}
```

## Seçim kontrolleri

`Checkbox`, `TriStateCheckbox`, `RadioButton`, `Switch`, `Slider` ve `RangeSlider`. Durumsuzdurlar: verdiğiniz değeri gösterir ve değişiklikleri bir geri çağrıyla bildirirler.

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
            Checkbox(checked = muted, onCheckedChange = null)   // onu bütün satır açıp kapatır
            Text("Mute")
        }
    }
}
```

Tıklamayı kendisi işleyen bir satırın içindeki kontrole, yukarıdaki gibi geri çağrı olarak `null` verin; böylece satır tek bir dokunma hedefi ve erişilebilirlik için tek bir öğe olur.

### Puanlama çubukları

Material'da puanlama çubuğu yok; Kompoz'da Compose uygulamalarının kullandığı compose-ratingbar'ınki (a914-gowtham'ın) var. Basmak puanı hemen verir, yıldızların üzerinde sürüklemek onu değiştirir (`onValueChange`); parmak kalkınca `onRatingChanged` son puanı alır:

```kotlin
@Kompozable
fun Review() {
    var rating by remember { mutableStateOf(0f) }
    RatingBar(value = rating, stepSize = StepSize.HALF, style = RatingBarStyle.Fill(),
              onValueChange = { rating = it }) { /* kaydet */ }
}
```

`numOfStars` (5), `size` (32 dp) ve `spaceBetween` (her iki yanda 6 dp) biçimini verir; `stepSize`, `StepSize.ONE` ya da `StepSize.HALF` olur; `RatingBarStyle.Stroke(width, activeColor, strokeColor)` (varsayılanı) yıldızların çevresini çizer, `RatingBarStyle.Fill(activeColor, inActiveColor)` içlerini doldurur; `painterEmpty` ve `painterFilled` kendi çiziminizi kullanır. `isIndicator = true` yalnızca puanı gösterir ve bir yıldızın bir kısmını da doldurur (3,3); `hideInactiveStars` puandan sonraki yıldızları çizmez. Erişilebilirlik hizmetleri onu 0'dan yıldız sayısına giden bir kaydırıcı olarak görür ve değerini değiştirebilir.

## Chip'ler

`AssistChip`, `FilterChip`, `InputChip` ve `SuggestionChip`, Compose'daki gibi `label`, `leadingIcon`, `trailingIcon` ve `enabled` ile (yükseltilmiş olanları da var):

```kotlin body
var unread by remember { mutableStateOf(false) }
FilterChip(selected = unread, onClick = { unread = !unread }, label = { Text("Unread") })
AssistChip(onClick = { }, label = { Text("Help") }, leadingIcon = { Icon(Icons.Filled.Info, contentDescription = null, modifier = Modifier.size(18.dp)) })
```

Bir alana yazılan çipler (etiketler, alıcılar) bir `ChipTextField`'dır: bkz. [Metin](text.md#bir-alana-yazılan-çipler).

## Metin alanları

Etiketli, yer tutuculu, ikonlu, önekli, sonekli, yardımcı metinli ve hatalı `TextField` ve `OutlinedTextField`; arama için `SearchBar` ve `DockedSearchBar`; bir sayı için `NumberField` ve `OutlinedNumberField`; telefon numarası ya da kart için `MaskVisualTransformation`; tek kullanımlık kod için `OtpField`. Bkz. [Metin](text.md#metin-alanları).

## Diyaloglar, alt sayfalar ve menüler

Bunlar arayüzün geri kalanının üstünde görünür. Her biri çağırdığınız yerde kompoze edilir, böylece durumunu ve composition local'larını korur; Kompoz da onu en üste yerleştirir. Birini, bir durum öyle söylediği sürece onu çağırarak gösterin:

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

| Bileşen | Kullanım |
|---|---|
| `AlertDialog`, `BasicAlertDialog`, `Dialog` | Bir karar ister. |
| `ModalBottomSheet` | Alttan kayarak açılan, aşağı sürüklenerek kapatılan içerik. |
| `DropdownMenu` + `DropdownMenuItem` | Onu açan öğeye bağlı bir menü. |
| `ExposedDropdownMenuBox` | Seçeneklerden oluşan bir menüsü olan metin alanı; otomatik tamamlama (aşağıda). |
| `DatePicker`, `DateRangePicker`, `TimePicker`, `TimeInput` | Tek başına ya da `DatePickerDialog` / `TimePickerDialog` içinde tarihler ve saatler. |
| `TooltipBox` + `PlainTooltip` / `RichTooltip` | Uzun basınca ya da üzerine gelince bir ipucu. |

### Otomatik tamamlama

`ExposedDropdownMenuBox`, Compose'un otomatik tamamlamasıdır da: kullanıcının yazdığı, `Modifier.menuAnchor(ExposedDropdownMenuAnchorType.PrimaryEditable)` ile işaretlenmiş bir alan, menüsü açıkken klavyeyi bırakmaz; menü de eşleşenleri gösterir. Alanın oku, menüyü açıp kapatan ayrı bir çapa olabilir (`SecondaryEditable`). Alan odaktayken Aşağı ve Yukarı menünün etkin öğeleri arasında gezer (Aşağı menüyü açar), Enter işaretli olanı seçer, Escape menüyü kapatır; dışarıya bir tıklama menüyü kapatır ve yine oradakine ulaşır. Salt okunur bir alan (`PrimaryNotEditable`) Enter ya da Boşluk ile de açılır.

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
            label = { Text("Şehir") },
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

Menü çapadan, onun genişliğinde sarkar (`matchAnchorWidth = false`: öğeleri kadar geniş) ve altındaki ya da üstündeki boşluktan uzun olmaz; `scrollState`, `shape`, `containerColor`, `tonalElevation`, `shadowElevation` ve `border` Compose'dakilerdir. Erişilebilirlik hizmetlerine çapa, açık ya da kapalı bir açılır liste (combo box) olarak görünür.

### Popup'lar

`Popup`, diyalogların ve menülerin üzerine kurulduğu yapı taşıdır: her şeyin üstünde, bağlı olduğu düğüme (içinde kompoze edildiği) göre yerleştirilen içerik. Compose'daki gibi `alignment` ve `offset` ya da kendi `PopupPositionProvider`'ınızı, geri, Escape ve dışarı tıklamalar için `onDismissRequest`'i ve `PopupProperties`'i alır (`focusable = false` dışındaki girdiyi geçirir; `dismissOnClickOutside = false` değilse dışarıya bir tıklama yine `onDismissRequest`'i çağırır):

```kotlin
@Kompozable
fun Above(shown: Boolean, onClose: () -> Unit) {
    if (shown) {
        Popup(popupPositionProvider = object : PopupPositionProvider {
            override fun calculatePosition(anchorBounds: IntRect, windowSize: IntSize, layoutDirection: LayoutDirection, popupContentSize: IntSize): IntOffset {
                return IntOffset(anchorBounds.left, anchorBounds.top - popupContentSize.height - 8)
            }
        }, onDismissRequest = onClose, properties = PopupProperties(focusable = false)) {
            Text("Bağlandığı öğenin üstünde", modifier = Modifier.background(MaterialTheme.colorScheme.inverseSurface).padding(8.dp))
        }
    }
}
```

## Snackbar'lar

Bir `SnackbarHost`, bir `SnackbarHostState`'in mesajlarını gösterir. `showSnackbar`, snackbar gidene kadar askıya alır ve nasıl gittiğini söyler; bu yüzden onu Compose'daki gibi bir coroutine içinde çağırın (düz bir geri çağrıdan yalnızca mesajı gösterir):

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

### Toast'lar

Pencerenin kenarında yığılan ve kendiliğinden giden kısa iletiler toast'lardır (web'in en bilineni Sonner'ınki). Compose'da yoktur; Kompoz'da Sonner'ın Compose'a taşınmış hali olan compose-sonner'ın API'si vardır: onları her yerden göstermek için `rememberToasterState()`, çizmek için bir `Toaster`.

```kotlin
@Kompozable
fun Save() {
    val toaster = rememberToasterState()
    Button(onClick = {
        toaster.show("Kaydedildi", type = ToastType.Success, action = TextToastAction("Geri al") { /* … */ })
    }) { Text("Kaydet") }
    Toaster(state = toaster, richColors = true)
}
```

Bir toast `duration`'ı kadar kalır (4 sn; `ToasterDefaults.DurationShort` 2 sn, `DurationLong` 8 sn ya da `6.seconds`), sonra gider; `onToastDismissed` her birinin gidişini duyar. En yenisi öndedir, arkasında `maxVisibleToasts` (3) tanesine kadar, daha küçük ve azıcık görünerek (`expanded = true`: alt alta); görünmezken süreleri durur (`dismissPause`). Aynı `id`'li bir toast gösterileni günceller ("Yükleniyor…"dan "Yüklendi"ye). `type`'ı ona bir simge, `richColors` ile de kendine ait renkler verir (Sonner'ınkiler, açık ya da `darkTheme`); `action` ona bir düğme koyar, `showCloseButton` bir ×; kaydırılınca gider (`swipeDirections`: varsayılan aşağı; `ToastSwipeDirections.Down + ToastSwipeDirections.Horizontal`). `alignment` onları yerleştirir (varsayılan alt orta), `offset` ve `containerPadding` kaydırır; `iconSlot`, `messageSlot`, `actionSlot`, `closeButton` ve `toastBox` parçalarını, `contentColor`, `border`, `background`, `shape`, `contentPadding` ve `widthPolicy` görünümünü değiştirir. Erişilebilirlik hizmetleri her toast'u geldiğinde okur. `dismiss(toast)`, `dismiss(id)` ve `dismissAll()` onları koddan kaldırır.

## İlerleme

Bir `progress` lambdasıyla ya da onsuz (belirsiz) `CircularProgressIndicator` ve `LinearProgressIndicator`; M3 Expressive'in `LoadingIndicator`, `ContainedLoadingIndicator` ve dalgalı göstergeleri. Belirsiz göstergeler çizim aşamasında canlanır, bu yüzden hiçbir şeyi yeniden kompoze etmezler.

```kotlin body
#! val progress = 0.4f
CircularProgressIndicator()                      // belirsiz
LinearProgressIndicator(progress = { progress }) // %40
LinearWavyProgressIndicator(progress = { progress }, amplitude = { 0.5f })  // daha alçak bir dalga
ContainedLoadingIndicator(progress = { progress }, containerColor = MaterialTheme.colorScheme.tertiaryContainer)
```

### Adım göstergeleri

Bir akışın adımları (bir ödeme, bir kayıt, bir siparişin teslimatı) ve ne kadar ilerlendiği: Material'da adım göstergesi yok; Kompoz'da KotStep'inki (binayshaw7777'nin kitaplığı, 3. sürümünün API'si) var. `currentStep` bir lambdadır: tam kısmından önceki adımlar tamamlanmıştır (bir onay işareti), tam kısmındaki adım şimdiki adımdır ve kesir kısmı o adımın çizgisinin ne kadar dolduğudur:

```kotlin
@Kompozable
fun Checkout() {
    var currentStep by remember { mutableStateOf(0f) }
    KotStep(currentStep = { currentStep }, style = KotStepStyle(stepLayoutStyle = StepLayoutStyle.Horizontal)) {
        step(title = "1", trailingLabel = { Text("Sepet") }, onClick = { currentStep = 0f })
        step(icon = Icons.Default.Home, trailingLabel = { Text("Adres") }, onClick = { currentStep = 1f })
        step(trailingLabel = { Text("Ödeme") }, onClick = { currentStep = 2f })
    }
}
```

Bir adım `title`'ını, `icon`'unu, kendi `content`'ini ya da (hiçbiri yoksa) ortasında nokta olan bir halka gösterir. `leadingLabel` ve `trailingLabel` onun önüne ve arkasına gelir (dikey bir göstergenin adımlarının solu ve sağı, yatay olanınkinin üstü ve altı), diğer adımların etiketleriyle hizalanır; uzun bir arka etiket çizgiyi uzatır; `isCollapsible` bir adım tıklanınca etiketlerini ve çizgisini kapatır. `KotStepStyle` düzeni (varsayılanı `StepLayoutStyle.Vertical`), `showCheckMarkOnDone`'ı, `ignoreCurrentState`'i (bir zaman çizelgesi: `currentStep` dahil ona kadar tamamlanmış) ve her durum için bir stili tutar: `StepStyle(stepColor, stepSize, stepShape, textStyle, iconStyle, borderStyle)`'lardan `StepStyles(onTodo, onCurrent, onDone)`, `LineStyle(lineColor, progressColor, lineLength, lineThickness, linePadding, lineStrokeCap, progressStrokeCap, lineType, progressType)`'lardan `LineStyles`; çizgiler `LineType.Solid`, `LineType.Dashed(dashLength, gapLength)` ya da `LineType.Dotted(gapLength)` olur; `StepStyles.default(onCurrent = …)` diğerlerinin varsayılanlarını korur. Renkler ve boyutlar durumla birlikte, çizgilerin dolması da canlandırılarak değişir. Erişilebilirlik hizmetleri her adımı ve durumunu okur.

### Yüklenirken yer tutucular

İçerik yüklenirken yerinde bir yer tutucu (iskelet) görünebilir. Accompanist'inki kaldırıldığından beri Compose'da yoktur; Kompoz'da Compose uygulamalarının benimsediği iki API vardır. `Modifier.placeholder` (eygraber'ın compose-placeholder'ı, Material 3 varsayılanlarıyla Accompanist'in API'si), `visible` iken düğümü tek renkli bir şekil olarak çizer, içeriği soluklaşır, üzerinde bir vurgu hareket eder; `Modifier.shimmer` (valentinilk'in compose-shimmer'ı) içeriği, bir iskeletin gri kutularını, üzerinden geçen bir bantla maskeler:

```kotlin
@Kompozable
fun Profile(loading: Boolean) {
    Column {
        Text("Ada Lovelace", modifier = Modifier.placeholder(visible = loading, highlight = PlaceholderHighlight.shimmer()))
        Text("Matematikçi", modifier = Modifier.placeholder(visible = loading, highlight = PlaceholderHighlight.fade()))
    }
}

@Kompozable
fun Skeleton() {
    val shimmer = rememberShimmer(shimmerBounds = ShimmerBounds.Window)   // hepsi aynı anda
    Row(modifier = Modifier.shimmer(shimmer)) {
        Box(modifier = Modifier.size(48.dp).background(Color.LightGray, CircleShape))
        Box(modifier = Modifier.size(160.dp, 16.dp).background(Color.LightGray))
    }
}
```

Bir yer tutucunun `color`'ı verilmezse yüzeyin üzerindeki içerik renginin %10'unun yüzeyle karışımıdır, `shape`'i Material 3'ün küçük şeklidir (8 dp); yer tutucu ile içerik çapraz geçişle birbirine dönüşür (`placeholderFadeAnimationSpec`, `contentFadeAnimationSpec`). `PlaceholderHighlight.fade()` üzerinde bir rengi belirip söndürür; `PlaceholderHighlight.shimmer()` sol üst köşesinden büyüyen bir parıltı çizer (`progressForMaxAlpha`); ikisi de `highlightColor` ve `animationSpec` alır, varsayılanlar `PlaceholderDefaults`'tadır. Bir parıltının bandı her düğümün üzerinden kendi başına (`ShimmerBounds.View`, `Modifier.shimmer()`), pencerenin üzerinden (`Window`: bir `rememberShimmer`'ın bütün düğümleri aynı anda) ya da verdiğiniz bir dikdörtgenin üzerinden geçer (`Custom`, `shimmer.updateBounds(rect)`: o zamana kadar hiçbir şey çizilmez). `ShimmerTheme` (`LocalShimmerTheme`, `defaultShimmerTheme`) animasyonu (`shimmerSpec`: 800 ms boyunca geçer, 1,5 s durur), karışım kipini (DstIn), açısını (15°), renklerini ve genişliğini (400 dp) tutar.

### Renk seçiciler

Material'da renk seçici yok; Kompoz'da Compose uygulamalarının kullandığı skydoves'un colorpicker-compose'u var. Bir denetleyiciyi bir HSV çarkı (ya da bir palet görseli), kaydırıcılar ve rengi gösteren bir karo paylaşır:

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

Dokunmak dokunulan yeri seçer, sürüklemek parmağı izler (`onStart`, `onFinish`); `onColorPickingFinished` parmak kalkınca rengi alır, `onColorChanged` her değişikliği (`ColorEnvelope`'u: renk, `hexCode`'u ve kullanıcının dokunarak ya da sürükleyerek seçip seçmediği), denetleyicinin `debounceDuration`'ıyla seyreltilmiş olarak. `HueSlider`, `SaturationSlider`, `BrightnessSlider` ve `AlphaSlider` rengin kendi kısmını ayarlar (yatay ya da `orientation = SliderOrientation.Vertical`); `ImageColorPicker(paletteImageBitmap = …)` bir görselin piksellerinden seçer. Koddan: `selectByColor`, `selectByHsv`, `setHue`, `setBrightness`, `setAlpha`; `wheelColor`, `wheelRadius` ya da bir `wheelImageBitmap` seçiciyi değiştirir, `enabled = false` onu durdurur.

### Web sayfaları

Compose'da web görünümü yok; Kompoz'da Compose uygulamalarının kullandığı KevinnZou'nun compose-webview-multiplatform'u var. Bir durum neyin gösterileceğini ve yüklemenin nasıl gittiğini söyler, bir gezgin onu yönetir:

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
        Button(onClick = { navigator.navigateBack() }, enabled = navigator.canGoBack) { Text("Geri") }
        WebView(state = state, navigator = navigator, modifier = Modifier.fillMaxSize())
    }
}
```

`rememberWebViewStateWithHTMLData` kendi HTML'inizi gösterir (bağlantıları için `baseUrl`), `rememberWebViewStateWithHTMLFile` varlıklarınızdan bir dosyayı; `state.content`'i değiştirmek başka bir şey yükler, `rememberWebViewState`'e verilen yeni bir URL de. Durumda `lastLoadedUrl`, `pageTitle`, `loadingState` (`Initializing`, `progress`'iyle `Loading`, `Finished`), `isLoading` ve `errorsForCurrentRequest` var. Gezgin geri ve ileri gider (`canGoBack`, `canGoForward`), yeniden yükler, durdurur, bir URL (başlıklarıyla), HTML, bir dosya ya da bir POST yükler ve JavaScript çalıştırır (`evaluateJavaScript(script) { result -> }`, sonuç JSON olarak); bir WebView onu kullanmadan önce istenenler birini bekler. `state.webSettings` (ya da `extraSettings = { … }`): JavaScript, kullanıcı aracısı, yakınlaştırma düzeyi, dosya URL'lerinin erişimi, arka plan rengi. Sistemin geri hareketi, gidebildiği sürece sayfada geri gider (`captureBackPresses`); `onCreated` ve `onDispose` sayfanın motoruyla gelir.

Sayfa buradaki her şey gibi çizilir (kırpılır, döndürülür, üstüne çizilir; macOS'ta ve web'de, aşağıda, pencerenin üstüne konur); odak ondayken fareyi, tekerleği ve tuşları alır (bir basış ona odağı verir). Motor platformunkidir: Linux'ta, Kompoz onunla derlenmişse WPE WebKit (`KOMPOZ_WITH_WPE`, `wpe-webkit-2.0` kuruluysa varsayılan olarak açık); Android'de dokunuşları ve klavyeyi de alan sistemin WebView'u (yazılan alan klavyenin üstüne kaydırılır); Windows'ta, Kompoz başlıklarıyla derlenmişse (`KOMPOZ_WITH_WEBVIEW2`: `scripts/fetch-deps.sh` ya da vcpkg'nin `webview2-sdk`'sı getirir) ve yükleyicisi `WebView2Loader.dll` programın yanındaysa, sayfası Kompoz'un çizdiği görüntüye yakalanan Edge WebView2 (WebView2 çalışma zamanı Windows 11 ile ve güncellenmiş Windows 10 ile gelir); sayfa odaktayken klavyeyi ve giriş yöntemini kendi penceresi alır; macOS'ta, WebView'un olduğu yere pencerenin üstüne konan ve görünen kısmına kırpılan bir görünüm olarak, fareyi, klavyeyi ve giriş yöntemini her Mac uygulamasının web görünümü gibi kendisi alan WebKit'in WKWebView'u (Kompoz'un aynı pencerede o yerin üstüne çizdiği, örneğin bir menü, onun altında kalır; kendi pencerelerindeki açılır pencereler üstündedir); web'de aynı biçimde tuvalin üstüne konan bir `<iframe>`, girdisini tarayıcı verir. Tarayıcı başka kökenden bir sayfayı uygulamadan saklar: web'de başlık, adres, betikler, JS köprüsü, konsol, kaydırma ve geçmiş uygulamanın kendi kökenindeki sayfalar içindir (WebView'a verilen HTML, uygulamanın kendi dosyaları), geçmiş WebView'un yüklediği sayfalardır, çerezler uygulamanın kendisininkidir (`document.cookie`) ve yakalayıcıya sorulmaz (bir sayfa bir iframe'in gezinmesini durduramaz); `wasmJSWebSettings` iframe'in arka planını, çerçevesini, korumalı alanını (sandbox), tam ekranını ve kutusunun stilini belirler. Fare imleci sayfanın istediği görünümü alır. Henüz olmayan yerlerde WebView, sayfanın duracağı yerde bunu söyler.

Sayfa, uygulamayı bir JS köprüsüyle çağırır: her sayfadaki `window.kmpJsBridge.callNative(methodName, params, callback)`, yöntemi için kaydedilmiş işleyiciye ulaşır; işleyicinin `callback`'e verdiği, sayfanın geri çağrısına döner. `processParams` parametreleri bir `@Serializable` sınıf olarak okur, `dataToJsonString` bir sınıfı yazar:

```kotlin
@Serializable
data class Greeting(val message: String)

@Kompozable
fun BridgedPage() {
    val state = rememberWebViewStateWithHTMLData(data = "<button onclick=\"window.kmpJsBridge.callNative('Greet', JSON.stringify({message: 'merhaba'}), function (r) { document.title = r })\">Selamla</button>")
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
                callback(dataToJsonString(Greeting("Kompoz aldı: ${greeting.message}")))
            }
        })
    }
    WebView(state = state, navigator = navigator, webViewJsBridge = jsBridge,
            consoleBridge = ConsoleBridge(onLog = { println(it) }), modifier = Modifier.fillMaxSize())
}
```

Gezginin `requestInterceptor`'ı ana çerçevenin sayfaları gösterilmeden önce sorulur (Linux'ta her birinin yanıtı gelirken, Android'de, Windows'ta ve macOS'ta her biri başlamadan önce): `Allow`, `Reject` ya da yerine başka bir istek yüklemek için `Modify(request)`. Bir `ConsoleBridge`, sayfanın `console.log`, `info`, `warn`, `error` ve `debug` iletilerini (ve yakalanmamış hatalarını) JSON olarak duyar: düzey, içerik, dosya ve satır. `state.cookieManager` WebView'ların çerezlerini ayarlar, okur ve siler (`Cookie(name, value, domain, path, expiresDate, …)`); çağrıları bir eşyordamda askıya alınır: `state.cookieManager.getCookies("https://kotlinlang.org")`. `webSettings.logSeverity` WebView'un ne kadar günlük yazacağını belirler; her platformun ayarları `androidWebSettings`, `desktopWebSettings` (Linux'ta `disablePopupWindows`: açılır pencerenin sayfası WebView'un kendisinde açılır; yoksa açılır pencereler açılmaz), `iOSWebSettings` ve `wasmJSWebSettings` içindedir.

`rememberSaveableWebViewState` sayfayı uygulamanın kaydedilen durumuyla saklar (Android arka plandaki uygulamaları kapatır): WebView'un geçmişi, sayfası ve kaydırması, başlığı ve URL'si, bir sonraki WebView'da yeniden gösterilir (Windows'ta sayfası ve kaydırması: WebView2 saklanacak bir geçmiş vermez; macOS'ta macOS 12'den başlayarak). Kendi başına bir şey göstermez; kaydedilmiş bir şey yoksa sayfa gezginle yüklenir:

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

Gidip geri gelen bir WebView (bir sekme, geri yığınındaki bir ekran) sayfasını aynı biçimde yeniden gösterir: `state.viewState` ve `state.scrollOffset` gittiği andaki hâlidir.

### Video

Compose'da video oynatıcı yok; Kompoz'da Nucleus'unki var (`nucleus.media-player`; Compose Multiplatform uygulamalarının kullandığı kdroidFilter'ın ComposeMediaPlayer'ı buna dönüştü). Bir durum medyayı oynatır ve oynatmanın nasıl gittiğini söyler, bir yüzey resmi üstünde sizin denetimlerinizle gösterir:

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
            Text(if (playerState.isPlaying) "Duraklat" else "Oynat")
        }
    }
}
```

`openUri` bir yol ya da adres alır (`file://`, `http(s)://` ve platformun oynatıcısının okuduğu başka ne varsa), `openFile` [dosya pencerelerinin](resources.md#dosyalar) verdiği bir dosyayı, `openAsset` varlıklarınızdan birini; `InitialPlayerState.PAUSE` onu ilk karesinde duraklatılmış açar. Durumda `hasMedia`, `isPlaying`, `isLoading` (açılırken, sarılırken ya da ağı beklerken), saniye olarak `currentTime` ve `duration`, `positionText` ve `durationText` ("01:05", bir saati geçince "1:02:03"), `aspectRatio`, `metadata` (boyut, süre, kare hızı, bit hızı, kabın türü, başlık, sesin kanalları ve örnekleme hızı; oynatıcı öğrendikçe doldurulur) ve `error` (olmayan, tanınmayan ya da sunucusunun geri çevirdiği bir kaynak için `SourceError`, bağlantı kurulamadığında `NetworkError`, tanınan ama çözülemeyen biri için `CodecError`, yoksa `UnknownError`; her biri `message`'ıyla; `clearError()`) vardır. `play`, `pause`, `stop`, `restart`, `seekTo(0..1000)`; `volume` (0'dan 1'e), `playbackSpeed` (0.25'ten 2'ye, sesin perdesi korunur) ve `loop` özellik olarak ayarlanır, `onPlaybackEnded` ve `onRestart` dinlenir. Sürgünün konumu `sliderPos`'tur, 0'dan 1000'e: `seekStart` onu bir parmak sürüklerken taşır (`userDragging`, oynatıcının konumu onu geri almaz), `seekFinished` oraya sarar. `rememberVideoPlayerState` oynatıcıyı kompozisyondan çıkarken bırakır; `createVideoPlayerState` ile yapılanı `dispose()` bırakır. `PreviewableVideoPlayerState(isPlaying = false, …)` yalnızca kendisine verileni söyler; denetimlerinizin önizlemeleri ve testleri için.

Bir çalma listesi öğelerini birbiri ardına oynatır; sıradaki, bu bitmeden birkaç saniye önce açılır ve oynatma ara vermeden sürer:

```kotlin body
#! val playerState = rememberVideoPlayerState()
playerState.setPlaylist(listOf(
    MediaItem(uri = "https://example.com/bir.mp4", title = "Bir"),
    MediaItem(uri = "https://example.com/iki.mp4", title = "İki", headers = mapOf("Authorization" to "Bearer …")),
))
```

`setPlaylist` bir `startIndex` ve `initializeplayerState` de alır. `next()` ve `skipTo(index)` listede ilerler; `previous()` bir öğenin ilk 3 saniyesinde öncekine, sonrasında bunun başına gider; `playlist` ve `currentIndex` nerede olduğunu söyler, `onItemChanged` ilerleyişini dinler. `repeatMode` `RepeatMode.OFF` (varsayılan: sonuncudan sonra durur), `ONE` (aynı öğe yeniden; `loop = true`'nun ayarladığı) ya da `ALL`'dır (sonuncudan sonra ilki); `shuffle = true` onları kendi sırasıyla oynatır. Bir `MediaItem`'ın `headers`'ı ve `openUri(uri, headers = …)`'ninki HTTP üzerinden her istekle gönderilir, `User-Agent` da (oynatıcıları bir uygulamanın başlıklarını göndermeyen Windows ve macOS'ta, bunları ekleyen, Kompoz'un makinenin kendisindeki, 127.0.0.1'deki küçük bir vekil sunucusu üzerinden; bir HLS çalma listesinin yanındaki parçaları da onları alır); `artist` ve `artworkUri` öğeyi tanımlar.

`tracks` medyanın ses, resim ve altyazı parçalarını sıralar; her biri bir `MediaTrack`'tir (`id`, `type`: `TrackType.AUDIO`, `VIDEO` ya da `TEXT`, `label`, `language`, resmin `width` ve `height`'ı, `bitrate` ve seçili olup olmadığı: `selected`). `selectTrack(track)` birini seçer; `clearTrackSelection(TrackType.TEXT)` medyanın altyazılarını kapatır, diğer ikisi içinse seçimi oynatıcıya geri bırakır. Medyanın kendi bir parçasının altyazıları resmin üstüne altyazı dosyalarınınki gibi çizilir, metinleri `cues`'dadır. Windows'ta Media Foundation yalnızca sesin parçalarını sıralar: resim orada tek parçadır, medyanın altyazıları sunulmaz.

`seekMode` bir sarmanın nereye düşeceğini söyler: `SeekMode.EXACT` (varsayılan) tam o âna, `CLOSEST_SYNC` en yakın anahtar kareye; ileri geri gezinmek için daha hızlıdır. `seekToMillis` bir zamana sarar. Canlı bir yayında `isLive` vardır, `duration` yoktur; içinde sarılabileceği pencere `seekableStartMs`'ten `seekableEndMs`'e kadardır, `seekTo` ve sürgü de o pencerede gezinir. `stats` (`renderedFrames`, `droppedFrames`, `bufferedAheadMs`) medya açıldığından beri oynatmanın nasıl gittiğini söyler; gözlenmez, sorulunca okunur. Durumun `playback`'i, bir `MediaPlaybackState`, hepsini oynatır ve geri kalanı ondadır: `hasNext`, `positionMs` ve `durationMs`, `videoWidth` ve `videoHeight`, `preservesPitch` (`false` hızın perdeyi de değiştirmesine izin verir), her hatayı geldikçe dinleyen `onError`, bir akışın zamanlı üst verisini zamanında dinleyen `onTimedMetadata` (`TimedMetadata`: DASH'in olayları ve HLS'in ID3 çerçeveleri, `schemeIdUri` `ID3_SCHEME`; Android'de). Ses yükseltilip biçimlendirilebilir: `playback.loudnessGainDb` (0'dan `MAX_LOUDNESS_GAIN_DB`'ye, 20; `volume`'un 1'inin ötesinde bir kazanç) ve `playback.equalizer` (bir `EqualizerBand(frequencyHz, gainDb)` listesi: her frekansta yaklaşık bir oktav genişliğinde, en çok `MAX_EQUALIZER_GAIN_DB`, 15 dB yukarı ya da aşağı bir tepe filtresi); her platformda aynı işlem; `outputLevelDb` de onlardan sonra çıkanın seviyesidir (dBFS, sorulunca okunur). macOS'ta dosyalara uygulanır, HLS akışlarına değil. `playback.skipSilence = true` sessiz bölümleri atlar, Android'de (ExoPlayer'ınki; diğer platformların oynatıcılarında yok). `createMediaPlaybackState()` yüzeysiz bir tane yapar (`audioOnly = true`: oynattığı her şeyin yalnızca sesi), `dispose()` ile bırakılır.

`contentScale` resmin yüzeye nasıl sığacağını söyler (varsayılan `Fit`, `Crop`, `FillWidth`, `FillHeight`, `FillBounds`, `None`); kareler çizilmeden önce yüzeyin boyutuna küçültülür. `toggleFullscreen()` (ya da `isFullscreen = true`) resmi ve üstündekileri masaüstlerinde ekranı dolduran kendi penceresinde gösterir (telefonlarda ve web'de uygulamayı dolduran bir iletişim kutusunda); Escape ya da pencereyi kapatmak bunu bitirir.

Resim içinde resim telefonlarındır (Android 8 ve sonrası, telefonda varsa: `isPipSupported`). `isPipEnabled = true` iken `enterPip()` (bir suspend fonksiyonu: bir eşyordamdan çağırın) resmi uygulamayı dolduracak şekilde gösterir, sonra uygulamanın penceresini resmin biçiminde küçük bir pencereye koyar ve nasıl gittiğini söyler (`PipResult.Success`, `NotSupported`, `NotEnabled`, `NotPossible`); kullanıcı uygulamadan çıkarken uygulama oraya kendisi de girer. `isPipActive` içinde olduğunu söyler; çıkınca resim yerine döner. Uygulamanın etkinliği buna izin vermelidir: bildirim dosyasında `android:supportsPictureInPicture="true"`.

`rememberVideoPlayerState(audioMode = AudioMode(interruptionMode = InterruptionMode.MixWithOthers), cacheConfig = CacheConfig(enabled = true))` sesinin diğer uygulamalarınkiyle nasıl gideceğini söyler (varsayılan `DoNotMix` sesi onlardan alır; başka bir uygulama sesi aldığında ya da kulaklık çıktığında duraklar) ve ağdan okuduğunu bir dahaki sefere diske saklar (`maxCacheSizeBytes`, varsayılan 100 MB; `clearCache()` onu boşaltır); telefonlarda. Android'de ekran kilitliyken de duraklar, kilit açılınca devam eder.

Altyazılar SubRip (`.srt`) ya da WebVTT dosyalarıdır; bir yol, bir varlık ya da bir adres; oynatıcının zamanında resmin üstüne çizilir: `playerState.selectSubtitleTrack(SubtitleTrack(label = "Türkçe", language = "tr", src = "subtitles/film.tr.srt"))`, `disableSubtitles()`, görünüşleri `subtitleTextStyle` ve `subtitleBackgroundColor`'da. `SrtParser.parse` ve `WebVttParser.parse` onları ipuçlarına okur, `SubtitleDisplay` ve `ComposeSubtitleLayer` onları her yerde gösterir.

Oynatıcı platformunkidir: Linux'ta GStreamer, Kompoz onunla derlendiğinde (`KOMPOZ_WITH_GSTREAMER`, `gstreamer-1.0`, `gstreamer-app-1.0`, `gstreamer-video-1.0` ve `gstreamer-audio-1.0` kuruluysa varsayılan olarak açık); kurulu eklentilerinin çözdüğünü oynatır (alışılmış MP4 ve WebM için `gst-plugins-good` ve `gst-libav`), sesi masaüstünün ses sunucusuna gider (`gst-plugins-good`'un `autoaudiosink`'i üzerinden: o yoksa video sessiz oynar). Windows'ta Media Foundation'ın Media Engine'i, macOS'ta AVFoundation'ın AVPlayer'ıdır; sistemin çözücülerinin çözdüğünü oynatırlar (her yerde H.264 ya da HEVC ve AAC'li MP4). Android'de Media3'ün ExoPlayer'ıdır; telefonun çözücülerinin çözdüğünü oynatır: video oynatan bir uygulama Kompoz'un `platform/android/java-media3` klasörünü Java kaynaklarına, Media3'ün `media3-exoplayer`, `media3-datasource` ve `media3-database`'ini bağımlılıklarına, `WAKE_LOCK` iznini de bildirim dosyasına ekler (showcase'in `build.gradle.kts`'i ve bildirim dosyası nasıl yapıldığını gösterir); bunlar olmayan bir uygulamada oynatıcı yoktur. Web'de tarayıcının `<video>`'sudur; resimleri her yerdeki gibi uygulamanın içine çizilir: başka bir sitenin videosu ancak sunucusu diğer sitelerin onu okumasına izin veriyorsa oynar (CORS; yoksa hata bunu söyler), kare hızı ve sesin kanalları orada bilinmez; istek başlıklarıyla açılan bir dosya önce onlarla indirilir ve bellekten oynatılır (bir öğe uygulamanın başlıklarını göndermez), `CLOSEST_SYNC` de tarayıcının yapabildiği yerde anahtar kareye sarar (Firefox'un ve Safari'nin `fastSeek`'i; Chrome tam sarar). Oynatıcının olmadığı yerde (şimdilik iOS) yüzey, resmin olacağı yerde bunu söyler.

Akışlar: HLS (`.m3u8`), DASH (`.mpd`) ve Smooth Streaming (`<ad>.ism/Manifest`) dosyalar gibi oynar; çeşitleri, ses parçaları ve altyazıları `tracks`'te, canlı bir akışın penceresi `seekableStartMs`..`seekableEndMs`'te, zamanlı üst verileri (DASH'in olayları, HLS'in ID3'ü) `onTimedMetadata`'dadır. Nucleus'un `media-hls`, `media-dash` ve `media-smoothstreaming`'i gibi, bir uygulama oynattığı biçimleri kendisi alır: web'de `kompoz::media_hls`, `kompoz::media_dash` ya da `kompoz::media_smoothstreaming`'e bağlanır (tarayıcının Media Source Extensions'ı üzerinde hls.js ve dash.js, `scripts/fetch-deps.sh`'tan; tarayıcıda MSE yoksa öğenin kendisi), Android'de Media3'ün `media3-exoplayer-hls`, `-dash` ya da `-smoothstreaming`'ini bağımlılıklarına ekler (showcase'in `build.gradle.kts`'i nasıl yapıldığını gösterir). Linux'ta GStreamer oynatır (`gst-plugins-good`'un uyarlanabilir ayrıştırıcıları, HLS'in MPEG-TS parçalarını `gst-plugins-bad`, alışılmış H.264 ve AAC'lerini de `gst-libav`; Ubuntu 24.04'ün `gst-plugins-base` 1.24.2'si ve `gst-libav` 1.24.1'i her akışta ve çözülen her karede bellek sızdırır, 1.24.5'te ve 1.24.2'de düzeltildi: Kompoz'un CI'ı ikisini de 1.24.13 olarak derler), Windows'ta Media Foundation HLS ve DASH'i (bir HLS akışının resmi, çözücüsünün yapıldığı boyutta söylenir; çeşitlerinin kendi boyutu söylenmez), macOS'ta AVPlayer HLS'i (orada DASH ya da Smooth Streaming yok: böyle bir akış hemen başarısız olur). Sunucunun geri çevirdiği bir istek (HTTP 4xx) yeniden denenmez: kaynağın hatasıdır.

Çevrimdışı oynatma, Nucleus'un `MediaDownloads`'ı gibi: `MediaDownloads.download(uri, headers)` bir medyayı cihaza kaydeder (bir dosyayı ya da çalma listelerinin andığı her çeşidi, sunumu, anahtarı ve parçasıyla bir HLS akışını); o andan sonra aynı URI'yi açan bir oynatıcı, ağ olsun olmasın, `MediaDownloads.remove(uri)`'ye dek kaydedilmiş kopyayı oynatır. `MediaDownloads.downloads` bir `MediaDownload` `StateFlow`'udur (`uri`, `state`: `DownloadState.QUEUED`, `DOWNLOADING`, `COMPLETED` ya da `FAILED`; `bytesDownloaded`, `totalBytes`, bilinmezken -1, bir akışınki tamamlanana dek; `error`), `collectAsState()` ile okunur; uygulamanın bir sonraki çalışması onları yeniden listeler (uygulamanın sürerken kapandığı birini başarısız olarak). Kaydedilmiş ya da süren birini indirmek bir şey yapmaz; başarısız olan baştan başlar. Linux, Windows ve macOS'ta Kompoz onları kendisi indirir, ikişer ikişer, platformun HTTP istemcisiyle (libcurl, WinINet, NSURLSession), uygulamanın veri dizinine (`$XDG_DATA_HOME/kompoz/<uygulama>`, `%LOCALAPPDATA%\Kompoz\<uygulama>`, `~/Library/Application Support/<uygulama>`, `media-downloads` altında; `KOMPOZ_MEDIA_DOWNLOADS` ortam değişkeni başka birini adlandırır); kaydedilmiş bir dosya kendi yolundan, kaydedilmiş bir akış 127.0.0.1'deki küçük sunucudan oynar. DASH ve Smooth Streaming orada indirilmez (masaüstündeki Nucleus'ta olduğu gibi: böyle bir indirme bunu söyleyerek başarısız olur). Android'de onları Media3'ün `DownloadManager`'ı indirir, ikişer ikişer, uygulamanın dosya dizinine (`kompoz_media_downloads`, hiçbir şeyin boşaltmadığı bir önbellek), DASH ve Smooth Streaming'i de (oynatmak için olduğu gibi Media3'ün onlara ait modülleriyle); oynatıcılar onun üzerinden okur: kaydedilmiş bir URI'nin çalma listeleri ve parçaları cihazdan gelir. Web'de onları sayfa indirir (ikişer ikişer, `fetch` ile; bu yüzden başka bir sitenin sunucusu buna izin vermelidir: CORS), Cache Storage'a (`kompoz-media-downloads` önbelleği), liste `localStorage`'da; kaydedilmiş bir medya nesne URL'lerinden oynar (bir akışın çalma listeleri andıklarının URL'lerine yeniden yazılır); DASH ve Smooth Streaming orada da indirilmez.

Küçük resimler, Nucleus'un `loadVideoThumbnail`'ı gibi: bir askıya alınan işlev olan `loadVideoThumbnail(uri, positionMs, maxSize = 320, headers = …)`, medyanın o anı içeren karesini (duraklatılmış bir oynatıcının orada göstereceği kare; sonun ötesinde sonuncusu) en-boy oranı korunarak, hiç büyütülmeden `maxSize` × `maxSize`'a sığdırılmış bir `ImageBitmap` olarak verir; herhangi bir oynatıcıdan ayrı çözülür, bir sarma çubuğunun önizlemeleri ya da bölümlerin resimleri içindir; medya okunamazsa null'dır. Kaydedilmiş bir indirme cihazdan okunur. Linux onu kendi GStreamer hattıyla, Windows bir Media Foundation kaynak okuyucusuyla, macOS `AVAssetImageGenerator`'la (zaman payı olmadan), Android `MediaMetadataRetriever`'la, web kendi `<video>`'su ile bir tuvale çizerek çözer (tarayıcının oynattığı dosyalar, HLS ya da DASH değil; başka bir sitenin dosyası CORS ister).

Sistemin medya denetimleri, Nucleus'un `media-session`'ı gibi: `MediaSessionEffect(playerState.playback)` bir oynatıcıyı, kompozisyonda olduğu sürece sistemin oynayanı gösterdiği yerde gösterir (ya da `MediaSessionBinding(playback)` `close()`'una dek): öğenin başlığı (yoksa medyanınki, o da yoksa URI'sinin son parçası), sanatçısı ve resmi, oynayıp oynamadığı, konumu ve süresi, ardında ve önünde bir öğe olup olmadığı; medya tuşları, bir kulaklığın düğmeleri, bildirimin ve kilit ekranının denetimleri de ona geri gelir (`SessionCommand`: `Play`, `Pause`, `Toggle`, `Stop`, `Next`, `Previous`, `SeekTo`, `SeekBy`). Linux onu MPRIS ile gösterir (oturum veri yolunda `org.mpris.MediaPlayer2.<uygulama>.instance<pid>_<n>`: masaüstünün medya uygulamacığı, `playerctl`), Windows Sistem Medya Taşıma Denetimleri ile (ses açılır penceresi, kilit ekranı), macOS Şimdi Oynatılıyor'da (`MPNowPlayingInfoCenter`, `MPRemoteCommandCenter`), Android bir Media3 `MediaSession`'ı ile (uygulama `platform/android/java-media3-session`'ı ve `media3-session`'ı ekler, bildirim ve arka planda oynatma için `dev.kompoz.KompozPlaybackService`'i `mediaPlayback` ön plan hizmeti türüyle bildirir: showcase'in `build.gradle.kts`'i ve manifesti nasıl yapıldığını gösterir), web `navigator.mediaSession` ile. `platformMediaSession()` platformun `PlatformMediaSession`'ıdır (`update`, `start`, `release`); başka her şey için uygulamanın kendisininki kullanılabilir.

Yalnızca ses, Nucleus'un `audio-player`'ı gibi: `AudioPlayer()` sesi video oynatıcıyla aynı motorlarla çalar (yalnızca sesli bir `MediaPlaybackState` üzerinde, `player.playback`); bu yüzden aynı kaynakları açar ve aynı biçimde davranır; MP3, AAC (M4A), WAV ve FLAC her yerde çalar. `play(url, loop = false)` bir URL'yi ya da yolu açıp çalar, `play(items, startIndex)` bir çalma listesini; `play()`, `pause()`, `stop()`, `seekTo(ms)`, `next()`, `previous()`, `skipTo(i)`, `setVolume` (0..1, sistemin sesi değil) ve `setRate` (0,25..2; ikisi de sınırlanır) onu sürer; `repeatMode`, `shuffle`, `onItemChanged`, `tracks` ve `selectTrack` oynatmanınkilerdir. `state` bir `AudioPlayerState`'tir (`PLAYING`, `PAUSED`: yüklü ve duruyor, `BUFFERING`: açılıyor ya da veri bekliyor, `IDLE`: medya yok); `isPlaying`, `positionMs`, `durationMs`, `error`, `volume`, `rate`, `isLive` gözlenir; `currentPosition()` ve `currentDuration()` medya yokken null'dır. `setOnErrorListener` her hatanın iletisini dinler; `release()` onu bırakır. `rememberAudioPlayerLiveState()` çağıran kompozisyondan çıkınca bırakılan bir tane yapar ve `state`'ini, `volume`'unu, `position`'ını ve `duration`'ını verir (`ComposeAudioPlayerLiveState`, içindeki `player` ile).

### Grafikler

Compose'da grafik yoktur; Kompoz'da Vico'nunkiler vardır (patrykandpatrick'in `vico`'su, Compose Multiplatform modülü): `<kompoz/vico.hpp>`'de, `kompoz::vico` ad alanında (Vico'nun paketi). Bir grafiğin verisini `CartesianChartModelProducer` tutar: `runTransaction` (bir askıya alınan işlev) onu ayarlar ve onu gösteren her `CartesianChartHost` ona uyar. Grafik, eksenlerinin arasındaki katmanlarıdır:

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

Bir işlemde `lineModel { … }` bir çizgi katmanına serilerini verir: `series(y…)` (x değerleri 0, 1, 2…), `series(y)` onların bir listesini, `series(x, y)` iki listeyi; her `series` bir çizgi. `extras { it[key] = value }` verinin yanında değerler tutar (her biri bir `ExtraStore.Key<T>()`); grafiğin lambdaları `ExtraStore`'u alır. Bir öncekiyle aynı bir işlem hiçbir şeyi değiştirmez. `CartesianChartHost(chart, model)` ise doğrudan verilen bir `CartesianChartModel`'i gösterir. Yüksekliği ayarlanmadığında taşıyıcı, katman alanı için `chartAreaHeight` (192 dp) artı eksenlerin gerektirdiği yer kadardır; ilk işleme kadar `placeholder` görünür. İçerik taşıyıcıdan darsa genişliğe yayılır (Vico'nun varsayılan yakınlaştırması); kaydırma, yakınlaştırma ve canlandırmaları sonra geliyor.

Bir çizgi katmanı her seriyi bir `Line` olarak çizer; sağlayıcının çizgileri sırayla alınır (varsayılan olarak temanın üç rengi):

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

Bir `Line`'ın `fill`'i çizgiyi boyar (`LineFill.single(fill)` ya da bir y'nin üstünde ve altında `LineFill.double(topFill, bottomFill, splitY)`), `stroke`'u `LineStroke.Continuous(thickness, cap)` ya da `LineStroke.Dashed(thickness, cap, dashLength, gapLength)`'tir, `areaFill`'i onunla y = 0 arasını doldurur (`AreaFill.single(fill, splitY)`, `AreaFill.double(…)`), `pointProvider`'ı her değerin üstüne bir `Point` koyar (bir bileşen, `size` genişliğinde), `interpolator`'ı değerleri birleştirir (`Interpolator.Sharp`, `cubic(curvature)`, `catmullRom(alpha)`), `dataLabel`'ı her değeri noktasının üstüne yazar (`dataLabelPosition`, `dataLabelValueFormatter`, `dataLabelRotationDegrees`). Bir `Fill` bir renk ya da bir fırçadır. Kompoz'un kendine ait bir `Fill`'i de vardır, DrawScope'un biçemi; o hiç çağrılmayan bir değerdir: kompozc `Fill(…)`'i, `Fill.Black`'i ve `Fill.Transparent`'ı Vico'nunki olarak yazar, C++'ta `vico::Fill` denir. Katmanın `pointSpacing`'i iki x değeri arasındaki yerdir (32 dp, noktaların boyu eklenir), `rangeProvider`'ı gösterdiği y aralığıdır: `CartesianLayerRangeProvider.auto()` (varsayılan: 0'dan ya da altından en büyük değerin yukarı yuvarlanmışına), `fixed(minX, maxX, minY, maxY)` ya da `Intrinsic`; `verticalAxisPosition = Axis.Position.Vertical.End` onu bitiş ekseninin ölçeğine koyar.

Sütunlar: işlemde `columnModel { … }`, grafikte `rememberColumnCartesianLayer()`. Her x'in sütunları yığınlar hâlinde yan yana durur; yığınlar arasında `stackSpacing` (8 dp), onların grupları arasında `groupSpacing` (16 dp) vardır; `stackKeyProvider` hangi serilerin bir yığını paylaştığını söyler: `StackKeyProvider.Grouped` (varsayılan: her biri kendi yığınında), `StackKeyProvider.Stacked` (hepsi bir yığında, biri ötekinin üstünde) ya da serilerin anahtarlarından sizin yazdığınız (`series(…, key = "Ankara")`; varsayılan olarak serinin sırası):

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

Bir sütun bir `LineComponent`'tir (`thickness` genişliği, `shape` köşeleri); `ColumnProvider`'ınkiler serilere sırayla verilir (varsayılan olarak temanın renkleri, 16 dp). `dataLabel` her yığının toplamını üstüne yazar (eksiyse altına: `dataLabelPosition`, `dataLabelValueFormatter`, `dataLabelRotationDegrees`); `rangeProvider` ve `verticalAxisPosition` çizgi katmanınınkiler gibidir, aralık yığınların toplamlarına uzanır. Bir grafikte iki tür katman da olabilir: bir işlemde `columnModel` ve `lineModel` ile `rememberCartesianChart(rememberColumnCartesianLayer(), rememberLineCartesianLayer(), …)`.

Mumlar: işlemde `candlestickModel(x, opening, closing, low, high)` (`x` olmadan: 0, 1, 2…), grafikte `rememberCandlestickCartesianLayer()`. Her mumun gövdesi açılış fiyatından kapanış fiyatına, fitilleri en düşüğüne ve en yükseğine uzanır:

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

Her kayıt fiyatının nasıl değiştiğini söyler: `absoluteChange` açılışından, `relativeChange` bir önceki kapanıştan (`Change.Bullish`, `Bearish`, `Neutral`). `CandleProvider` bunlara göre bir `Candle` seçer (bir `body` ile `topWick` ve `bottomWick`'i, `LineComponent`'ler; fitiller varsayılan olarak gövdenin renginde, 1 dp): `CandleProvider.absolute(bullish, neutral, bearish)` (varsayılan: temanın yeşili, metin rengi ve kırmızısı, dolu, 8 dp) ya da `CandleProvider.absoluteRelative(…)` (fiyat açılıştan yükseldiyse ya da aynı kaldıysa boş, düştüyse dolu; renkleri bir önceki güne göre değişimden). `minCandleBodyHeight` aynı kalan bir gövdeyi görünür tutar (1 dp), `candleSpacing` iki mum arasındaki yerdir (4 dp), `scaleCandleWicks` fitilleri de yakınlaştırmayla kalınlaştırır; `rangeProvider` ve `verticalAxisPosition` diğer katmanlarınkiler gibidir.

İşaretçiler, açıklamalar ve süslemeler:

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

`marker` dokunulan x'teki değerleri gösterir; ne zaman göstereceğini `markerController` söyler: `CartesianMarkerController.rememberShowOnPress()` (varsayılan: basılıyken), `rememberShowOnHover()` (fare neredeyse) ya da `rememberToggleOnTap()` (bir dokunuş gösterir, aynı x'e bir dokunuş gizler). `DefaultCartesianMarker` değerleri `label`'ına yazar (`ValueFormatter.default(decimalCount, decimalSeparator, thousandsSeparator, prefix, suffix, colorCode)`: her değer kendi çizgisinin, sütununun ya da mumunun renginde, bir yığının önce toplamı, bir mumun fiyatları "O …, C …, L …, H …" olarak; ya da kendi yazdığınız) `labelPosition`'da (`Top`, `Bottom`, `AroundPoint`, `AbovePoint`, `BelowPoint`), her noktada bir `indicator` (her noktanın rengi için yapılır, `indicatorSize` genişliğinde) ve x boyunca bir `guideline` ile. Arka planı `MarkerCornerBasedShape` biçimli bir etiket değerlere doğru bir uç gösterir. `markerVisibilityListener` gösterildiğini, kaydığını ve gizlendiğini duyar (`onShown`, `onUpdated`, `onHidden`); `persistentMarkers` işaretçileri x değerlerinde tutar (`marker at x`), dokunmadan çizilir.

`decorations` katmanların üstüne çizer: `HorizontalLine(y, line, labelComponent, label, …)` bir y'de boydan boya bir çizgi, `HorizontalBox(y, box, labelComponent, label, …)` iki y arasında bir şerit (etiketleri varsayılan olarak değer, "18–24"; `horizontalLabelPosition`, `verticalLabelPosition`, `labelRotationDegrees`, `verticalAxisPosition`). Kendi yazdığınız bir `Decoration` `drawUnderLayers` ve `drawOverLayers` ile çizer. `legend` grafiğin altına gelir: `rememberHorizontalLegend` öğelerini satırlara dizer, sığmayanı alt satıra geçirir, `rememberVerticalLegend` alt alta; her `LegendItem` bir `icon`, bir `labelComponent` ve bir `label`'dır (`iconSize`, `iconLabelSpacing`, `rowSpacing`, `columnSpacing`, `padding`). `fadingEdges` içeriği kaydırılabildiği kenarlarda soldurur (`rememberFadingEdges(width)` ya da `(startWidth, endWidth)`, kaydırmayla). `LineFill.colorScale { renk at y; … }` ve `AreaFill.colorScale { … }` bir çizgiyi ve altındaki alanı değerlerine göre renklendirir; verilen y'lerin arasındaki renkler karıştırılır.

Eksenler, `VerticalAxis.rememberStart()` ve `rememberEnd()`, `HorizontalAxis.rememberTop()` ve `rememberBottom()`, varsayılan olarak temanın bileşenleriyle çizilir (`rememberAxisLineComponent()`, `rememberAxisTickComponent()`, `rememberAxisGuidelineComponent()`: kesikli, `rememberAxisLabelComponent()`); `line`, `tick`, `guideline` ve `label` başkalarını ya da `null` alır. `valueFormatter` etiketleri yazar (`CartesianValueFormatter.decimal(decimalCount, decimalSeparator, thousandsSeparator, prefix, suffix)`, `yPercent()` ya da kendi yazdığınız: `CartesianValueFormatter { context, value, verticalAxisPosition -> … }`), `itemPlacer` hangi değerlerin etiketi olacağını söyler: `VerticalAxis.ItemPlacer.step(step)` ve `count(count)`, `HorizontalAxis.ItemPlacer.aligned(spacing, offset)`, `segmented()` (etiketler x değerlerinin arasında) ve `extremes()`. `size` (`BaseAxis.Size.Auto(min, max)`, `Fixed`, `Text`), `labelRotationDegrees`, `tickLength`, `tickPosition`, `lineDrawingOrder`, `titleComponent` ve `title` (`titlePosition` ile), dikey eksenlerin `horizontalLabelPosition`'ı ve `verticalLabelPosition`'ı da Vico'nunkilerdir. Bileşenler: `rememberLineComponent`, `rememberShapeComponent` (`fill`, `shape`, `margins`, `strokeFill`, `strokeThickness`) ve `rememberTextComponent` (`style`, `lineCount`, `overflow`, `margins`, `padding`, `background`, `minWidth`). `ProvideVicoTheme(VicoTheme(…))` varsayılanların aldığı renkleri ayarlar (`VicoTheme.Light()` ve `Dark()`: varsayılan olarak sistemin).

## Diğer bileşenler

Rozetler (`BadgedBox`, `Badge`), ayırıcılar (`HorizontalDivider`, `VerticalDivider`), carousel'ler (bkz. [Listeler ve ızgaralar](lists.md#carouseller)), çekip yenileme, kaydırarak kapatma (`SwipeToDismissBox`), yüzen araç çubukları ve daha fazlası. Tam listesi [API sayfasında](api.md).

## Ayrıca bakın

- [Tema](theming.md): renkler, tipografi ve koyu tema.
- [Gezinme](navigation.md): ekranlar ve geri yığını.
- [Metin](text.md): metin alanları ayrıntısıyla.

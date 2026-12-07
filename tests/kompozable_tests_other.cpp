// Another source of kompozable_tests: its @Kompozable functions, data classes and vals are used
// from kompozable_tests.cpp as Kotlin calls them from another file of the module (named arguments,
// defaults), with no header.

#include <kompoz/kompoz.hpp>

using namespace kompoz;

data class Sticker(val label: String, val count: Int = 0)

@Kompozable
fun StickerRow(sticker: Sticker, prefix: String = "", suffix: String = "") {
    Text("$prefix${sticker.label}:${sticker.count}$suffix")
}

val StickerGreeting = "selam " + Shout

private val Shout = "!"

// An overload of kompozable_tests.cpp's describe: one name's functions may be in several files.
fun describe(d: Double): String = "ondalık $d"

// An interface of this file, implemented in kompozable_tests.cpp (an object, a data class).
interface Emblem {
    val text: String
    fun shown() = "<$text>"
}

// Its C++ names kompozable_tests.cpp's Kotlin too (a data class): its translation declares it here, and so does the
// language server's view of it (tests/kompozc_lsp_test.py: the file as it is has no diagnostics).
[[maybe_unused]] static std::string padLabel() { return Pad{3, "p"}.label; }

// Vico's chart as its samples write it (kompozable_tests.cpp draws it): a transaction's series and extras, the axes
// by name, a title read from the extras, a value formatter's lambda.
#include <kompoz/vico.hpp>

using namespace kompoz::vico;

val ChartCityKey = ExtraStore.Key<String>()

@Kompozable
fun TemperatureChart() {
    val modelProducer = remember { CartesianChartModelProducer() }
    LaunchedEffect(Unit) {
        modelProducer.runTransaction {
            lineModel { series(listOf(0, 2, 6, 11, 16, 20, 24)) }
            extras { it[ChartCityKey] = "Ankara" }
        }
    }
    CartesianChartHost(
        rememberCartesianChart(
            rememberLineCartesianLayer(),
            startAxis = VerticalAxis.rememberStart(titleComponent = rememberTextComponent(), title = { it[ChartCityKey] }),
            bottomAxis = HorizontalAxis.rememberBottom(valueFormatter = CartesianValueFormatter { _, x, _ -> "G${x.toInt()}" }),
        ),
        modelProducer,
        modifier = Modifier.testTag("grafik"),
    )
}

// Columns as Vico's samples write them: two series by key, stacked by a provider of the test's (both in one stack:
// 3 + 4 over the first x), their totals written over them.
@Kompozable
fun StackedColumns() {
    val modelProducer = remember { CartesianChartModelProducer() }
    LaunchedEffect(Unit) {
        modelProducer.runTransaction {
            columnModel {
                series(3, 1, key = "a")
                series(listOf(4, 2), key = "b")
            }
        }
    }
    CartesianChartHost(
        rememberCartesianChart(
            rememberColumnCartesianLayer(
                stackKeyProvider = ColumnCartesianLayer.StackKeyProvider { _, _, _ -> "hepsi" },
                dataLabel = rememberTextComponent(),
            ),
        ),
        modelProducer,
    )
    // (a static function read as a property after a constructor whose initializer has a lambda with a body: kompozc
    // reads vico_cartesian.hpp's StackKeyProvider so, the lambda's `;` ending no declaration)
    val grouped = ColumnCartesianLayer.StackKeyProvider.Grouped
    Text(if (grouped == ColumnCartesianLayer.StackKeyProvider.Grouped) "yan yana" else "?", modifier = Modifier.testTag("yığın"))
}


// Candles as Vico's samples write them: the prices by name, the candles chosen by their change from the opening and
// from the candle before, theme colors.
@Kompozable
fun PriceCandles() {
    val modelProducer = remember { CartesianChartModelProducer() }
    LaunchedEffect(Unit) {
        modelProducer.runTransaction {
            candlestickModel(opening = listOf(10, 12, 12), closing = listOf(12, 12, 9), low = listOf(9, 11, 8), high = listOf(13, 13, 12))
        }
    }
    CartesianChartHost(
        rememberCartesianChart(
            rememberCandlestickCartesianLayer(CandlestickCartesianLayer.CandleProvider.absoluteRelative()),
            startAxis = VerticalAxis.rememberStart(),
        ),
        modelProducer,
        modifier = Modifier.testTag("mumlar"),
    )
}

// A marker, a legend and decorations as Vico's samples write them: the line's colors scaled by value, a box between
// two y's, a line at one, the legend's items from the extras' keys.
@Kompozable
fun MarkedChart() {
    val modelProducer = remember { CartesianChartModelProducer() }
    LaunchedEffect(Unit) { modelProducer.runTransaction { lineModel { series(0, 10, 20, 30) } } }
    val label = rememberTextComponent(background = ShapeComponent(fill = Fill(Color.White), shape = MarkerCornerBasedShape(RoundedCornerShape(4.dp))))
    val marker = rememberDefaultCartesianMarker(
        label = label,
        indicator = { color -> ShapeComponent(fill = Fill(color), shape = CircleShape) },
        guideline = rememberAxisGuidelineComponent(),
    )
    CartesianChartHost(
        rememberCartesianChart(
            rememberLineCartesianLayer(
                LineCartesianLayer.LineProvider.series(
                    LineCartesianLayer.rememberLine(
                        fill = LineCartesianLayer.LineFill.colorScale { Color.Red at 30; Color.Blue at 0 },
                        areaFill = LineCartesianLayer.AreaFill.colorScale { Color.Red.copy(alpha = 0.3f) at 30; Color.Transparent at 0 },
                    )
                )
            ),
            marker = marker,
            persistentMarkers = { _ -> marker at 3 },
            decorations = listOf(
                HorizontalLine(y = { 25.0 }, line = rememberLineComponent(fill = Fill(Color.Red)), labelComponent = label),
                HorizontalBox(y = { 5.0..15.0 }, box = rememberShapeComponent(fill = Fill(Color.Green.copy(alpha = 0.2f))), labelComponent = label),
            ),
            legend = rememberHorizontalLegend(items = { _ -> add(LegendItem(ShapeComponent(fill = Fill(Color.Red)), label, "Sıcaklık")) }),
        ),
        modelProducer,
    )
}

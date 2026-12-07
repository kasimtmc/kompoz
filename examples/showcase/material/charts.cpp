// Charts with Vico's API (patrykandpatrick/vico): line charts fed by a CartesianChartModelProducer.

#include "showcase.hpp"

#include <kompoz/vico.hpp>

using namespace kompoz::vico;

// Each month's mean temperature (°C) in two cities.
val chartCities = listOf("Ankara", "Antalya")
val chartTemperatures = listOf(
    listOf(0, 2, 6, 11, 16, 20, 24, 24, 19, 13, 7, 2),
    listOf(10, 11, 13, 17, 21, 26, 29, 29, 25, 20, 15, 12),
)
// Each month's rainfall (mm) in them.
val chartRain = listOf(
    listOf(40, 36, 38, 40, 46, 30, 13, 10, 18, 30, 32, 44),
    listOf(250, 160, 100, 50, 30, 10, 3, 3, 15, 70, 170, 260),
)
val chartMonths = listOf("Oca", "Şub", "Mar", "Nis", "May", "Haz", "Tem", "Ağu", "Eyl", "Eki", "Kas", "Ara")

// A city's year: the area under its line fading out, the months under it, °C beside it; a tap on a
// city runs a transaction and the chart follows.
@Kompozable
fun ChartsSection() {
    val modelProducer = remember { CartesianChartModelProducer() }
    var city by remember { mutableIntStateOf(0) }
    LaunchedEffect(city) {
        modelProducer.runTransaction { lineModel { series(chartTemperatures[city]) } }
    }
    val primary = MaterialTheme.colorScheme.primary
    Section("CartesianChartHost · LineCartesianLayer (Vico)") {
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            chartCities.forEachIndexed { index, name ->
                FilterChip(selected = city == index, onClick = { city = index }, label = { Text(name) })
            }
        }
        CartesianChartHost(
            rememberCartesianChart(
                rememberLineCartesianLayer(
                    LineCartesianLayer.LineProvider.series(
                        LineCartesianLayer.rememberLine(
                            fill = LineCartesianLayer.LineFill.single(Fill(primary)),
                            areaFill = LineCartesianLayer.AreaFill.single(
                                Fill(Brush.verticalGradient(listOf(primary.copy(alpha = 0.4f), Color.Transparent)))
                            ),
                            interpolator = LineCartesianLayer.Interpolator.cubic(),
                        )
                    )
                ),
                startAxis = VerticalAxis.rememberStart(valueFormatter = CartesianValueFormatter.decimal(decimalCount = 0, suffix = " °C")),
                bottomAxis = HorizontalAxis.rememberBottom(
                    valueFormatter = CartesianValueFormatter { _, x, _ -> chartMonths[x.toInt() % 12] },
                    guideline = null,
                ),
            ),
            modelProducer,
        )
    }
    ChartsTwoLinesSection()
    ChartsColumnsSection()
    ChartsCandlesSection()
}

// Both cities at once: points on the lines, the second dashed and on the end axis's scale, the
// values over the points, Catmull-Rom curves.
@Kompozable
fun ChartsTwoLinesSection() {
    val modelProducer = remember { CartesianChartModelProducer() }
    LaunchedEffect(Unit) {
        modelProducer.runTransaction {
            lineModel {
                series(chartTemperatures[0])
                series(chartTemperatures[1])
            }
        }
    }
    val colors = MaterialTheme.colorScheme
    val dot = rememberShapeComponent(fill = Fill(colors.tertiary), shape = CircleShape)
    val valueLabel = rememberTextComponent(style = TextStyle(fontSize = 9.sp, color = colors.onSurfaceVariant))
    Section("İki seri · noktalar · kesikli çizgi · değer etiketleri") {
        CartesianChartHost(
            rememberCartesianChart(
                rememberLineCartesianLayer(
                    LineCartesianLayer.LineProvider.series(
                        LineCartesianLayer.rememberLine(
                            fill = LineCartesianLayer.LineFill.single(Fill(colors.primary)),
                            pointProvider = LineCartesianLayer.PointProvider.single(LineCartesianLayer.Point(dot, size = 6.dp)),
                            interpolator = LineCartesianLayer.Interpolator.catmullRom(),
                            dataLabel = valueLabel,
                        ),
                        LineCartesianLayer.rememberLine(
                            fill = LineCartesianLayer.LineFill.single(Fill(colors.tertiary)),
                            stroke = LineCartesianLayer.LineStroke.Dashed(thickness = 2.dp),
                            interpolator = LineCartesianLayer.Interpolator.catmullRom(),
                        ),
                    ),
                    rangeProvider = CartesianLayerRangeProvider.fixed(minY = -5.0, maxY = 35.0),
                ),
                startAxis = VerticalAxis.rememberStart(itemPlacer = VerticalAxis.ItemPlacer.step(step = { 10.0 })),
                bottomAxis = HorizontalAxis.rememberBottom(
                    valueFormatter = CartesianValueFormatter { _, x, _ -> chartMonths[x.toInt() % 12] },
                    itemPlacer = HorizontalAxis.ItemPlacer.aligned(spacing = { 2 }),
                ),
            ),
            modelProducer,
            chartAreaHeight = 220.dp,
        )
    }
}

// The rainfall as columns, the series keyed by city: side by side (each in a stack of its own), or
// stacked with each month's total over it.
@Kompozable
fun ChartsColumnsSection() {
    val modelProducer = remember { CartesianChartModelProducer() }
    var stacked by remember { mutableStateOf(false) }
    LaunchedEffect(Unit) {
        modelProducer.runTransaction {
            columnModel {
                series(chartRain[0], key = "Ankara")
                series(chartRain[1], key = "Antalya")
            }
        }
    }
    val colors = MaterialTheme.colorScheme
    val totals = rememberTextComponent(style = TextStyle(fontSize = 8.sp, color = colors.onSurfaceVariant))
    Section("ColumnCartesianLayer · StackKeyProvider (Vico)") {
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            FilterChip(selected = !stacked, onClick = { stacked = false }, label = { Text("Yan yana") })
            FilterChip(selected = stacked, onClick = { stacked = true }, label = { Text("Üst üste") })
        }
        CartesianChartHost(
            rememberCartesianChart(
                rememberColumnCartesianLayer(
                    ColumnCartesianLayer.ColumnProvider.series(
                        rememberLineComponent(fill = Fill(colors.primary), thickness = 6.dp, shape = RoundedCornerShape(2.dp, 2.dp, 0.dp, 0.dp)),
                        rememberLineComponent(fill = Fill(colors.tertiary), thickness = 6.dp, shape = RoundedCornerShape(2.dp, 2.dp, 0.dp, 0.dp)),
                    ),
                    groupSpacing = 8.dp,
                    stackKeyProvider = if (stacked) ColumnCartesianLayer.StackKeyProvider.Stacked else ColumnCartesianLayer.StackKeyProvider.Grouped,
                    stackSpacing = 2.dp,
                    dataLabel = if (stacked) totals else null,
                ),
                startAxis = VerticalAxis.rememberStart(valueFormatter = CartesianValueFormatter.decimal(decimalCount = 0, suffix = " mm")),
                bottomAxis = HorizontalAxis.rememberBottom(
                    valueFormatter = CartesianValueFormatter { _, x, _ -> chartMonths[x.toInt() % 12] },
                    itemPlacer = HorizontalAxis.ItemPlacer.aligned(spacing = { 2 }),
                ),
            ),
            modelProducer,
        )
    }
}

// Twenty days of a price: each day's opening, closing, low and high.
val chartOpening = listOf(100, 104, 103, 107, 106, 110, 108, 105, 109, 113, 112, 116, 114, 111, 115, 118, 117, 121, 119, 123)
val chartClosing = listOf(104, 103, 107, 106, 110, 108, 105, 109, 113, 112, 116, 114, 111, 115, 118, 117, 121, 119, 123, 122)
val chartLow = listOf(98, 101, 102, 104, 104, 106, 103, 103, 107, 110, 110, 112, 109, 110, 113, 115, 116, 117, 118, 120)
val chartHigh = listOf(106, 106, 109, 109, 112, 111, 109, 111, 115, 115, 118, 118, 115, 117, 120, 120, 123, 122, 125, 125)

// The price as candles: by its change from the opening (absolute), or hollow and filled by that and
// colored by its change from the day before (absoluteRelative).
@Kompozable
fun ChartsCandlesSection() {
    val modelProducer = remember { CartesianChartModelProducer() }
    var relative by remember { mutableStateOf(false) }
    LaunchedEffect(Unit) {
        modelProducer.runTransaction {
            candlestickModel(opening = chartOpening, closing = chartClosing, low = chartLow, high = chartHigh)
        }
    }
    val absolute = CandlestickCartesianLayer.CandleProvider.absolute()
    val absoluteRelative = CandlestickCartesianLayer.CandleProvider.absoluteRelative()
    Section("CandlestickCartesianLayer · CandleProvider (Vico)") {
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            FilterChip(selected = !relative, onClick = { relative = false }, label = { Text("absolute") })
            FilterChip(selected = relative, onClick = { relative = true }, label = { Text("absoluteRelative") })
        }
        CartesianChartHost(
            rememberCartesianChart(
                rememberCandlestickCartesianLayer(
                    if (relative) absoluteRelative else absolute,
                    rangeProvider = CartesianLayerRangeProvider.fixed(minY = 95.0, maxY = 130.0),
                ),
                startAxis = VerticalAxis.rememberStart(itemPlacer = VerticalAxis.ItemPlacer.step(step = { 5.0 })),
                bottomAxis = HorizontalAxis.rememberBottom(
                    valueFormatter = CartesianValueFormatter { _, x, _ -> "${x.toInt() + 1}" },
                    itemPlacer = HorizontalAxis.ItemPlacer.aligned(spacing = { 5 }),
                ),
            ),
            modelProducer,
        )
    }
}

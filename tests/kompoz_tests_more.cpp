// Kompoz's tests, continued (kompoz_tests.cpp has the first ones and main()).

#include "kompoz_tests_support.hpp"

// ---- Window insets --------------------------------------------------------------------------

TEST(window_insets_paddings_consume_what_the_outer_ones_took) {
    KompozTestRule rule([] {
        Row(Modifier().fillMaxSize(), [] {
            // The bars outside, the keyboard inside: only the part of it below the navigation bar.
            Box(Modifier().weight(1).fillMaxHeight().systemBarsPadding().testTag("bars"),
                [] { Box(Modifier().fillMaxSize().imePadding().testTag("ime")); });
            // Padding the app applied itself, declared as consumed.
            Box(Modifier().weight(1).fillMaxHeight().padding(0, 0, 0, 100).consumeWindowInsets(PaddingValues{0, 0, 0, 100}),
                [] { Box(Modifier().fillMaxSize().imePadding().testTag("consumed")); });
        });
    }, {400, 800});
    CHECK(near(rule.onNodeWithTag("ime").node()->contentBounds().bottom(), 800));  // no insets yet
    rule.host().setSystemInsets({.statusBars = {0, 24, 0, 0}, .navigationBars = {0, 0, 0, 48}, .ime = {0, 0, 0, 300}});
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("bars").node()->contentBounds().y, 24));
    CHECK(near(rule.onNodeWithTag("ime").node()->contentBounds().bottom(), 800 - 48 - 252));
    CHECK(near(rule.onNodeWithTag("consumed").node()->contentBounds().bottom(), 800 - 100 - 200));
}

TEST(consumed_window_insets_are_told) {
    std::vector<WindowInsets> outer, inner, first;
    auto padded = mutableStateOf(true);
    auto relaid = mutableStateOf(0);  // read during layout only: laid out again, not recomposed
    KompozTestRule rule([&] {
        Box(Modifier()
                .onConsumedWindowInsetsChanged([&](const WindowInsets& w) { first.push_back(w); })
                .then(padded.get() ? Modifier().statusBarsPadding() : Modifier())
                .onConsumedWindowInsetsChanged([&](const WindowInsets& w) { outer.push_back(w); }),
            [=, &inner] {
                kompozable(CallSite::current(), [&inner, relaid] {  // skipped when its parent recomposes: the same element
                    Box(Modifier()
                            .layout([relaid](const MeasureNext& measure, const Constraints& c, Offset&) {
                                relaid.get();
                                return measure(c);
                            })
                            .consumeWindowInsets(WindowInsets{0, 0, 0, 40})
                            .onConsumedWindowInsetsChanged([&inner](const WindowInsets& w) { inner.push_back(w); }));
                });
            });
    });
    rule.host().setSystemInsets({.statusBars = {0, 24, 0, 0}});
    rule.waitForIdle();
    // Before the padding nothing is taken; after it, the status bar; inside, also what it consumed.
    CHECK(!first.empty() && (first.back() == WindowInsets{}));
    CHECK(!outer.empty() && (outer.back() == WindowInsets{0, 24, 0, 0}));
    CHECK(!inner.empty() && (inner.back() == WindowInsets{0, 24, 0, 40}));
    // Told again when it changes; not on a layout that leaves it as it was.
    size_t told = inner.size();
    rule.host().setSystemInsets({.statusBars = {0, 30, 0, 0}});
    rule.waitForIdle();
    CHECK(inner.size() == told + 1 && (inner.back() == WindowInsets{0, 30, 0, 40}));
    relaid.set(1);
    rule.waitForIdle();
    CHECK(inner.size() == told + 1);  // laid out again, the same: not told
    padded.set(false);
    rule.waitForIdle();
    CHECK((inner.back() == WindowInsets{0, 0, 0, 40}));
}

TEST(preferred_frame_rates_gather_the_fastest) {
    auto fast = mutableStateOf(true), high = mutableStateOf(false);
    KompozTestRule rule([&] {
        Column([=] {
            Box(Modifier().size(10).preferredFrameRate(90));
            Box(Modifier().size(10).preferredFrameRate(FrameRateCategory::Normal));
            if (fast.get()) Box(Modifier().size(10).preferredFrameRate(120));
            if (high.get()) Box(Modifier().size(10).preferredFrameRate(FrameRateCategory::High));
        });
    });
    CHECK(near(rule.host().preferredFrameRate(), 120) && rule.host().preferredFrameRateCategory() == FrameRateCategory::Normal);
    fast.set(false);
    high.set(true);
    rule.waitForIdle();
    CHECK(near(rule.host().preferredFrameRate(), 90) && rule.host().preferredFrameRateCategory() == FrameRateCategory::High);
    KompozTestRule none([&] { Box(Modifier().size(10)); });
    CHECK(near(none.host().preferredFrameRate(), 0) && none.host().preferredFrameRateCategory() == FrameRateCategory::Default);
}

TEST(selectable_groups_are_told_to_accessibility) {
    auto chosen = mutableStateOf(1);
    KompozTestRule rule([&] {
        Row(Modifier().selectableGroup().testTag("grup"), [=] {
            for (int i = 0; i < 3; ++i)
                Box(Modifier().size(40).selectable(chosen.get() == i, [chosen, i] { chosen.set(i); }, SemanticsRole::RadioButton));
        });
        Row(Modifier().testTag("düz"), [=] { Text("grup değil"); });
    });
    std::vector<SemanticsNode> tree = rule.host().semanticsTree();
    auto group = std::find_if(tree.begin(), tree.end(), [](const SemanticsNode& n) { return n.selectableGroup; });
    CHECK(group != tree.end() && std::count_if(tree.begin(), tree.end(), [](const SemanticsNode& n) { return n.selectableGroup; }) == 1);
    if (group == tree.end()) return;
    int id = group->id, items = 0, checked = 0;
    for (const SemanticsNode& n : tree)
        if (n.parent == id) ++items, checked += n.checked.value_or(false);
    CHECK(items == 3 && checked == 1);
}

TEST(a_brush_painter_takes_its_color_filter) {
    Brush gradient = Brush::horizontalGradient({colors::Black, colors::White});
    // Each stop through the filter.
    Brush tinted = ColorFilter::tint(Color::hex(0xFF0000)).apply(gradient);
    CHECK(tinted.colorAtParameter(0) == ColorFilter::tint(Color::hex(0xFF0000)).apply(colors::Black) &&
          tinted.colorAtParameter(1) == ColorFilter::tint(Color::hex(0xFF0000)).apply(colors::White));
    Brush lit = ColorFilter::lighting(Color{0.5f, 0.5f, 0.5f, 1}, Color{0.1f, 0, 0, 0}).apply(gradient);
    CHECK(near(lit.colorAtParameter(1).red(), 0.6f, 0.01f) && near(lit.colorAtParameter(1).green(), 0.5f, 0.01f) && near(lit.colorAtParameter(0).red(), 0.1f, 0.01f));
    // Painted: the filtered brush (the middle of the box, the middle of the filtered gradient).
    KompozTestRule rule([&] {
        Image(BrushPainter(gradient), "degrade", Modifier().size(100).testTag("boya"), Alignment::Center, ContentScale::Fit, 1,
              ColorFilter::lighting(Color{0, 0, 0, 1}, Color{0, 0.5f, 0, 0}));
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    bool green = false;
    for (Color c : canvas.rectColors) green = green || (near(c.green(), 0.5f, 0.02f) && near(c.red(), 0, 0.02f) && near(c.blue(), 0, 0.02f));
    CHECK(green);
}

TEST(window_insets_kinds_and_arithmetic) {
    std::vector<WindowInsets> seen;
    KompozTestRule rule([&] {
        seen = {WindowInsets::systemBars(), WindowInsets::safeDrawing(), WindowInsets::safeContent()};
    });
    rule.host().setSystemInsets({.statusBars = {0, 24, 0, 0}, .navigationBars = {0, 0, 0, 48}, .ime = {0, 0, 0, 300},
                                 .displayCutout = {30, 0, 0, 0}, .systemGestures = {20, 0, 20, 0}});
    rule.waitForIdle();
    CHECK((seen[0] == WindowInsets{0, 24, 0, 48}));
    CHECK((seen[1] == WindowInsets{30, 24, 0, 300}));
    CHECK((seen[2] == WindowInsets{30, 24, 20, 300}));
    // The caption bar is a system bar; safeGestures gathers the gesture edges, the tappable
    // elements and the waterfall, and safeContent takes them in.
    std::vector<WindowInsets> more;
    KompozTestRule more_([&] {
        more = {WindowInsets::systemBars(),   WindowInsets::captionBar(),      WindowInsets::mandatorySystemGestures(),
                WindowInsets::tappableElement(), WindowInsets::waterfall(),   WindowInsets::safeGestures(),
                WindowInsets::safeDrawing(),  WindowInsets::safeContent()};
    });
    more_.host().setSystemInsets({.statusBars = {0, 24, 0, 0}, .navigationBars = {0, 0, 0, 20}, .systemGestures = {16, 0, 16, 0},
                                  .captionBar = {0, 32, 0, 0}, .mandatorySystemGestures = {0, 0, 0, 30},
                                  .tappableElement = {0, 0, 0, 40}, .waterfall = {6, 0, 7, 0}});
    more_.waitForIdle();
    CHECK((more[0] == WindowInsets{0, 32, 0, 20} && more[1] == WindowInsets{0, 32, 0, 0} && more[2] == WindowInsets{0, 0, 0, 30} &&
           more[3] == WindowInsets{0, 0, 0, 40} && more[4] == WindowInsets{6, 0, 7, 0}));
    CHECK((more[5] == WindowInsets{16, 0, 16, 40} && more[6] == WindowInsets{0, 32, 0, 20} && more[7] == WindowInsets{16, 32, 16, 40}));
    // Their paddings.
    KompozTestRule padded([&] {
        Column([=] {
            for (auto [tag, m] : {std::pair{"başlık", Modifier().captionBarPadding()}, std::pair{"şelale", Modifier().waterfallPadding()},
                                  std::pair{"hareket", Modifier().systemGesturesPadding()},
                                  std::pair{"zorunlu", Modifier().mandatorySystemGesturesPadding()},
                                  std::pair{"güvenli", Modifier().safeGesturesPadding()}})
                Box(m.width(100), [tag] { Box(Modifier().size(10).testTag(tag)); });
        });
    }, {400, 800});
    padded.host().setSystemInsets({.systemGestures = {16, 0, 16, 0}, .captionBar = {0, 32, 0, 0}, .mandatorySystemGestures = {0, 0, 0, 30},
                                   .tappableElement = {0, 0, 0, 40}, .waterfall = {6, 0, 7, 0}});
    padded.waitForIdle();
    auto at = [&](const char* tag) { return padded.onNodeWithTag(tag).bounds(); };
    CHECK(near(at("başlık").y, 32) && near(at("şelale").x, 6) && near(at("hareket").x, 16) && near(at("güvenli").x, 16));
    CHECK(near(at("güvenli").y - at("zorunlu").y, 40));  // its 30 below
    WindowInsets a{10, 20, 30, 40}, b{15, 5, 30, 50};
    CHECK((a.unionWith(b) == WindowInsets{15, 20, 30, 50}));
    CHECK((a.exclude(b) == WindowInsets{0, 15, 0, 0}));
    CHECK((a.only(WindowInsetsSides::Horizontal | WindowInsetsSides::Bottom) == WindowInsets{10, 0, 30, 40}));
}

TEST(visibility_is_told_as_nodes_come_and_go) {
    ScrollState scroll, inner;
    std::vector<std::string> log;
    auto shown = mutableStateOf(true), placed = mutableStateOf(true);
    LayoutBoundsHolder box;
    auto note = [&](std::string name) { return [&log, name](bool v) { log.push_back(name + (v ? " +" : " -")); }; };
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize().verticalScroll(scroll), [=, &box, &inner, &log] {
            Row([=] {  // (taking the second one away moves nothing)
                Box(Modifier().size(100).onVisibilityChanged(note("üst")));
                if (shown.get()) Box(Modifier().size(50).onVisibilityChanged(note("gidecek")));
                Layout(Modifier().size(50), [&] { Box(Modifier().size(50).onVisibilityChanged(note("yerleşik"))); },
                       [&](const std::vector<Measurable>& children, const Constraints& c) {
                           Placeable p = children[0].measure(c);
                           if (placed.get()) p.place(0, 0);  // measured but left out: not visible
                           return Size{50, 50};
                       });
            });
            Box(Modifier().height(900));
            Box(Modifier().size(100).onVisibilityChanged(note("alt"), {.minFractionVisible = 0.5f}));  // at 1000
            Box(Modifier().size(100).onFirstVisible([&] { log.push_back("ilk"); }, {.minDurationMs = 500}));  // at 1100
            Box(Modifier().size(100).onVisibilityChanged(note("süreli"), {.minDurationMs = 300}));  // at 1200
            Column(Modifier().height(200).layoutBounds(box).verticalScroll(inner), [=, &box] {  // at 1300, a box of its own
                Box(Modifier().height(250));
                Box(Modifier().size(50).onVisibilityChanged(note("kutuda"), {.viewport = box}));
                Box(Modifier().height(300));
            });
            Box(Modifier().height(2000));
        });
    }, {400, 800});
    using V = std::vector<std::string>;
    CHECK((log == V{"üst +", "gidecek +", "yerleşik +"}));  // what shows at first; the rest isn't told
    shown.set(false);  // gone while visible: not visible
    rule.waitForIdle();
    CHECK((log == V{"üst +", "gidecek +", "yerleşik +", "gidecek -"}));
    placed.set(false);  // still there, but no longer placed
    rule.waitForIdle();
    CHECK(log.back() == "yerleşik -");
    log.clear();
    scroll.scrollTo(250);  // "alt" 750..850: half of it in, not more; "üst" out
    rule.waitForIdle();
    CHECK((log == V{"üst -"}));
    scroll.scrollTo(260);  // 60% of it in
    rule.waitForIdle();
    CHECK((log == V{"üst -", "alt +"}));
    log.clear();
    scroll.scrollTo(450);  // the first-visible one all in (650..750): told after 500 ms of it
    rule.advanceTimeBy(300);  // (waitForIdle would run the 500 ms out)
    CHECK(log.empty());
    rule.advanceTimeBy(300);
    CHECK((log == V{"ilk"}));
    scroll.scrollTo(0);
    rule.waitForIdle();
    scroll.scrollTo(450);
    rule.waitForIdle();
    rule.advanceTimeBy(1000);
    CHECK(std::ranges::count(log, std::string("ilk")) == 1);  // only the first time
    scroll.scrollTo(0);
    rule.waitForIdle();
    log.clear();
    scroll.scrollTo(450);
    rule.waitForIdle();
    CHECK((log == V{"üst -", "alt +"}));
    scroll.scrollTo(550);  // "süreli" all in: waiting for the app to settle runs its 300 ms out
    rule.waitForIdle();
    CHECK(log.back() == "süreli +");
    // In its box's viewport: at 300 in a 200 dp box, inside the window but not the box.
    log.clear();
    scroll.scrollTo(800);  // the box at 500..700 on screen, its item at 750..800: in the window, off the box
    rule.waitForIdle();
    CHECK(std::ranges::count(log, std::string("kutuda +")) == 0);
    inner.scrollTo(200);  // the item at 50..100 in the box
    rule.waitForIdle();
    CHECK(std::ranges::count(log, std::string("kutuda +")) == 1);
}

TEST(window_inset_sizes_make_spacers_under_the_bars) {
    auto rtl = mutableStateOf(false);
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [&] {
            Column([=] {
                Spacer(Modifier().windowInsetsTopHeight(WindowInsets::statusBars()).testTag("üst"));
                Spacer(Modifier().windowInsetsBottomHeight(WindowInsets::navigationBars()).testTag("alt"));
                Row([=] {
                    Spacer(Modifier().height(10).windowInsetsStartWidth(WindowInsets::displayCutout()).testTag("baş"));
                    Spacer(Modifier().height(10).windowInsetsEndWidth(WindowInsets::displayCutout()).testTag("son"));
                });
                Column(Modifier().statusBarsPadding(), [] {  // taken above it: nothing left
                    Spacer(Modifier().windowInsetsTopHeight(WindowInsets::statusBars()).testTag("alınmış"));
                });
            });
        });
    }, {400, 800});
    rule.host().setSystemInsets({.statusBars = {0, 24, 0, 0}, .navigationBars = {0, 0, 0, 48}, .displayCutout = {30, 0, 12, 0}});
    rule.waitForIdle();
    auto at = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    CHECK(near(at("üst").height, 24) && near(at("alt").height, 48) && near(at("alınmış").height, 0));
    CHECK(near(at("baş").width, 30) && near(at("son").width, 12));
    rtl.set(true);  // right to left: the start is the right
    rule.waitForIdle();
    CHECK(near(at("baş").width, 12) && near(at("son").width, 30));
}

TEST(scaffold_and_navigation_bar_leave_the_keyboard_to_ime_padding) {
    PaddingValues seen;
    KompozTestRule rule([&] {
        Scaffold(Modifier().fillMaxSize(),
                 bottomBar = [] {
                     NavigationBar(Modifier().testTag("bar"), [] { NavigationBarItem(true, [] {}, Icons::Filled::Home, "Bir"); });
                 },
                 [=, &seen](PaddingValues padding) {
                     seen = padding;
                     Box(Modifier().fillMaxSize().padding(padding).consumeWindowInsets(padding).imePadding().testTag("content"));
                 });
    }, {400, 800});
    rule.host().setSystemInsets({.navigationBars = {0, 0, 0, 48}});
    rule.waitForIdle();
    float barHeight = rule.onNodeWithTag("bar").bounds().height;
    CHECK(near(seen.calculateBottomPadding(), barHeight) && near(rule.onNodeWithTag("content").node()->contentBounds().bottom(), 800 - barHeight));
    rule.host().setSystemInsets({.navigationBars = {0, 0, 0, 48}, .ime = {0, 0, 0, 320}});
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("bar").bounds().height, barHeight));  // the keyboard covers it, doesn't lift it
    CHECK(near(seen.calculateBottomPadding(), barHeight));
    CHECK(near(rule.onNodeWithTag("content").node()->contentBounds().bottom(), 800 - 320));  // above the keyboard
    rule.host().setSystemInsets({.navigationBars = {0, 0, 0, 48}, .displayCutout = {30, 0, 0, 0}});  // a camera at the side
    rule.waitForIdle();
    CHECK(near(seen.calculateStartPadding(), 30) && near(rule.onNodeWithTag("bar").bounds().height, barHeight));
}

TEST(system_bars_appearance_reaches_the_platform_when_it_changes) {
    auto calls = std::make_shared<std::vector<std::pair<bool, bool>>>();
    auto dark = mutableStateOf(false);
    auto other = mutableStateOf(0);
    KompozTestRule rule([&] {
        SystemBarsAppearance(!dark.get());
        Text(std::to_string(other.get()));
    });
    // Composed before the platform listened: it gets the current appearance when it starts to.
    rule.host().setCallbacks({.systemBarsAppearance = [calls](bool s, bool n) { calls->push_back({s, n}); }});
    CHECK((calls->size() == 1 && calls->back() == std::pair{true, true}));
    other.set(1);  // recomposes with the same appearance: nothing new
    rule.waitForIdle();
    CHECK(calls->size() == 1);
    dark.set(true);
    rule.waitForIdle();
    CHECK((calls->size() == 2 && calls->back() == std::pair{false, false}));
}


// ---- Keyboard focus and key events ---------------------------------------------------------

TEST(tab_reaches_buttons_and_enter_or_space_clicks_them) {
    auto log = std::make_shared<std::vector<std::string>>();
    auto text = mutableStateOf(std::string());
    KompozTestRule rule([&] {
        Column([=] {
            Button([log] { log->push_back("bir"); }, Modifier().testTag("one"), [] { Text("Bir"); });
            TextField(text.get(), [text](std::string v) { text.set(std::move(v)); }, Modifier().testTag("field"));
            Button([log] { log->push_back("iki"); }, Modifier().testTag("two"), [] { Text("İki"); });
            Box(Modifier().size(40).focusable().testTag("box"));
        });
    });
    auto focused = [&](const char* tag) { return rule.host().focusedNode() == rule.onNodeWithTag(tag).node(); };
    CHECK(rule.host().keyDown(Key::Tab) && focused("one"));
    CHECK(rule.host().keyDown(Key::Enter) && (*log == std::vector<std::string>{"bir"}));
    rule.host().keyDown(Key::Tab);
    CHECK(rule.host().focusedNode() && rule.host().focusedNode()->modifier.find<FocusableElement>());  // the field
    rule.host().keyDown(Key::Tab);
    CHECK(focused("two") && rule.host().keyDown(Key::Space) && log->back() == "iki");
    rule.host().keyDown(Key::Tab);
    CHECK(focused("box"));
    rule.host().keyDown(Key::Tab, {.shift = true});
    CHECK(focused("two"));
    rule.waitForIdle();
    testing::RecordingCanvas canvas;  // the focused button shows it
    rule.host().draw(canvas);
    CHECK(rule.onNodeWithTag("two").node()->focused);
    // Pointing ends keyboard focus; a tap doesn't focus a button or a focusable().
    rule.onNodeWithTag("one").performClick();
    CHECK(!rule.host().focusedNode() && log->back() == "bir");
    rule.onNodeWithTag("box").performClick();
    CHECK(!rule.host().focusedNode());
}

TEST(key_events_preview_down_then_field_then_bubble_up) {
    auto log = std::make_shared<std::vector<std::string>>();
    auto text = mutableStateOf(std::string());
    FocusRequester r;
    auto handler = [log](std::string name, bool stop) {
        return [log, name, stop](const KeyEvent& e) {
            log->push_back(name + (e.type == KeyEventType::KeyDown ? " down" : " up"));
            return stop && e.key == Key::F2;
        };
    };
    KompozTestRule rule([&] {
        Box(Modifier().onPreviewKeyEvent(handler("outer.preview", false)).onKeyEvent(handler("outer", false)), [=, &r] {
            Box(Modifier().onPreviewKeyEvent(handler("inner.preview", true)).onKeyEvent(handler("inner", false)), [=, &r] {
                TextField(text.get(), [text](std::string v) { text.set(std::move(v)); }, Modifier().focusRequester(r));
            });
        });
    });
    r.requestFocus();
    rule.waitForIdle();
    rule.host().keyDown(Key::F1);
    CHECK((*log == std::vector<std::string>{"outer.preview down", "inner.preview down", "inner down", "outer down"}));
    log->clear();
    CHECK(rule.host().keyDown(Key::F2));  // the inner preview takes it: the field never sees it
    CHECK((*log == std::vector<std::string>{"outer.preview down", "inner.preview down"}));
    log->clear();
    rule.host().keyDown(Key::B);  // typed in the field (the text comes as text input): doesn't bubble
    rule.host().keyDown(Key::Backspace);
    CHECK((*log == std::vector<std::string>{"outer.preview down", "inner.preview down", "outer.preview down", "inner.preview down"}));
    log->clear();
    rule.host().keyUp(Key::F1);
    CHECK(log->size() == 4 && log->back() == "outer up");
}

// Text typed where no field takes it: a KeyEventType::Unknown event with it (Compose Desktop's KEY_TYPED), to the
// focused node and those around it; with a field focused, the field takes it and no handler hears of it.
TEST(typed_text_without_a_field_is_a_key_event) {
    auto events = std::make_shared<std::vector<KeyEvent>>();
    auto text = mutableStateOf(std::string());
    FocusRequester box, field;
    KompozTestRule rule([&] {
        Column(Modifier().onKeyEvent([events](const KeyEvent& e) { events->push_back(e); return e.type == KeyEventType::Unknown; }), [&] {
            Box(Modifier().size(40).focusRequester(box).focusable());
            TextField(text.get(), [text](std::string v) { text.set(std::move(v)); }, Modifier().focusRequester(field));
        });
    });
    box.requestFocus();
    rule.waitForIdle();
    rule.host().keyDown(Key::Unknown, {}, 34);  // the key's platform code (X's for ğ on a Turkish layout)
    rule.host().textInput("ğ");
    rule.host().textInput("@");
    CHECK(events->size() == 3);
    if (events->size() == 3) {
        CHECK((*events)[0].type == KeyEventType::KeyDown && (*events)[0].nativeKeyCode == 34);
        CHECK((*events)[1].type == KeyEventType::Unknown && (*events)[1].text == "ğ" && (*events)[1].utf16CodePoint == 0x11F);
        CHECK((*events)[2].text == "@" && (*events)[2].utf16CodePoint == '@' && (*events)[2].key == Key::Unknown);
    }
    events->clear();
    field.requestFocus();
    rule.waitForIdle();
    rule.host().textInput("şı");
    rule.waitForIdle();
    CHECK(text.get() == "şı" && events->empty());
}

TEST(arrow_keys_move_focus_to_the_nearest_one_that_way) {
    KompozTestRule rule([] {
        Column([] {
            for (int row = 0; row < 3; ++row)
                Row([=] {
                    for (int col = 0; col < 3; ++col)
                        Box(Modifier().size(50).padding(5).clickable([] {}).testTag(std::format("{}{}", row, col)));
                });
        });
    });
    auto at = [&](const char* tag) { return rule.host().focusedNode() == rule.onNodeWithTag(tag).node(); };
    rule.host().keyDown(Key::Tab);
    CHECK(at("00"));
    rule.host().keyDown(Key::Right);
    rule.host().keyDown(Key::Down);
    CHECK(at("11"));
    rule.host().keyDown(Key::Down);
    rule.host().keyDown(Key::Left);
    CHECK(at("20"));
    CHECK(!rule.host().keyDown(Key::Left) && at("20"));  // nothing further that way
    rule.host().keyDown(Key::Up);
    CHECK(at("10"));
}

TEST(focus_groups_keep_arrow_keys_inside_first) {
    // a1 and a2 in a 240 x 340 box (a group or not); b, d and c around it.
    auto button = [](float x, float y, const char* tag) {  // 40 dp, its top left at (x, y)
        Box(Modifier().padding(x, y, 0, 0), [=] { Box(Modifier().size(40).clickable([] {}).testTag(tag)); });
    };
    auto screen = [button](bool grouped) {
        return [grouped, button] {
            Box(Modifier().size(400, 600), [=] {
                Box(grouped ? Modifier().size(240, 340).focusGroup() : Modifier().size(240, 340), [=] {
                    button(0, 0, "a1");
                    button(200, 150, "a2");
                });
                button(100, 0, "b");
                button(150, 300, "d");
                button(0, 500, "c");
            });
        };
    };
    {
        KompozTestRule rule(screen(false));  // no group: the nearest of all
        auto at = [&](const char* tag) { return rule.host().focusedNode() == rule.onNodeWithTag(tag).node(); };
        rule.host().keyDown(Key::Tab);
        rule.host().keyDown(Key::Right);
        CHECK(at("b"));
        rule.host().keyDown(Key::Tab, {.shift = true});  // a2
        rule.host().keyDown(Key::Left);
        CHECK(at("d"));
        rule.host().keyDown(Key::Tab);  // c
        rule.host().keyDown(Key::Up);
        CHECK(at("d"));
    }
    KompozTestRule rule(screen(true));
    auto at = [&](const char* tag) { return rule.host().focusedNode() == rule.onNodeWithTag(tag).node(); };
    rule.host().keyDown(Key::Tab);
    rule.host().keyDown(Key::Right);
    CHECK(at("a2"));  // inside the group first, though b is nearer
    CHECK(!rule.host().keyDown(Key::Right) && at("a2"));  // nothing that way, in it or around it
    rule.host().keyDown(Key::Left);
    CHECK(at("a1"));  // not d
    rule.host().keyDown(Key::Tab);  // a2
    rule.host().keyDown(Key::Down);
    CHECK(at("d"));  // nothing below it in the group: out of it
    rule.host().keyDown(Key::Tab);  // Tab still goes in order: d, c
    CHECK(at("c"));
    // From outside, the group is one target (nearer than d), entered at its nearest: a2.
    rule.host().keyDown(Key::Up);
    CHECK(at("a2"));
}

TEST(arrow_keys_find_focusables_where_an_offset_put_them) {
    KompozTestRule rule([] {
        Box(Modifier().size(400, 400), [] {
            Box(Modifier().size(40).clickable([] {}).testTag("a"));
            Box(Modifier().offset(200, 0).size(40).clickable([] {}).testTag("b"));   // moved right
            Box(Modifier().offset(0, 150).size(40).clickable([] {}).testTag("c"));   // and down
        });
    });
    auto at = [&](const char* tag) { return rule.host().focusedNode() == rule.onNodeWithTag(tag).node(); };
    rule.host().keyDown(Key::Tab);
    rule.host().keyDown(Key::Right);
    CHECK(at("b"));  // where it is drawn and tapped, not where the node would be without the offset
    rule.host().keyDown(Key::Left);
    rule.host().keyDown(Key::Down);
    CHECK(at("c"));
    // Focused, it is scrolled into view where it is.
    ScrollState scroll;
    KompozTestRule list([&] {
        Column(Modifier().size(200, 200).verticalScroll(scroll), [] {
            Box(Modifier().size(40).clickable([] {}));
            Box(Modifier().offset(0, 400).size(40).clickable([] {}));  // drawn at 440, below the view
            Box(Modifier().size(40, 1000));
        });
    });
    list.host().keyDown(Key::Tab);
    list.host().keyDown(Key::Tab);
    list.waitForIdle();
    CHECK(scroll.value() >= 280 - 0.5f);  // its bottom (480) at the view's (200)
}

TEST(nested_focus_groups_count_as_their_outermost_from_outside) {
    // G holds e and the group H (holding h1) at its bottom right; c is under it all.
    auto button = [](float x, float y, const char* tag) {
        Box(Modifier().padding(x, y, 0, 0), [=] { Box(Modifier().size(40).clickable([] {}).testTag(tag)); });
    };
    KompozTestRule rule([&] {
        Box(Modifier().size(400, 600), [=] {
            Box(Modifier().size(400, 340).focusGroup(), [=] {
                Box(Modifier().padding(300, 240, 0, 0), [=] { Box(Modifier().size(100).focusGroup(), [=] { button(60, 0, "h1"); }); });
                button(310, 300, "e");
            });
            button(330, 500, "c");
        });
    });
    auto at = [&](const char* tag) { return rule.host().focusedNode() == rule.onNodeWithTag(tag).node(); };
    for (int i = 0; i < 3; ++i) rule.host().keyDown(Key::Tab);  // h1, e, c
    CHECK(at("c"));
    // Up: G is the target (not H, though H is right above), entered at its nearest: e.
    rule.host().keyDown(Key::Up);
    CHECK(at("e"));
}

TEST(focus_properties_skip_and_redirect_the_focus) {
    FocusRequester first, last, field;
    KompozTestRule rule([&] {
        Column([=, &field, &first, &last] {
            Row([=, &first, &last] {
                Box(Modifier().size(50).clickable([] {}).focusRequester(first)
                        .focusProperties({.next = last, .right = FocusRequester::cancel()}).testTag("bir"));
                Box(Modifier().size(50).clickable([] {}).focusProperties({.canFocus = false}).testTag("iki"));
                Box(Modifier().size(50).clickable([] {}).testTag("üç"));
            });
            TextField("", [](std::string) {}, Modifier().focusRequester(field).focusProperties({.canFocus = false}).testTag("alan"),
                      singleLine = true);
            Box(Modifier().size(50).clickable([] {}).focusRequester(last).focusProperties({.previous = first, .down = field}).testTag("son"));
            // A target's properties are its own: the clickable inside one that can't be focused still can.
            Box(Modifier().size(80).clickable([] {}).focusProperties({.canFocus = false}).testTag("dış"),
                [] { Box(Modifier().size(40).clickable([] {}).testTag("iç")); });
        });
    });
    auto at = [&](const char* tag) { return rule.host().focusedNode() == rule.onNodeWithTag(tag).node(); };
    rule.host().keyDown(Key::Tab);
    CHECK(at("bir"));
    CHECK(!rule.host().keyDown(Key::Right) && at("bir"));  // cancel(): it stays (the nearest that way would be "üç")
    rule.host().keyDown(Key::Tab);  // next: straight to "son", past "üç"
    CHECK(at("son"));
    rule.host().keyDown(Key::Tab, {.shift = true});  // previous: back to "bir"
    CHECK(at("bir"));
    rule.host().keyDown(Key::Down);  // no say for Down: the nearest below that can take it (past the field)
    CHECK(at("son"));
    rule.host().moveFocus(FocusDirection::Down);  // to one that can't take it: the usual way instead
    CHECK(at("iç"));  // a target's properties are its own: the clickable inside "dış" can take it
    rule.host().keyDown(Key::Up);
    rule.host().keyDown(Key::Up);
    CHECK(at("bir"));
    rule.host().moveFocus(FocusDirection::Right);  // cancelled
    rule.host().keyDown(Key::Down);
    CHECK(at("son"));
    // Can't be focused: not by a tap, nor a requester.
    rule.onNodeWithTag("alan").performClick();
    field.requestFocus();
    rule.waitForIdle();
    CHECK(at("son"));
}

TEST(rtl_layout_mirrors_rows_alignment_padding_and_offset) {
    auto rtl = mutableStateOf(true);
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [&] {
            Column(Modifier().width(200), [=] {
                Row([=] {
                    Box(Modifier().size(10).testTag("a"));
                    Box(Modifier().size(20).testTag("b"));
                    Box(Modifier().size(30).testTag("c"));
                });
                Box(Modifier().fillMaxWidth().height(20), Alignment::TopStart, [=] { Box(Modifier().size(20).testTag("başta")); });
                Row(Modifier().fillMaxWidth(), horizontalArrangement = Arrangement::End, [=] { Box(Modifier().size(20).testTag("sonda")); });
                Box(Modifier().fillMaxWidth().padding(16, 0, 4, 0), [=] { Box(Modifier().fillMaxWidth().height(10).testTag("dolgu")); });
                Box(Modifier().fillMaxWidth().absolutePadding(16, 0, 4, 0), [=] { Box(Modifier().fillMaxWidth().height(10).testTag("mutlak dolgu")); });
                Box(Modifier().size(20).offset(10, 0), [=] { Box(Modifier().fillMaxSize().testTag("kayık")); });
                Box(Modifier().size(20).absoluteOffset(10, 0), [=] { Box(Modifier().fillMaxSize().testTag("mutlak kayık")); });
                KompozitionLocalProvider({LocalLayoutDirection.provides(LayoutDirection::Ltr)}, [&] {
                    Row(Modifier().fillMaxWidth(), [=] { Box(Modifier().size(10).testTag("içte soldan")); });
                });
            });
        });
    });
    auto x = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds().x; };
    // Right to left: the row starts at the right (and the column puts it there), Start is the right.
    CHECK(near(x("a"), 190) && near(x("b"), 170) && near(x("c"), 140));
    CHECK(near(x("başta"), 180) && near(x("sonda"), 0));
    CHECK(near(x("dolgu"), 4) && near(rule.onNodeWithTag("dolgu").bounds().width, 180));  // 16 at the start: the right
    CHECK(near(x("mutlak dolgu"), 16));
    CHECK(near(x("kayık"), 170) && near(x("mutlak kayık"), 190));  // offset towards the end: left
    CHECK(near(x("içte soldan"), 0));  // a left-to-right part inside
    rtl.set(false);
    rule.waitForIdle();
    CHECK(near(x("a"), 0) && near(x("b"), 10) && near(x("c"), 30));
    CHECK(near(x("başta"), 0) && near(x("sonda"), 180) && near(x("dolgu"), 16) && near(x("mutlak dolgu"), 16));
    CHECK(near(x("kayık"), 10) && near(x("mutlak kayık"), 10));
}

TEST(rtl_horizontal_scrolling_starts_at_the_right_and_follows_the_finger) {
    ScrollState scroll, down;
    LazyListState list;
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(LayoutDirection::Rtl)}, [&] {
            Column([=, &down, &list, &scroll] {
                Row(Modifier().width(200).height(40).horizontalScroll(scroll).testTag("kaydır"), [=] {
                    for (int i = 0; i < 10; ++i) Box(Modifier().size(50, 40).clickable([] {}).testTag(std::format("k{}", i)));
                });
                LazyRow(Modifier().width(200).height(40).testTag("liste"), state = list, [] {
                    items(20, [](int i) { Box(Modifier().size(50, 40).testTag(std::format("l{}", i))); });
                });
                Column(Modifier().size(100, 100).verticalScroll(down).testTag("dikey"), [] {
                    for (int i = 0; i < 5; ++i) Box(Modifier().size(100, 50));
                });
            });
        });
    }, {200, 400});
    Rect area = rule.onNodeWithTag("kaydır").bounds(), lazy = rule.onNodeWithTag("liste").bounds();
    CHECK(near(rule.onNodeWithTag("k0").bounds().right(), area.right()) && near(rule.onNodeWithTag("k1").bounds().right(), area.right() - 50));
    CHECK(near(rule.onNodeWithTag("l0").bounds().right(), lazy.right()));
    // The finger to the right goes on (the content follows it), to the left back.
    rule.swipe({area.x + 30, area.y + 20}, {area.x + 130, area.y + 20});
    rule.waitForIdle();
    CHECK(scroll.value() > 60 && rule.onNodeWithTag("k0").bounds().x > area.right() - 50);
    rule.swipe({lazy.x + 30, lazy.y + 20}, {lazy.x + 130, lazy.y + 20});
    rule.waitForIdle();
    CHECK(list.firstVisibleItemIndex() >= 1);
    Rect column = rule.onNodeWithTag("dikey").bounds();  // up and down don't mirror
    rule.swipe({column.x + 50, column.y + 90}, {column.x + 50, column.y + 10});
    rule.waitForIdle();
    CHECK(down.value() > 30);
    float went = scroll.value();
    rule.swipe({area.x + 130, area.y + 20}, {area.x + 60, area.y + 20});
    rule.waitForIdle();
    CHECK(scroll.value() < went);
    // Brought into view by keyboard focus: the sixth (off at the left) scrolls in.
    scroll.scrollTo(0);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("k0").bounds().right(), area.right()));
    for (int i = 0; i < 6; ++i) rule.host().keyDown(Key::Tab);
    rule.waitForIdle();
    Rect sixth = rule.onNodeWithTag("k5").bounds();
    CHECK(rule.host().focusedNode() == rule.onNodeWithTag("k5").node() && sixth.x >= area.x - 0.5f && sixth.right() <= area.right() + 0.5f);
}

TEST(rtl_pager_turns_with_the_finger_the_other_way) {
    PagerState state(0, [] { return 5; });
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(LayoutDirection::Rtl)}, [&] {
            HorizontalPager(state, Modifier().fillMaxWidth().height(200).testTag("sayfalar"),
                            [](int page) { Box(Modifier().fillMaxSize().testTag(std::format("s{}", page))); });
        });
    }, {300, 400});
    Rect area = rule.onNodeWithTag("sayfalar").bounds();
    rule.swipe({area.x + 40, 100}, {area.x + 200, 100}, 6);  // a quick swipe to the right: the next page
    rule.waitForIdle();
    CHECK(state.currentPage() == 1 && near(rule.onNodeWithTag("s1").bounds().x, area.x));
    rule.swipe({area.x + 260, 100}, {area.x + 100, 100}, 6);  // to the left: back
    rule.waitForIdle();
    CHECK(state.currentPage() == 0);
}

TEST(rtl_keeps_unplaced_children_and_the_insets_where_they_are) {
    auto tick = mutableStateOf(0);
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(LayoutDirection::Rtl)}, [&] {
            Column(Modifier().fillMaxSize(), [=] {
                tick.get();  // a recomposition: measured and placed again
                Layout(Modifier().size(100, 50).testTag("düzen"),
                       [] {
                           Box(Modifier().size(20).testTag("yerleşen"));
                           Box(Modifier().size(30).testTag("bekleyen"));
                       },
                       [](const std::vector<Measurable>& children, const Constraints& c) {
                           children[0].measure(c.loosen()).place(0, 0);
                           children[1].measure(c.loosen());  // measured, never placed
                           return Size{100, 50};
                       });
                // The window's left and right stay the screen's.
                Box(Modifier().fillMaxWidth().windowInsetsPadding(WindowInsets::systemBars()),
                    [] { Box(Modifier().fillMaxWidth().height(10).testTag("içeride")); });
            });
        });
    }, {300, 600});
    rule.host().setSystemInsets({.navigationBars = {40, 0, 0, 0}});
    rule.waitForIdle();
    float waiting = rule.onNodeWithTag("bekleyen").bounds().x;
    float layoutX = rule.onNodeWithTag("düzen").bounds().x;
    CHECK(near(layoutX, 200) && near(rule.onNodeWithTag("yerleşen").bounds().x, layoutX + 80));
    for (int i = 0; i < 3; ++i) {  // laid out again and again: what wasn't placed doesn't flip
        tick.set(tick.peek() + 1);
        rule.waitForIdle();
        CHECK(near(rule.onNodeWithTag("bekleyen").bounds().x, waiting));
    }
    CHECK(near(rule.onNodeWithTag("içeride").bounds().x, 40));  // the left inset, at the left
}

TEST(rtl_drawer_and_swipe_to_dismiss_follow_the_mirror) {
    DrawerState* drawer = nullptr;
    std::optional<SwipeToDismissBoxState> swipe;
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(LayoutDirection::Rtl)}, [&] {
            auto& state = remember([] { return DrawerState(); });
            drawer = &state;
            ModalNavigationDrawer([] { ModalDrawerSheet(Modifier().testTag("sheet"), [] { Text("Gelen kutusu"); }); }, state, [=, &swipe] {
                auto s = rememberSwipeToDismissBoxState();
                swipe = s;
                Column(Modifier().padding(0, 300, 0, 0), [=] {
                    SwipeToDismissBox(s, [] { Box(Modifier().fillMaxSize()); }, [] { Box(Modifier().fillMaxWidth().height(60).testTag("satır")); });
                });
            });
        });
    }, {400, 800});
    rule.swipe({380, 100}, {100, 100}, 12);  // the drawer is at the right: dragged open to the left
    rule.waitForIdle();
    Rect sheet = rule.onNodeWithTag("sheet").bounds();
    CHECK(drawer->isOpen() && near(sheet.right(), 400) && near(sheet.x, 40));  // 400 wide: a 344 + 16 sheet at the right
    rule.swipe({100, 100}, {380, 100}, 12);  // and shut to the right
    rule.waitForIdle();
    CHECK(!drawer->isOpen());
    // Swiped to the left in a right-to-left layout: from the start to the end.
    rule.swipe({300, 330}, {40, 330}, 20);
    rule.waitForIdle();
    CHECK(swipe->currentValue() == SwipeToDismissBoxValue::StartToEnd && rule.onNodeWithTag("satır").bounds().right() <= 1);
}

TEST(rtl_nested_horizontal_scrolls_hand_over_the_right_way) {
    ScrollState outer;
    LazyListState inner;
    PagerState pages(0, [] { return 3; });
    LazyListState onPage;
    enum class Spot { Start, End };
    std::optional<AnchoredDraggableState<Spot>> knob;
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(LayoutDirection::Rtl)}, [&] {
            Column([=, &inner, &knob, &onPage, &outer, &pages] {
                // A lazy row inside a horizontal scroll: what the row can't take goes on to the scroll.
                Row(Modifier().width(200).height(40).horizontalScroll(outer), [=, &inner] {
                    LazyRow(Modifier().width(200).height(40).testTag("iç"), state = inner,
                            [] { items(3, [](int) { Box(Modifier().size(100, 40)); }); });
                    Box(Modifier().size(300, 40));
                });
                // A lazy row on a page: past its end, the drag moves the page.
                HorizontalPager(pages, Modifier().width(200).height(60), [=, &onPage](int page) {
                    if (page == 0)
                        LazyRow(Modifier().fillMaxSize().testTag("sayfadaki"), state = onPage,
                                [] { items(3, [](int) { Box(Modifier().size(100, 60)); }); });
                });
                // anchoredDraggable keeps to the screen: the finger to the right is towards the end.
                auto s = rememberAnchoredDraggableState(Spot::Start);
                knob = s;
                Box(Modifier().width(256).height(56).onSizeChanged([s](Size) {
                    s.updateAnchors({{Spot::Start, 0}, {Spot::End, 200}});
                }), [=] {
                    Box(Modifier().absoluteOffset([s] { return Offset{s.requireOffset(), 0}; }).anchoredDraggable(s, Orientation::Horizontal).size(56),
                        [] { Box(Modifier().fillMaxSize().testTag("tutamak")); });
                });
            });
        });
    }, {200, 600});
    Rect r = rule.onNodeWithTag("iç").bounds();
    rule.swipe({r.x + 10, r.y + 20}, {r.x + 190, r.y + 20}, 20);  // to the right: on, past the row's end into the scroll
    rule.waitForIdle();
    CHECK(inner.firstVisibleItemIndex() == 1 && outer.value() > 30);
    onPage.scrollToItem(2);  // at its end
    rule.waitForIdle();
    Rect p = rule.onNodeWithTag("sayfadaki").bounds();
    rule.swipe({p.x + 10, p.y + 30}, {p.x + 190, p.y + 30}, 9);  // on, past half a page: the page turns
    rule.waitForIdle();
    CHECK(pages.currentPage() == 1);
    Rect k = rule.onNodeWithTag("tutamak").bounds();
    rule.swipe({k.x + 28, k.y + 28}, {k.x + 178, k.y + 28}, 12);
    rule.waitForIdle();
    CHECK(knob->currentValue() == Spot::End);
}

TEST(rtl_mirrors_arrows_switches_and_sliders) {
    auto rtl = mutableStateOf(true);
    auto value = mutableStateOf(0.f);
    auto range = mutableStateOf(std::pair(20.f, 80.f));
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [&] {
            Column(Modifier().width(220), [=] {
                Row([=] {
                    Icon(Icons::AutoMirrored::Filled::ArrowBack, "Geri");
                    Icon(Icons::Filled::Star, "Yıldız");
                });
                Switch(true, [](bool) {}, Modifier().testTag("açık"));
                Switch(false, [](bool) {}, Modifier().testTag("kapalı"));
                Slider(value.get(), [value](float v) { value.set(v); }, Modifier().width(220).testTag("kaydırıcı"),
                       valueFrom = 0, valueTo = 100);
                RangeSlider(range.get(), [range](std::pair<float, float> v) { range.set(v); }, Modifier().width(220).testTag("aralık"),
                            valueFrom = 0, valueTo = 100);
            });
        });
    });
    // The arrow is drawn mirrored (about its middle); a star is a star. The arrow that mirrors is a
    // vector of its own, as Compose's Icons.AutoMirrored are.
    ImageVector back = Icons::AutoMirrored::Filled::ArrowBack;
    CHECK(back.autoMirror() && !Icons::Filled::ArrowBack.autoMirror() && back.root() == Icons::Filled::ArrowBack.root() &&
          back.name() == "AutoMirrored.Filled.ArrowBack" && Icons::Filled::ArrowBack.name() == "Filled.ArrowBack" && Icons::Filled::Star.name() == "Filled.Star");
    auto mirroredAt = [&](const testing::RecordingCanvas& c) {  // the left edges of what is drawn mirrored
        std::vector<float> at;
        for (const Matrix& m : c.transforms)
            if (near(m.values[Matrix::ScaleX], -1, 0.001f)) at.push_back(m.map(Offset{0, 0}).x / 2);
        return at;
    };
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.vectors.size() == 2 && canvas.vectors[0] == back.id() && canvas.vectors[1] == Icons::Filled::Star.id());
    CHECK(mirroredAt(canvas).size() == 1 && canvas.vectorBounds.size() == 2 && near(mirroredAt(canvas)[0], canvas.vectorBounds[0].center().x, 0.01f));
    // A switch that is on has its thumb at the end: the left.
    auto thumbX = [&](const char* tag) {  // the last square drawn inside it
        Rect b = rule.onNodeWithTag(tag).bounds();
        float x = -1;
        for (const Rect& r : canvas.rects)
            if (near(r.width, r.height) && r.width < 30 && r.x >= b.x && r.right() <= b.right() && r.y >= b.y && r.bottom() <= b.bottom()) x = r.center().x - b.x;
        return x;
    };
    CHECK(thumbX("açık") > 0 && thumbX("açık") < 26 && thumbX("kapalı") > 26);
    // The slider's track starts at the right: a tap a quarter in from the right is 25.
    Rect slider = rule.onNodeWithTag("kaydırıcı").bounds();
    tap(rule, {slider.right() - 10 - 50, slider.y + 22});
    rule.waitForIdle();
    CHECK(near(value.peek(), 25));
    testing::RecordingCanvas slid;
    rule.host().draw(slid);
    bool activeAtRight = std::ranges::any_of(slid.rects, [&](const Rect& r) {
        return near(r.height, 4) && near(r.right(), slider.right() - 10) && near(r.width, 50);
    });
    CHECK(activeAtRight);
    // The range's start thumb is at the right: a tap near it moves it; together, a drag to the right picks it.
    Rect r = rule.onNodeWithTag("aralık").bounds();
    tap(rule, {r.right() - 10 - 2 * 10, r.y + 22});
    rule.waitForIdle();
    CHECK(near(range.peek().first, 10) && near(range.peek().second, 80));
    testing::RecordingCanvas ranged;  // the active part between 80 (left) and 10 (right)
    rule.host().draw(ranged);
    bool between = std::ranges::any_of(ranged.rects, [&](const Rect& a) {
        return near(a.height, 4) && near(a.x, r.right() - 10 - 160) && near(a.width, 140);
    });
    CHECK(between);
    range.set({50, 50});
    rule.waitForIdle();
    rule.swipe({r.right() - 10 - 100, r.y + 22}, {r.right() - 10 - 40, r.y + 22});
    rule.waitForIdle();
    CHECK(near(range.peek().first, 20) && near(range.peek().second, 50));
    // Left to right again: the arrow as it is.
    rtl.set(false);
    rule.waitForIdle();
    testing::RecordingCanvas ltr;
    rule.host().draw(ltr);
    CHECK(!ltr.vectors.empty() && ltr.vectors[0] == back.id() && mirroredAt(ltr).empty());
}

TEST(rtl_tab_rows_keep_their_indicators_under_the_selected_tab) {
    auto selected = mutableStateOf(0);
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(LayoutDirection::Rtl)}, [&] {
            Column([=] {
                PrimaryTabRow(selected.get(), Modifier().testTag("sekmeler"), [&] {
                    for (int i = 0; i < 3; ++i)
                        Tab(selected.get() == i, [selected, i] { selected.set(i); }, [i] { Text(std::format("S{}", i)); }, {},
                            Modifier().testTag(std::format("s{}", i)));
                });
                PrimaryScrollableTabRow(selected.get(), Modifier(), [&] {
                    for (int i = 0; i < 12; ++i)
                        Tab(selected.get() == i, [selected, i] { selected.set(i); }, [i] { Text(std::format("Şehir {}", i)); }, {},
                            Modifier().testTag(std::format("k{}", i)));
                });
            });
        });
    }, {300, 600});
    auto indicators = [&] {  // the 3 dp tall rounded bars
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        std::vector<Rect> out;
        for (const Rect& r : canvas.rects)
            if (near(r.height, 3)) out.push_back(r);
        return out;
    };
    auto centered = [](const Rect& bar, const Rect& tab) { return near(bar.center().x, tab.center().x, 1); };
    auto bars = indicators();
    CHECK(bars.size() == 2 && centered(bars[0], rule.onNodeWithTag("s0").bounds()));
    CHECK(rule.onNodeWithTag("s0").bounds().x > 150);  // the first tab at the right
    selected.set(2);
    rule.waitForIdle();
    bars = indicators();
    CHECK(bars.size() == 2 && centered(bars[0], rule.onNodeWithTag("s2").bounds()) && centered(bars[1], rule.onNodeWithTag("k2").bounds()));
    selected.set(7);  // a scrollable row brings the tab into the middle
    rule.waitForIdle();
    Rect k7 = rule.onNodeWithTag("k7").bounds();
    bars = indicators();
    CHECK(near(k7.center().x, 150, 2) && bars.size() == 1 && centered(bars[0], k7));  // (the first row has no tab 7)
}

TEST(circular_progress_keeps_a_gap_to_its_track_and_turns_in_six_seconds) {
    auto spinning = mutableStateOf(false);
    Color primary, track;
    KompozTestRule rule([&] {
        primary = colorScheme().primary;
        track = colorScheme().secondaryContainer;
        Column([=] {
            CircularProgressIndicator(0.25f);
            if (spinning.get()) CircularProgressIndicator();
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    // Compose 1.4's: from 12 o'clock a quarter, then a gap (4 dp and the round caps: 8 dp of a 40 dp
    // circle, 22.9°), the track round to the gap before the start.
    float gap = 8 / (3.14159265f * 40) * 360;
    CHECK(canvas.arcs.size() == 2);
    if (canvas.arcs.size() == 2) {
        CHECK(canvas.arcs[0].color == track && near(canvas.arcs[0].start, -90 + 90 + gap, 0.1f) && near(canvas.arcs[0].sweep, 270 - 2 * gap, 0.1f));
        CHECK(canvas.arcs[1].color == primary && near(canvas.arcs[1].start, -90, 0.1f) && near(canvas.arcs[1].sweep, 90, 0.1f));
    }
    // Indeterminate: no track; its arc 10% long at the start, grown to 87% by 3 s; turned 1080° in
    // 6 s with 90° more in 300 ms every 1.5 s.
    spinning.set(true);
    rule.advanceFrame();  // (an endless animation: never idle)
    auto arc = [&] {
        testing::RecordingCanvas c;
        rule.host().draw(c);
        return c.arcs.back();
    };
    auto first = arc();
    CHECK(first.color == primary && near(first.sweep, 36, 3));
    rule.advanceTimeBy(1600);  // past the first jump
    auto later = arc();
    float turned = later.start - first.start;
    CHECK(turned > 1600.f / 6000 * 1080 + 80 && turned < 1600.f / 6000 * 1080 + 120 && later.sweep > first.sweep);
}

TEST(switch_colors_and_press_as_compose_1_4) {
    ColorScheme cs;
    auto on = mutableStateOf(false);
    KompozTestRule rule([&] {
        cs = colorScheme();
        Column([=] {
            Switch(on.get(), [on](bool v) { on.set(v); }, Modifier().testTag("anahtar"));
            Switch(true, nullptr, Modifier(), enabled = false);
            Switch(false, nullptr, Modifier(), enabled = false);
        });
    });
    auto shapes = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        std::vector<std::pair<Rect, Color>> out;
        for (size_t i = 0; i < canvas.rects.size(); ++i) out.push_back({canvas.rects[i], canvas.rectColors[i]});
        return out;
    };
    auto faded = [&](Color c, float a) { return c.copy(a).compositeOver(cs.surface); };  // (SwitchDefaults': over the surface)
    auto has = [](const std::vector<std::pair<Rect, Color>>& all, float w, Color c) {
        return std::any_of(all.begin(), all.end(), [&](const auto& p) { return near(p.first.width, w) && p.second == c; });
    };
    auto off = shapes();
    // Off: a surfaceContainerHighest track, a 16 dp outline thumb; disabled, faded over the surface.
    CHECK(has(off, 52, cs.surfaceContainerHighest) && has(off, 16, cs.outline));
    CHECK(has(off, 52, faded(cs.onSurface, 0.12f)) && has(off, 24, cs.surface) && has(off, 52, faded(cs.surfaceContainerHighest, 0.12f)) &&
          has(off, 16, faded(cs.onSurface, 0.38f)));
    // Pressed: 28 dp at once.
    Offset at = rule.onNodeWithTag("anahtar").bounds().center();
    rule.host().pointerDown(at);
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(has(shapes(), 28, cs.outline));
    rule.host().pointerUp(at);
    rule.waitForIdle();
    CHECK(has(shapes(), 24, cs.onPrimary) && has(shapes(), 52, cs.primary));
}

TEST(rtl_linear_progress_fills_from_the_right) {
    auto spinning = mutableStateOf(false);
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(LayoutDirection::Rtl)}, [&] {
            Column(Modifier().width(200), [=] {
                LinearProgressIndicator(0.25f, Modifier().fillMaxWidth());
                if (spinning.get()) LinearProgressIndicator(Modifier().fillMaxWidth());
            });
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    // Compose 1.4's: the track from 29% (past a 4 dp gap and the round caps), a quarter at the right,
    // the stop at the left end.
    CHECK(canvas.rects.size() == 3 && sameRect(canvas.rects[0], {0, 0, 144, 4}) && sameRect(canvas.rects[1], {148, 0, 52, 4}) &&
          sameRect(canvas.rects[2], {0, 0, 4, 4}));
    Color primary = canvas.rectColors[1];
    spinning.set(true);
    rule.advanceTimeBy(500);  // line 1's head on its way from the right, its tail just off
    testing::RecordingCanvas moving;
    rule.host().draw(moving);
    bool line = false;
    for (size_t i = 0; i < moving.rects.size(); ++i)
        line = line || (moving.rects[i].y >= 3.5f && moving.rectColors[i] == primary && moving.rects[i].right() > 190 && moving.rects[i].x > 100);
    CHECK(line);
}

TEST(rtl_from_the_host_and_menus_under_the_anchors_end) {
    auto open = mutableStateOf(false);
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize(), [=] {
            Row([=] {
                Box(Modifier().size(20).testTag("ilk"));
                Box(Modifier().size(20));
            });
            Box(Modifier().fillMaxWidth(), Alignment::Center, [=] {
                Box(Modifier().size(100, 40).testTag("çapa"), [=] {
                    DropdownMenu(open.get(), [open] { open.set(false); }, Modifier().testTag("menü"), [=] {
                        DropdownMenuItem([] { Text("Kısa"); }, [] {});
                    });
                });
            });
        });
    }, {400, 800});
    CHECK(near(rule.onNodeWithTag("ilk").bounds().x, 0));
    rule.host().setLayoutDirection(LayoutDirection::Rtl);  // the system's language is written right to left
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("ilk").bounds().right(), 400));
    open.set(true);
    rule.waitForIdle();
    Rect anchor = rule.onNodeWithTag("çapa").bounds(), menu = rule.onNodeWithTag("menü").bounds();
    CHECK(near(anchor.right(), 250) && menu.width > 100 && near(menu.right(), anchor.right(), 1));  // its end under the anchor's
    CHECK(isRtlLanguage("ar") && isRtlLanguage("ar-EG") && isRtlLanguage("he_IL") && isRtlLanguage("FA") && isRtlLanguage("ur-PK") &&
          isRtlLanguage("iw"));
    CHECK(!isRtlLanguage("tr-TR") && !isRtlLanguage("en") && !isRtlLanguage("") && !isRtlLanguage("arn"));
}

TEST(lazy_grid_state_goes_by_item_and_tells_rows_and_columns) {
    std::optional<LazyGridState> state, sideways;
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] {
        auto s = rememberLazyGridState(10);  // opens at item 10's row
        state = s;
        scope = rememberCoroutineScope();
        Column([=, &sideways, &state] {
            LazyVerticalGrid(GridCells::Fixed(3), Modifier().size(300, 400), kompoz::state = s, verticalArrangement = Arrangement::spacedBy(10), horizontalArrangement = Arrangement::spacedBy(6),
                             [] {
                                 item([] { Box(Modifier().fillMaxWidth().height(50)); }, LazyGridScope::FullLine);  // item 0: a row of its own
                                 items(60, [](int i) { Box(Modifier().fillMaxWidth().height(i % 2 ? 80 : 60)); });   // items 1..60
                             });
            auto h = rememberLazyGridState();
            sideways = h;
            LazyHorizontalGrid(GridCells::Fixed(2), Modifier().size(300, 200), kompoz::state = h,
                               [] { items(20, [](int) { Box(Modifier().width(70).fillMaxHeight()); }); });
        });
    }, {400, 800});
    // Rows: [0], [1 2 3], [4 5 6] ... item 10 starts the fifth.
    CHECK(state->firstVisibleItemIndex() == 10 && near(state->firstVisibleItemScrollOffset(), 0));
    auto opened = state->layoutInfo().visibleItemsInfo;  // laid out from there, not just said so
    CHECK(!opened.empty() && opened[0].index == 10);
    state->scrollToItem(20);  // in the row [19 20 21]: the row's first is the first visible
    rule.waitForIdle();
    CHECK(state->firstVisibleItemIndex() == 19);
    LazyGridLayoutInfo info = state->layoutInfo();
    CHECK(info.totalItemsCount == 61 && info.maxSpan == 3 && info.orientation == Orientation::Vertical && near(info.mainAxisItemSpacing, 10));
    CHECK(info.visibleItemsInfo.size() >= 6 && info.visibleItemsInfo[0].index == 19);
    if (info.visibleItemsInfo.size() >= 3) {
        // Cells 96 wide (300 less two gaps of 6, by three); their own heights.
        const auto& a = info.visibleItemsInfo[0];
        const auto& b = info.visibleItemsInfo[1];
        const auto& c = info.visibleItemsInfo[2];
        CHECK(a.row == 7 && a.column == 0 && b.column == 1 && c.column == 2 && b.row == 7);
        CHECK(near(a.offset.x, 0) && near(b.offset.x, 102) && near(c.offset.x, 204) && near(a.offset.y, 0) && near(b.offset.y, 0));
        CHECK(near(a.size.width, 96) && near(a.size.height, 60) && near(b.size.height, 80));
        CHECK(info.visibleItemsInfo[3].row == 8 && near(info.visibleItemsInfo[3].offset.y, 80 + 10));  // below the row's tallest, past the gap
    }
    LazyGridState s = *state;
    scope->launch([s]() -> Task { co_await s.animateScrollToItem(0); });
    rule.waitForIdle();
    CHECK(state->firstVisibleItemIndex() == 0 && !state->canScrollBackward() && state->canScrollForward());
    info = state->layoutInfo();
    CHECK(!info.visibleItemsInfo.empty() && info.visibleItemsInfo[0].index == 0 && near(info.visibleItemsInfo[0].size.width, 300));
    scope->launch([s]() -> Task { co_await s.animateScrollToItem(30); });  // to item 30's row: [28 29 30]
    rule.waitForIdle();
    CHECK(state->firstVisibleItemIndex() == 28);
    // Sideways: the lines are columns.
    sideways->scrollToItem(7);  // columns [0 1], [2 3], [4 5], [6 7]
    rule.waitForIdle();
    LazyGridLayoutInfo side = sideways->layoutInfo();
    CHECK(sideways->firstVisibleItemIndex() == 6 && side.orientation == Orientation::Horizontal && !side.visibleItemsInfo.empty());
    if (side.visibleItemsInfo.size() >= 2) {
        const auto& first = side.visibleItemsInfo[0];
        const auto& second = side.visibleItemsInfo[1];
        CHECK(first.index == 6 && first.column == 3 && first.row == 0 && second.row == 1 && near(second.offset.y, 100) && near(first.size.width, 70));
    }
}

TEST(text_sizes_in_em_are_shares_of_a_font_size) {
    CHECK(16_sp == TextUnit(16) && !TextUnit(16).isEm() && TextUnit::em(2).isEm() && 1.5_em == TextUnit::em(1.5f));
    CHECK(near(TextUnit::em(1.5f).resolve(20), 30) && near(TextUnit(12).resolve(20), 12));
    KompozTestRule rule([&] {
        Column([=] {
            ProvideTextStyle({.fontSize = 20}, [] {
                Text("büyük", fontSize = 1.5_em);       // of the 20 around it
                Text("aralıklı", letterSpacing = 0.1_em);  // of its own 20
            });
            Text(buildAnnotatedString([](AnnotatedString::Builder& b) {
                     b.append("ana");
                     b.withStyle({.fontSize = 0.5_em}, [&] { b.append("küçük"); });                     // of the text's 20
                     b.withStyle({.fontSize = 30, .letterSpacing = 0.1_em}, [&] { b.append("geniş"); });  // of its own 30
                 }),
                 Modifier(), fontSize = 20);
            Text("satır", fontSize = 10, lineHeight = 1.5_em);
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    auto fontOf = [&](const std::string& t) {
        for (size_t i = 0; i < canvas.texts.size(); ++i)
            if (canvas.texts[i] == t) return canvas.fonts[i];
        return Font{-1};
    };
    CHECK(near(fontOf("büyük").size, 30) && near(fontOf("aralıklı").size, 20) && near(fontOf("aralıklı").letterSpacing, 2, 0.01f));
    CHECK(near(fontOf("ana").size, 20) && near(fontOf("küçük").size, 10) && near(fontOf("geniş").size, 30) && near(fontOf("geniş").letterSpacing, 3, 0.01f));
    CHECK(near(fontOf("satır").lineHeight, 15));
}

TEST(font_feature_settings_reach_the_fonts_text_is_drawn_in) {
    uint16_t tnum = FontFeatures::id("tnum"), smcp = FontFeatures::id("smcp"), frac = FontFeatures::id("frac");
    CHECK(FontFeatures::id("") == 0 && FontFeatures::id("tnum") == tnum && tnum != smcp && tnum > 0);
    CHECK(FontFeatures::settings(FontFeatures::id("smcp, \"liga\" 0")) == "smcp, \"liga\" 0" && FontFeatures::settings(0).empty());
    KompozTestRule rule([&] {
        Column([=, &frac, &smcp, &tnum] {
            Text("123", style = TextStyle{.fontFeatureSettings = "tnum"});
            Text(buildAnnotatedString([](AnnotatedString::Builder& b) {
                b.append("ab");
                b.withStyle({.fontFeatureSettings = "smcp"}, [&] { b.append("cd"); });
            }));
            ProvideTextStyle({.fontFeatureSettings = "frac"}, [] { Text("1/2"); });
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    auto featuresOf = [&](const std::string& t) -> int {
        for (size_t i = 0; i < canvas.texts.size(); ++i)
            if (canvas.texts[i] == t) return canvas.fonts[i].features;
        return -1;
    };
    CHECK(featuresOf("123") == tnum && featuresOf("ab") == 0 && featuresOf("cd") == smcp && featuresOf("1/2") == frac);
}

TEST(line_break_strategies_pick_where_lines_break) {
    // Characters 5 dp wide (size 10): a 30 dp line holds 6, a 60 dp one 12.
    auto lines = [](KompozTestRule& rule) { return rule.drawnTexts(); };
    auto texts = [](std::initializer_list<const char*> l) { return std::vector<std::string>(l.begin(), l.end()); };
    auto strategy = mutableStateOf(LineBreak::Unspecified);
    std::optional<TextLayoutMeasurer> measurer;
    KompozTestRule rule([&] {
        measurer = rememberTextMeasurer();
        Column([=] {
            Text("aaa bb cc ddddd", Modifier().width(30), fontSize = 10, style = TextStyle{.lineBreak = strategy.get()});
            Text("aaa bbb ccc ddd e", Modifier().width(60), fontSize = 10, style = TextStyle{.lineBreak = strategy.get()});
        });
    });
    // Simple (the default): each line as full as it goes, leaving "cc" alone.
    CHECK(lines(rule) == texts({"aaa bb", "cc", "ddddd", "aaa bbb ccc", "ddd e"}));
    strategy.set(LineBreak::Simple);
    rule.waitForIdle();
    CHECK(lines(rule) == texts({"aaa bb", "cc", "ddddd", "aaa bbb ccc", "ddd e"}));
    // Paragraph (HighQuality): the least uneven ends (3² + 1² beats 0² + 4²), the last line free.
    strategy.set(LineBreak::Paragraph);
    rule.waitForIdle();
    CHECK(lines(rule) == texts({"aaa", "bb cc", "ddddd", "aaa bbb ccc", "ddd e"}));
    // Heading (Balanced): as even as it gets without another line, the last one too.
    strategy.set(LineBreak::Heading);
    rule.waitForIdle();
    CHECK(lines(rule) == texts({"aaa", "bb cc", "ddddd", "aaa bbb", "ccc ddd e"}));
    // A word wider than the line: split as before ("aa", "bbbbbb", "bbbb c"), whatever the strategy.
    for (const LineBreak& b : {LineBreak::Heading, LineBreak::Paragraph}) {
        TextLayoutResult r = measurer->measure("aa bbbbbbbbbb c", {.fontSize = 10, .lineBreak = b}, 30);
        CHECK(r.lineCount() == 3 && r.getLineStart(1) == 3 && r.getLineEnd(1) == 9 && r.getLineEnd(2) == 15);
    }
    // The first line's indent counts: 20 dp of 40 leaves room for "aaaa" alone, not "aaaa bb".
    TextLayoutResult indented = measurer->measure("aaaa bb cccc", {.fontSize = 10, .textIndent = {20, 0}, .lineBreak = LineBreak::Paragraph}, 40);
    CHECK(indented.lineCount() == 2 && indented.getLineEnd(0) == 4);
    // The measurer takes it too.
    TextLayoutResult balanced = measurer->measure("aaa bbb ccc ddd e", {.fontSize = 10, .lineBreak = LineBreak::Heading}, 60);
    CHECK(balanced.lineCount() == 2 && balanced.getLineEnd(0) == 7);
    CHECK(LineBreak::Heading.strategy == LineBreak::Strategy::Balanced && LineBreak::Paragraph.strategy == LineBreak::Strategy::HighQuality &&
          LineBreak::Simple.strategy == LineBreak::Strategy::Simple && LineBreak::Unspecified.strategy == LineBreak::Strategy::Unspecified);
}

TEST(provide_text_style_and_text_without_a_direction_follow_the_layout) {
    auto rtl = mutableStateOf(true);
    std::optional<TextLayoutMeasurer> measurer;
    KompozTestRule rule([&] {
        Column([=, &measurer] {
            ProvideTextStyle({.fontSize = 20, .color = Color::hex(0x336699)}, [&] {
                Text("Başlık");
                ProvideTextStyle({.fontWeight = FontWeight::Bold}, [&] { Text("Kalın"); });  // merged: still 20
            });
            Text("Düz");
            KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [&] {
                measurer = rememberTextMeasurer();
                Text("12345", Modifier().width(200).testTag("rakam"));
                Text("Merhaba", Modifier().width(200).testTag("latin"));
                TextField("678", [](std::string) {}, Modifier().testTag("alan"), singleLine = true);
            });
        });
    }, {400, 800});
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    auto at = [&](const std::string& t) {
        for (size_t i = 0; i < canvas.texts.size(); ++i)
            if (canvas.texts[i] == t) return int(i);
        return -1;
    };
    int title = at("Başlık"), bold = at("Kalın"), plain = at("Düz");
    CHECK(title >= 0 && bold >= 0 && plain >= 0);
    if (title >= 0 && bold >= 0 && plain >= 0) {
        CHECK(near(canvas.fonts[size_t(title)].size, 20) && canvas.colors[size_t(title)] == Color::hex(0x336699));
        CHECK(near(canvas.fonts[size_t(bold)].size, 20) && canvas.fonts[size_t(bold)].weight == FontWeight::Bold &&
              canvas.colors[size_t(bold)] == Color::hex(0x336699));
        CHECK(!near(canvas.fonts[size_t(plain)].size, 20) && canvas.colors[size_t(plain)] != Color::hex(0x336699));
    }
    // Digits have no direction: right to left they start at the right; Latin letters keep theirs.
    Rect digits = rule.onNodeWithTag("rakam").bounds(), latin = rule.onNodeWithTag("latin").bounds(), field = rule.onNodeWithTag("alan").bounds();
    int d = at("12345"), l = at("Merhaba"), f = at("678");
    CHECK(d >= 0 && l >= 0 && f >= 0);
    if (d >= 0 && l >= 0 && f >= 0) {
        CHECK(canvas.baselines[size_t(d)].x > digits.x + 100 && near(canvas.baselines[size_t(l)].x, latin.x));
        CHECK(canvas.baselines[size_t(f)].x > field.x + field.width / 2);
    }
    // Two lines in 200 (14 dp: 7 a digit): the shorter first one at the right, as the measurer remembered.
    std::string twoLines = "1234567890 12345678901234567890";
    TextLayoutResult measured = measurer->measure(twoLines, {}, 200);
    CHECK(measured.lineCount() == 2 && measured.getLineLeft(0) > 100);
    rtl.set(false);
    rule.waitForIdle();
    testing::RecordingCanvas ltr;
    rule.host().draw(ltr);
    for (size_t i = 0; i < ltr.texts.size(); ++i)
        if (ltr.texts[i] == "12345") CHECK(near(ltr.baselines[i].x, digits.x));
    CHECK(measurer->measure(twoLines, {}, 200).getLineLeft(0) < 1);
}

TEST(multi_choice_segmented_buttons_toggle_each_and_tell_their_roles) {
    auto walk = mutableStateOf(true), bike = mutableStateOf(false);
    auto period = mutableStateOf(0);
    int carTaps = 0;
    KompozTestRule rule([&] {
        Column([=, &carTaps] {
            MultiChoiceSegmentedButtonRow(Modifier().width(300), [&] {
                SegmentedButton(walk.get(), [walk](bool on) { walk.set(on); }, [] { Text("Yürüyüş"); });
                SegmentedButton(bike.get(), [bike](bool on) { bike.set(on); }, [] { Text("Bisiklet"); });
                SegmentedButton(false, [&](bool) { ++carTaps; }, [] { Text("Araba"); }, Modifier(), {.enabled = false});
            });
            SingleChoiceSegmentedButtonRow(Modifier().width(300).testTag("tekli"), [&] {
                const char* names[] = {"Gün", "Hafta", "Ay"};
                for (int i = 0; i < 3; ++i)
                    SegmentedButton(period.get() == i, [period, i] { period.set(i); }, [&, i] { Text(names[i]); }, Modifier(),
                                    {.icon = i == 2 ? Content([] { Icon(Icons::Filled::Star, "Yıldız"); }) : Content{}});
            });
        });
    });
    rule.onNodeWithText("Bisiklet").performClick();  // each on its own: walking stays on
    CHECK(bike.peek() && walk.peek());
    rule.onNodeWithText("Yürüyüş").performClick();
    CHECK(!walk.peek() && bike.peek());
    rule.onNodeWithText("Araba").performClick();
    CHECK(carTaps == 0);
    rule.onNodeWithText("Ay").performClick();
    CHECK(period.peek() == 2);
    auto tree = rule.host().semanticsTree();
    auto node = [&](const char* word) -> const SemanticsNode* {
        for (const auto& n : tree)
            if (n.label.find(word) != std::string::npos && n.role != SemanticsRole::None) return &n;
        return nullptr;
    };
    const SemanticsNode *bikeNode = node("Bisiklet"), *walkNode = node("Yürüyüş"), *carNode = node("Araba"), *month = node("Ay");
    CHECK(bikeNode && bikeNode->role == SemanticsRole::Checkbox && bikeNode->checked == true);
    CHECK(walkNode && walkNode->checked == false && carNode && !carNode->enabled);
    CHECK(month && month->role == SemanticsRole::RadioButton && month->checked == true);
    auto group = detail::semanticsOf(rule.onNodeWithTag("tekli").node()->modifier);
    CHECK(group && group->selectableGroup);
    // A selected one shows a check mark, unless it has an icon of its own; a disabled one is dim.
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(std::ranges::count(canvas.vectors, Icons::Filled::Check.id()) == 1);  // "Bisiklet" (the month has its star)
    CHECK(std::ranges::count(canvas.vectors, Icons::Filled::Star.id()) == 1);
    for (size_t i = 0; i < canvas.texts.size(); ++i)
        if (canvas.texts[i] == "Araba") CHECK(canvas.colors[i] == lightColorScheme().onSurface.copy(0.38f));
}

TEST(lazy_staggered_grid_state_goes_by_item_and_tells_lanes) {
    std::optional<LazyStaggeredGridState> state;
    std::optional<CoroutineScope> scope;
    auto height = [](int i) { return float(50 + (i * 37) % 100); };
    KompozTestRule rule([&] {
        auto s = rememberLazyStaggeredGridState(30);  // opens at item 30
        state = s;
        scope = rememberCoroutineScope();
        Column([=, &state] {
            Text(std::format("ilk {}", s.firstVisibleItemIndex()), Modifier().testTag("ilk"));
            LazyVerticalStaggeredGrid(StaggeredGridCells::Fixed(2), Modifier().size(400, 600).testTag("ızgara"),
                                      kompoz::state = s, contentPadding = PaddingValues{0, 10, 0, 10}, verticalItemSpacing = 8, horizontalArrangement = Arrangement::spacedBy(8),
                                      [&] {
                                          items(200, [&](int i) { Box(Modifier().fillMaxWidth().height(height(i)).testTag(std::format("s{}", i))); });
                                      });
        });
    }, {400, 800});
    Rect grid = rule.onNodeWithTag("ızgara").bounds();
    CHECK(near(rule.onNodeWithTag("s30").bounds().y, grid.y + 10));  // its top where the content starts
    int first = state->firstVisibleItemIndex();
    CHECK(first <= 30 && rule.onNodeWithTag("ilk").text() == std::format("ilk {}", first));
    // What is in view, as the nodes are: lanes of 196, offsets from the content's start.
    auto checkInfo = [&] {
        LazyStaggeredGridLayoutInfo info = state->layoutInfo();
        bool ok = info.lanes == 2 && info.totalItemsCount == 200 && !info.visibleItemsInfo.empty() &&
                  info.visibleItemsInfo.front().index == state->firstVisibleItemIndex();
        for (const auto& item : info.visibleItemsInfo) {
            Rect b = rule.onNodeWithTag(std::format("s{}", item.index)).bounds();
            ok = ok && near(item.offset.y, b.y - grid.y - 10) && near(item.offset.x, b.x - grid.x) && near(item.size.width, 196) &&
                 near(item.size.height, b.height) && item.lane == (b.x > grid.x + 100 ? 1 : 0);
            ok = ok && b.y < grid.bottom() && b.bottom() > grid.y;  // in view, all of them
        }
        return ok;
    };
    CHECK(checkInfo());
    state->scrollToItem(100);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("s100").bounds().y, grid.y + 10) && checkInfo());
    CHECK(rule.onNodeWithTag("ilk").text() == std::format("ilk {}", state->firstVisibleItemIndex()));
    LazyStaggeredGridState s = *state;
    scope->launch([s]() -> Task { co_await s.animateScrollToItem(0); });
    rule.waitForIdle();
    CHECK(state->firstVisibleItemIndex() == 0 && near(state->firstVisibleItemScrollOffset(), 0) && !state->canScrollBackward() &&
          state->canScrollForward() && rule.onNodeWithTag("ilk").text() == "ilk 0");
    state->scrollState().scrollTo(25);  // partly scrolled out: the offset says how much
    rule.waitForIdle();
    CHECK(state->firstVisibleItemIndex() == 0 && near(state->firstVisibleItemScrollOffset(), 25));
    state->scrollToItem(150);  // and a scroll right after it (a finger) wins over keeping item 150 at the top
    state->scrollState().scrollTo(0);
    rule.waitForIdle();
    CHECK(near(state->scrollState().value(), 0) && state->firstVisibleItemIndex() == 0);

    // A tall item in one lane, short ones in the other: scrolled past the short ones, only the
    // tall one and what is in view count, not the indices between them.
    LazyStaggeredGridState tall;
    KompozTestRule other([&] {
        LazyVerticalStaggeredGrid(StaggeredGridCells::Fixed(2), Modifier().size(400, 300), kompoz::state = tall, [] {
            item([] { Box(Modifier().fillMaxWidth().height(800)); });
            items(40, [](int) { Box(Modifier().fillMaxWidth().height(50)); });
        });
    }, {400, 800});
    tall.scrollState().scrollTo(400);
    other.waitForIdle();
    auto items = tall.layoutInfo().visibleItemsInfo;
    CHECK(!items.empty() && items[0].index == 0 && (items.size() < 2 || items[1].index >= 9));  // 1..8 are above the view
}

TEST(list_detail_pane_scaffold_shows_one_pane_or_two) {
    std::optional<ListDetailPaneScaffoldNavigator<int>> nav;
    auto scaffold = [&] {
        auto n = rememberListDetailPaneScaffoldNavigator<int>();
        nav = n;
        ListDetailPaneScaffold(
            n,
            [&] {
                Column([=] {
                    for (int i = 0; i < 5; ++i)
                        Text(std::format("Şehir {}", i),
                             Modifier().clickable([n, i] { n.navigateTo(ListDetailPaneScaffoldRole::Detail, i); }).testTag(std::format("liste{}", i)));
                });
            },
            [&](const std::optional<int>& item) { Text(item ? std::format("Ayrıntı {}", *item) : "Seçilmedi", Modifier().testTag("ayrıntı")); });
    };
    {
        KompozTestRule rule(scaffold, {400, 800});  // compact: one pane at a time
        CHECK(rule.onNodeWithTag("liste0").exists() && !rule.onNodeWithTag("ayrıntı").exists() && !nav->canNavigateBack());
        Rect third = rule.onNodeWithTag("liste3").bounds();
        tap(rule, {third.x + 10, third.y + third.height / 2});
        rule.advanceTimeBy(48);
        CHECK(rule.onNodeWithText("Ayrıntı 3").bounds().x > 10);  // sliding in from the end
        rule.waitForIdle();
        CHECK(!rule.onNodeWithTag("liste0").exists() && near(rule.onNodeWithText("Ayrıntı 3").bounds().x, 0));
        CHECK(nav->canNavigateBack() && nav->currentDestination().pane == ListDetailPaneScaffoldRole::Detail &&
              nav->currentDestination().contentKey == 3);
        nav->navigateTo(ListDetailPaneScaffoldRole::Detail, 4);  // another detail: in place, no slide
        rule.advanceFrame();
        CHECK(!rule.onNodeWithText("Ayrıntı 3").exists() && near(rule.onNodeWithText("Ayrıntı 4").bounds().x, 0));
        nav->navigateBack();
        rule.waitForIdle();
        CHECK(rule.host().keyDown(Key::Escape));  // Back: the list again, from the start
        rule.advanceFrame();
        rule.advanceTimeBy(48);
        CHECK(rule.onNodeWithText("Ayrıntı 3").exists() && !rule.onNodeWithText("Seçilmedi").exists());  // leaving as it was
        CHECK(rule.onNodeWithTag("liste0").bounds().x < -10);
        rule.waitForIdle();
        CHECK(rule.onNodeWithTag("liste0").exists() && !rule.onNodeWithTag("ayrıntı").exists() && !nav->canNavigateBack());
        CHECK(!rule.host().keyDown(Key::Escape));  // nothing to go back to: the platform's back
    }
    {
        KompozTestRule rule(scaffold, {1000, 800});  // expanded: side by side
        CHECK(rule.onNodeWithTag("liste0").exists() && rule.onNodeWithText("Seçilmedi").exists());
        CHECK(near(rule.onNodeWithTag("ayrıntı").bounds().x, 360 + 24));
        rule.onNodeWithTag("liste2").performClick();
        rule.waitForIdle();
        CHECK(rule.onNodeWithText("Ayrıntı 2").exists() && rule.onNodeWithTag("liste0").exists());
        nav->navigateTo(ListDetailPaneScaffoldRole::Detail, 4);
        rule.waitForIdle();
        CHECK(rule.onNodeWithText("Ayrıntı 4").exists());
        nav->navigateBack();  // the previous detail
        rule.waitForIdle();
        CHECK(rule.onNodeWithText("Ayrıntı 2").exists());
        nav->navigateBack();
        rule.waitForIdle();
        CHECK(rule.onNodeWithText("Seçilmedi").exists() && !nav->navigateBack());
    }
}

TEST(wavy_progress_waves_in_the_middle_and_keeps_a_gap_to_its_track) {
    auto progress = mutableStateOf(0.f);
    auto rtl = mutableStateOf(false);
    Color primary, track;
    KompozTestRule rule([&] {
        primary = colorScheme().primary;
        track = colorScheme().secondaryContainer;
        KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [&] {
            Column(Modifier().width(200), [=] {
                LinearWavyProgressIndicator(progress.get(), Modifier().fillMaxWidth());  // 200 x 10
                CircularWavyProgressIndicator(progress.get());                         // 48 x 48 below
            });
        });
    });
    auto drawn = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        return canvas;
    };
    auto flat = drawn();
    CHECK(flat.paths.size() == 2);  // the tracks alone
    CHECK(sameRect(flat.paths[0], {2, 5, 196, 0}) && flat.pathColors[0] == track && flat.pathStrokes[0] == 4);
    CHECK(sameRect(flat.paths[1], {3.6f, 13.6f, 40.8f, 40.8f}) && flat.pathColors[1] == track);  // a whole flat circle
    CHECK(flat.rects.size() == 1 && sameRect(flat.rects[0], {196, 3, 4, 4}) && flat.rectColors[0] == primary);  // the stop
    CHECK(!rule.host().hasPendingWork());  // nothing waves

    progress.set(0.5f);
    rule.advanceTimeBy(100);
    auto rising = drawn();
    CHECK(rising.paths.size() == 4 && rising.paths[1].height > 0.5f && rising.paths[1].height < 5);  // the wave grows in
    rule.advanceTimeBy(500);
    auto half = drawn();
    CHECK(half.paths.size() == 4);
    if (half.paths.size() == 4) {
        CHECK(sameRect(half.paths[0], {106, 5, 92, 0}) && half.pathColors[0] == track);  // a gap after the middle
        CHECK(near(half.paths[1].x, 2) && near(half.paths[1].right(), 98) && half.pathColors[1] == primary);
        CHECK(half.paths[1].height > 5.5f && half.paths[1].height < 6.01f);  // 3 dp up and down: the height less the stroke
        CHECK(half.pathColors[2] == track && half.paths[2].right() < 20 && near(half.paths[2].x, 3.6f));  // the left half
        CHECK(half.pathColors[3] == primary && half.paths[3].x > 25 && half.paths[3].right() > 44.6f && half.paths[3].right() < 46.01f);
    }
    CHECK(half.rects.size() == 1 && sameRect(half.rects[0], {196, 3, 4, 4}));
    rule.onAllNodesWithText("50%").assertCountEquals(2);
    rule.advanceTimeBy(100);
    auto later = drawn();
    CHECK(later.paths.size() == 4 && later.pathShapes[1] != half.pathShapes[1] && near(later.paths[1].x, 2));  // the wave moves along
    CHECK(later.pathShapes[0] == half.pathShapes[0]);                                                   // the track doesn't

    progress.set(0.97f);
    rule.advanceTimeBy(600);
    auto full = drawn();
    CHECK(full.paths.size() == 2 && full.rects.empty());  // no room for the tracks
    if (full.paths.size() == 2) {
        CHECK(near(full.paths[0].height, 0) && near(full.paths[0].right(), 192));  // flat again
        CHECK(near(full.paths[1].width, 40.8f) && full.pathColors[1] == primary);
    }
    rule.waitForIdle();
    CHECK(!rule.host().hasPendingWork());  // and still

    progress.set(0.5f);
    rtl.set(true);
    rule.advanceTimeBy(600);
    auto mirrored = drawn();
    CHECK(mirrored.paths.size() == 4);
    if (mirrored.paths.size() == 4) {
        CHECK(sameRect(mirrored.paths[0], {2, 5, 92, 0}));                                     // the track on the left
        CHECK(near(mirrored.paths[1].x, 102) && near(mirrored.paths[1].right(), 198));          // from the right
        CHECK(mirrored.paths[3].x > 152 + 25 && mirrored.paths[3].right() > 152 + 44.6f);     // the circle still goes clockwise
    }
    CHECK(mirrored.rects.size() == 1 && sameRect(mirrored.rects[0], {0, 3, 4, 4}));

    KompozTestRule custom([&] {
        Column([=] {
            LinearWavyProgressIndicator(1.f, Modifier().width(200), WavyProgressIndicatorOptions{.amplitude = [](float) { return 0.5f; }, .wavelength = 20, .waveSpeed = 0});
            CircularWavyProgressIndicator(1.f, Modifier(), WavyProgressIndicatorOptions{.amplitude = [](float) { return 1.f; }, .waveSpeed = 0});
        });
    });
    testing::RecordingCanvas still;
    custom.host().draw(still);
    CHECK(still.paths.size() == 2 && near(still.paths[0].height, 3, 0.05f));  // half the wave
    CHECK(!custom.host().hasPendingWork());                                   // standing
    if (still.paths.size() == 2) {  // a whole number of waves round the circle: they meet at the top
        const auto& turn = still.pathShapes[1].commands();
        CHECK(turn.size() > 3 && turn.back().verb == PathCommand::Verb::Close);
        if (turn.size() > 3) CHECK(near(turn.front().x, turn[turn.size() - 2].x, 0.01f) && near(turn.front().y, turn[turn.size() - 2].y, 0.01f));
    }
}

TEST(wavy_amplitude_rises_and_falls_on_their_own_curves) {
    auto big = mutableStateOf(false);
    KompozTestRule rule([&] {
        LinearWavyProgressIndicator(0.5f, Modifier().width(200), WavyProgressIndicatorOptions{.amplitude = [big](float) { return big.get() ? 1.f : 0.f; }});
    });
    auto wave = [&] {  // the wave's height: twice its amplitude (3 dp at most)
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        float h = 0;
        for (const Rect& r : canvas.paths) h = std::max(h, r.height);
        return h;
    };
    big.set(true);
    rule.advanceTimeBy(125);
    float rising = wave();  // the standard easing: well on its way at a quarter
    rule.waitForIdle();
    big.set(false);
    rule.advanceTimeBy(125);
    float falling = wave();  // the emphasized accelerating one: hardly gone at a quarter
    CHECK(rising > 2.5f && rising < 5 && falling > 5.3f);
}

TEST(indeterminate_wavy_progress_chases_with_its_track_in_the_gaps) {
    auto shown = mutableStateOf(false);
    Color primary, track;
    KompozTestRule rule([&] {
        primary = colorScheme().primary;
        track = colorScheme().secondaryContainer;
        if (shown.get())
            Column(Modifier().width(200), [=] {
                LinearWavyProgressIndicator(Modifier().fillMaxWidth());
                CircularWavyProgressIndicator();
            });
    });
    shown.set(true);
    int twoLines = 0, trackFrames = 0, arcFrames = 0;
    std::set<float> arcStarts;
    for (int i = 0; i < 110; ++i) {  // a whole 1750 ms round
        rule.advanceFrame();
        testing::RecordingCanvas c;
        rule.host().draw(c);
        std::vector<Rect> lines, tracks, arcs, arcTracks;
        for (size_t k = 0; k < c.paths.size(); ++k) {
            bool linear = c.paths[k].bottom() < 10.5f, active = c.pathColors[k] == primary;
            CHECK(active || c.pathColors[k] == track);
            (linear ? (active ? lines : tracks) : (active ? arcs : arcTracks)).push_back(c.paths[k]);
        }
        twoLines += lines.size() == 2;
        trackFrames += !tracks.empty();
        for (Rect l : lines) {
            if (l.width > 40) CHECK(l.height > 5.5f);  // waving
            for (Rect t : tracks) CHECK(std::max(t.x - l.right(), l.x - t.right()) >= 8 - 0.01f);  // round ends 2 dp each, a 4 dp gap
        }
        CHECK(lines.size() + tracks.size() > 0 && lines.size() <= 2);
        if (arcs.size() == 1 && arcTracks.size() == 1) {
            ++arcFrames;
            arcStarts.insert(std::round(arcs[0].x * 10));
        }
    }
    CHECK(twoLines > 5 && trackFrames > 100);
    CHECK(arcFrames == 110 && arcStarts.size() > 20);  // the arc always has its track, and turns
}

TEST(toggle_buttons_morph_from_round_to_square_and_tell_they_are_checked) {
    CHECK(near(RoundedCornerShapePercent(50).radiusFor({0, 0, 100, 40}), 20));
    CHECK(near(lerp(CircleShape, RoundedCornerShape(12), 0.5f).radiusFor({0, 0, 100, 40}), 16));  // 6 dp + 25 %
    CHECK(near(lerp(RectangleShape, CircleShape, 1).radiusFor({0, 0, 100, 40}), 20));
    auto bold = mutableStateOf(false), italic = mutableStateOf(true);
    auto clicks = std::make_shared<int>(0);
    ColorScheme cs = lightColorScheme();
    KompozTestRule rule([&] {
        Column([=] {
            ToggleButton(bold.get(), [bold](bool on) { bold.set(on); }, Modifier().testTag("kalın"), {}, [] { Text("Kalın"); });
            OutlinedToggleButton(italic.get(), [italic](bool on) { italic.set(on); }, Modifier().testTag("italik"), {}, [] { Text("İtalik"); });
            Button([clicks] { ++*clicks; }, Modifier().testTag("düğme"), shapes = ButtonShapes{}, [] { Text("Bas"); });
            TonalToggleButton(true, [clicks](bool) { ++*clicks; }, Modifier().testTag("ton"), {}, [] { Text("Ton"); });
            ToggleButton(true, [clicks](bool) { ++*clicks; }, Modifier().testTag("kapalı"), {.enabled = false}, [] { Text("Kapalı"); });
            ElevatedToggleButton(true, [](bool) {}, Modifier().testTag("kabarık"), {}, [] { Text("Kabarık"); });
        });
    });
    auto look = [&](const char* tag) {  // the background filling the button: its corner radius and color
        testing::RecordingCanvas c;
        rule.host().draw(c);
        Rect b = rule.onNodeWithTag(tag).bounds();
        b = {b.x, b.y + 4, b.width, b.height - 8};  // the 40 dp button in its 48 dp of room
        for (size_t i = 0; i < c.rects.size(); ++i)
            if (sameRect(c.rects[i], b)) return std::pair{c.rectRadii[i], c.rectColors[i]};
        return std::pair{-1.f, Color{}};
    };
    auto [round, plain] = look("kalın");
    CHECK(near(round, 20) && plain == cs.surfaceContainer);
    rule.onNodeWithTag("kalın").assertIsOff();
    Offset at = rule.onNodeWithTag("kalın").bounds().center();
    rule.host().pointerDown(at);
    rule.advanceFrame();
    rule.advanceFrame();
    float morphing = look("kalın").first;
    CHECK(morphing < 19.5f && morphing > 8.5f);  // on its way
    rule.advanceTimeBy(400);
    CHECK(near(look("kalın").first, 8));  // squarer while held
    rule.host().pointerUp(at);
    rule.advanceTimeBy(400);
    auto [square, filled] = look("kalın");
    CHECK(near(square, 12) && filled == cs.primary && bold.get());  // square once checked
    rule.onNodeWithTag("kalın").assertIsOn();
    tap(rule, at);
    rule.waitForIdle();
    CHECK(!bold.get() && near(look("kalın").first, 20) && look("kalın").second == cs.surfaceContainer);

    auto bordered = [&] {
        testing::RecordingCanvas c;
        rule.host().draw(c);
        Rect b = rule.onNodeWithTag("italik").bounds();
        b = {b.x, b.y + 4, b.width, b.height - 8};  // the 40 dp button in its 48 dp of room
        for (size_t i = 0; i < c.strokes.size(); ++i)
            if (sameRect(c.strokes[i], b)) return c.strokeColors[i] == cs.outlineVariant;
        return false;
    };
    CHECK(look("italik").second == cs.inverseSurface && !bordered());  // checked: filled, no outline
    tap(rule, rule.onNodeWithTag("italik").bounds().center());
    rule.waitForIdle();
    CHECK(!italic.get() && bordered());

    CHECK(near(look("düğme").first, 20));
    Offset b = rule.onNodeWithTag("düğme").bounds().center();
    rule.host().pointerDown(b);
    rule.advanceTimeBy(400);
    CHECK(near(look("düğme").first, 8));  // a plain button with shapes morphs while held
    rule.host().pointerUp(b);
    rule.advanceTimeBy(400);
    CHECK(near(look("düğme").first, 20) && *clicks == 1);

    CHECK(look("ton").second == cs.secondary && near(look("ton").first, 12));
    CHECK(look("kapalı").second == cs.onSurface.copy(0.1f));
    tap(rule, rule.onNodeWithTag("kapalı").bounds().center());
    rule.waitForIdle();
    CHECK(*clicks == 1);  // disabled
    rule.onNodeWithTag("kapalı").assertIsNotEnabled().assertIsOn();
    auto tree = rule.host().semanticsTree();
    bool told = false;
    for (const auto& n : tree) told |= n.label.find("Kabarık") != std::string::npos && n.role == SemanticsRole::Checkbox && n.checked == true;
    CHECK(told);  // a checkbox to accessibility services

    testing::RecordingCanvas raised;
    rule.host().draw(raised);
    Rect elevated = rule.onNodeWithTag("kabarık").bounds();
    for (size_t i = 1; i < raised.rects.size(); ++i)
        if (sameRect(raised.rects[i], elevated)) CHECK(raised.rectRadii[i - 1] > 11.5f);  // the shadow under it is as square
}

TEST(button_group_grows_the_held_button_and_squeezes_its_neighbours) {
    MutableInteractionSource first, second, third;
    auto rtl = mutableStateOf(false);
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [&] {
            Column([=, &first, &second, &third] {
                ButtonGroup([&](const ButtonGroupScope& group) {
                    Button([] {}, group.animateWidth(first).testTag("a"), interactionSource = first, [] { Text("Önceki"); });
                    Button([] {}, group.animateWidth(second).testTag("b"), interactionSource = second, [] { Text("Oynat"); });
                    Button([] {}, group.animateWidth(third).testTag("c"), interactionSource = third, [] { Text("Sonraki"); });
                });
                Button([] {}, Modifier().width(50), [] { Text("Dar"); });  // narrower than its label and padding
            });
        });
    });
    auto at = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    Rect a0 = at("a"), b0 = at("b"), c0 = at("c");
    CHECK(near(b0.x - a0.right(), 12) && near(c0.x - b0.right(), 12) && near(a0.x, 0));  // spaced apart
    CHECK(b0.width < a0.width && a0.width < c0.width);                                     // as wide as their labels

    rule.host().pointerDown(b0.center());
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(at("b").width > b0.width + 0.5f && at("b").width < b0.width * 1.14f);  // on its way
    rule.advanceTimeBy(500);
    float extra = b0.width * 0.15f;
    CHECK(near(at("b").width, b0.width + extra) && near(at("a").width, a0.width - extra / 2) && near(at("c").width, c0.width - extra / 2));
    CHECK(near(at("a").x, 0) && near(at("c").right(), c0.right(), 1.01f));  // the row keeps its width (a px either way: each part rounded, as Compose's)
    CHECK(near(at("c").x - at("b").right(), 12));
    rule.host().pointerUp(b0.center());
    rule.advanceTimeBy(500);
    CHECK(sameRect(at("a"), a0) && sameRect(at("b"), b0) && sameRect(at("c"), c0));

    rule.host().pointerDown(a0.center());  // the first one takes it all from the second
    rule.advanceTimeBy(500);
    extra = a0.width * 0.15f;
    CHECK(near(at("a").width, a0.width + extra) && near(at("b").width, b0.width - extra) && sameRect(at("c"), c0));
    float line = rule.onNodeWithText("Önceki").bounds().height;
    CHECK(near(at("b").height, b0.height) && near(rule.onNodeWithText("Oynat").bounds().height, line));  // squeezed, the padding gives way
    Rect label = rule.onNodeWithText("Oynat").bounds();
    CHECK(near(label.x - at("b").x, at("b").right() - label.right()));                                 // and the label stays centered
    Rect narrow = rule.onNodeWithText("Dar").bounds();
    CHECK(near(narrow.height, line) && near(narrow.width, 22) && narrow.x > 10);  // a fixed width too (21.3 rounded up)
    rule.host().pointerUp(a0.center());
    rule.advanceTimeBy(500);

    rtl.set(true);
    rule.waitForIdle();
    CHECK(near(at("a").right(), c0.right()) && at("c").x < at("b").x);  // from the right
    rule.host().pointerDown(at("c").center());  // the last one, on the left now, takes from the middle
    rule.advanceTimeBy(500);
    extra = c0.width * 0.15f;
    CHECK(near(at("c").width, c0.width + extra) && near(at("b").width, b0.width - extra) && near(at("c").x, 0));

    MutableInteractionSource only, big, small;
    KompozTestRule extreme([&] {
        Column([=, &big, &only, &small] {
            ButtonGroup([&](const ButtonGroupScope& group) {
                Button([] {}, group.animateWidth(only).testTag("tek"), interactionSource = only, [] { Text("Tek"); });
            });
            ButtonGroup(Modifier(), {.expandedRatio = 0.6f, .spacing = 4}, [&](const ButtonGroupScope& group) {
                Button([] {}, group.animateWidth(big).testTag("büyük"), interactionSource = big, [] { Text("Önceki"); });
                Button([] {}, group.animateWidth(small).testTag("küçük"), interactionSource = small, [] { Text("Oynat"); });
                Box(Modifier().size(64).testTag("kutu"));
            });
        });
    });
    auto in = [&](const char* tag) { return extreme.onNodeWithTag(tag).bounds(); };
    Rect alone = in("tek");
    extreme.host().pointerDown(alone.center());
    extreme.advanceTimeBy(500);
    CHECK(sameRect(in("tek"), alone));  // no neighbour to take from
    extreme.host().pointerUp(alone.center());
    extreme.advanceTimeBy(500);
    Rect big0 = in("büyük"), small0 = in("küçük"), box = in("kutu");
    CHECK(near(small0.y, box.y + 8) && near(small0.x - big0.right(), 4));  // centered in the row (48 dp of room each), 4 dp apart
    extreme.host().pointerDown(big0.center());
    extreme.advanceTimeBy(500);
    CHECK(near(in("küçük").width, small0.width - big0.width * 0.6f) && sameRect(in("kutu"), box));
    CHECK(near(in("küçük").height, small0.height));  // past its label: that wraps, the row keeps its height
    Rect wrapped = extreme.onNodeWithText("Oynat").bounds();
    CHECK(wrapped.x >= in("küçük").x - 0.01f && wrapped.right() <= in("küçük").right() + 0.01f);  // inside the button
}

TEST(shapes_with_corners_of_their_own_reach_the_canvas_mirrored_in_rtl) {
    auto same = [](const CornerRadii& a, const CornerRadii& b) {
        return near(a.topLeft, b.topLeft, 0.01f) && near(a.topRight, b.topRight, 0.01f) && near(a.bottomRight, b.bottomRight, 0.01f) &&
               near(a.bottomLeft, b.bottomLeft, 0.01f);
    };
    Rect r{0, 0, 100, 40};
    Shape tab = RoundedCornerShape(16, 8, 0, 4);
    CHECK(same(tab.radiiFor(r), {16, 8, 0, 4}) && near(tab.radiusFor(r), 16));
    CHECK(same(tab.radiiFor(r, true), {8, 16, 4, 0}));                           // the start on the right
    CHECK(same(RoundedCornerShape(30, 0, 0, 30).radiiFor(r), {20, 0, 0, 20}));    // a side's two corners fit in it
    CHECK(same(RoundedCornerShape(0, 30, 30, 0).radiiFor(r), {0, 20, 20, 0}));
    CHECK(same(RoundedCornerShape(CornerPercent(50), {8}, {8}, CornerPercent(50)).radiiFor(r), {20, 8, 8, 20}));
    CHECK(same(lerp(CircleShape, RoundedCornerShape(0, 8, 8, 0), 0.5f).radiiFor(r), {10, 14, 14, 10}));  // corner by corner
    CHECK(same(RoundedCornerShape(12).radiiFor(r, true), {12, 12, 12, 12}));

    auto rtl = mutableStateOf(false);
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [&] {
            Box(Modifier().size(100, 40).shadow(2, tab).background(Color{1, 0, 0, 1}, tab).border(1, colors::Black, tab).clip(tab).clickable([] {}));
        });
    });
    DisplayList list(rule.host().textMeasurer());
    auto frame = [&] {
        list.begin({400, 800}, 0.5f);
        rule.host().draw(list);
        return list.end();
    };
    frame();
    testing::RecordingCanvas drawn;
    list.replay(drawn);  // through a display list, as a screen gets it
    CHECK(drawn.rectCorners.size() == 1 && same(drawn.rectCorners[0], {16, 8, 0, 4}));  // the background
    CHECK(drawn.elevationShadows.size() == 1 && same(drawn.elevationShadows[0].outline.roundRect.radii(), {16, 8, 0, 4}));  // the shadow's outline
    CHECK(drawn.strokeCorners.size() == 1 && same(drawn.strokeCorners[0], {16, 8, 0, 4}));
    CHECK(drawn.clipShapes.size() == 2 && same(drawn.clipShapes[0].radii, {16, 8, 0, 4}) && same(drawn.clipShapes[1].radii, {16, 8, 0, 4}));  // the shadow's, the clip

    rule.host().pointerDown({50, 20});
    rule.advanceFrame();
    rule.advanceFrame();
    testing::RecordingCanvas pressed;
    rule.host().draw(pressed);
    CHECK(pressed.clipShapes.size() == 3 && same(pressed.clipShapes[2].radii, {16, 8, 0, 4}));  // the ripple keeps to the shape
    rule.host().pointerUp({50, 20});
    rule.waitForIdle();
    frame();

    rtl.set(true);
    rule.waitForIdle();
    CHECK(frame().has_value());  // only the corners changed, and that is a change
    testing::RecordingCanvas mirrored;
    list.replay(mirrored);
    CHECK(mirrored.rectCorners.size() == 1 && same(mirrored.rectCorners.back(), {8, 16, 4, 0}));
    CHECK(mirrored.elevationShadows.size() == 1 && same(mirrored.elevationShadows[0].outline.roundRect.radii(), {8, 16, 4, 0}));
    CHECK(mirrored.strokeCorners.size() == 1 && same(mirrored.strokeCorners[0], {8, 16, 4, 0}));
    CHECK(mirrored.clipShapes.size() == 2 && same(mirrored.clipShapes[1].radii, {8, 16, 4, 0}));

    MutableInteractionSource source;  // a graphicsLayer's clip and an indication's ripple
    KompozTestRule other([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(LayoutDirection::Rtl)}, [&] {
            Column([=, &source, &tab] {
                Box(Modifier().size(100, 40).graphicsLayer(GraphicsLayerScope{.alpha = 0.5f, .shape = tab, .clip = true}).background(Color{0, 0, 1, 1}));
                Box(Modifier().size(100, 40).clickable([] {}, {.interactionSource = source, .indication = false}).background(Color{0, 1, 0, 1}, tab)
                        .indication(source, ripple()));
            });
        });
    });
    other.host().pointerDown({50, 60});
    testing::RecordingCanvas layered;
    for (int i = 0; i < 3; ++i) {  // drawn every frame: an indication follows the press as it draws
        other.advanceFrame();
        layered = {};
        other.host().draw(layered);
    }
    CHECK(layered.layerCorners.size() == 1 && layered.clipShapes.size() == 1);  // the layer's, the ripple's clip
    for (const CornerRadii& corners : layered.layerCorners) CHECK(same(corners, {8, 16, 4, 0}));
    for (const auto& k : layered.clipShapes) CHECK(same(k.radii, {8, 16, 4, 0}));
}

TEST(connected_button_group_rounds_the_outer_ends_and_the_checked_one) {
    auto same = [](const CornerRadii& a, const CornerRadii& b) {
        return near(a.topLeft, b.topLeft, 0.05f) && near(a.topRight, b.topRight, 0.05f) && near(a.bottomRight, b.bottomRight, 0.05f) &&
               near(a.bottomLeft, b.bottomLeft, 0.05f);
    };
    Rect r{0, 0, 100, 40};
    CHECK(same(ButtonGroupDefaults::connectedLeadingButtonShapes().shape.radiiFor(r), {20, 8, 8, 20}));
    CHECK(same(ButtonGroupDefaults::connectedLeadingButtonShapes().shape.radiiFor(r, true), {8, 20, 20, 8}));  // the start on the right
    CHECK(same(ButtonGroupDefaults::connectedTrailingButtonShapes().pressedShape.radiiFor(r), {4, 20, 20, 4}));
    auto picked = mutableStateOf(-1);
    KompozTestRule rule([&] {
        Row(Modifier().width(320), horizontalArrangement = Arrangement::spacedBy(ButtonGroupDefaults::ConnectedSpaceBetween), [=] {
            const char* labels[] = {"Gün", "Hafta", "Ay"};
            for (int i = 0; i < 3; ++i)
                ToggleButton(picked.get() == i, [picked, i](bool) { picked.set(i); }, Modifier().weight(1).testTag(labels[i]),
                             {.shapes = i == 0   ? ButtonGroupDefaults::connectedLeadingButtonShapes()
                                        : i == 2 ? ButtonGroupDefaults::connectedTrailingButtonShapes()
                                                 : ButtonGroupDefaults::connectedMiddleButtonShapes()},
                             [&, i] { Text(labels[i]); });
        });
    });
    auto corners = [&](const char* tag) {
        testing::RecordingCanvas c;
        rule.host().draw(c);
        Rect b = rule.onNodeWithTag(tag).bounds();
        b = {b.x, b.y + 4, b.width, b.height - 8};  // the 40 dp button in its 48 dp of room
        for (size_t i = 0; i < c.rects.size(); ++i)
            if (sameRect(c.rects[i], b)) return c.rectCorners[i];
        return CornerRadii(-1);
    };
    Rect day = rule.onNodeWithTag("Gün").bounds(), week = rule.onNodeWithTag("Hafta").bounds();
    CHECK(near(week.x - day.right(), 2));  // connected: 2 dp apart
    CHECK(same(corners("Gün"), {20, 8, 8, 20}) && same(corners("Hafta"), {8, 8, 8, 8}) && same(corners("Ay"), {8, 20, 20, 8}));
    rule.host().pointerDown(week.center());
    rule.advanceTimeBy(400);
    CHECK(same(corners("Hafta"), {4, 4, 4, 4}));  // squarer while held
    rule.host().pointerUp(week.center());
    rule.advanceFrame();
    rule.advanceFrame();
    CornerRadii between = corners("Hafta");
    CHECK(between.topLeft > 4.5f && between.topLeft < 19.5f);  // on its way round
    rule.waitForIdle();
    CHECK(picked.peek() == 1 && same(corners("Hafta"), {20, 20, 20, 20}));  // checked: fully round
    tap(rule, day.center());
    rule.waitForIdle();
    CHECK(same(corners("Gün"), {20, 20, 20, 20}) && same(corners("Hafta"), {8, 8, 8, 8}));  // corner by corner, back again
}

TEST(split_button_rounds_its_menu_button_when_checked_and_turns_the_arrow) {
    auto same = [](const CornerRadii& a, const CornerRadii& b) {
        return near(a.topLeft, b.topLeft, 0.05f) && near(a.topRight, b.topRight, 0.05f) && near(a.bottomRight, b.bottomRight, 0.05f) &&
               near(a.bottomLeft, b.bottomLeft, 0.05f);
    };
    auto open = mutableStateOf(false), rtl = mutableStateOf(false);
    auto saves = std::make_shared<int>(0);
    ColorScheme cs = lightColorScheme();
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [&] {
            Column([=] {
                SplitButtonLayout([&] { SplitButtonDefaults::LeadingButton([saves] { ++*saves; }, Modifier().testTag("kaydet"), {}, [] { Text("Kaydet"); }); },
                                  [&] {
                                      SplitButtonDefaults::TrailingButton(open.get(), [open](bool on) { open.set(on); }, Modifier().testTag("menü"), {},
                                                                          [&] { SplitButtonDefaults::TrailingButtonIcon(open.get()); });
                                  });
                SplitButtonLayout([] { SplitButtonDefaults::LeadingButton([] {}, Modifier().testTag("ton"), {.kind = SplitButtonKind::Tonal}, [] { Text("Ton"); }); },
                                  [] { SplitButtonDefaults::TrailingButton(false, [](bool) {}, Modifier(), {.kind = SplitButtonKind::Tonal}, [] {}); });
            });
        });
    });
    struct Look {
        CornerRadii corners;
        Color color;
        float turn;  // the arrow's
    };
    auto look = [&](const char* tag) {
        testing::RecordingCanvas c;
        rule.host().draw(c);
        Look out{CornerRadii(-1), {}, 0};
        Rect b = rule.onNodeWithTag(tag).bounds();
        b = {b.x, b.y + 4, b.width, b.height - 8};  // the 40 dp button in its 48 dp of room
        for (size_t i = 0; i < c.rects.size(); ++i)
            if (sameRect(c.rects[i], b)) {
                out = {c.rectCorners[i], c.rectColors[i], 0};
                break;
            }
        for (const Matrix& m : c.transforms) out.turn = std::max(out.turn, std::abs(placedOf(m).turn));
        return out;
    };
    Rect lead = rule.onNodeWithTag("kaydet").bounds(), trail = rule.onNodeWithTag("menü").bounds();
    CHECK(near(trail.x - lead.right(), 2) && near(trail.width, 48) && near(trail.height, lead.height));
    CHECK(same(look("kaydet").corners, {20, 4, 4, 20}) && look("kaydet").color == cs.primary);
    CHECK(same(look("menü").corners, {4, 20, 20, 4}) && look("menü").color == cs.primary && look("menü").turn == 0);
    rule.onNodeWithTag("menü").assertIsOff();
    CHECK(look("ton").color == cs.secondaryContainer);

    tap(rule, trail.center());
    rule.waitForIdle();
    CHECK(open.peek() && same(look("menü").corners, {20, 20, 20, 20}) && look("menü").color == cs.primary);  // round, same colors
    CHECK(near(look("menü").turn, 180, 0.5f));                                                             // the arrow turned over
    rule.onNodeWithTag("menü").assertIsOn();

    rule.host().pointerDown(lead.center());
    rule.advanceTimeBy(400);
    CHECK(same(look("kaydet").corners, {20, 8, 8, 20}));  // rounder inside while held
    rule.host().pointerUp(lead.center());
    rule.waitForIdle();
    CHECK(*saves == 1 && same(look("kaydet").corners, {20, 4, 4, 20}));

    tap(rule, trail.center());
    rtl.set(true);
    rule.waitForIdle();
    CHECK(!open.peek() && same(look("kaydet").corners, {4, 20, 20, 4}) && rule.onNodeWithTag("menü").bounds().right() < rule.onNodeWithTag("kaydet").bounds().x);
}

TEST(fab_menu_opens_from_the_bottom_and_its_button_turns_round) {
    auto open = mutableStateOf(false);
    auto picked = std::make_shared<std::string>();
    auto progress = std::make_shared<float>(-1);
    ColorScheme cs = lightColorScheme();
    KompozTestRule rule([&] {
        Box(Modifier().size(400, 600), Alignment::BottomEnd, [=] {
            FloatingActionButtonMenu(open.get(), [&] {
                ToggleFloatingActionButton(open.get(), [open](bool on) { open.set(on); }, [progress](const ToggleFloatingActionButtonScope& s) {
                    *progress = s.checkedProgress();
                    Icon(Icons::Filled::Add, "Menü");
                }, Modifier().testTag("fab"));
            }, [&](const FloatingActionButtonMenuScope& menu) {
                for (const char* label : {"Belge", "Fotoğraf", "Kişi"})
                    FloatingActionButtonMenuItem(menu, [picked, label] { *picked = label; }, [label] { Text(label); },
                                                 [] { Icon(Icons::Filled::Add, ""); }, Modifier().testTag(label));
            });
        });
    });
    auto fill = [&](Rect b) {  // the background filling `b`: its radius and color
        testing::RecordingCanvas c;
        rule.host().draw(c);
        for (size_t i = 0; i < c.rects.size(); ++i)
            if (sameRect(c.rects[i], b)) return std::pair{c.rectRadii[i], c.rectColors[i]};
        return std::pair{-1.f, Color{}};
    };
    auto button = [&] { return fill(rule.onNodeWithTag("fab").node()->children[0]->bounds()); };  // inside its container
    auto sameColor = [](Color a, Color b) { return near(a.red(), b.red(), 0.01f) && near(a.green(), b.green(), 0.01f) && near(a.blue(), b.blue(), 0.01f) && near(a.alpha(), b.alpha(), 0.01f); };
    Rect fab = rule.onNodeWithTag("fab").bounds();
    CHECK(near(fab.right(), 400) && near(fab.bottom(), 600) && near(fab.width, 56));
    CHECK(near(button().first, 16) && sameColor(button().second, cs.primaryContainer) && *progress == 0);
    CHECK(!rule.onNodeWithTag("Belge").exists());  // closed: no items

    tap(rule, fab.center());
    rule.advanceTimeBy(64);
    auto height = [&](const char* tag) {  // as much as shows of it: its AnimatedVisibility's
        return rule.onNodeWithTag(tag).exists() ? rule.onNodeWithTag(tag).node()->parent->bounds().height : 0.f;
    };
    CHECK(height("Kişi") > 0 && height("Belge") == 0);  // the one next to the button first
    CHECK(*progress > 0 && *progress < 1);
    rule.waitForIdle();
    CHECK(near(button().first, 28) && sameColor(button().second, cs.primary) && near(*progress, 1, 0.01f));  // a primary circle
    Rect top = rule.onNodeWithTag("Belge").bounds(), middle = rule.onNodeWithTag("Fotoğraf").bounds(), bottom = rule.onNodeWithTag("Kişi").bounds();
    CHECK(near(top.height, 56) && near(middle.y - top.bottom(), 4) && near(bottom.y - middle.bottom(), 4));
    CHECK(near(fab.y - bottom.bottom(), 8) && near(top.right(), 400) && near(bottom.right(), 400));  // above the button, at its end
    CHECK(near(fill(top).first, 28) && fill(top).second == cs.primaryContainer);                       // pills

    tap(rule, middle.center());
    CHECK(*picked == "Fotoğraf");
    open.set(false);
    rule.advanceTimeBy(80);
    CHECK(height("Belge") < 56 && near(height("Kişi"), 56));  // closing from the top
    rule.waitForIdle();
    CHECK(!rule.onNodeWithTag("Kişi").exists() && near(button().first, 16));
    bool off = false;
    for (const auto& n : rule.host().semanticsTree()) off |= n.label.find("Menü") != std::string::npos && n.checked == false;
    CHECK(off);  // told unchecked

    auto medium = mutableStateOf(false);  // a medium one: 80 dp, 56 once checked, shrinking towards its top end
    KompozTestRule sized([&] {
        ToggleFloatingActionButton(medium.get(), [medium](bool on) { medium.set(on); }, [](const ToggleFloatingActionButtonScope&) {},
                                   Modifier().testTag("orta"), {.containerSize = 80, .checkedContainerSize = 56});
    });
    auto inner = [&] { return sized.onNodeWithTag("orta").node()->children[0]->bounds(); };
    CHECK(sameRect(sized.onNodeWithTag("orta").bounds(), {0, 0, 80, 80}) && sameRect(inner(), {0, 0, 80, 80}));
    medium.set(true);
    sized.waitForIdle();
    CHECK(sameRect(inner(), {24, 0, 56, 56}));
}

TEST(floating_toolbar_shows_its_side_actions_when_expanded_and_leaves_on_scroll) {
    auto expanded = mutableStateOf(false);
    ColorScheme cs = lightColorScheme();
    auto action = [](const char* tag) { Box(Modifier().size(48).testTag(tag)); };
    KompozTestRule rule([&] {
        Column([=] {
            HorizontalFloatingToolbar(expanded.get(), Modifier().testTag("yatay"),
                                      leadingContent = [&] { action("baş"); }, trailingContent = [&] { action("son"); }, [=] { action("orta"); });
            VerticalFloatingToolbar(expanded.get(), Modifier().testTag("dikey"),
                                    floatingToolbarColors = FloatingToolbarDefaults::vibrantFloatingToolbarColors(), trailingContent = [&] { action("alt"); }, [=] { action("dikey-orta"); });
            HorizontalFloatingToolbar(expanded.get(), [&] { FloatingToolbarDefaults::StandardFloatingActionButton([] {}, Modifier().testTag("fab"), [] {}); }, Modifier().testTag("fablı"),
                                      [=] { action("araç"); });
        });
    });
    auto at = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    auto fill = [&](Rect b) {
        testing::RecordingCanvas c;
        rule.host().draw(c);
        for (size_t i = 0; i < c.rects.size(); ++i)
            if (sameRect(c.rects[i], b)) return std::pair{c.rectRadii[i], c.rectColors[i]};
        return std::pair{-1.f, Color{}};
    };
    Rect bar = at("yatay");
    CHECK(sameRect(bar, {0, 0, 64, 64}) && sameRect(at("orta"), {8, 8, 48, 48}));  // collapsed: the content, 8 dp around
    CHECK(near(fill(bar).first, 32) && fill(bar).second == cs.surfaceContainer);   // a pill
    CHECK(!rule.onNodeWithTag("baş").exists() && !rule.onNodeWithTag("alt").exists());
    Rect column = at("dikey");
    CHECK(sameRect(column, {0, 64, 64, 64}) && fill(column).second == cs.primaryContainer);  // vibrant
    CHECK(!rule.onNodeWithTag("araç").exists() && sameRect(at("fablı"), at("fab")) && near(at("fab").width, 56));  // only the FAB
    CHECK(fill(at("fab")).second == cs.secondaryContainer);

    expanded.set(true);
    rule.waitForIdle();
    bar = at("yatay");
    CHECK(near(bar.width, 8 + 3 * 48 + 8) && near(at("baş").x, 8) && near(at("orta").x, 56) && near(at("son").x, 104));
    column = at("dikey");
    CHECK(near(column.height, 8 + 2 * 48 + 8) && near(at("alt").y, column.y + 56));  // the trailing one below
    Rect tools = at("araç"), fab = at("fab");
    CHECK(near(fab.x - tools.right(), 8 + 8) && near(fab.width, 56));  // the toolbar (8 dp padding), 8 dp, then the FAB

    // Out of view as the content scrolls forwards, back as it scrolls back.
    FloatingToolbarScrollBehavior* behavior = nullptr;
    KompozTestRule page([&] {
        static FloatingToolbarScrollBehavior kept, side;
        kept = FloatingToolbarDefaults::exitAlwaysScrollBehavior(FloatingToolbarExitDirection::Bottom);
        side = FloatingToolbarDefaults::exitAlwaysScrollBehavior(FloatingToolbarExitDirection::End);
        behavior = &kept;
        Box(Modifier().size(400, 600).nestedScroll(kept.nestedScrollConnection).nestedScroll(side.nestedScrollConnection), [=] {
            LazyColumn(Modifier().fillMaxSize(), [] { items(100, [](int) { Box(Modifier().fillMaxWidth().height(60)); }); });
            HorizontalFloatingToolbar(true, Modifier().align(Alignment::BottomCenter).offset(0, -16).testTag("araçlar"),
                                      scrollBehavior = kept, [=] { action("sayfa"); });
            VerticalFloatingToolbar(true, Modifier().align(Alignment::CenterEnd).offset(-16, 0), scrollBehavior = side, [=] { action("yan"); });
        });
    }, {400, 600});
    auto moved = [&] { return page.onNodeWithTag("sayfa").bounds(); };  // an action in it: where the toolbar's offsets put it
    Rect shown = moved(), beside = page.onNodeWithTag("yan").bounds();
    CHECK(near(shown.bottom(), 600 - 16 - 8) && behavior && near(behavior->state.offsetLimit(), 64 + 16));
    page.swipe({200, 400}, {200, 370}, 10);  // 30 dp forwards (less the touch slop)
    page.advanceFrame();
    float went = behavior->state.offset();
    CHECK(went > 20 && went < 30.5f && near(moved().y, shown.y + went));
    page.swipe({200, 400}, {200, 300}, 10);  // past its limit: gone
    page.waitForIdle();
    CHECK(near(behavior->state.offset(), 80) && moved().y >= 600 - 0.5f);
    CHECK(near(page.onNodeWithTag("yan").bounds().x, beside.x + 80) && near(page.onNodeWithTag("yan").bounds().y, beside.y));  // off the end
    page.host().pointerDown({200, 300});  // back over half way, then held still and let go: it comes all the way back
    for (int i = 1; i <= 12; ++i) {
        page.advanceFrame();
        page.host().pointerMove({200, 300 + 5.f * float(i)});
    }
    for (int i = 0; i < 10; ++i) {
        page.advanceFrame();
        page.host().pointerMove({200, 360});
    }
    float halfway = behavior->state.offset();
    page.host().pointerUp({200, 360});
    page.waitForIdle();
    CHECK(halfway > 5 && halfway < 40);  // (not by a fling: there was none)
    CHECK(near(behavior->state.offset(), 0) && sameRect(moved(), shown));
}

TEST(loading_indicator_morphs_and_turns_and_grows_into_a_burst) {
    auto shown = mutableStateOf(false);
    auto progress = mutableStateOf(0.f);
    ColorScheme cs = lightColorScheme();
    KompozTestRule rule([&] {
        Column([=] {
            LoadingIndicator(progress.get(), Modifier().testTag("belirli"));         // 48 dp: a 38 dp shape in the middle
            ContainedLoadingIndicator(progress.get(), Modifier().testTag("kaplı"));  // in a circle
            if (shown.get()) {
                LoadingIndicator(Modifier().testTag("belirsiz"));
                ContainedLoadingIndicator(Modifier().testTag("kaplı-belirsiz"));
            }
        });
    });
    auto drawn = [&] {
        testing::RecordingCanvas c;
        rule.host().draw(c);
        return c;
    };
    auto inside = [](Rect r, Rect box) {
        return r.x >= box.x - 0.01f && r.y >= box.y - 0.01f && r.right() <= box.right() + 0.01f && r.bottom() <= box.bottom() + 0.01f;
    };
    auto round = drawn();
    CHECK(round.paths.size() == 2 && sameRect(round.paths[0], {5, 5, 38, 38}) && round.pathColors[0] == cs.primary);  // a circle at 0
    CHECK(round.rects.size() == 1 && sameRect(round.rects[0], {0, 48, 48, 48}) && near(round.rectRadii[0], 24) &&
          round.rectColors[0] == cs.primaryContainer && round.pathColors[1] == cs.onPrimaryContainer);
    rule.onAllNodesWithText("0%").assertCountEquals(2);
    CHECK(!rule.host().hasPendingWork());  // a determinate one only moves with its progress

    progress.set(1);
    rule.waitForIdle();
    auto burst = drawn();
    CHECK(burst.paths.size() == 2 && burst.pathShapes[0] != round.pathShapes[0] && inside(burst.paths[0], {5, 5, 38, 38}));
    float nearest = 1e9f, farthest = 0;  // its lobes: the outline comes and goes
    for (const PathCommand& p : burst.pathShapes[0].commands()) {
        if (p.verb == PathCommand::Verb::Close) continue;
        float d = std::hypot(p.x - 24, p.y - 24);
        nearest = std::min(nearest, d), farthest = std::max(farthest, d);
    }
    CHECK(near(farthest, 19, 0.05f) && nearest < 17 && nearest > 14);
    CHECK(burst.pathShapes[0].commands()[0].x < 24);  // turned half way round on the way
    rule.onAllNodesWithText("100%").assertCountEquals(2);

    shown.set(true);
    rule.advanceFrame();
    Rect box{5, 96 + 5, 38, 38};
    std::vector<PathCommand> last;
    float jump = 0, turned = 0, lastAngle = NAN;  // how far its first point has gone round
    std::set<size_t> outlines;
    int frames = int(4 * 7 * LoadingIndicatorDefaults::MorphMillis / 16) + 20;  // a whole round of morphs, and its wrap
    for (int i = 0; i < frames; ++i) {
        rule.advanceFrame();
        auto c = drawn();
        if (c.paths.size() != 4) {
            CHECK(c.paths.size() == 4);
            break;
        }
        CHECK(inside(c.paths[2], box) && c.pathColors[2] == cs.primary);
        CHECK(c.pathColors[3] == cs.onPrimaryContainer && c.rects.size() == 2 && c.rectColors[1] == cs.primaryContainer);
        const auto& now = c.pathShapes[2].commands();
        if (!last.empty() && last.size() == now.size())
            for (size_t k = 0; k < now.size(); ++k) jump = std::max(jump, std::hypot(now[k].x - last[k].x, now[k].y - last[k].y));
        last = now;
        float angle = std::atan2(now[0].y - 24, now[0].x - 24);  // (the path's own coordinates)
        if (!std::isnan(lastAngle)) turned += std::remainder(angle - lastAngle, 2 * std::numbers::pi_v<float>);
        lastAngle = angle;
        outlines.insert(std::hash<std::string>{}(std::to_string(int(c.paths[2].width * 4)) + "x" + std::to_string(int(c.paths[2].height * 4))));
    }
    CHECK(jump > 0.2f && jump < 4);       // always on the move, never a leap (not even where the cycle starts again)
    CHECK(outlines.size() > 10);          // and its outline changes
    float turns = turned / (2 * std::numbers::pi_v<float>);
    CHECK(turns > 10 && turns < 12);      // a quarter turn a morph (28: 7 turns) on top of a turn every 4.7 s
    rule.onNodeWithTag("belirsiz").assertTextEquals("loading");
}

TEST(short_navigation_bar_ripples_start_under_the_finger) {
    auto arrangement = mutableStateOf(ShortNavigationBarArrangement::EqualWeight);
    KompozTestRule rule([&] {
        ShortNavigationBar(Modifier(), kompoz::arrangement = arrangement.get(), [=] {
            ShortNavigationBarItem(true, [] {}, [] { Box(Modifier().size(24)); }, [] { Text("Ana"); }, Modifier().testTag("ana"));
            ShortNavigationBarItem(false, [] {}, [] { Box(Modifier().size(24)); }, [] { Text("Ara"); });
        });
    }, {400, 300});
    auto rippleAt = [&](Offset at) {
        rule.host().pointerDown(at);
        rule.advanceFrame();
        testing::RecordingCanvas first;
        rule.host().draw(first);  // (a ripple starts when it is first drawn)
        rule.advanceFrame();
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        bool found = false;
        for (size_t i = 0; i < canvas.rects.size(); ++i) {
            Rect r = canvas.rects[i];
            found |= near(r.width, r.height, 0.01f) && canvas.rectColors[i].alpha() < 0.2f && near(r.center().x, at.x, 3) && near(r.center().y, at.y, 3);
        }
        rule.host().pointerUp(at);
        rule.waitForIdle();
        return found;
    };
    // Its icon on top: the 56 × 32 pill above the label.
    Rect label = rule.onNodeWithText("Ana").bounds();
    CHECK(rippleAt({label.center().x + 12, label.y - 20}));
    // Its icon at the start: the pill around both.
    arrangement.set(ShortNavigationBarArrangement::Centered);
    rule.waitForIdle();
    label = rule.onNodeWithText("Ana").bounds();
    CHECK(rippleAt({label.center().x, label.center().y + 6}));
}

TEST(short_navigation_bar_shares_the_width_or_centres_its_items) {
    auto selected = mutableStateOf(0);
    auto arrangement = mutableStateOf(std::optional<ShortNavigationBarArrangement>(ShortNavigationBarArrangement::EqualWeight));
    ColorScheme cs = lightColorScheme();
    auto bar = [&] {
        ShortNavigationBar(Modifier().testTag("çubuk"), kompoz::arrangement = arrangement.get(), windowInsets = WindowInsets{}, [=] {
            const char* labels[] = {"Ana", "Ara", "Profil"};
            for (int i = 0; i < 3; ++i)
                ShortNavigationBarItem(selected.get() == i, [selected, i] { selected.set(i); }, [] { Box(Modifier().size(24)); },
                                       [&, i] { Text(labels[i]); }, Modifier().testTag(labels[i]));
        });
    };
    KompozTestRule rule(bar, {360, 640});
    auto at = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    struct Look {
        std::vector<Rect> pills;  // the indicators drawn
        std::vector<float> radii;
        std::vector<std::pair<std::string, Color>> labels;
    };
    auto look = [&] {
        testing::RecordingCanvas c;
        rule.host().draw(c);
        Look out;
        for (size_t i = 0; i < c.rects.size(); ++i)
            if (c.rectColors[i] == cs.secondaryContainer) out.pills.push_back(c.rects[i]), out.radii.push_back(c.rectRadii[i]);
        for (size_t i = 0; i < c.texts.size(); ++i) out.labels.push_back({c.texts[i], c.colors[i]});
        return out;
    };
    CHECK(sameRect(at("çubuk"), {0, 0, 360, 64}) && sameRect(at("Ana"), {0, 0, 120, 64}) && sameRect(at("Profil"), {240, 0, 120, 64}));
    Look first = look();
    // Behind the icon, above the label: 32 + 4 + 16 (labelMedium's line) centered in 64.
    CHECK(first.pills.size() == 1 && sameRect(first.pills[0], {32, 6, 56, 32}) && near(first.radii[0], 16));
    CHECK(first.labels.size() == 3 && first.labels[0].second == cs.secondary && first.labels[1].second == cs.onSurfaceVariant);
    rule.onNodeWithTag("Ana").assertIsSelected();
    rule.onNodeWithTag("Ara").assertIsNotSelected();
    int tabs = 0;
    for (const auto& n : rule.host().semanticsTree()) tabs += n.role == SemanticsRole::Tab;
    CHECK(tabs == 3);  // tabs to accessibility services

    tap(rule, at("Ara").center());
    rule.advanceFrame();
    Look growing = look();
    CHECK(selected.peek() == 1 && growing.pills.size() >= 1);
    if (!growing.pills.empty()) {
        Rect p = growing.pills.back();
        CHECK(p.width > 1 && p.width < 55 && near(p.center().x, 180));  // from the middle out
    }
    rule.waitForIdle();
    Look second = look();
    CHECK(second.pills.size() == 1 && sameRect(second.pills[0], {152, 6, 56, 32}));

    arrangement.set(ShortNavigationBarArrangement::Centered);
    rule.waitForIdle();
    // As wide as the widest (16 + 24 icon + 4 + "Profil" 39 + 16), together in the middle.
    CHECK(sameRect(at("Ana"), {32, 0, 99, 64}) && sameRect(at("Ara"), {131, 0, 99, 64}) && sameRect(at("Profil"), {230, 0, 99, 64}));  // (31.5… at whole px)
    Look centered = look();  // round icon and label ("Ara" 19.5, rounded up)
    CHECK(centered.pills.size() == 1 && sameRect(centered.pills[0], {141, 12, 80, 40}) && near(centered.radii[0], 20));

    arrangement.set(std::nullopt);  // by the window: compact shares the width
    rule.waitForIdle();
    CHECK(sameRect(at("Ana"), {0, 0, 120, 64}));
    KompozTestRule wide(bar, {700, 400});  // medium and up: centered
    CHECK(near(wide.onNodeWithTag("Ana").bounds().width, 99) && wide.onNodeWithTag("Ana").bounds().x > 200);
}

TEST(layouts_that_measure_twice_probe_first_so_sizes_settle) {
    MutableInteractionSource first, second;
    auto squeezed = mutableStateOf(0.f), item = mutableStateOf(0.f), label = mutableStateOf(0.f);
    auto reports = std::make_shared<int>(0);
    KompozTestRule rule([&] {
        Column([=, &first, &second] {
            ButtonGroup([&](const ButtonGroupScope& group) {
                Button([] {}, group.animateWidth(first).testTag("a"), interactionSource = first, [] { Text("Önceki"); });
                Button([] {}, group.animateWidth(second).onSizeChanged([squeezed, reports](Size s) {
                    ++*reports;
                    squeezed.set(s.width);
                }), interactionSource = second, [] { Text("Oynat"); });
            });
            ShortNavigationBar(Modifier(), arrangement = ShortNavigationBarArrangement::Centered, windowInsets = WindowInsets{}, [=] {
                ShortNavigationBarItem(true, [] {}, [] {}, [] { Text("Ana"); }, Modifier().onSizeChanged([item, reports](Size s) {
                    ++*reports;
                    item.set(s.width);
                }));
                ShortNavigationBarItem(false, [] {}, [] {}, [] { Text("Uzun sekme"); });
            });
            Button([] {}, Modifier().width(16), [=] {  // narrower than its label: the padding gone, the label wraps
                Text("Dar", Modifier().onSizeChanged([label, reports](Size s) {
                    ++*reports;
                    label.set(s.height);
                }));
            });
            Text(std::format("{} {} {}", squeezed.get(), item.get(), label.get()));  // reads them: a change recomposes
        });
    });
    rule.host().pointerDown(rule.onNodeWithTag("a").bounds().center());
    rule.advanceTimeBy(600);  // held and settled: the second button squeezed
    int settled = *reports;
    rule.advanceTimeBy(300);
    CHECK(*reports == settled);  // told once of each size, not of a size measured on the way
    // The sizes they ended up with: 84 less 15% of 91 (labelLarge's letters 7.1 wide), the widest
    // item's 16 + 65 + 16.
    CHECK(near(squeezed.peek(), 70.35f) && near(item.peek(), 97));
}

TEST(wide_navigation_rail_widens_and_puts_the_labels_after_the_icons) {
    WideNavigationRailState rail;
    auto selected = mutableStateOf(0);
    ColorScheme cs = lightColorScheme();
    KompozTestRule rule([&] {
        WideNavigationRail(Modifier().testTag("ray"), state = rail, header = [] { Box(Modifier().size(40).testTag("başlık")); }, windowInsets = WindowInsets{}, [=] {
            const char* labels[] = {"Gelen", "Giden"};
            for (int i = 0; i < 2; ++i)
                WideNavigationRailItem(selected.get() == i, [selected, i] { selected.set(i); }, [] { Box(Modifier().size(24)); },
                                       [&, i] { Text(labels[i]); }, Modifier().testTag(labels[i]));
        });
    }, {400, 600});
    auto at = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    auto pills = [&] {
        testing::RecordingCanvas c;
        rule.host().draw(c);
        std::vector<std::pair<Rect, float>> out;
        for (size_t i = 0; i < c.rects.size(); ++i)
            if (c.rectColors[i] == cs.secondaryContainer) out.push_back({c.rects[i], c.rectRadii[i]});
        return out;
    };
    // Collapsed: 96 dp, the header in the middle, each icon above its label.
    CHECK(sameRect(at("ray"), {0, 0, 96, 600}) && sameRect(at("başlık"), {28, 44, 40, 40}));
    CHECK(sameRect(at("Gelen"), {0, 124, 96, 64}) && sameRect(at("Giden"), {0, 192, 96, 64}));
    auto collapsed = pills();
    CHECK(collapsed.size() == 1 && sameRect(collapsed[0].first, {20, 130, 56, 32}) && near(collapsed[0].second, 16));  // 6 dp down
    rule.onNodeWithTag("Gelen").assertIsSelected();

    rail.expand();
    rule.advanceFrame();
    rule.advanceFrame();
    float widening = at("ray").width;
    CHECK(widening > 97 && widening < 219 && rail.isExpanded());  // on its way
    rule.waitForIdle();
    // Expanded: 220 dp, items 56 dp tall from 20 dp in, the label after the icon and the indicator round both.
    CHECK(sameRect(at("ray"), {0, 0, 220, 600}) && near(at("başlık").x, 20));
    CHECK(sameRect(at("Gelen"), {0, 124, 220, 56}) && sameRect(at("Giden"), {0, 180, 220, 56}));
    auto open = pills();
    CHECK(open.size() == 1 && sameRect(open[0].first, {20, 124, 16 + 24 + 8 + 36 + 16, 56}) && near(open[0].second, 28));  // 35.5 rounded up

    tap(rule, at("Giden").center());
    rule.waitForIdle();
    CHECK(selected.peek() == 1 && pills().size() == 1 && near(pills()[0].first.y, 180));
    rail.toggle();
    rule.waitForIdle();
    CHECK(!rail.isExpanded() && sameRect(at("ray"), {0, 0, 96, 600}) && sameRect(at("Giden"), {0, 192, 96, 64}));
}

TEST(supporting_pane_scaffold_puts_its_supporting_pane_at_the_end_or_slides_it_in) {
    std::optional<SupportingPaneScaffoldNavigator<int>> nav;
    auto scaffold = [&] {
        auto n = rememberSupportingPaneScaffoldNavigator<int>();
        nav = n;
        SupportingPaneScaffold(
            n,
            [&] {
                Column([=] {
                    Text("Makale", Modifier().testTag("ana"));
                    Text("İlgili", Modifier().clickable([n] { n.navigateTo(SupportingPaneScaffoldRole::Supporting, 7); }).testTag("aç"));
                });
            },
            [&](const std::optional<int>& item) { Text(item ? std::format("Destek {}", *item) : "Destek", Modifier().testTag("destek")); });
    };
    {
        KompozTestRule rule(scaffold, {400, 800});  // compact: the main pane
        CHECK(rule.onNodeWithTag("ana").exists() && !rule.onNodeWithTag("destek").exists() && !nav->canNavigateBack());
        tap(rule, rule.onNodeWithTag("aç").bounds().center());
        rule.advanceTimeBy(48);
        CHECK(rule.onNodeWithText("Destek 7").bounds().x > 10);  // sliding in from the end
        rule.waitForIdle();
        CHECK(!rule.onNodeWithTag("ana").exists() && near(rule.onNodeWithText("Destek 7").bounds().x, 0));
        CHECK(nav->currentDestination().pane == SupportingPaneScaffoldRole::Supporting && nav->supportingKey() == 7);
        CHECK(rule.host().keyDown(Key::Escape));  // Back: the main pane again
        rule.waitForIdle();
        CHECK(rule.onNodeWithTag("ana").exists() && !rule.onNodeWithTag("destek").exists() && !nav->canNavigateBack());
    }
    {
        KompozTestRule rule(scaffold, {1000, 800});  // expanded: side by side, the supporting pane at the end
        CHECK(rule.onNodeWithTag("ana").exists() && rule.onNodeWithText("Destek").exists());
        CHECK(near(rule.onNodeWithTag("destek").bounds().x, 1000 - 360) && near(rule.onNodeWithTag("ana").bounds().x, 0));
        nav->navigateTo(SupportingPaneScaffoldRole::Supporting, 3);
        rule.waitForIdle();
        CHECK(rule.onNodeWithText("Destek 3").exists() && rule.onNodeWithTag("ana").exists());
    }
    {
        KompozTestRule rule([&] {  // two panes asked for, wherever: and right to left, the supporting one on the left
            KompozitionLocalProvider({LocalLayoutDirection.provides(LayoutDirection::Rtl)}, [&] {
                auto n = rememberSupportingPaneScaffoldNavigator<int>();
                SupportingPaneScaffold(n, [] { Text("Makale", Modifier().testTag("ana")); }, [](const std::optional<int>&) { Text("Destek", Modifier().testTag("destek")); },
                                            Modifier(), {.maxHorizontalPartitions = 2, .supportingPaneWidth = 200});
            });
        }, {600, 800});
        auto pane = [&](const char* tag) { return rule.onNodeWithTag(tag).node()->parent->bounds(); };  // the box it is in
        CHECK(sameRect(pane("destek"), {0, 0, 200, 800}) && sameRect(pane("ana"), {224, 0, 376, 800}));
    }
}

TEST(modal_wide_navigation_rail_opens_over_the_content_with_a_scrim) {
    WideNavigationRailState rail;
    auto picked = mutableStateOf(0);
    auto hide = mutableStateOf(false);
    ColorScheme cs = lightColorScheme();
    KompozTestRule rule([&] {
        Row(Modifier().fillMaxSize(), [=, &rail] {
            ModalWideNavigationRail(Modifier(), state = rail, hideOnCollapse = hide.get(), windowInsets = WindowInsets{}, [=] {
                for (int i = 0; i < 2; ++i)
                    WideNavigationRailItem(picked.get() == i, [picked, i] { picked.set(i); }, [] { Box(Modifier().size(24)); },
                                           [i] { Text(i == 0 ? "Gelen" : "Giden"); }, Modifier().testTag(i == 0 ? "gelen" : "giden"));
            });
            Box(Modifier().weight(1).fillMaxHeight().testTag("içerik"));
        });
    }, {400, 600});
    auto items = [&] { return rule.onAllNodesWithTag("gelen"); };
    CHECK(items().size() == 1 && near(items()[0].bounds().width, 96) && near(rule.onNodeWithTag("içerik").bounds().x, 96));  // collapsed in place

    rail.expand();
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(items().size() == 2);  // the one in place, and the expanded one over everything
    float sliding = items().size() == 2 ? std::min(items()[0].bounds().x, items()[1].bounds().x) : 0;
    CHECK(sliding < -10);  // coming in from the start
    rule.waitForIdle();
    testing::RecordingCanvas c;
    rule.host().draw(c);
    bool scrim = false, sheet = false;
    for (size_t i = 0; i < c.rects.size(); ++i) {
        scrim |= sameRect(c.rects[i], {0, 0, 400, 600}) && near(c.rectColors[i].alpha(), 0.32f, 0.01f);
        sheet |= sameRect(c.rects[i], {0, 0, 220, 600}) && c.rectColors[i] == cs.surfaceContainer && near(c.rectCorners[i].topRight, 16) &&
                 near(c.rectCorners[i].topLeft, 0);
    }
    CHECK(scrim && sheet);
    CHECK(items().size() == 2 && near(std::max(items()[0].bounds().width, items()[1].bounds().width), 220));
    CHECK(near(rule.onNodeWithTag("içerik").bounds().x, 96));  // the content doesn't move

    tap(rule, {350, 300});  // the scrim: collapsed
    rule.waitForIdle();
    CHECK(!rail.isExpanded() && items().size() == 1);
    rail.expand();
    rule.waitForIdle();
    CHECK(rule.host().keyDown(Key::Escape));  // Back too
    rule.waitForIdle();
    CHECK(!rail.isExpanded() && items().size() == 1);

    hide.set(true);  // nothing in place while collapsed
    rule.waitForIdle();
    CHECK(items().size() == 0 && near(rule.onNodeWithTag("içerik").bounds().x, 0));
    rail.expand();
    rule.waitForIdle();
    CHECK(items().size() == 1 && near(items()[0].bounds().width, 220));
    tap(rule, {items()[0].bounds().center().x, 500});  // on the rail but not an item: stays open
    rule.waitForIdle();
    CHECK(rail.isExpanded());
}

TEST(expressive_fabs_come_in_sizes_and_extended_ones_narrow_to_their_icon) {
    auto expanded = mutableStateOf(true);
    auto clicks = std::make_shared<int>(0);
    ColorScheme cs = lightColorScheme();
    KompozTestRule rule([&] {
        Column([=] {
            MediumFloatingActionButton([clicks] { ++*clicks; }, Modifier().testTag("orta"), [] { Box(Modifier().size(28)); });
            SmallExtendedFloatingActionButton([clicks] { ++*clicks; }, Icons::Filled::Add, "Yeni", Modifier().testTag("küçük"), kompoz::expanded = expanded.get());
            MediumExtendedFloatingActionButton([] {}, Icons::Filled::Edit, "Yaz", Modifier().testTag("orta-uzun"), kompoz::expanded = expanded.get());
            LargeExtendedFloatingActionButton([] {}, Icons::Filled::Edit, "Yaz", Modifier().testTag("büyük"), kompoz::expanded = expanded.get());
        });
    });
    auto at = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    auto fill = [&](Rect b) {
        testing::RecordingCanvas c;
        rule.host().draw(c);
        for (size_t i = 0; i < c.rects.size(); ++i)
            if (sameRect(c.rects[i], b)) return std::pair{c.rectRadii[i], c.rectColors[i]};
        return std::pair{-1.f, Color{}};
    };
    CHECK(sameRect(at("orta"), {0, 0, 80, 80}) && near(fill(at("orta")).first, 20) && fill(at("orta")).second == cs.primaryContainer);
    // Expanded: padding, icon, gap, label, padding (labels titleMedium / titleLarge / headlineSmall).
    CHECK(sameRect(at("küçük"), {0, 80, 16 + 24 + 8 + 33 + 16, 56}) && near(fill(at("küçük")).first, 16));  // 32.6 rounded up
    CHECK(sameRect(at("orta-uzun"), {0, 136, 26 + 28 + 12 + 33 + 26, 80}) && near(fill(at("orta-uzun")).first, 20));
    CHECK(sameRect(at("büyük"), {0, 216, 28 + 36 + 16 + 36 + 28, 96}) && near(fill(at("büyük")).first, 28));
    auto texts = rule.drawnTexts();
    CHECK(std::count(texts.begin(), texts.end(), "Yeni") == 1);
    rule.onNodeWithContentDescription("Yeni").assertHasClickAction();

    expanded.set(false);
    rule.advanceFrame();
    rule.advanceFrame();
    float narrowing = at("küçük").width;
    CHECK(narrowing < 95 && narrowing > 57);  // on its way
    rule.waitForIdle();
    // Collapsed: square FABs around their icons, the labels gone.
    CHECK(sameRect(at("küçük"), {0, 80, 56, 56}) && sameRect(at("orta-uzun"), {0, 136, 80, 80}) && sameRect(at("büyük"), {0, 216, 96, 96}));
    Rect icon = rule.onNodeWithTag("büyük").node()->children[0]->bounds();
    CHECK(near(icon.x, 30) && near(icon.y, 216 + 30));  // in the middle
    texts = rule.drawnTexts();
    CHECK(std::count(texts.begin(), texts.end(), "Yeni") == 0);
    tap(rule, at("küçük").center());
    tap(rule, at("orta").center());
    CHECK(*clicks == 2);
}

TEST(flexible_top_app_bars_are_bigger_and_place_their_title_across) {
    KompozTestRule rule([&] {
        Column([=] {
            MediumFlexibleTopAppBar(title = [] { Text("Notlar"); }, windowInsets = WindowInsets{},
                                    modifier = Modifier().testTag("orta-çubuk"));
            MediumFlexibleTopAppBar(title = [] { Text("Notlar"); }, subtitle = [] { Text("12 not"); }, windowInsets = WindowInsets{},
                                    modifier = Modifier().testTag("alt-yazılı"));
            LargeFlexibleTopAppBar(title = [] { Text("Gelen"); },
                                   windowInsets = WindowInsets{},
                                   titleHorizontalAlignment = Alignment::CenterHorizontally,
                                   modifier = Modifier().testTag("büyük-çubuk"));
            LargeFlexibleTopAppBar(title = [] { Text("Giden"); },
                                   subtitle = [] { Text("2 ileti"); },
                                   windowInsets = WindowInsets{},
                                   titleHorizontalAlignment = Alignment::End,
                                   modifier = Modifier().testTag("son-çubuk"));
        });
    }, {400, 1000});
    auto at = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    CHECK(near(at("orta-çubuk").height, 112) && near(at("alt-yazılı").height, 136));
    CHECK(near(at("büyük-çubuk").height, 120) && near(at("son-çubuk").height, 152));
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::map<std::string, float> sizes;
    for (size_t i = 0; i < canvas.texts.size(); ++i) sizes[canvas.texts[i]] = std::max(sizes[canvas.texts[i]], canvas.fonts[i].size);
    CHECK(near(sizes["Notlar"], 28) && near(sizes["12 not"], 14) && near(sizes["Gelen"], 36) && near(sizes["2 ileti"], 16));
    // The large titles (fake glyphs half an em wide): Start's 16 dp in, centered, 16 dp from the end.
    auto largeAt = [&](const std::string& text, float size) {
        for (size_t i = 0; i < canvas.texts.size(); ++i)
            if (canvas.texts[i] == text && near(canvas.fonts[i].size, size)) return canvas.baselines[i].x;
        return -1.f;
    };
    CHECK(near(largeAt("Notlar", 28), 16) && near(largeAt("Gelen", 36), 200 - 45) && near(largeAt("Giden", 36), 400 - 16 - 90));
    CHECK(near(largeAt("2 ileti", 16), 400 - 16 - 58));  // its subtitle at the end too (7 letters of 8.15, rounded up)
}

TEST(app_bar_rows_put_what_does_not_fit_in_a_menu) {
    auto width = mutableStateOf(200.f);
    auto maxItems = mutableStateOf(std::numeric_limits<int>::max());
    std::vector<std::string> clicked;
    bool starred = false;
    const char* names[] = {"Bir", "İki", "Üç", "Dört", "Beş"};
    const ImageVector* icons[] = {&Icons::Filled::Add, &Icons::Filled::Edit, &Icons::Filled::Share, &Icons::Filled::Delete, &Icons::Filled::Star};
    KompozTestRule rule([&] {
        Box(Modifier().width(width.get()), [=, &clicked, &icons, &names, &starred] {
            AppBarRow([&](AppBarScope& s) {
                for (int i = 0; i < 4; ++i)
                    s.clickableItem([&, i] { clicked.push_back(names[i]); }, [i, &names, &icons] { Icon(*icons[i], names[i]); },
                                    std::string(names[i]) + " öğesi");  // the menu's label
                s.toggleableItem(starred, [&](bool v) { starred = v; }, [] { Icon(Icons::Filled::Star, "Beş"); }, "Beş öğesi");
            }, Modifier().testTag("satır"), {.maxItemCount = maxItems.get()});
        });
    }, {400, 800});
    auto shown = [&](const char* name) {  // drawn in the row (the ones left out are composed, not placed)
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        const ImageVector& icon = std::string(name) == "More options" ? Icons::Filled::MoreVert
                                                                            : *icons[std::find_if(std::begin(names), std::end(names),
                                                                                                  [&](const char* n) { return std::string(n) == name; }) -
                                                                                     std::begin(names)];
        return std::ranges::count(canvas.vectors, icon.id()) > 0;
    };
    // 200 dp: room kept for the ⋮ (48): three of them, the rest in its menu.
    CHECK(shown("Bir") && shown("Üç") && !shown("Dört") && !shown("Beş") && shown("More options"));
    CHECK(near(rule.onNodeWithTag("satır").bounds().width, 4 * 48));
    rule.onNodeWithContentDescription("More options").performClick();
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Dört öğesi").exists() && rule.onNodeWithText("Beş öğesi").exists() && !rule.onNodeWithText("Üç öğesi").exists());
    rule.onNodeWithText("Beş öğesi").performClick();  // a toggle from the menu: flipped, the menu gone
    rule.waitForIdle();
    CHECK(starred && !rule.onNodeWithText("Dört öğesi").exists());
    rule.onNodeWithContentDescription("More options").performClick();
    rule.waitForIdle();
    rule.onNodeWithText("Dört öğesi").performClick();
    rule.waitForIdle();
    CHECK((clicked == std::vector<std::string>{"Dört"}) && !rule.onNodeWithText("Beş öğesi").exists());  // and the menu closed
    width.set(240);  // four fit, and the last one takes the button's room: no menu
    rule.waitForIdle();
    CHECK(shown("Beş") && !shown("More options") && near(rule.onNodeWithTag("satır").bounds().width, 5 * 48));
    maxItems.set(3);  // three slots: two, and the button
    rule.waitForIdle();
    CHECK(shown("İki") && !shown("Üç") && shown("More options"));
}

TEST(app_bar_columns_put_what_does_not_fit_in_a_menu_below) {
    int clicked = -1;
    KompozTestRule rule([&] {
        Box(Modifier().height(150), [=, &clicked] {
            AppBarColumn([&](AppBarScope& s) {
                s.clickableItem([&] { clicked = 0; }, [] { Icon(Icons::Filled::Add, "Ekle"); }, "Ekle öğesi");
                s.clickableItem([&] { clicked = 1; }, [] { Icon(Icons::Filled::Edit, "Düzenle"); }, "Düzenle öğesi");
                s.clickableItem([&] { clicked = 2; }, [] { Icon(Icons::Filled::Share, "Paylaş"); }, "Paylaş öğesi");
                s.clickableItem([&] { clicked = 3; }, [] { Icon(Icons::Filled::Delete, "Sil"); }, "Sil öğesi");
            }, Modifier().testTag("sütun"));
        });
    }, {400, 800});
    // 150 dp tall: 48 kept for the ⋮, two fit above it.
    Rect column = rule.onNodeWithTag("sütun").bounds();
    CHECK(near(column.height, 3 * 48) && near(column.width, 48));
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    auto drawn = [&](const ImageVector& v) { return std::ranges::count(canvas.vectors, v.id()) > 0; };
    CHECK(drawn(Icons::Filled::Add) && drawn(Icons::Filled::Edit) && !drawn(Icons::Filled::Share) && drawn(Icons::Filled::MoreVert));
    CHECK(near(rule.onNodeWithContentDescription("More options").bounds().y, column.y + 2 * 48 + 12));  // at the bottom
    rule.onNodeWithContentDescription("More options").performClick();
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Paylaş öğesi").exists() && rule.onNodeWithText("Sil öğesi").exists() && !rule.onNodeWithText("Düzenle öğesi").exists());
    rule.onNodeWithText("Sil öğesi").performClick();
    CHECK(clicked == 3);
}

TEST(top_app_bars_show_a_subtitle_under_the_title) {
    ColorScheme cs = lightColorScheme();
    KompozTestRule rule([&] {
        Column([=] {
            TopAppBar(title = [] { Text("Gelen kutusu", Modifier().testTag("başlık")); },
                      subtitle = [] { Text("3 okunmamış", Modifier().testTag("alt")); });
            CenterAlignedTopAppBar(title = [] { Text("Takvim", Modifier().testTag("orta-başlık")); },
                                   subtitle = [] { Text("Ekim", Modifier().testTag("orta-alt")); });
            MediumTopAppBar(title = [] { Text("Notlar", Modifier().testTag("m-başlık")); }, subtitle = [] { Text("12 not", Modifier().testTag("m-alt")); },
                            modifier = Modifier().testTag("orta-çubuk"));
        });
    }, {400, 800});
    auto at = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    // Small: the subtitle (12 sp) right under the title (22 sp), the two in the middle of the 64 dp bar.
    Rect title = at("başlık"), sub = at("alt");
    CHECK(near(sub.y, title.bottom()) && near(sub.x, title.x) && near(title.x, 16));
    CHECK(near(title.y, (64 - 28 - 16) / 2) && near(sub.height, 16));  // titleLarge's and labelMedium's lines
    testing::RecordingCanvas c;
    rule.host().draw(c);
    bool told = false;
    for (size_t i = 0; i < c.texts.size(); ++i)
        if (c.texts[i] == "3 okunmamış") told = c.colors[i] == cs.onSurfaceVariant && near(c.fonts[i].size, 12);
    CHECK(told);
    bool regular = false;  // the title in titleLarge, at the regular weight
    for (size_t i = 0; i < c.texts.size(); ++i)
        if (c.texts[i] == "Gelen kutusu") regular = c.fonts[i].weight == FontWeight::Normal && near(c.fonts[i].size, 22);
    CHECK(regular);
    // Centered: both in the middle.
    CHECK(near(at("orta-başlık").center().x, 200) && near(at("orta-alt").center().x, 200) && near(at("orta-alt").y, at("orta-başlık").bottom()));
    // Medium: 24 dp taller for it, the subtitle under the large title, 24 dp above the bottom.
    Rect bar = at("orta-çubuk");
    CHECK(near(bar.height, 112 + 24));
    auto subs = rule.onAllNodesWithTag("m-alt");  // the small one in the top row (faded in as it collapses) and the large one's
    CHECK(subs.size() == 2);
    float lowest = 0;
    for (size_t i = 0; i < subs.size(); ++i) lowest = std::max(lowest, subs[i].bounds().bottom());
    CHECK(near(lowest, bar.bottom() - 24));
}

TEST(bottom_app_bars_spread_out_and_leave_as_the_content_scrolls_on) {
    auto flexible = mutableStateOf(true);
    BottomAppBarScrollBehavior* behavior = nullptr;
    KompozTestRule rule([&] {
        static BottomAppBarScrollBehavior kept;
        kept = BottomAppBarDefaults::exitAlwaysScrollBehavior();
        behavior = &kept;
        Scaffold(Modifier().fillMaxSize().nestedScroll(kept.nestedScrollConnection),
                 bottomBar = [&] {
                    if (flexible.get())
                        FlexibleBottomAppBar(Modifier().testTag("çubuk"), scrollBehavior = kept, windowInsets = false, [] {
                            for (const char* tag : {"a", "b", "c"}) Box(Modifier().size(48).testTag(tag));
                        });
                    else
                        BottomAppBar(actions = [] { Box(Modifier().size(48).testTag("a")); }, windowInsets = false, scrollBehavior = kept,
                                     modifier = Modifier().testTag("çubuk"));
                },
                 [](PaddingValues padding) {
                     LazyColumn(Modifier().fillMaxSize(), contentPadding = padding, [] {
                         items(60, [](int) { Box(Modifier().fillMaxWidth().height(60)); });
                     });
                 });
    }, {400, 600});
    auto at = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    // Spread out across its 64 dp, 16 dp in from the sides.
    CHECK(sameRect(at("çubuk"), {0, 536, 400, 64}) && near(at("a").x, 16) && near(at("b").x, 176) && near(at("c").x, 336));
    CHECK(near(behavior->state.offsetLimit(), 64));
    rule.swipe({200, 300}, {200, 270}, 10);  // forwards: it slides down as far
    rule.advanceFrame();
    float went = behavior->state.offset();
    CHECK(went > 20 && went < 30.5f && near(at("çubuk").height, 64 - went) && near(at("a").y, 536 + went + 8));
    rule.swipe({200, 400}, {200, 250}, 10);  // past it: gone
    rule.waitForIdle();
    CHECK(near(behavior->state.offset(), 64) && near(at("çubuk").height, 0));
    rule.host().pointerDown({200, 300});  // back a little over half way, held, let go: all the way back
    for (int i = 1; i <= 8; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({200, 300 + 6.5f * float(i)});
    }
    for (int i = 0; i < 10; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({200, 352});
    }
    float halfway = behavior->state.offset();
    rule.host().pointerUp({200, 352});
    rule.waitForIdle();
    CHECK(halfway > 5 && halfway < 32 && near(behavior->state.offset(), 0) && near(at("çubuk").height, 64));

    flexible.set(false);  // the classic one leaves the same way, 80 dp of it
    rule.waitForIdle();
    CHECK(near(at("çubuk").height, 80) && near(behavior->state.offsetLimit(), 80));
    rule.swipe({200, 400}, {200, 250}, 10);
    rule.waitForIdle();
    CHECK(near(behavior->state.offset(), 80) && near(at("çubuk").height, 0));
}

TEST(vertical_slider_grows_upwards_and_follows_a_vertical_drag) {
    auto value = mutableStateOf(0.25f), reversed = mutableStateOf(0.5f);
    ColorScheme cs = lightColorScheme();
    KompozTestRule rule([&] {
        Row(Modifier().height(220), [=] {
            VerticalSlider(value.get(), [value](float v) { value.set(v); }, Modifier().testTag("dikey"));
            VerticalSlider(reversed.get(), [reversed](float v) { reversed.set(v); }, Modifier().testTag("ters"), steps = 3, reverseDirection = true);
        });
    }, {400, 600});
    Rect slider = rule.onNodeWithTag("dikey").bounds();
    CHECK(sameRect(slider, {0, 0, 48, 220}) && sameRect(rule.onNodeWithTag("ters").bounds(), {48, 0, 48, 220}));  // 48 dp to touch
    auto thumbOf = [&](float x) {  // the thumb drawn in the column at x: its centre
        testing::RecordingCanvas c;
        rule.host().draw(c);
        Offset best{-1, -1};
        for (size_t i = 0; i < c.rects.size(); ++i)
            if (near(c.rects[i].width, 20) && near(c.rects[i].height, 20) && near(c.rects[i].center().x, x) && c.rectColors[i] == cs.primary)
                best = c.rects[i].center();
        return best;
    };
    // The track runs from 10 dp in at the bottom (the minimum) to 10 dp in at the top.
    CHECK(near(thumbOf(24).y, 210 - 200 * 0.25f));
    CHECK(near(thumbOf(72).y, 10 + 200 * 0.5f));  // reversed: the minimum at the top
    tap(rule, {22, 60});  // a tap sets it: 150 of 200 dp up
    CHECK(near(value.peek(), 0.75f, 0.01f));
    rule.host().pointerDown({22, 160});  // a vertical drag moves it
    for (int i = 1; i <= 10; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({22, 160 - 10.f * float(i)});
    }
    rule.host().pointerUp({22, 60});
    rule.waitForIdle();
    CHECK(near(value.peek(), 0.75f, 0.01f));
    rule.host().pointerDown({22, 100});  // sideways does nothing
    for (int i = 1; i <= 10; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({22 + 10.f * float(i), 100});
    }
    rule.host().pointerUp({122, 100});
    rule.waitForIdle();
    CHECK(near(value.peek(), 0.55f, 0.01f));  // (only the press set it)
    tap(rule, {66, 10 + 200 * 0.3f});  // steps: on the nearest of five
    CHECK(near(reversed.peek(), 0.25f, 0.01f));
}

TEST(button_group_puts_what_does_not_fit_into_a_menu) {
    auto log = std::make_shared<std::vector<std::string>>();
    auto cut = mutableStateOf(false);
    auto width = mutableStateOf(400.f);
    KompozTestRule rule([&] {
        Box(Modifier().width(width.get()), [=] {
            ButtonGroup({{.label = "Kopyala", .onClick = [log] { log->push_back("kopyala"); }},
                         {.label = "Yapıştır", .onClick = [log] { log->push_back("yapıştır"); }},
                         {.label = "Kes", .checked = cut.get(), .onCheckedChange = [cut](bool on) { cut.set(on); }},
                         {.label = "Sil", .onClick = [log] { log->push_back("sil"); }},
                         {.label = "Paylaş", .onClick = [log] { log->push_back("paylaş"); }}});
        });
    }, {600, 800});
    auto shown = [&](const char* text) {  // drawn on the screen (the widths are measured out of sight too)
        auto all = rule.onAllNodesWithText(text);
        for (size_t i = 0; i < all.size(); ++i)
            if (all[i].bounds().width > 0) return true;
        return false;
    };
    auto drawn = [&](const char* text) {
        auto texts = rule.drawnTexts();
        return std::count(texts.begin(), texts.end(), text) > 0;
    };
    // 97 + 104 + 69 dp of buttons (12 apart) fit with the ⋮ button in 400; Sil and Paylaş don't.
    CHECK(drawn("Kopyala") && drawn("Yapıştır") && drawn("Kes") && !drawn("Sil") && !drawn("Paylaş") && shown("Kes"));
    CHECK(rule.onNodeWithContentDescription("More options").exists());
    tap(rule, rule.onNodeWithText("Kopyala", true).bounds().center());
    tap(rule, rule.onNodeWithContentDescription("More options").bounds().center());  // the menu: the rest
    rule.waitForIdle();
    CHECK(drawn("Sil") && drawn("Paylaş"));
    auto items = rule.onAllNodesWithText("Paylaş");
    Rect item{};
    for (size_t i = 0; i < items.size(); ++i)
        if (items[i].bounds().width > 0) item = items[i].bounds();
    tap(rule, item.center());
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"kopyala", "paylaş"}) && !drawn("Sil"));  // picked, and the menu closed
    width.set(600);  // room for all: no ⋮
    rule.waitForIdle();
    CHECK(drawn("Sil") && drawn("Paylaş") && !rule.onNodeWithContentDescription("More options").exists());
    width.set(300);  // the toggle goes into the menu: there, a check mark once checked
    cut.set(true);
    rule.waitForIdle();
    CHECK(!drawn("Kes"));
    tap(rule, rule.onNodeWithContentDescription("More options").bounds().center());
    rule.waitForIdle();
    CHECK(drawn("Kes") && rule.onNodeWithContentDescription("Selected").exists());
    auto toggles = rule.onAllNodesWithText("Kes");
    Rect kes{};
    for (size_t i = 0; i < toggles.size(); ++i)
        if (toggles[i].bounds().width > 0) kes = toggles[i].bounds();
    tap(rule, kes.center());  // picked in the menu: it toggles
    rule.waitForIdle();
    CHECK(!cut.peek());
}

TEST(children_measured_but_not_placed_are_not_drawn_hit_or_told) {
    auto taps = std::make_shared<int>(0), positioned = std::make_shared<int>(0);
    KompozTestRule rule([&] {
        Layout(Modifier().size(200, 100), [&] {
            Box(Modifier().size(50).background(Color{1, 0, 0, 1}).testTag("yerleşen"));
            Box(Modifier().size(80).background(Color{0, 0, 1, 1}).clickable([taps] { ++*taps; }).semantics({.contentDescription = "gizli"})
                    .onGloballyPositioned([positioned](const LayoutCoordinates&) { ++*positioned; }).testTag("bekleyen"));
        }, [](const std::vector<Measurable>& m, const Constraints& c) {
            m[0].measure(c.loosen()).place(0, 0);
            m[1].measure(c.loosen());  // measured for its size only
            return Size{200, 100};
        });
    });
    CHECK(rule.onNodeWithTag("yerleşen").node()->isPlaced() && !rule.onNodeWithTag("bekleyen").node()->isPlaced());
    testing::RecordingCanvas c;
    rule.host().draw(c);
    bool red = false, blue = false;
    for (Color col : c.rectColors) red |= col == Color{1, 0, 0, 1}, blue |= col == Color{0, 0, 1, 1};
    CHECK(red && !blue);  // not drawn
    tap(rule, {60, 60});  // where it would be
    CHECK(*taps == 0);    // not hit
    bool told = false;
    for (const auto& n : rule.host().semanticsTree()) told |= n.label.find("gizli") != std::string::npos;
    CHECK(!told);          // not told to accessibility services
    CHECK(*positioned == 0);  // nor told where it is
}

TEST(switch_shows_an_icon_in_its_thumb_and_grows_it_while_held) {
    auto on = mutableStateOf(false);
    auto iconColor = std::make_shared<Color>();
    MutableInteractionSource source;
    ColorScheme cs = lightColorScheme();
    KompozTestRule rule([&] {
        Column([=, &source] {
            Switch(on.get(), [on](bool v) { on.set(v); }, Modifier().testTag("simgeli"),
                   interactionSource = source, thumbContent = [iconColor] {
                        *iconColor = LocalContentColor.current();
                        Box(Modifier().fillMaxSize().testTag("simge"));
                    });
            Switch(false, [](bool) {}, Modifier().testTag("düz"));
        });
    });
    auto thumbIn = [&](Rect area) {  // the round square drawn in the switch, smaller than its track
        testing::RecordingCanvas c;
        rule.host().draw(c);
        Rect found{};
        for (size_t i = 0; i < c.rects.size(); ++i) {
            const Rect& r = c.rects[i];
            if (near(r.width, r.height) && r.width < 30 && r.width > 1 && r.x >= area.x - 0.5f && r.right() <= area.right() + 0.5f &&
                r.y >= area.y - 0.5f && r.bottom() <= area.bottom() + 0.5f && near(c.rectRadii[i], r.width / 2))
                found = r;
        }
        return found;
    };
    // 52 x 32 in the middle of 48 dp of room to touch it.
    Rect withIcon = rule.onNodeWithTag("simgeli").bounds(), plain = rule.onNodeWithTag("düz").bounds();
    CHECK(sameRect(withIcon, {0, 0, 52, 48}) && sameRect(plain, {0, 48, 52, 48}));
    CHECK(sameRect(thumbIn(withIcon), {4, 12, 24, 24}));  // off, but an icon keeps it large
    CHECK(sameRect(thumbIn(plain), {8, 64, 16, 16}));     // off and plain: small
    CHECK(sameRect(rule.onNodeWithTag("simge").bounds(), {8, 16, 16, 16}) && *iconColor == cs.surfaceContainerHighest);
    tap(rule, withIcon.center());
    rule.waitForIdle();
    CHECK(on.peek() && sameRect(thumbIn(withIcon), {24, 12, 24, 24}));
    CHECK(sameRect(rule.onNodeWithTag("simge").bounds(), {28, 16, 16, 16}) && *iconColor == cs.onPrimaryContainer);  // with the thumb
    rule.host().pointerDown(withIcon.center());
    rule.advanceTimeBy(300);
    CHECK(source.collectIsPressedAsState() && sameRect(thumbIn(withIcon), {22, 10, 28, 28}));  // held: larger
    rule.host().pointerUp(withIcon.center());
    rule.waitForIdle();
    CHECK(!on.peek() && sameRect(thumbIn(withIcon), {4, 12, 24, 24}));
}

TEST(secure_text_field_shows_the_character_just_typed_for_a_moment) {
    std::optional<TextFieldState> secret, other;
    auto mode = mutableStateOf(TextObfuscationMode::RevealLastTyped);
    int submitted = 0;
    std::string clipboard = "önceki";
    std::optional<ImeOptions> keyboard;
    KompozTestRule rule([&] {
        auto s = rememberTextFieldState();
        secret = s;
        Column([=, &other, &submitted] {
            SecureTextField(s, Modifier().testTag("şifre"), label = "Parola", textObfuscationMode = mode.get(), onSubmit = [&] { ++submitted; });
            other = rememberTextFieldState("gizli");
            OutlinedSecureTextField(*other, Modifier().testTag("diğer"),
                                    textObfuscationCharacter = "*", inputTransformation = InputTransformation::maxLength(6));
        });
    }, {400, 800});
    rule.host().setCallbacks({.textInput = [&](bool active, Rect, const TextEditState&, const ImeOptions& o) {
                                  if (active) keyboard = o;
                              },
                              .getClipboard = [&] { return clipboard; },
                              .setClipboard = [&](const std::string& t) { clipboard = t; }});
    auto shows = [&](std::string_view text) {
        auto texts = rule.drawnTexts();
        return std::find(texts.begin(), texts.end(), text) != texts.end();
    };
    CHECK(shows("*****"));  // its own character
    {  // filled and outlined
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        Rect filled = rule.onNodeWithTag("şifre").bounds(), outlined = rule.onNodeWithTag("diğer").bounds();
        bool outline = false, container = false;
        for (size_t i = 0; i < canvas.paths.size(); ++i)
            if (canvas.pathStrokes[i] > 0 && near(canvas.paths[i].width, outlined.width, 2) && near(canvas.paths[i].y, outlined.y, 2)) outline = true;
        for (size_t i = 0; i < canvas.rects.size(); ++i)
            if (canvas.rectColors[i] == lightColorScheme().surfaceContainerHighest && near(canvas.rects[i].y, filled.y)) container = true;
        CHECK(outline && container);
    }
    tap(rule, rule.onNodeWithTag("şifre").bounds().center());  // a finger's tap
    // A password keyboard, without suggestions, for one line.
    CHECK(keyboard && keyboard->keyboardType == KeyboardType::Password && !keyboard->autoCorrect && keyboard->singleLine);
    rule.host().textInput("a");
    rule.advanceFrame();
    CHECK(shows("a"));
    rule.host().textInput("ç");  // the one before turns into a dot
    rule.advanceFrame();
    CHECK(secret->text() == "aç" && shows("•ç"));
    rule.advanceTimeBy(1400);
    CHECK(shows("•ç"));
    rule.advanceTimeBy(200);  // 1.5 s on
    CHECK(shows("••"));
    // Typed in the middle: that one shows; a deletion hides it at once.
    rule.host().keyDown(Key::Left);
    rule.host().textInput("b");
    rule.advanceFrame();
    CHECK(secret->text() == "abç" && shows("•b•"));
    // Changed in code meanwhile: nothing of the new text shows.
    secret->edit([](TextFieldBuffer& b) {
        b.replace(0, b.length(), "xy");
        b.placeCursorBeforeCharAt(1);
    });
    rule.advanceFrame();
    CHECK(shows("••"));
    // An input method changing the text after the caret, or before it, typed nothing there.
    rule.host().textEdit({"xyz", 1, 1});
    rule.advanceFrame();
    CHECK(secret->text() == "xyz" && shows("•••"));
    rule.host().textEdit({"ab", 2, 2});
    rule.host().textEdit({"acb", 2, 2});
    rule.advanceFrame();
    CHECK(secret->text() == "acb" && shows("•••"));
    secret->edit([](TextFieldBuffer& b) {
        b.replace(0, b.length(), "abç");
        b.placeCursorBeforeCharAt(2);
    });
    rule.advanceFrame();
    rule.host().keyDown(Key::Backspace);
    rule.advanceFrame();
    CHECK(secret->text() == "aç" && shows("••"));
    // Pasted (more than one character): nothing shows.
    rule.host().textInput("xyz");
    rule.advanceFrame();
    CHECK(shows("•••••"));
    // Leaving the field hides it too.
    rule.host().textInput("q");
    rule.advanceFrame();
    CHECK(secret->text() == "axyzqç" && shows("••••q•"));
    rule.host().keyDown(Key::Tab);
    rule.advanceFrame();
    CHECK(shows("••••••"));
    rule.host().textInput("1");  // the app's own transformation still has its say
    rule.host().textInput("2");
    rule.advanceFrame();
    CHECK(other->text() == "gizli1" && shows("*****1"));
    // Never copied, whatever is shown; Enter submits instead of starting a line.
    rule.onNodeWithTag("şifre").performClick();
    rule.host().keyDown(Key::A, {.ctrl = true});
    rule.host().keyDown(Key::C, {.ctrl = true});
    rule.host().keyDown(Key::X, {.ctrl = true});
    CHECK(clipboard == "önceki" && secret->text().size() == 7);
    rule.host().keyDown(Key::End);
    rule.host().keyDown(Key::Enter);
    CHECK(submitted == 1 && secret->text().find('\n') == std::string::npos);
    // Hidden: dots only, even what was just typed.
    mode.set(TextObfuscationMode::Hidden);
    rule.advanceFrame();
    rule.host().textInput("w");
    rule.advanceFrame();
    CHECK(shows("•••••••"));
    // Visible: the text itself, still not copied.
    mode.set(TextObfuscationMode::Visible);
    rule.advanceFrame();
    std::string text = secret->text();
    CHECK(shows(text));
    rule.host().keyDown(Key::A, {.ctrl = true});
    rule.host().keyDown(Key::C, {.ctrl = true});
    CHECK(clipboard == "önceki");
}

TEST(a_tap_on_a_text_fields_icon_focuses_it) {
    std::optional<ImeOptions> keyboard;
    int eyes = 0;
    auto value = mutableStateOf(std::string());
    KompozTestRule rule([&] {
        Column([=, &eyes] {
            OutlinedTextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().testTag("alan"),
                              label = "Şifre", leadingIcon = [] { Icon(Icons::Filled::Lock, "kilit"); },
                              trailingIcon = [&] { IconButton([&] { ++eyes; }, [] { Icon(Icons::Filled::Visibility, "göz"); }); });
        });
    }, {400, 800});
    rule.host().setCallbacks({.textInput = [&](bool active, Rect, const TextEditState&, const ImeOptions& o) {
        keyboard = active ? std::optional(o) : std::nullopt;
    }});
    // The leading icon is part of the field: a tap there focuses it, as in Compose.
    tap(rule, rule.onNodeWithContentDescription("kilit").bounds().center());
    CHECK(keyboard.has_value());
    rule.host().textInput("a");
    rule.waitForIdle();
    CHECK(value.peek() == "a");
    // The caret goes to the nearer end: the start beside the leading icon.
    value.set("xyz");
    rule.waitForIdle();
    rule.host().keyDown(Key::Tab);  // away
    tap(rule, rule.onNodeWithContentDescription("kilit").bounds().center());
    rule.host().textInput("a");
    rule.waitForIdle();
    CHECK(value.peek() == "axyz");
    // A clickable trailing icon keeps its click, and the field the caret.
    tap(rule, rule.onNodeWithContentDescription("göz").bounds().center());
    rule.host().textInput("b");
    rule.waitForIdle();
    CHECK(eyes == 1 && value.peek() == "abxyz");
    // Held on it, it doesn't select a word of the field either.
    Offset eye = rule.onNodeWithContentDescription("göz").bounds().center();
    rule.host().pointerDown(eye);
    rule.advanceTimeBy(600);
    rule.host().pointerUp(eye);
    rule.host().textInput("c");
    rule.waitForIdle();
    CHECK(value.peek() == "abcxyz");
}

TEST(elevated_chips_cast_a_shadow_and_leading_icon_tabs_sit_side_by_side) {
    auto on = mutableStateOf(false), enabled = mutableStateOf(true);
    auto tab = mutableStateOf(0);
    int assists = 0;
    ColorScheme cs = lightColorScheme();
    KompozTestRule rule([&] {
        Column([=, &assists] {
            ElevatedAssistChip([&] { ++assists; }, [] { Text("Yol tarifi"); }, ChipOptions{.enabled = enabled.get()}, Modifier().testTag("assist"));
            ElevatedFilterChip(on.get(), [&] { on.set(!on.get()); }, [] { Text("Açık"); }, ChipOptions{}, Modifier().testTag("filter"));
            ElevatedSuggestionChip([] {}, [] { Text("Öneri"); }, ChipOptions{}, Modifier().testTag("suggestion"));
            AssistChip([] {}, [] { Text("Düz"); }, ChipOptions{}, Modifier().testTag("plain"));
            PrimaryTabRow(tab.get(), Modifier().testTag("tabs"), [&] {
                for (int i = 0; i < 2; ++i)
                    LeadingIconTab(tab.get() == i, [&, i] { tab.set(i); }, [i] { Text(i == 0 ? "Uçuş" : "Otel"); },
                                   [i] { Icon(i == 0 ? Icons::Filled::Star : Icons::Filled::Home, i == 0 ? "uçak" : "ev"); },
                                   Modifier().testTag("tab" + std::to_string(i)), {.unselectedContentColor = colorScheme().onSurfaceVariant});
            });
        });
    }, {400, 800});
    struct Look {
        int shadows = 0, borders = 0;
        std::optional<Color> container;
    };
    auto look = [&](const char* tag) {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        Rect b = rule.onNodeWithTag(tag).bounds();
        Look l;
        for (const auto& e : canvas.elevationShadows)
            if (b.contains(e.bounds.center()) && e.elevation() > 0) ++l.shadows;
        for (size_t i = 0; i < canvas.rects.size(); ++i) {
            Color c = canvas.rectColors[i];
            if (!b.contains(canvas.rects[i].center())) continue;
            if (!l.container && near(canvas.rects[i].width, b.width) && near(canvas.rects[i].height, 32) && near(canvas.rectRadii[i], 8))
                l.container = c;
        }
        for (size_t i = 0; i < canvas.strokes.size(); ++i)
            if (b.contains(canvas.strokes[i].center()) && canvas.strokeColors[i].alpha() > 0) ++l.borders;
        return l;
    };
    // On surfaceContainerLow, a shadow and no border; the plain chip keeps its border.
    for (const char* tag : {"assist", "filter", "suggestion"}) {
        Look l = look(tag);
        CHECK(l.shadows > 0 && l.borders == 0 && l.container == cs.surfaceContainerLow);
        CHECK(near(rule.onNodeWithTag(tag).bounds().height, 48));  // 32 dp tall in 48 dp of room
    }
    Look plain = look("plain");
    CHECK(plain.shadows == 0 && plain.borders == 1 && plain.container != cs.surfaceContainerLow);
    // Selected: secondaryContainer.
    rule.onNodeWithText("Açık").performClick();
    rule.waitForIdle();
    CHECK(on.peek() && look("filter").container == cs.secondaryContainer && look("filter").shadows > 0);
    // Disabled: a faint container, no shadow, no clicks.
    rule.onNodeWithText("Yol tarifi").performClick();
    CHECK(assists == 1);
    enabled.set(false);
    rule.waitForIdle();
    Look off = look("assist");
    CHECK(off.shadows == 0 && off.container == cs.onSurface.copy(0.12f));
    rule.onNodeWithText("Yol tarifi").performClick();
    CHECK(assists == 1);
    // Leading icon tabs: 48 tall, the icon 8 dp before the text, both centered in the tab.
    Rect t0 = rule.onNodeWithTag("tab0").bounds(), icon = rule.onNodeWithContentDescription("uçak").bounds(), text = rule.onNodeWithText("Uçuş").bounds();
    CHECK(near(t0.height, 48) && near(rule.onNodeWithTag("tabs").bounds().height, 48));
    CHECK(near(text.x, icon.right() + 8) && near(icon.center().y, t0.center().y) && near(text.center().y, t0.center().y));
    CHECK(icon.x - t0.x == std::floor((t0.width - (text.right() - icon.x)) / 2 + 0.5f));  // centered at whole px (the half px to the right)
    // The selected one in primary (the other as asked), its indicator under both.
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    for (size_t i = 0; i < canvas.texts.size(); ++i) {
        if (canvas.texts[i] == "Uçuş") CHECK(canvas.colors[i] == cs.primary);
        if (canvas.texts[i] == "Otel") CHECK(canvas.colors[i] == cs.onSurfaceVariant);
    }
    CHECK(std::count(canvas.vectorColors.begin(), canvas.vectorColors.end(), cs.primary) == 1);
    std::optional<Rect> indicator;
    for (const Rect& r : canvas.rects)
        if (near(r.height, 3)) indicator = r;
    CHECK(indicator && near(indicator->x, icon.x) && near(indicator->width, text.right() - icon.x));
    rule.onNodeWithText("Otel").performClick();
    CHECK(tab.peek() == 1);
}

TEST(pane_expansion_handle_drags_the_split_and_settles_on_an_anchor) {
    auto rtl = mutableStateOf(false);
    std::optional<PaneExpansionState> expansion;
    ColorScheme cs = lightColorScheme();
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [&] {
            auto n = rememberListDetailPaneScaffoldNavigator<int>();
            auto e = rememberPaneExpansionState({PaneExpansionAnchor::Proportion(0), PaneExpansionAnchor::Offset(360),
                                                 PaneExpansionAnchor::Proportion(0.5f), PaneExpansionAnchor::Offset(-100)});
            expansion = e;
            ListDetailPaneScaffold(
                n, [] { Box(Modifier().fillMaxSize().testTag("liste")); },
                [](const std::optional<int>&) { Box(Modifier().fillMaxSize().testTag("ayrıntı")); }, Modifier(),
                {.maxHorizontalPartitions = 2, .paneExpansionState = e, .paneExpansionDragHandle = [](PaneExpansionState s) {
                     auto source = remember([] { return MutableInteractionSource(); });
                     VerticalDragHandle(paneExpansionDraggable(s, source).testTag("tutamaç"), source);
                 }});
        });
    }, {1000, 600});
    auto list = [&] { return rule.onNodeWithTag("liste").bounds(); };
    auto details = [&] { return rule.onNodeWithTag("ayrıntı").bounds(); };
    auto handle = [&] { return rule.onNodeWithTag("tutamaç").bounds(); };
    struct Pill {
        Rect r;
        Color color;
    };
    auto pill = [&]() -> std::optional<Pill> {  // the handle as drawn
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        for (size_t i = 0; i < canvas.rects.size(); ++i)
            if (handle().contains(canvas.rects[i].center()) && canvas.rects[i].width < 20) return Pill{canvas.rects[i], canvas.rectColors[i]};
        return std::nullopt;
    };
    // As the scaffold lays it out until dragged: the list 360 wide, the handle in the 24 dp between.
    CHECK(near(list().width, 360) && near(details().x, 384) && near(details().width, 616) && expansion->isUnspecified());
    CHECK(near(handle().width, 24) && near(handle().height, 48) && near(handle().center().x, 372) && near(handle().center().y, 300));
    auto p = pill();
    CHECK(p && near(p->r.width, 4) && near(p->r.height, 48) && near(p->r.center().x, 372) && p->color == cs.outline);
    // Dragged, it follows the finger (past the 8 dp touch slop) and grows; held still and let go,
    // the split settles on the nearest anchor: half of the 976 dp.
    Offset c = handle().center();
    rule.host().pointerDown(c);
    for (float d : {20.f, 60.f, 100.f}) rule.host().pointerMove({c.x + d, c.y});
    rule.advanceTimeBy(600);
    CHECK(near(list().width, 452) && near(details().x, 476) && !expansion->isUnspecified() && near(expansion->firstPaneWidth(), 452));
    p = pill();
    CHECK(p && near(p->r.width, 12) && near(p->r.height, 52) && p->color == cs.onSurface);
    rule.host().pointerUp({c.x + 100, c.y});
    rule.waitForIdle();
    CHECK(near(list().width, 488) && near(details().width, 488));
    p = pill();
    CHECK(p && near(p->r.width, 4) && p->color == cs.outline);
    // Flung: on to the next anchor that way, an offset from the end the last one.
    auto fling = [&](float dx) {
        Offset from = handle().center();
        rule.swipe(from, {from.x + dx, from.y}, 3);
        rule.waitForIdle();
    };
    fling(-60);
    CHECK(near(list().width, 360));
    fling(60);
    CHECK(near(list().width, 488));
    fling(60);
    CHECK(near(list().width, 876));
    fling(60);
    CHECK(near(list().width, 876));
    // Set in code (up to the room), then back to the scaffold's widths.
    expansion->setFirstPaneWidth(5000);
    rule.waitForIdle();
    CHECK(near(list().width, 976) && near(details().width, 0));
    expansion->setFirstPaneProportion(0.25f);
    rule.waitForIdle();
    CHECK(near(list().width, 244));
    expansion->clear();
    rule.waitForIdle();
    CHECK(near(list().width, 360) && expansion->isUnspecified());
    // Dragged past the start it stops there, and coming back moves it at once.
    c = handle().center();
    rule.host().pointerDown(c);
    for (float d : {-100.f, -300.f, -600.f}) rule.host().pointerMove({c.x + d, c.y});
    rule.advanceFrame();
    CHECK(near(list().width, 0) && near(expansion->firstPaneWidth(), 0));
    rule.host().pointerMove({c.x - 550, c.y});
    rule.advanceTimeBy(300);
    CHECK(near(list().width, 50));
    rule.host().pointerUp({c.x - 550, c.y});
    expansion->clear();
    rule.waitForIdle();
    // Right to left: the list on the right, dragging left widens it.
    rtl.set(true);
    rule.waitForIdle();
    CHECK(near(list().x, 640) && near(handle().center().x, 628));
    c = handle().center();
    rule.host().pointerDown(c);
    for (float d : {20.f, 60.f, 100.f}) rule.host().pointerMove({c.x - d, c.y});
    rule.advanceTimeBy(600);
    CHECK(near(list().width, 452) && near(list().x, 548));
    rule.host().pointerUp({c.x - 100, c.y});
    rule.waitForIdle();
    CHECK(near(list().width, 488) && near(list().x, 512));
    fling(-60);  // flung left: wider
    CHECK(near(list().width, 876));
}

TEST(pane_expansion_handle_alone_brings_its_own_state) {
    KompozTestRule rule([&] {
        auto n = rememberListDetailPaneScaffoldNavigator<int>();
        ListDetailPaneScaffold(
            n, [] { Box(Modifier().fillMaxSize().testTag("liste")); }, [](const std::optional<int>&) { Box(Modifier().fillMaxSize()); },
            Modifier(),
            {.maxHorizontalPartitions = 2,
             .paneExpansionDragHandle = [](PaneExpansionState s) { VerticalDragHandle(paneExpansionDraggable(s).testTag("tutamaç")); }});
    }, {1000, 600});
    Offset c = rule.onNodeWithTag("tutamaç").bounds().center();
    rule.host().pointerDown(c);
    for (float d : {20.f, 60.f, 108.f}) rule.host().pointerMove({c.x + d, c.y});
    rule.advanceTimeBy(300);
    rule.host().pointerUp({c.x + 108, c.y});
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("liste").bounds().width, 460));  // no anchors: where it was let go
}

TEST(pane_expansion_without_a_handle_and_on_a_supporting_pane_scaffold) {
    std::optional<PaneExpansionState> expansion;
    auto panes = mutableStateOf(2);
    KompozTestRule rule([&] {
        auto n = rememberSupportingPaneScaffoldNavigator<int>();
        auto e = rememberPaneExpansionState();
        expansion = e;
        SupportingPaneScaffold(
            n, [] { Box(Modifier().fillMaxSize().testTag("ana")); },
            [](const std::optional<int>&) { Box(Modifier().fillMaxSize().testTag("destek")); }, Modifier(),
            {.maxHorizontalPartitions = panes.get(), .paneExpansionState = e});
    }, {1000, 600});
    // The supporting pane keeps its 360 dp until the main pane's width is set; no handle.
    CHECK(near(rule.onNodeWithTag("ana").bounds().width, 616) && near(rule.onNodeWithTag("destek").bounds().width, 360));
    expansion->setFirstPaneWidth(700);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("ana").bounds().width, 700) && near(rule.onNodeWithTag("destek").bounds().width, 276));
    // One pane at a time: the main pane fills the window whatever the state says.
    panes.set(1);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("ana").bounds().width, 1000) && !rule.onNodeWithTag("destek").exists());
}

TEST(expressive_menu_groups_and_checked_and_selected_items) {
    auto open = mutableStateOf(true);
    auto bold = mutableStateOf(true), italic = mutableStateOf(false);
    auto align = mutableStateOf(0);
    int settings = 0;
    ColorScheme cs = lightColorScheme();
    KompozTestRule rule([&] {
        Box(Modifier().padding(20), [=, &settings] {
            Box(Modifier().size(40));
            DropdownMenuPopup(open.get(), [&] { open.set(false); }, [=, &settings] {
                DropdownMenuGroup(MenuDefaults::groupShape(0, 3), Modifier().testTag("g0"), [=] {
                    DropdownMenuItem(bold.get(), [&](bool v) { bold.set(v); }, [] { Text("Kalın"); }, shape = MenuDefaults::itemShape(0, 2));
                    DropdownMenuItem(italic.get(), [&](bool v) { italic.set(v); }, [] { Text("İtalik"); }, shape = MenuDefaults::itemShape(1, 2));
                });
                Spacer(Modifier().height(MenuDefaults::GroupSpacing));
                DropdownMenuGroup(MenuDefaults::groupShape(1, 3), Modifier().testTag("g1"), [=] {
                    const char* names[] = {"Sola", "Ortaya", "Sağa"};
                    for (int i = 0; i < 3; ++i)
                        DropdownMenuItem(align.get() == i, [&, i] { align.set(i); }, [&, i] { Text(names[i]); },
                                         shape = MenuDefaults::itemShape(i, 3));
                });
                Spacer(Modifier().height(MenuDefaults::GroupSpacing));
                DropdownMenuGroup(MenuDefaults::groupShape(2, 3), Modifier().testTag("g2"), [=, &settings] {
                    DropdownMenuItem([] { Text("Ayarlar"); }, [&] { ++settings; },
                                     supportingText = [] { Text("Görünüm ve yazı"); }, shape = MenuDefaults::itemShape(0, 1));
                });
            });
        });
    }, {400, 800});
    // Shapes: round at the menu's (and a group's) ends, small where they meet.
    CHECK(MenuDefaults::groupShape(0, 3) == RoundedCornerShape(16, 16, 4, 4) && MenuDefaults::groupShape(1, 3) == RoundedCornerShape(4, 4, 4, 4));
    CHECK(MenuDefaults::groupShape(2, 3) == RoundedCornerShape(4, 4, 16, 16) && MenuDefaults::groupShape(0, 1) == RoundedCornerShape(16, 16, 16, 16));
    CHECK(MenuDefaults::itemShape(0, 2) == RoundedCornerShape(12, 12, 4, 4) && MenuDefaults::itemShape(1, 3) == RoundedCornerShape(4, 4, 4, 4));
    // The groups are the cards, as wide as the menu and 2 dp apart; no card behind them.
    Rect g0 = rule.onNodeWithTag("g0").bounds(), g1 = rule.onNodeWithTag("g1").bounds(), g2 = rule.onNodeWithTag("g2").bounds();
    CHECK(near(g1.y, g0.bottom() + 2) && near(g2.y, g1.bottom() + 2) && near(g0.width, g1.width) && near(g1.width, g2.width));
    CHECK(near(g0.y, 80) && near(g0.x, 8));  // under the box it is composed in, 8 dp off the window's edge
    auto drawn = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        return canvas;
    };
    auto fill = [](const testing::RecordingCanvas& c, Rect inside, Color color) -> std::optional<size_t> {
        for (size_t i = 0; i < c.rects.size(); ++i)
            if (c.rectColors[i] == color && inside.contains(c.rects[i].center())) return i;
        return std::nullopt;
    };
    auto c = drawn();
    auto card = fill(c, g0, cs.surfaceContainerLow);
    CHECK(card && sameRect(c.rects[*card], g0) && (c.rectCorners[*card] == CornerRadii{16, 16, 4, 4}));
    card = fill(c, g2, cs.surfaceContainerLow);
    CHECK(card && (c.rectCorners[*card] == CornerRadii{4, 4, 16, 16}));
    CHECK(!fill(c, g0, cs.surfaceContainer));
    // Checked: in tertiaryContainer, 12 dp round, inset 4 dp in its group, a check before it.
    Rect boldRow = rule.onNodeWithText("Kalın").bounds(), italicRow = rule.onNodeWithText("İtalik").bounds();
    auto on = fill(c, {g0.x, boldRow.y - 10, g0.width, boldRow.height + 20}, cs.tertiaryContainer);
    CHECK(on && near(c.rects[*on].x, g0.x + 4) && near(c.rects[*on].width, g0.width - 8) && (c.rectCorners[*on] == CornerRadii{12, 12, 12, 12}));
    CHECK(!fill(c, {g0.x, italicRow.y - 10, g0.width, italicRow.height + 20}, cs.tertiaryContainer));
    for (size_t i = 0; i < c.texts.size(); ++i) {
        if (c.texts[i] == "Kalın") CHECK(c.colors[i] == cs.onTertiaryContainer);
        if (c.texts[i] == "İtalik") CHECK(c.colors[i] == cs.onSurface);
    }
    CHECK(std::count(c.vectorColors.begin(), c.vectorColors.end(), cs.onTertiaryContainer) == 2);  // bold's check, the left alignment's
    rule.onNodeWithText("Kalın").assertIsOn();
    rule.onNodeWithText("İtalik").assertIsOff().performClick();
    rule.onNodeWithText("Kalın").performClick();
    rule.waitForIdle();
    CHECK(italic.peek() && !bold.peek() && open.peek());
    // Selected: one of several.
    rule.onNodeWithText("Sola").assertIsSelected();
    rule.onNodeWithText("Sağa").performClick();
    rule.waitForIdle();
    CHECK(align.peek() == 2);
    rule.onNodeWithText("Sağa").assertIsSelected();
    rule.onNodeWithText("Sola").assertIsNotSelected();
    c = drawn();
    Rect right = rule.onNodeWithText("Sağa").bounds();
    CHECK(fill(c, {g1.x, right.y - 10, g1.width, right.height + 20}, cs.tertiaryContainer));
    // A supporting line under the text, quieter: the text labelLarge, the line bodyMedium (Compose's).
    Rect title = rule.onNodeWithText("Ayarlar").bounds(), line = rule.onNodeWithText("Görünüm ve yazı").bounds();
    CHECK(line.y >= title.bottom() - 0.5f && near(line.x, title.x));
    Typography t;  // the default type scale
    for (size_t i = 0; i < c.texts.size(); ++i) {
        if (c.texts[i] == "Görünüm ve yazı") CHECK(c.colors[i] == cs.onSurfaceVariant && c.fonts[i].size == t.bodyMedium.size);
        if (c.texts[i] == "Ayarlar") CHECK(c.fonts[i].size == t.labelLarge.size && c.fonts[i].weight == t.labelLarge.weight);
    }
    rule.onNodeWithText("Ayarlar").performClick();
    CHECK(settings == 1);
}

TEST(search_bar_state_expands_full_screen_or_docked) {
    std::optional<SearchBarState> state;
    std::optional<TextFieldState> text;
    std::vector<std::string> searched;
    auto docked = mutableStateOf(false);
    KompozTestRule rule([&] {
        auto s = rememberSearchBarState();
        state = s;
        auto t = rememberTextFieldState();
        text = t;
        auto scope = rememberCoroutineScope();
        auto field = [=, &searched] {
            SearchBarDefaults::InputField(s, t,
                                          {.onSearch = [&, s, scope](std::string q) {
                                               searched.push_back(q);
                                               scope.launch([s]() -> Task { co_await s.animateToCollapsed(); });
                                           },
                                           .placeholder = "Şehir ara"});
        };
        auto results = [=] {
            for (const char* city : {"Ankara", "Antalya", "Bursa"})
                if (std::string(city).starts_with(t.text())) Text(city, Modifier().fillMaxWidth().height(48));
        };
        Column(Modifier().padding(16, 100, 16, 0), [=] {
            SearchBar(s, field, Modifier().fillMaxWidth().testTag("bar"));
            Text("Sayfa");
        });
        if (docked.get())
            ExpandedDockedSearchBar(s, field, results);
        else
            ExpandedFullScreenSearchBar(s, field, results);
    }, {400, 800});
    auto& host = rule.host();
    CHECK(state->currentValue() == SearchBarValue::Collapsed && state->targetValue() == SearchBarValue::Collapsed && state->progress() == 0);
    CHECK(host.overlayCount() == 0 && rule.onNodeWithContentDescription("Şehir ara").exists() && !rule.onNodeWithText("Bursa").exists());
    // A tap expands it: heading there at once, settled when the fade is done.
    Offset pill = rule.onNodeWithTag("bar").bounds().center();
    host.pointerDown(pill);
    host.pointerUp(pill);
    rule.advanceTimeBy(100);
    CHECK(state->targetValue() == SearchBarValue::Expanded && state->currentValue() == SearchBarValue::Collapsed);
    CHECK(state->progress() > 0.1f && state->progress() < 0.9f && host.overlayCount() == 1);
    {  // the view fades in with it
        testing::RecordingCanvas canvas;
        host.draw(canvas);
        float p = state->progress();
        CHECK(std::any_of(canvas.layerAlphas.begin(), canvas.layerAlphas.end(), [p](float a) { return near(a, p, 0.05f); }));
    }
    rule.waitForIdle();
    CHECK(state->currentValue() == SearchBarValue::Expanded && state->progress() == 1 && rule.onNodeWithText("Bursa").exists());
    CHECK(host.focusedNode() && host.focusedNode()->modifier.find<FocusableElement>());  // the field, to type into
    CHECK(rule.onNodeWithTag("bar").node()->children.empty());  // the collapsed bar is empty meanwhile
    host.textInput("An");
    rule.waitForIdle();
    CHECK(text->text() == "An" && rule.onNodeWithText("Antalya").exists() && !rule.onNodeWithText("Bursa").exists());
    // Searching collapses it (the app does); the view fades out first.
    host.imeAction(ImeAction::Search);
    rule.advanceTimeBy(64);
    CHECK((searched == std::vector<std::string>{"An"}) && state->targetValue() == SearchBarValue::Collapsed && host.overlayCount() == 1);
    rule.waitForIdle();
    CHECK(state->currentValue() == SearchBarValue::Collapsed && state->progress() == 0 && host.overlayCount() == 0);
    CHECK(rule.onNodeWithContentDescription("An").exists());  // the bar shows the query
    // Back collapses it too.
    rule.onNodeWithContentDescription("An").performClick();
    rule.waitForIdle();
    host.keyDown(Key::Escape);
    rule.waitForIdle();
    CHECK(state->currentValue() == SearchBarValue::Collapsed && host.overlayCount() == 0);
    // In code, without the animation.
    state->snapTo(SearchBarValue::Expanded);
    rule.advanceFrame();
    CHECK(state->currentValue() == SearchBarValue::Expanded && state->progress() == 1 && host.overlayCount() == 1);
    state->snapTo(SearchBarValue::Collapsed);
    rule.waitForIdle();
    CHECK(host.overlayCount() == 0);
    // Docked: over the collapsed bar, at its width; a tap outside collapses it.
    docked.set(true);
    rule.waitForIdle();
    Rect bar = rule.onNodeWithTag("bar").bounds();
    rule.onNodeWithContentDescription("An").performClick();
    rule.waitForIdle();
    CHECK(host.overlayCount() == 1 && state->currentValue() == SearchBarValue::Expanded);
    Rect first = rule.onNodeWithText("Ankara").bounds();  // under the field and its divider
    CHECK(near(first.x, bar.x) && near(first.width, bar.width) && near(first.y, bar.y + 56 + 1));
    host.pointerDown({200, 750});
    host.pointerUp({200, 750});
    rule.waitForIdle();
    CHECK(state->currentValue() == SearchBarValue::Collapsed && host.overlayCount() == 0);
}

TEST(full_screen_search_grows_out_of_its_bar_and_follows_the_back_gesture) {
    std::optional<SearchBarState> state;
    std::optional<CoroutineScope> scope;
    auto wide = mutableStateOf(false);
    KompozTestRule rule([&] {
        auto s = rememberSearchBarState();
        state = s;
        scope = rememberCoroutineScope();
        auto t = rememberTextFieldState();
        auto field = [=] { SearchBarDefaults::InputField(s, t, {.placeholder = "Ara"}); };
        auto open = [=] { SearchBarDefaults::InputField(s, t, {.placeholder = "Ara"}, Modifier().testTag("açık")); };
        // The bar at 40, 100, 320 x 56; wide: at 16, 10, 368 x 56.
        Column(wide.get() ? Modifier().padding(16, 10, 16, 0) : Modifier().padding(40, 100, 40, 0),
               [=] { SearchBar(s, field, Modifier().fillMaxWidth()); });
        ExpandedFullScreenSearchBar(s, open, [] { Text("Sonuç", Modifier().testTag("sonuç")); });
    }, {400, 800});
    SearchBarState s = *state;
    KompozHost& host = rule.host();
    auto field = [&] { return rule.onNodeWithTag("açık").bounds(); };  // the expanded view's
    // The surface as drawn: its rect and corner radius.
    struct Surface {
        Rect rect;
        float radius = -1;
    };
    auto surface = [&] {
        rule.advanceFrame();
        testing::RecordingCanvas canvas;
        host.draw(canvas);
        Surface out;
        for (size_t i = 0; i < canvas.rects.size(); ++i)
            if (canvas.rectColors[i] == colorScheme().surfaceContainerHigh && canvas.rects[i].height > 100) out = {canvas.rects[i], canvas.rectRadii[i]};
        return out;
    };
    // Part way out of the bar: between its bounds and the window's, the field 8 dp lower as it goes.
    scope->launch([s]() -> Task { co_await s.animateToExpanded(); });
    rule.advanceTimeBy(150);
    float p = s.progress();
    CHECK(p > 0.2f && p < 0.95f);
    Rect a = field();
    CHECK(near(a.x, lerp(40, 0, p), 0.5f) && near(a.width, lerp(320, 400, p), 0.5f) && near(a.y, lerp(100, 0, p) + 8 * p, 0.5f));
    CHECK(near(rule.onNodeWithTag("sonuç").bounds().y, a.bottom() + 8 * p + 1, 0.5f));  // the results under it, 8 dp more as it goes
    rule.waitForIdle();
    CHECK(near(field().x, 0) && near(field().y, 8) && near(field().width, 400) && near(rule.onNodeWithTag("sonuç").bounds().y, 8 + 56 + 8 + 1));
    CHECK(surface().radius == 0);
    // Back from the left, half way, the finger 200 dp lower: nine tenths of the window, to the
    // right (8 dp from its edge), 6 dp lower with the finger, the field's 8 dp above going.
    float b = Easing{0.1f, 0.1f, 0.f, 1.f}(0.5f);
    host.backStarted({10, 400, 0, BackEventCompat::SwipeEdge::Left});
    host.backProgressed({60, 600, 0.5f, BackEventCompat::SwipeEdge::Left});
    Surface g = surface();
    Rect f = field();
    CHECK(near(f.x, 32 * b, 0.5f) && near(f.width, lerp(400, 360, b), 0.5f) && near(f.y, lerp(0, 8 + 6, b) + 8 * (1 - b), 0.5f));
    CHECK(near(g.radius, 28 * b, 0.5f) && near(g.rect.height, lerp(800, 720, b), 0.5f) && near(g.rect.y, lerp(0, 14, b), 0.5f));
    host.backCancelled();  // as it was
    rule.advanceFrame();
    CHECK(near(field().x, 0) && near(field().y, 8) && near(field().width, 400) && s.targetValue() == SearchBarValue::Expanded);
    // Done from the right: to the left (8 dp in), then back into the bar from there.
    host.backStarted({390, 400, 0, BackEventCompat::SwipeEdge::Right});
    host.backProgressed({340, 400, 0.5f, BackEventCompat::SwipeEdge::Right});
    rule.advanceFrame();
    CHECK(near(field().x, 8 * b, 0.5f));
    CHECK(host.backInvoked());
    rule.advanceTimeBy(100);
    float q = s.progress();
    CHECK(s.targetValue() == SearchBarValue::Collapsed && q > 0.05f && q < 0.95f);
    Rect h = field();
    CHECK(near(h.x, lerp(40, 8 * b, q), 0.5f) && near(h.width, lerp(320, lerp(400, 360, b), q), 0.5f));
    CHECK(near(h.y, lerp(100, 8 * b, q) + lerp(0, 8, std::min(q, 1 - b)), 0.5f));
    rule.waitForIdle();
    CHECK(s.currentValue() == SearchBarValue::Collapsed && host.overlayCount() == 0);
    // Opened again: whole, the gesture forgotten.
    scope->launch([s]() -> Task { co_await s.animateToExpanded(); });
    rule.waitForIdle();
    CHECK(near(field().x, 0) && near(field().width, 400) && surface().radius == 0);
    // A bar wider than nine tenths and near the top: the view keeps its width, and goes no
    // further right or lower than the bar.
    s.snapTo(SearchBarValue::Collapsed);
    wide.set(true);
    rule.waitForIdle();
    s.snapTo(SearchBarValue::Expanded);
    rule.waitForIdle();
    host.backStarted({10, 400, 0, BackEventCompat::SwipeEdge::Left});
    host.backProgressed({60, 600, 0.5f, BackEventCompat::SwipeEdge::Left});
    rule.advanceFrame();
    Rect k = field();
    CHECK(near(k.x, 16 * b, 0.5f) && near(k.width, lerp(400, 368, b), 0.5f) && near(k.y, lerp(0, 10, b) + 8 * (1 - b), 0.5f));
    host.backCancelled();
}

TEST(top_search_bar_sits_alone_and_slides_away) {
    std::optional<TopAppBarScrollBehavior> behavior;
    std::optional<SearchBarState> search;
    std::optional<BottomAppBarState> bottom;
    LazyListState list;
    auto wide = mutableStateOf(false);
    KompozTestRule rule([&] {
        auto scroll = SearchBarDefaults::enterAlwaysSearchBarScrollBehavior();
        behavior = scroll;
        auto s = rememberSearchBarState();
        search = s;
        auto b = rememberBottomAppBarState();
        bottom = b;
        auto exit = BottomAppBarDefaults::exitAlwaysScrollBehavior(b);  // the caller's state
        auto text = rememberTextFieldState();
        auto field = [=] { SearchBarDefaults::InputField(s, text, {.placeholder = "Ara"}, Modifier().testTag("hap")); };
        Box(Modifier().width(wide.get() ? 1000.f : 400.f).fillMaxHeight(), [=, &list] {
            Scaffold(Modifier().fillMaxSize().nestedScroll(scroll.nestedScrollConnection).nestedScroll(exit.nestedScrollConnection),
                     topBar = [&] { TopSearchBar(s, field, Modifier(), scroll); },
                     bottomBar = [&] { BottomAppBar(actions = [] { Text("Alt"); }, scrollBehavior = exit); },
                     [=, &list](PaddingValues padding) {
                         LazyColumn(Modifier().fillMaxSize(), state = list, contentPadding = padding, [] {
                             items(100, [](int i) { Text("Satır " + std::to_string(i), Modifier().height(50).testTag("row" + std::to_string(i))); });
                         });
                     });
        });
    }, {1000, 800});
    auto pill = [&] { return rule.onNodeWithTag("hap").bounds(); };
    // 8 dp in from the edges, 56 tall; the content under its 72 dp.
    CHECK(near(pill().x, 8) && near(pill().y, 8) && near(pill().width, 384) && near(pill().height, 56) && near(rule.onNodeWithTag("row0").bounds().y, 72));
    // Scrolled on (40 dp, the slop's first): it slides up and gives the content its room.
    slowDrag(rule, {200, 400}, {200, 360}, 20);
    CHECK(near(behavior->state.heightOffset(), -30) && near(pill().y, 8 - 30) && near(rule.onNodeWithTag("row0").bounds().y, 72 - 30));
    CHECK(bottom->offset() == 0);  // the content hasn't moved yet
    // On until the content scrolls: the bottom bar, on the caller's state, leaves too.
    slowDrag(rule, {200, 600}, {200, 300}, 20);
    CHECK(near(behavior->state.heightOffset(), -72) && bottom->offset() > 0);
    // Back, and a tap on it expands the search.
    slowDrag(rule, {200, 300}, {200, 700}, 20);
    slowDrag(rule, {200, 300}, {200, 700}, 20);
    rule.waitForIdle();
    rule.onNodeWithTag("hap").performClick();
    rule.waitForIdle();
    CHECK(search->targetValue() == SearchBarValue::Expanded);
    search->snapTo(SearchBarValue::Collapsed);
    // In a wide window: 720 dp at most, in the middle.
    wide.set(true);
    rule.waitForIdle();
    CHECK(near(pill().width, 720) && near(pill().x, (1000 - 720) / 2.f));
    // Under the status bar.
    rule.host().setSystemInsets({.statusBars = {0, 24, 0, 0}});
    rule.waitForIdle();
    CHECK(near(pill().y, 24 + 8));
}

TEST(app_bar_with_search_slides_away_with_the_content) {
    std::optional<TopAppBarScrollBehavior> behavior;
    std::optional<SearchBarState> search;
    LazyListState list;
    int menus = 0;
    auto pinned = mutableStateOf(false);
    KompozTestRule rule([&] {
        auto scroll = SearchBarDefaults::enterAlwaysSearchBarScrollBehavior();
        behavior = scroll;
        auto s = rememberSearchBarState();
        search = s;
        auto text = rememberTextFieldState();
        auto field = [=] { SearchBarDefaults::InputField(s, text, {.placeholder = "Postalarda ara"}); };
        Scaffold(Modifier().fillMaxSize().nestedScroll(scroll.nestedScrollConnection),
                 topBar = [&] {
                    AppBarWithSearch(s, field, Modifier().testTag("çubuk"),
                                     {.navigationIcon = [&] { IconButton([&] { ++menus; }, [] { Icon(Icons::Filled::Menu, "Menü"); }); },
                                      .actions = [] { Icon(Icons::Filled::Person, "Hesap"); },
                                      .scrollBehavior = pinned.get() ? std::nullopt : std::optional(scroll)});
                },
                 [=, &list](PaddingValues padding) {
                     LazyColumn(Modifier().fillMaxSize(), state = list, contentPadding = padding, [] {
                         items(100, [](int i) { Text("Posta " + std::to_string(i), Modifier().height(50).testTag("row" + std::to_string(i))); });
                     });
                 });
        ExpandedFullScreenSearchBar(s, field, [] { Text("Sonuçlar"); });
    }, {400, 800});
    TopAppBarState state = behavior->state;
    // 72 dp: the pill (56) filling the room between the navigation icon's button (48 dp of room) and the actions, 4 dp from each.
    Rect bar = rule.onNodeWithTag("çubuk").bounds(), menu = rule.onNodeWithContentDescription("Menü").bounds(), account = rule.onNodeWithContentDescription("Hesap").bounds();
    Rect pill = rule.onNodeWithContentDescription("Postalarda ara").bounds();
    CHECK(near(bar.height, 72) && near(state.heightOffsetLimit(), -72) && near(rule.onNodeWithTag("row0").bounds().y, 72));
    CHECK(near(pill.height, 56) && near(pill.y, 8) && near(pill.x, menu.right() + 12 + 4) && near(pill.right(), account.x - 4) && near(account.right(), bar.right() - 4) && near(menu.center().y, 36));
    // Scrolled on: it slides up (first, the list waiting) and gives the content its room.
    slowDrag(rule, {200, 400}, {200, 360}, 20);
    CHECK(near(state.heightOffset(), -30) && list.firstVisibleItemIndex() == 0 && near(list.firstVisibleItemScrollOffset(), 0));
    CHECK(near(rule.onNodeWithTag("çubuk").bounds().height, 42) && near(rule.onNodeWithTag("row0").bounds().y, 42));
    CHECK(near(rule.onNodeWithContentDescription("Postalarda ara").bounds().y, 8 - 30));  // the pill slides with it
    slowDrag(rule, {200, 400}, {200, 200}, 20);
    CHECK(near(state.heightOffset(), -72) && near(rule.onNodeWithTag("çubuk").bounds().height, 0));
    // Scrolled back: it comes back before the list moves.
    int index = list.firstVisibleItemIndex();
    float offset = list.firstVisibleItemScrollOffset();
    slowDrag(rule, {200, 300}, {200, 340}, 20);
    CHECK(near(state.heightOffset(), -72 + 30) && list.firstVisibleItemIndex() == index && near(list.firstVisibleItemScrollOffset(), offset));
    // Its pill expands the search; the navigation icon is a button of its own.
    slowDrag(rule, {200, 300}, {200, 400}, 20);
    rule.waitForIdle();
    CHECK(near(state.heightOffset(), 0));
    rule.onNodeWithContentDescription("Menü").performClick();
    CHECK(menus == 1 && search->targetValue() == SearchBarValue::Collapsed);
    rule.onNodeWithContentDescription("Postalarda ara").performClick();
    rule.waitForIdle();
    CHECK(search->currentValue() == SearchBarValue::Expanded && rule.onNodeWithText("Sonuçlar").exists());
    // Without a scroll behavior it stays.
    search->snapTo(SearchBarValue::Collapsed);
    pinned.set(true);
    rule.waitForIdle();
    slowDrag(rule, {200, 600}, {200, 400}, 20);
    CHECK(near(rule.onNodeWithTag("çubuk").bounds().height, 72));
}

TEST(outline_shapes_fill_stroke_clip_shadow_and_ripple) {
    static const ShapeOutline triangle{{{0.5f, 0}, {1, 1}, {0, 1}}};  // pointing up
    static const ShapeOutline arrow{{{0, 0}, {1, 0.5f}, {0, 1}}};      // pointing to the end
    auto rtl = mutableStateOf(false);
    int taps = 0;
    MutableInteractionSource source;
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [&] {
            Column(Modifier().padding(20), [=, &source, &taps] {
                Box(Modifier()
                        .size(100, 50)
                        .shadow(4, OutlineShape(triangle), false)
                        .background(Color{1, 0, 0, 1}, OutlineShape(triangle))
                        .border(2, Color{0, 0, 1, 1}, OutlineShape(triangle))
                        .testTag("üçgen"));
                Box(Modifier().size(60).clip(OutlineShape(arrow)).background(Color{0, 1, 0, 1}).testTag("ok"));
                Box(Modifier().size(80).graphicsLayer([](GraphicsLayerScope& l) {
                    l.clip = true;
                    l.shape = OutlineShape(arrow);
                }).background(Color{0, 0, 0, 1}).testTag("katman"));
                Box(Modifier().size(70).background(Color{1, 1, 0, 1}, OutlineShape(triangle)).clickable([&] { ++taps; }).testTag("düğme"));
                Box(Modifier().size(50).background(Color{1, 0, 1, 1}, OutlineShape(triangle)).indication(source, ripple()));
            });
        });
    }, {400, 800});
    auto drawn = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        return canvas;
    };
    Rect tri = rule.onNodeWithTag("üçgen").bounds();
    auto c = drawn();
    // The background is the outline filled, stretched over the bounds; the border strokes it inside.
    std::optional<size_t> fill, stroke;
    for (size_t i = 0; i < c.paths.size(); ++i) {
        if (c.pathColors[i] == Color{1, 0, 0, 1} && c.pathStrokes[i] == 0) fill = i;
        if (c.pathColors[i] == Color{0, 0, 1, 1} && c.pathStrokes[i] == 2) stroke = i;
    }
    CHECK(fill && sameRect(c.paths[*fill], tri) && c.pathShapes[*fill].commands().size() == 4);  // three points, closed
    CHECK(stroke && sameRect(c.paths[*stroke], {tri.x + 1, tri.y + 1, tri.width - 2, tri.height - 2}));
    // The shadow: of the outline (a path), 4 dp up.
    CHECK(c.elevationShadows.size() == 1 && c.elevationShadows[0].outline.kind == Outline::Kind::Generic &&
          sameRect(c.elevationShadows[0].bounds, tri) && near(c.elevationShadows[0].elevation(), 4, 1e-4f));
    CHECK(std::none_of(c.rectColors.begin(), c.rectColors.end(), [](Color k) { return k == Color{1, 0, 0, 1}; }));
    // Clips: a shape's and a graphics layer's, each its outline as a path clip (no layer).
    CHECK(c.clipShapes.size() == 2 && c.layers == 0);
    if (c.clipShapes.size() == 2) {
        const Path& clip = *c.clipShapes[0].path;
        CHECK(sameRect(clip.bounds(), {0, 0, 60, 60}) && sameRect(c.clipShapes[1].path->bounds(), {0, 0, 80, 80}));
        CHECK(clip.commands()[0].x == 0 && clip.commands()[1].x == 60);  // from the start to the point at the end
    }
    // A ripple stays inside the outline it is drawn on.
    Rect button = rule.onNodeWithTag("düğme").bounds();
    rule.host().pointerDown(button.center());
    rule.advanceTimeBy(100);
    c = drawn();
    CHECK(c.clipShapes.size() == 3 && sameRect(c.clipShapes.back().path->bounds(), {0, 0, 70, 70}));
    rule.host().pointerUp(button.center());
    rule.waitForIdle();
    CHECK(taps == 1);
    // So does a source's ripple drawn by indication() (it follows presses as it draws).
    Interaction press = Interaction::press({25, 25});
    source.tryEmit(press);
    for (int k = 0; k < 6; ++k) {
        rule.advanceFrame();
        c = drawn();
    }
    CHECK(c.clipShapes.size() == 3 && sameRect(c.clipShapes.back().path->bounds(), {0, 0, 50, 50}));
    source.tryEmit(press.release());
    for (int k = 0; k < 60; ++k) {
        rule.advanceFrame();
        drawn();
    }
    // A display list replays path clips as such.
    DisplayList list(rule.host().textMeasurer());
    list.begin({400, 800}, 0.5f);
    rule.host().draw(list);
    list.end();
    testing::RecordingCanvas replayed;
    list.replay(replayed, std::nullopt);
    CHECK(replayed.clipShapes.size() == 2 && *replayed.clipShapes[0].path == *c.clipShapes[0].path &&
          *replayed.clipShapes[1].path == *c.clipShapes[1].path);
    // Right to left: mirrored, the arrow points to the left.
    rtl.set(true);
    rule.waitForIdle();
    c = drawn();
    CHECK(c.clipShapes.size() == 2 && c.clipShapes[0].path->commands()[0].x == 60 && c.clipShapes[0].path->commands()[1].x == 0);
}

TEST(material_shapes_fill_the_unit_square_and_morph) {
    // Every shape: inside the unit square, filling it one way at least, centered, star-shaped about
    // the middle (a ray from it leaves once), and smooth enough (many points) unless made of steps.
    for (const auto& named : MaterialShapes::all()) {
        const ShapeOutline& o = named.outline();
        float x0 = 1, y0 = 1, x1 = 0, y1 = 0;
        for (Offset p : o.points) x0 = std::min(x0, p.x), y0 = std::min(y0, p.y), x1 = std::max(x1, p.x), y1 = std::max(y1, p.y);
        bool fits = x0 >= -1e-4f && y0 >= -1e-4f && x1 <= 1 + 1e-4f && y1 <= 1 + 1e-4f;
        bool fills = near(x1 - x0, 1, 0.01f) || near(y1 - y0, 1, 0.01f);
        bool centered = near(x0, 1 - x1, 0.01f) && near(y0, 1 - y1, 0.01f);
        if (!fits || !fills || !centered) std::fprintf(stderr, "shape %s: %g %g %g %g\n", named.name, x0, y0, x1, y1);
        CHECK(fits && fills && centered);
        CHECK(o.points.size() >= 8);
        auto radii = polarRadii(o, 72);
        CHECK(std::all_of(radii.begin(), radii.end(), [](float r) { return r > 0.1f && r <= 0.71f; }));
        // The same object each time.
        CHECK(&named.outline() == &o);
    }
    using namespace MaterialShapes;
    CHECK(MaterialShapes::all().size() == 35 && std::string(all()[19].name) == "Cookie9Sided" && &all()[19].outline() == &Cookie9Sided());
    // A circle is round; a square's corners are rounded off; a triangle points up; a pill lies down.
    for (float r : polarRadii(Circle(), 36)) CHECK(near(r, 0.5f, 0.01f));
    auto squareRadii = polarRadii(Square(), 8);  // 0, 45, 90... degrees
    CHECK(near(squareRadii[0], 0.5f, 0.01f) && squareRadii[1] < 0.66f && squareRadii[1] > 0.55f);
    float top = 1;
    Offset apex;
    for (Offset p : Triangle().points)
        if (p.y < top) top = p.y, apex = p;
    CHECK(near(apex.x, 0.5f, 0.02f));
    auto pill = polarRadii(Pill(), 4);
    CHECK(near(pill[0], 0.5f, 0.01f) && pill[1] < 0.35f);
    // A cookie with n sides has n bumps.
    auto bumps = [](const ShapeOutline& o) {  // times it rises past its mean distance
        auto r = polarRadii(o, 720);
        float mean = std::accumulate(r.begin(), r.end(), 0.f) / 720;
        int n = 0;
        for (size_t i = 0; i < r.size(); ++i)
            if (r[(i + 719) % 720] < mean && r[i] >= mean) ++n;
        return n;
    };
    CHECK(bumps(Cookie4Sided()) == 4 && bumps(Cookie6Sided()) == 6 && bumps(Cookie7Sided()) == 7 && bumps(Cookie9Sided()) == 9 &&
          bumps(Cookie12Sided()) == 12 && bumps(Clover4Leaf()) == 4 && bumps(Clover8Leaf()) == 8 && bumps(Burst()) == 12);
    // A rounded polygon fitted to the unit square; a star's notches its inner radius in.
    for (float r : polarRadii(roundedPolygon({{0, 0, 5}, {1, 0, 5}, {1, 1, 5}, {0, 1, 5}}), 36))  // too round: a corner takes half an edge
        CHECK(near(r, 0.5f, 0.02f));
    auto clover = polarRadii(Clover4Leaf(), 360);
    CHECK(*std::min_element(clover.begin(), clover.end()) / *std::max_element(clover.begin(), clover.end()) < 0.65f);  // deep notches
    ShapeOutline wide = roundedPolygon({{0, 0, 0}, {2, 0, 0}, {2, 1, 0}, {0, 1, 0}});
    CHECK(wide.points.size() == 4 && near(wide.points[0].y, 0.25f) && near(wide.points[2].y, 0.75f) && near(wide.points[1].x, 1));
    ShapeOutline star = roundedStar(5, 0.5f, 0, 0);  // tips every 72 degrees, the first at the top
    CHECK(star.points.size() == 10 && near(star.points[0].x, 0.5f) && near(star.points[0].y, 0) && star.points[1].y > 0.2f);
    // Each edge tried against the rays it can cross alone: what every ray against every edge finds.
    auto everyRay = [](const ShapeOutline& o, int n) {
        std::vector<float> radii(size_t(n), 0.f);
        const auto& p = o.points;
        for (int i = 0; i < n; ++i) {
            float a = 2 * std::numbers::pi_v<float> * float(i) / float(n), dx = std::cos(a), dy = std::sin(a);
            for (size_t k = 0; k < p.size(); ++k) {
                Offset u{p[k].x - 0.5f, p[k].y - 0.5f}, v{p[(k + 1) % p.size()].x - 0.5f, p[(k + 1) % p.size()].y - 0.5f};
                Offset e{v.x - u.x, v.y - u.y};
                float denom = dx * e.y - dy * e.x;
                if (std::abs(denom) < 1e-9f) continue;
                float t = (u.x * e.y - u.y * e.x) / denom, s = (u.x * dy - u.y * dx) / denom;
                if (t >= 0 && s >= -1e-5f && s <= 1 + 1e-5f) radii[size_t(i)] = std::max(radii[size_t(i)], t);
            }
        }
        return radii;
    };
    ShapeOutline throughTheMiddle{{{0.5f, 0.5f}, {1, 0.2f}, {1, 0.8f}}}, crossing{{{0, 0.5f}, {1, 0.5f}, {1, 1}, {0, 1}}};
    for (const ShapeOutline* o : {&throughTheMiddle, &crossing, &wide, &star})
        for (int n : {4, 7, 180}) CHECK(polarRadii(*o, n) == everyRay(*o, n));
    for (const auto& named : all())
        for (int n : {36, 180, 720}) CHECK(polarRadii(named.outline(), n) == everyRay(named.outline(), n));
    // A morph: the start, the end, half way between; each step its own outline, made once.
    Morph morph(Circle(), Square());
    auto a = polarRadii(Circle(), 8), b = polarRadii(Square(), 8);
    auto r0 = polarRadii(morph.outlineAt(0), 8), r1 = polarRadii(morph.outlineAt(1), 8), half = polarRadii(morph.outlineAt(0.5f), 8);
    for (size_t i = 0; i < 8; ++i) CHECK(near(r0[i], a[i], 0.01f) && near(r1[i], b[i], 0.01f) && near(half[i], (a[i] + b[i]) / 2, 0.01f));
    CHECK(&morph.outlineAt(0.5f) == &morph.outlineAt(0.501f) && &morph.outlineAt(0.5f) == &morph.outlineAt(0.499f) &&
          &morph.outlineAt(0.5f) != &morph.outlineAt(0.6f));  // the nearest of 64 steps
    CHECK(morph.toShape(0.3f).kind == Shape::Kind::Outline && morph.toShape(0.3f).outline == &morph.outlineAt(0.3f));
    CHECK(toShape(Heart()).outline == &Heart() && !(toShape(Heart()) == toShape(Bun())));
}

TEST(scrollbars_show_where_the_content_is_and_move_it) {
    ScrollState scroll, wide;
    LazyListState list;
    auto contentHeight = mutableStateOf(1000.f);
    ScrollbarStyle style;
    KompozTestRule rule([&] {
        Column([=, &list, &scroll, &wide] {
            Box(Modifier().size(300, 200).testTag("kutu"), [=, &scroll] {
                Column(Modifier().fillMaxSize().verticalScroll(scroll), [=] { Box(Modifier().fillMaxWidth().height(contentHeight.get())); });
                VerticalScrollbar(rememberScrollbarAdapter(scroll), Modifier().align(Alignment::CenterEnd).fillMaxHeight().testTag("dikey"));
            });
            Box(Modifier().size(300, 300), [=, &list] {
                LazyColumn(Modifier().fillMaxSize(), state = list, [] {
                    items(100, [](int i) { Text("Satır " + std::to_string(i), Modifier().height(50)); });
                });
                VerticalScrollbar(rememberScrollbarAdapter(list), Modifier().align(Alignment::CenterEnd).fillMaxHeight().testTag("liste"));
            });
            Box(Modifier().size(200, 60), [=, &wide] {
                Row(Modifier().fillMaxSize().horizontalScroll(wide), [=] { Box(Modifier().width(800).fillMaxHeight()); });
                HorizontalScrollbar(rememberScrollbarAdapter(wide), Modifier().align(Alignment::BottomCenter).fillMaxWidth().testTag("yatay"));
            });
        });
    }, {400, 800});
    auto thumbIn = [&](const char* tag) -> std::optional<std::pair<Rect, Color>> {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        Rect bar = rule.onNodeWithTag(tag).bounds();
        for (size_t i = 0; i < canvas.rects.size(); ++i)
            if (bar.contains(canvas.rects[i].center()) && canvas.rectColors[i].alpha() > 0 && canvas.rectColors[i].red() == 0) return std::pair{canvas.rects[i], canvas.rectColors[i]};
        return std::nullopt;
    };
    auto anyThumb = [&](const char* tag) {  // anything drawn across the bar, wherever along it
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        Rect bar = rule.onNodeWithTag(tag).bounds();
        return std::any_of(canvas.rects.begin(), canvas.rects.end(), [&](const Rect& r) {
            return near(r.x, bar.x) && near(r.width, bar.width) && !(r.y >= bar.bottom() || r.bottom() <= bar.y);  // NaN: counted
        });
    };
    // 8 dp at the end; the thumb a fifth of the track (200 of 1000 in view), at the start.
    Rect bar = rule.onNodeWithTag("dikey").bounds();
    CHECK(near(bar.width, 8) && near(bar.height, 200) && near(bar.right(), 300) && near(scroll.viewportSize(), 200));
    auto t = thumbIn("dikey");
    CHECK(t && near(t->first.y, bar.y) && near(t->first.height, 40) && t->second == style.unhoverColor);
    // Scrolled half way, the thumb is half way down its travel.
    scroll.scrollTo(400);
    rule.waitForIdle();
    t = thumbIn("dikey");
    CHECK(t && near(t->first.y, bar.y + 80));
    // Dragged, the thumb moves the content by as much as its travel stands for (800 / 160 per dp).
    Offset grab{bar.center().x, bar.y + 100};
    rule.host().pointerDown(grab);
    for (float d : {4.f, 12.f, 24.f}) rule.host().pointerMove({grab.x, grab.y + d});
    rule.advanceTimeBy(200);
    CHECK(near(scroll.value(), 400 + (24 - ViewConfiguration{}.touchSlop) * 5, 1));
    t = thumbIn("dikey");
    CHECK(t && t->second != style.unhoverColor);  // darker while dragged
    rule.host().pointerUp({grab.x, grab.y + 24});
    rule.waitForIdle();
    // A click on the track pages towards it.
    float before = scroll.value();
    rule.host().pointerDown({bar.center().x, bar.y + 195});
    rule.host().pointerUp({bar.center().x, bar.y + 195});
    rule.waitForIdle();
    CHECK(near(scroll.value(), before + 200));
    rule.host().pointerDown({bar.center().x, bar.y + 2});
    rule.host().pointerUp({bar.center().x, bar.y + 2});
    rule.waitForIdle();
    CHECK(near(scroll.value(), before));
    t = thumbIn("dikey");
    rule.host().pointerDown(t->first.center());  // a click on the thumb itself: nothing
    rule.host().pointerUp(t->first.center());
    rule.waitForIdle();
    CHECK(near(scroll.value(), before));
    // The mouse over it darkens it.
    rule.host().pointerMove(bar.center());
    rule.advanceTimeBy(400);
    t = thumbIn("dikey");
    CHECK(t && t->second == style.hoverColor);
    rule.host().pointerMove({100, 700});
    rule.advanceTimeBy(400);
    // A very long content: the thumb keeps 16 dp. Nothing to scroll: no thumb.
    contentHeight.set(20000);
    rule.waitForIdle();
    t = thumbIn("dikey");
    CHECK(t && near(t->first.height, 16));
    contentHeight.set(100);
    rule.waitForIdle();
    CHECK(!anyThumb("dikey"));
    // A lazy list's: 100 items of 50 in 300 dp, the thumb 18 dp; at the 50th item, half way.
    Rect listBar = rule.onNodeWithTag("liste").bounds();
    t = thumbIn("liste");
    CHECK(t && near(t->first.height, 18) && near(t->first.y, listBar.y));
    list.scrollToItem(47, 25);
    rule.waitForIdle();
    t = thumbIn("liste");
    CHECK(t && near(t->first.y, listBar.y + (300 - 18) * 2375.f / 4700, 1));
    // A click on its track pages by the 300 dp in view, keeping the offset into the item.
    rule.host().pointerDown({listBar.center().x, listBar.bottom() - 3});
    rule.host().pointerUp({listBar.center().x, listBar.bottom() - 3});
    rule.waitForIdle();
    CHECK(list.firstVisibleItemIndex() == 53 && near(list.firstVisibleItemScrollOffset(), 25));
    t = thumbIn("liste");
    // Dragging its thumb to the end shows the last items.
    Offset g{listBar.center().x, t->first.center().y};
    rule.host().pointerDown(g);
    for (float d : {10.f, 100.f, 200.f}) rule.host().pointerMove({g.x, g.y + d});
    rule.advanceTimeBy(200);
    rule.host().pointerUp({g.x, g.y + 200});
    rule.waitForIdle();
    CHECK(list.firstVisibleItemIndex() >= 93);
    // Across: the thumb a quarter of the track, at the bottom edge.
    Rect across = rule.onNodeWithTag("yatay").bounds();
    t = thumbIn("yatay");
    CHECK(near(across.height, 8) && near(across.bottom(), rule.onNodeWithTag("yatay").node()->parent->bounds().bottom()));
    CHECK(t && near(t->first.width, 50) && near(t->first.x, across.x));
    wide.scrollTo(600);
    rule.waitForIdle();
    t = thumbIn("yatay");
    CHECK(t && near(t->first.right(), across.right()));
}

TEST(right_click_opens_context_menus) {
    auto value = mutableStateOf(std::string("merhaba dünya"));
    std::string clipboard = "pano";
    std::vector<std::string> picked;
    KompozTestRule rule([&] {
        Column([=, &picked] {
            TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().width(300).testTag("alan"), singleLine = true);
            ContextMenuArea(
                [&] {
                    return std::vector<ContextMenuItem>{{"Yenile", [&] { picked.push_back("Yenile"); }}, {"Sil", [&] { picked.push_back("Sil"); }, false}};
                },
                [] { Box(Modifier().size(400, 300).testTag("kart")); });
            ContextMenuArea([] { return std::vector<ContextMenuItem>{{"Gizli", [] {}}}; }, [] { Text("Kapalı alan"); }, Modifier(), false);
            Text("Sayfa", Modifier().testTag("sayfa"));
            ContextMenuArea([] { return std::vector<ContextMenuItem>{{"Bu menü öğesinin adı bir menünün en geniş halinden de uzun", [] {}}}; },
                            [] { Box(Modifier().size(400, 100).testTag("uzun")); });
        });
    }, {400, 800});
    auto& host = rule.host();
    host.setCallbacks({.getClipboard = [&] { return clipboard; }, .setClipboard = [&](const std::string& t) { clipboard = t; }});
    // An area's menu opens where it was clicked, its items as rows.
    Rect card = rule.onNodeWithTag("kart").bounds();
    Offset at{50, card.y + 30};
    CHECK(host.secondaryClick(at));
    rule.waitForIdle();
    CHECK(host.overlayCount() == 1);
    Rect first = rule.onNodeWithText("Yenile").node()->parent->bounds();
    CHECK(near(first.x, at.x) && near(first.y, at.y + 8) && near(first.height, 40));
    CHECK(near(rule.onNodeWithText("Sil").node()->parent->bounds().width, first.width) && near(first.width, 112));  // as the widest, at least 112
    rule.onNodeWithText("Sil").assertIsNotEnabled();
    rule.onNodeWithText("Sil").performClick();  // disabled: nothing
    CHECK(picked.empty() && host.overlayCount() == 1);
    rule.onNodeWithText("Yenile").performClick();  // runs and closes
    rule.waitForIdle();
    CHECK((picked == std::vector<std::string>{"Yenile"}) && host.overlayCount() == 0);
    host.secondaryClick(at);
    rule.waitForIdle();
    host.keyDown(Key::Escape);
    rule.waitForIdle();
    CHECK(host.overlayCount() == 0);
    // Near the window's corner it opens towards the inside.
    Offset corner{390, card.bottom() - 4};
    host.secondaryClick(corner);
    rule.waitForIdle();
    Rect flipped = rule.onNodeWithText("Yenile").node()->parent->bounds();
    CHECK(flipped.right() <= corner.x + 0.5f && flipped.x > 0);
    host.pointerDown({10, 790});  // a click outside closes it
    host.pointerUp({10, 790});
    rule.waitForIdle();
    CHECK(host.overlayCount() == 0);
    CHECK(!host.secondaryClick(rule.onNodeWithTag("sayfa").bounds().center()));  // nothing there
    CHECK(!host.secondaryClick(rule.onNodeWithText("Kapalı alan").bounds().center()) && host.overlayCount() == 0);  // disabled
    // A text field's own: focused by the click, the caret there, so nothing to cut or copy yet.
    Rect field = rule.onNodeWithTag("alan").bounds();
    CHECK(host.secondaryClick(field.center()));
    rule.waitForIdle();
    CHECK(host.focusedNode() && host.overlayCount() == 1);
    rule.onNodeWithText("Cut").assertIsNotEnabled();
    rule.onNodeWithText("Copy").assertIsNotEnabled();
    rule.onNodeWithText("Paste").assertIsEnabled();
    rule.onNodeWithText("Select all").performClick();
    rule.waitForIdle();
    // Inside the selection the click keeps it: copy, cut, paste.
    host.secondaryClick(field.center());
    rule.waitForIdle();
    rule.onNodeWithText("Copy").assertIsEnabled().performClick();
    rule.waitForIdle();
    CHECK(clipboard == "merhaba dünya" && value.peek() == "merhaba dünya");
    host.secondaryClick(field.center());
    rule.waitForIdle();
    rule.onNodeWithText("Cut").performClick();
    rule.waitForIdle();
    CHECK(value.peek().empty() && clipboard == "merhaba dünya");
    host.secondaryClick(field.center());
    rule.waitForIdle();
    rule.onNodeWithText("Paste").performClick();
    rule.waitForIdle();
    CHECK(value.peek() == "merhaba dünya" && host.overlayCount() == 0);
    // Outside the selection the click moves the caret there first: the selection is gone.
    host.setTextSelection(0, 3);  // "mer"
    rule.waitForIdle();
    host.secondaryClick({field.right() - 10, field.center().y});
    rule.waitForIdle();
    rule.onNodeWithText("Copy").assertIsNotEnabled();
    host.keyDown(Key::Escape);
    rule.waitForIdle();
    // A long item: the menu 280 dp wide at most (Compose's dropdown).
    host.secondaryClick(Offset{10, rule.onNodeWithTag("uzun").bounds().y + 10});
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithText("Bu menü öğesinin adı", true).node()->parent->bounds().width, 280));
    host.keyDown(Key::Escape);
    rule.waitForIdle();
}

TEST(menu_bar_opens_menus_and_runs_shortcuts) {
    std::vector<std::string> ran;
    auto numbers = mutableStateOf(false);
    auto shown = mutableStateOf(true);
    auto value = mutableStateOf(std::string("abc"));
    KompozTestRule rule([&] {
        Column([=, &ran] {
            if (shown.get())
                MenuBar({{"Dosya",
                          {{.text = "Aç", .onClick = [&] { ran.push_back("Aç"); }, .shortcut = KeyShortcut{Key::O, true}},
                           MenuBarItem::Separator(),
                           {.text = "Satır numaraları", .onClick = [&] { numbers.set(!numbers.peek()); }, .checked = numbers.get()},
                           {.text = "Son açılanlar",
                            .submenu = {{.text = "notlar.txt", .onClick = [&] { ran.push_back("notlar"); }},
                                        {.text = "liste.md", .onClick = [&] { ran.push_back("liste"); }, .shortcut = KeyShortcut{Key::L, true}},
                                        {.text = "çok uzun bir yolun en sonundaki uzun adlı bir belge.txt"}}},
                           {.text = "Kapat", .onClick = [&] { ran.push_back("Kapat"); }, .shortcut = KeyShortcut{Key::W, true}, .enabled = false}}},
                         {"Düzen",
                          {{.text = "Tümünü seç", .onClick = [&] { ran.push_back("menü"); }, .shortcut = KeyShortcut{Key::A, true}},
                           {.text = "Bul", .onClick = [&] { ran.push_back("Bul"); }, .shortcut = KeyShortcut{Key::F, true, true}}}}},
                        Modifier().testTag("çubuk"));
            TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().testTag("alan"), singleLine = true);
        });
    }, {800, 800});
    auto& host = rule.host();
    CHECK((KeyShortcut{Key::O, true}.text() == "Ctrl+O" && KeyShortcut{Key::F, true, true}.text() == "Ctrl+Shift+F" &&
           KeyShortcut{Key::F5}.text() == "F5" && KeyShortcut{Key::Z, true, false, true}.text() == "Ctrl+Alt+Z"));
    Rect bar = rule.onNodeWithTag("çubuk").bounds();
    Rect file = rule.onNodeWithText("Dosya").bounds(), edit = rule.onNodeWithText("Düzen").bounds();
    CHECK(near(bar.height, 40) && near(bar.y, 0) && edit.x > file.right() && host.overlayCount() == 0);
    // A click opens a menu under its title, the shortcuts at the end of the rows.
    tap(rule, file.center());
    rule.waitForIdle();
    CHECK(host.overlayCount() == 1 && rule.onNodeWithText("Ctrl+O").exists());
    Rect open = rule.onNodeWithText("Aç").bounds(), shortcut = rule.onNodeWithText("Ctrl+O").bounds();
    CHECK(open.y >= bar.bottom() && near(open.x, file.x + 20 + 12) && shortcut.x > open.right() + 12);  // after the checks' place
    CHECK(near(rule.onNodeWithText("Satır numaraları").bounds().x, open.x));  // no shortcut: still where the text starts
    rule.onNodeWithText("Kapat").assertIsNotEnabled();
    CHECK(!rule.onNodeWithContentDescription("Checked").exists());  // not ticked yet
    // The mouse moving to the other title switches menus.
    host.pointerMove(edit.center());
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Bul").exists() && !rule.onNodeWithText("Aç").exists() && rule.onNodeWithText("Ctrl+Shift+F").exists());
    rule.onNodeWithText("Bul").performClick();  // runs and closes
    rule.waitForIdle();
    CHECK((ran == std::vector<std::string>{"Bul"}) && host.overlayCount() == 0);
    // A check box item; then a submenu opened by the mouse, beside its item.
    tap(rule, file.center());
    rule.waitForIdle();
    rule.onNodeWithText("Satır numaraları").performClick();
    rule.waitForIdle();
    CHECK(numbers.peek() && host.overlayCount() == 0);
    tap(rule, file.center());
    rule.waitForIdle();
    CHECK(rule.onNodeWithContentDescription("Checked").exists());
    Rect recent = rule.onNodeWithText("Son açılanlar").node()->parent->bounds();
    host.pointerMove(recent.center());
    rule.waitForIdle();
    Rect notes = rule.onNodeWithText("notlar.txt").bounds();
    CHECK(near(rule.onNodeWithText("notlar.txt").node()->parent->bounds().width, 320));  // its long item: as wide as a card gets
    CHECK(notes.x > recent.right() && near(notes.y, recent.y + (recent.height - notes.height) / 2, 1));  // its first row level with the item
    rule.onNodeWithText("notlar.txt").performClick();
    rule.waitForIdle();
    CHECK(ran.back() == "notlar" && host.overlayCount() == 0);
    // Escape and a click outside close it.
    tap(rule, file.center());
    rule.waitForIdle();
    host.keyDown(Key::Escape);
    rule.waitForIdle();
    CHECK(host.overlayCount() == 0);
    tap(rule, file.center());
    rule.waitForIdle();
    tap(rule, {200, 700});
    rule.waitForIdle();
    CHECK(host.overlayCount() == 0);
    // Shortcuts work with the menus closed, unless the focused text field takes the key.
    ran.clear();
    host.keyDown(Key::O, {.ctrl = true});
    host.keyDown(Key::F, {.shift = true, .ctrl = true});
    host.keyDown(Key::W, {.ctrl = true});                // disabled: nothing
    host.keyDown(Key::O);                                 // no Ctrl: nothing
    host.keyDown(Key::F, {.ctrl = true});                 // no Shift: nothing
    host.keyDown(Key::O, {.shift = true, .ctrl = true});  // Shift too: nothing
    host.keyDown(Key::L, {.ctrl = true});                 // a submenu's
    CHECK((ran == std::vector<std::string>{"Aç", "Bul", "liste"}));
    rule.onNodeWithTag("alan").performClick();
    host.keyDown(Key::A, {.ctrl = true});  // the field selects all
    host.keyDown(Key::O, {.ctrl = true});  // the field leaves it to the menu
    CHECK((ran == std::vector<std::string>{"Aç", "Bul", "liste", "Aç"}));
    // Gone, its shortcuts go with it.
    shown.set(false);
    rule.waitForIdle();
    host.keyDown(Key::O, {.ctrl = true});
    CHECK(ran.size() == 4);
}

TEST(focus_moved_by_keys_scrolls_into_view_and_so_does_the_keyboard) {
    ScrollState scroll;
    auto text = mutableStateOf(std::string());
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize().imePadding().verticalScroll(scroll), [=] {
            for (int i = 0; i < 20; ++i)
                Button([] {}, Modifier().height(60).testTag(std::format("b{}", i)), [=] { Text(std::format("Düğme {}", i)); });
            TextField(text.get(), [text](std::string v) { text.set(std::move(v)); }, Modifier().height(60).testTag("field"));
        });
    }, {400, 800});
    for (int i = 0; i < 15; ++i) rule.host().keyDown(Key::Tab);
    rule.waitForIdle();
    Rect b14 = rule.onNodeWithTag("b14").bounds();
    CHECK(rule.host().focusedNode() == rule.onNodeWithTag("b14").node() && b14.y >= 0 && b14.bottom() <= 800 && scroll.value() > 0);
    // Back up: it scrolls back as far as needed.
    for (int i = 0; i < 14; ++i) rule.host().keyDown(Key::Tab, {.shift = true});
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("b0").bounds().y, 0));
    // A tapped field near the bottom, then the keyboard comes up over it: it scrolls above it.
    scroll.scrollTo(scroll.maxValue());
    rule.waitForIdle();
    Rect field = rule.onNodeWithTag("field").bounds();
    tap(rule, field.center());
    CHECK(rule.host().focusedNode() && rule.host().focusedNode()->bounds().bottom() > 700);
    rule.host().setSystemInsets({.ime = {0, 0, 0, 300}});
    rule.waitForIdle();
    Rect editing = rule.host().focusedNode()->bounds();  // the field's text area
    CHECK(editing.bottom() <= 500 + 0.5f && editing.bottom() > 450);
    // A window that isn't edge to edge gets shorter instead (the keyboard is no inset there).
    rule.host().setSystemInsets({});
    scroll.scrollTo(scroll.maxValue());
    rule.waitForIdle();
    rule.host().setViewportSize({400, 500});
    rule.waitForIdle();
    editing = rule.host().focusedNode()->bounds();
    CHECK(editing.bottom() <= 500 + 0.5f && editing.bottom() > 450);
    scroll.scrollTo(0);  // scrolled away from it, then taller again: it stays where it is
    rule.waitForIdle();
    rule.host().setViewportSize({400, 800});
    rule.waitForIdle();
    CHECK(near(scroll.value(), 0));
}


// ---- Multi-line text fields -----------------------------------------------------------------

TEST(multi_line_field_wraps_and_grows_up_to_max_lines) {
    auto value = mutableStateOf(std::string());
    KompozTestRule rule([&] {
        OutlinedTextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().testTag("f"), maxLines = 3);
    }, {400, 800});
    // 280 dp wide, 248 for text: 29 test characters (8.5 dp with bodyLarge's spacing) a line of
    // 24 dp (its line height).
    CHECK(near(rule.onNodeWithTag("f").bounds().height, 56));
    std::string words;
    for (int i = 0; i < 6; ++i) words += "aaaaaaaa ";  // three words a line
    value.set(words);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("f").bounds().height, 16 + 2 * 24 + 16));
    value.set(words + words);  // four lines: three show, the field scrolls
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("f").bounds().height, 16 + 3 * 24 + 16));
    auto texts = rule.drawnTexts();
    CHECK(texts.size() >= 3 && texts[0] == "aaaaaaaa aaaaaaaa aaaaaaaa ");
}

TEST(multi_line_field_keys_move_between_lines) {
    auto value = mutableStateOf(std::string("abc\ndefgh\nij"));
    KompozTestRule rule([&] {
        TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().testTag("f"));
    }, {400, 800});
    rule.onNodeWithTag("f").performClick();  // the tap puts the caret in the middle line...
    KompozHost& h = rule.host();
    h.keyDown(Key::End, {.ctrl = true});  // ...Ctrl+End at the end of the text, after "ij"
    auto step = [&](Key key, KeyModifiers mods, const char* typed) {
        h.keyDown(key, mods);
        h.textInput(typed);
        rule.waitForIdle();
        return value.peek();
    };
    CHECK(step(Key::Up, {}, "1") == "abc\nde1fgh\nij");          // same column on the line above
    CHECK(step(Key::Up, {}, "2") == "abc2\nde1fgh\nij");         // as far as that line goes
    CHECK(step(Key::Down, {}, "3") == "abc2\nde1f3gh\nij");
    CHECK(step(Key::Home, {}, "4") == "abc2\n4de1f3gh\nij");     // the line's start...
    CHECK(step(Key::End, {}, "5") == "abc2\n4de1f3gh5\nij");     // ...and end
    CHECK(step(Key::Enter, {}, "") == "abc2\n4de1f3gh5\n\nij");  // a new line
    CHECK(step(Key::Home, {.ctrl = true}, "6") == "6abc2\n4de1f3gh5\n\nij");  // the text's start
    h.keyDown(Key::Up);  // on the first line: to the start
    h.keyDown(Key::Down, {.shift = true});  // and select down a line
    h.keyDown(Key::Backspace);
    rule.waitForIdle();
    CHECK(value.peek() == "4de1f3gh5\n\nij");
}

TEST(tapping_a_multi_line_field_puts_the_caret_on_that_line) {
    auto value = mutableStateOf(std::string("abc\ndefgh\nij"));
    std::optional<ImeOptions> shown;
    KompozTestRule rule([&] {
        Column([=] {
            TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().testTag("f"));
            TextField("", nullptr, Modifier().testTag("single"), singleLine = true);
        });
    }, {400, 800});
    rule.host().setCallbacks({.textInput = [&](bool active, Rect, const TextEditState&, const ImeOptions& o) {
        if (active) shown = o;
    }});
    Rect f = rule.onNodeWithTag("f").bounds();
    tap(rule, {f.x + 16 + 2, f.y + 16 + 20 + 10});  // the second line's start
    rule.host().textInput("X");
    rule.waitForIdle();
    CHECK(value.peek() == "abc\nXdefgh\nij");
    CHECK(shown && !shown->singleLine);  // the keyboard is told: Enter makes new lines
    rule.onNodeWithTag("single").performClick();
    CHECK(shown && shown->singleLine);
}

TEST(single_line_field_joins_pasted_lines) {
    auto value = mutableStateOf(std::string());
    KompozTestRule rule([&] {
        TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().testTag("f"), singleLine = true);
    });
    rule.onNodeWithTag("f").performClick();
    rule.host().textEdit({"bir\niki", 7, 7, -1, -1});
    rule.waitForIdle();
    CHECK(value.peek() == "bir iki");
}

TEST(text_field_state_holds_the_text) {
    std::optional<TextFieldState> state;
    std::vector<std::string> resyncs;
    KompozTestRule rule([&] {
        auto s = rememberTextFieldState("merhaba");
        state = s;
        Column([=] {
            OutlinedTextField(s, Modifier().testTag("f"), label = "Not");
            Text("[" + s.text() + "]", Modifier().testTag("echo"));
        });
    });
    rule.host().setCallbacks({.textInputChanged = [&](const TextEditState& t) { resyncs.push_back(t.text); }});
    CHECK(rule.onNodeWithTag("echo").text() == "[merhaba]");
    rule.onNodeWithTag("f").performClick();
    rule.host().textInput(" dünya");
    rule.waitForIdle();
    CHECK(state->text() == "merhaba dünya" && rule.onNodeWithTag("echo").text() == "[merhaba dünya]");
    state->clearText();  // the app changes it: the keyboard is told
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("echo").text() == "[]" && !resyncs.empty() && resyncs.back().empty());
}

TEST(text_field_buffer_edits_and_moves_the_selection) {
    TextFieldBuffer b("merhaba dünya", {7, 7});  // the caret after "merhaba"
    CHECK(!b.changed() && b.length() == 14);
    b.insert(0, ">> ");  // before the caret: it moves along
    CHECK((b.text() == ">> merhaba dünya" && b.selection() == TextRange{10, 10}));
    b.append("!");  // after it: it stays
    CHECK((b.selection() == TextRange{10, 10}));
    b.setSelection({3, 10});  // "merhaba"
    b.replace(3, 10, "selam");  // what covered the replaced text covers the new one
    CHECK((b.text() == ">> selam dünya!" && b.selection() == TextRange{3, 8}));
    b.setSelection({5, 5});
    b.replace(3, 8, "hey");  // a caret inside the replaced text goes to its end
    CHECK((b.text() == ">> hey dünya!" && b.selection() == TextRange{6, 6}));
    b.remove(0, 3);
    CHECK((b.text() == "hey dünya!" && b.selection() == TextRange{3, 3}));
    b.selectAll();
    CHECK((b.selection() == TextRange{0, b.length()} && b.hasSelection()));
    b.setSelection({-4, 999});  // clamped
    CHECK((b.selection() == TextRange{0, b.length()}));
    b.placeCursorAtEnd();
    CHECK((b.selection() == TextRange{b.length(), b.length()} && b.changed()));
    b.revertAllChanges();
    CHECK((b.text() == "merhaba dünya" && b.selection() == TextRange{7, 7} && b.originalText() == "merhaba dünya"));
    TextRange backwards{9, 2};
    CHECK(backwards.min() == 2 && backwards.max() == 9 && backwards.length() == 7 && !backwards.collapsed());
}

TEST(text_field_state_keeps_its_selection) {
    std::optional<TextFieldState> state;
    TextEditState ime;
    KompozTestRule rule([&] {
        auto s = rememberTextFieldState("merhaba");
        state = s;
        Column([=] {
            TextField(s, Modifier().testTag("f"), singleLine = true);
            Text(std::format("{}-{}", s.selection().start, s.selection().end), Modifier().testTag("seçim"));
        });
    });
    rule.host().setCallbacks({.textInputChanged = [&](const TextEditState& t) { ime = t; }});
    CHECK((state->selection() == TextRange{7, 7} && rule.onNodeWithTag("seçim").text() == "7-7"));
    state->edit([](TextFieldBuffer& b) { b.placeCursorBeforeCharAt(3); });  // before it is focused
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("seçim").text() == "3-3");
    rule.host().keyDown(Key::Tab);  // focused: the keyboard starts from that caret
    rule.host().textInput("X");
    rule.waitForIdle();
    CHECK((state->text() == "merXhaba" && state->selection() == TextRange{4, 4} && rule.onNodeWithTag("seçim").text() == "4-4"));
    rule.host().keyDown(Key::Left);  // the caret moving is kept too
    CHECK((state->selection() == TextRange{3, 3}));
    rule.host().keyDown(Key::Right, {.shift = true});
    CHECK((state->selection() == TextRange{3, 4}));
    // Changed by the app while focused: the keyboard takes the text and the selection.
    state->setTextAndSelectAll("yeni metin");
    rule.waitForIdle();
    CHECK(ime.text == "yeni metin" && ime.selectionStart == 0 && ime.selectionEnd == 10);
    rule.host().textInput("Z");  // typed over the selection
    rule.waitForIdle();
    CHECK((state->text() == "Z" && state->selection() == TextRange{1, 1}));
    state->edit([](TextFieldBuffer& b) {
        b.append(" sonu");
        b.placeCursorBeforeCharAt(0);
    });
    rule.waitForIdle();
    CHECK(ime.text == "Z sonu" && ime.selectionStart == 0 && ime.selectionEnd == 0);
    state->edit([](TextFieldBuffer& b) { b.setSelection({2, 6}); });  // the selection alone
    rule.waitForIdle();
    CHECK(ime.selectionStart == 2 && ime.selectionEnd == 6);
    testing::RecordingCanvas canvas;  // and the field shows it
    rule.host().draw(canvas);
    CHECK(std::ranges::count(canvas.rectColors, lightColorScheme().primary.copy(0.4f)) == 1);
    rule.host().textInput("dip");
    rule.waitForIdle();
    CHECK(state->text() == "Z dip");
    rule.host().textInput("!");  // typed, then taken back by the app at once: the keyboard hears so at once
    state->setTextAndPlaceCursorAtEnd("Z dip");
    rule.advanceFrame();
    CHECK(ime.text == "Z dip" && ime.selectionEnd == 5);
}

TEST(output_transformation_formats_what_is_shown) {
    std::optional<TextFieldState> phone, amount;
    KompozTestRule rule([&] {
        Column([=, &amount, &phone] {
            auto p = rememberTextFieldState("5551234567");
            phone = p;
            TextField(p, Modifier().testTag("tel"), singleLine = true, outputTransformation = OutputTransformation{[](TextFieldBuffer& b) {
                for (int at : {8, 6, 3})
                    if (b.length() > at) b.insert(at, " ");
            }});
            auto a = rememberTextFieldState("250");
            amount = a;
            TextField(a, Modifier().testTag("tutar"), singleLine = true, outputTransformation = OutputTransformation{[](TextFieldBuffer& b) {
                b.insert(0, "$");
                b.append(" USD");
            }});
        });
    });
    auto drawn = [&](const std::string& t) { return std::ranges::count(rule.drawnTexts(), t) == 1; };
    CHECK(drawn("555 123 45 67") && drawn("$250 USD") && phone->text() == "5551234567");
    // Typed at the end: the value grows, the groups follow.
    rule.host().keyDown(Key::Tab);
    rule.host().textInput("8");
    rule.waitForIdle();
    CHECK(phone->text() == "55512345678" && drawn("555 123 45 678"));
    // A tap just past a separator (16dp in, 8.5dp a character) is before the digit after it.
    Rect tel = rule.onNodeWithTag("tel").bounds();
    tap(rule, {tel.x + 16 + 4 * 8.5f + 1, tel.y + tel.height / 2});
    rule.waitForIdle();
    CHECK((phone->selection() == TextRange{3, 3}));
    rule.host().textInput("0");
    rule.waitForIdle();
    CHECK(phone->text() == "555012345678" && drawn("555 012 34 5678"));
    tap(rule, {tel.x + 16 + 3 * 8.5f + 3, tel.y + tel.height / 2});  // on the separator itself: where it was put
    rule.waitForIdle();
    CHECK((phone->selection() == TextRange{3, 3}));
    // Around a prefix and a suffix: the caret stays between them.
    rule.host().keyDown(Key::Tab);
    CHECK((amount->selection() == TextRange{3, 3}));
    rule.host().textInput("0");
    rule.host().keyDown(Key::Home);
    rule.host().textInput("1");
    rule.waitForIdle();
    CHECK(amount->text() == "12500" && drawn("$12500 USD"));
    amount->edit([](TextFieldBuffer& b) { b.selectAll(); });
    rule.waitForIdle();
    Rect tutar = rule.onNodeWithTag("tutar").bounds();
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::vector<Rect> highlights;
    for (size_t i = 0; i < canvas.rects.size(); ++i)
        if (canvas.rectColors[i] == lightColorScheme().primary.copy(0.4f)) highlights.push_back(canvas.rects[i]);
    CHECK(highlights.size() == 1);  // over the digits only: from after "$" to before " USD"
    if (highlights.size() == 1) CHECK(near(highlights[0].x, tutar.x + 16 + 8.5f) && near(highlights[0].width, 5 * 8.5f));
    // What the keyboard and accessibility get is the text itself.
    bool plain = std::ranges::any_of(rule.host().semanticsTree(), [](const SemanticsNode& n) { return n.editable && n.value == "12500"; });
    CHECK(plain);
}

TEST(password_field_maps_its_selection_to_the_dots) {
    std::optional<TextFieldState> secret;
    KompozTestRule rule([&] {
        auto s = rememberTextFieldState("abçd");
        secret = s;
        TextField(s, Modifier().testTag("şifre"), singleLine = true, visualTransformation = VisualTransformation::Password);
    });
    rule.host().keyDown(Key::Tab);
    secret->edit([](TextFieldBuffer& b) { b.setSelection({1, 4}); });  // "bç": one dot in, two dots wide
    rule.waitForIdle();
    Rect field = rule.onNodeWithTag("şifre").bounds();
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::vector<Rect> highlights;
    for (size_t i = 0; i < canvas.rects.size(); ++i)
        if (canvas.rectColors[i] == lightColorScheme().primary.copy(0.4f)) highlights.push_back(canvas.rects[i]);
    CHECK(highlights.size() == 1);
    if (highlights.size() == 1) {
        float dot = highlights[0].x - (field.x + 16);
        CHECK(dot > 1 && near(highlights[0].width, 2 * dot));
    }
}

namespace {
// Reads only the undo state, in a scope of its own: undoing must tell it, not just the text.
void UndoStatus(TextFieldState state, CallSite site = CallSite::current()) {
    kompozable(site, state, [=] {
        UndoState undo = state.undoState();
        Text(std::format("{} {}", undo.canUndo(), undo.canRedo()), Modifier().testTag("ayrı"));
    });
}
} // namespace

TEST(text_field_state_undoes_a_word_at_a_time) {
    std::optional<TextFieldState> state;
    TextEditState ime;
    KompozTestRule rule([&] {
        auto s = rememberTextFieldState();
        state = s;
        Column([=] {
            TextField(s, Modifier());
            Text(std::format("{} {}", s.undoState().canUndo(), s.undoState().canRedo()), Modifier().testTag("durum"));
            UndoStatus(s);
        });
    });
    rule.host().setCallbacks({.textInputChanged = [&](const TextEditState& t) { ime = t; }});
    auto type = [&](std::string_view text) {  // a character at a time, as a keyboard does
        for (size_t i = 0; i < text.size();) {
            size_t from = i;
            utf8::next(text, i);
            rule.host().textInput(std::string(text.substr(from, i - from)));
        }
        rule.waitForIdle();
    };
    auto keys = [&](Key key, KeyModifiers modifiers) {
        rule.host().keyDown(key, modifiers);
        rule.waitForIdle();
    };
    auto status = [&] { return rule.onNodeWithTag("durum").text(); };
    CHECK(status() == "false false");
    rule.host().keyDown(Key::Tab);
    type("merhaba dünya");
    CHECK(state->text() == "merhaba dünya" && status() == "true false");
    keys(Key::Z, {});  // Z alone isn't undo
    CHECK(state->text() == "merhaba dünya");
    keys(Key::Z, {.ctrl = true});  // a word at a time
    CHECK(state->text() == "merhaba" && (state->selection() == TextRange{7, 7}) && ime.text == "merhaba");
    CHECK(rule.onNodeWithTag("ayrı").text() == "true true");
    keys(Key::Z, {.ctrl = true});
    CHECK(state->text().empty() && status() == "false true");
    keys(Key::Y, {.ctrl = true});
    keys(Key::Z, {.shift = true, .ctrl = true});
    CHECK(state->text() == "merhaba dünya" && status() == "true false" && ime.text == "merhaba dünya");
    // Backspace three times: one step back.
    for (int i = 0; i < 3; ++i) rule.host().keyDown(Key::Backspace);
    rule.waitForIdle();
    CHECK(state->text() == "merhaba dü");
    keys(Key::Z, {.ctrl = true});
    CHECK(state->text() == "merhaba dünya");
    // A line break is a step of its own, and so is what comes after it.
    type("\nso");
    keys(Key::Z, {.ctrl = true});
    CHECK(state->text() == "merhaba dünya\n");
    keys(Key::Z, {.ctrl = true});
    CHECK(state->text() == "merhaba dünya");
    // An edit made in code is a step too (not merged with the typing), and a new edit drops what could be redone.
    state->edit([](TextFieldBuffer& b) {
        b.append("!");
        b.placeCursorAtEnd();
    });
    rule.waitForIdle();
    type("?");
    keys(Key::Z, {.ctrl = true});
    CHECK(state->text() == "merhaba dünya!" && status() == "true true");
    keys(Key::Z, {.ctrl = true});
    CHECK(state->text() == "merhaba dünya");
    type("x");
    CHECK(status() == "true false");
    keys(Key::Home, {});  // typed somewhere else: a step of its own
    type("Y");
    keys(Key::Z, {.ctrl = true});
    CHECK(state->text() == "merhaba dünyax" && status() == "true true");
    state->edit([](TextFieldBuffer& b) { b.append("."); });  // a step of its own drops the redo list too
    rule.waitForIdle();
    CHECK(status() == "true false");
    state->undoState().clearHistory();
    rule.waitForIdle();
    CHECK(status() == "false false");
    state->undoState().undo();  // nothing to undo: nothing happens
    CHECK(state->text() == "merhaba dünyax.");
    // Steps are whole characters: "ö" typed before "ü" (they share a first byte), then "x" after it, is one step.
    state->edit([](TextFieldBuffer& b) {
        b.replace(0, b.length(), "aü");
        b.placeCursorBeforeCharAt(1);
    });
    rule.waitForIdle();
    type("ö");
    type("x");
    keys(Key::Z, {.ctrl = true});
    CHECK(state->text() == "aü");
}

TEST(input_transformations_change_or_refuse_what_is_typed) {
    auto code = mutableStateOf(std::string());
    std::optional<TextFieldState> name, digits;
    TextEditState ime;
    int told = 0;
    KompozTestRule rule([&] {
        Column([=, &digits, &name] {
            TextField(code.get(), [&](std::string v) { code.set(std::move(v)); }, Modifier(),
                      singleLine = true, inputTransformation = InputTransformation::maxLength(4));
            auto n = rememberTextFieldState();
            name = n;
            TextField(n, Modifier(), singleLine = true, inputTransformation = InputTransformation::allCaps("tr"));
            auto d = rememberTextFieldState("12");
            digits = d;
            auto onlyDigits = InputTransformation::byValue([](const std::string& current, const std::string& proposed) {
                return std::ranges::all_of(proposed, [](char c) { return c >= '0' && c <= '9'; }) ? proposed : current;
            });
            TextField(d, Modifier(), singleLine = true, inputTransformation = onlyDigits.then(InputTransformation::maxLength(5)));
        });
    });
    rule.host().setCallbacks({.textInputChanged = [&](const TextEditState& t) {
        ime = t;
        ++told;
    }});
    // At most four characters: a fifth, or a paste that would go past, is refused (and the keyboard told).
    rule.host().keyDown(Key::Tab);
    rule.host().textInput("çğö");  // code points, not bytes
    rule.host().textInput("d");
    rule.waitForIdle();
    CHECK(code.peek() == "çğöd" && told == 0);  // kept as typed: nothing to tell
    rule.host().textInput("e");
    rule.waitForIdle();
    CHECK(code.peek() == "çğöd" && told == 1 && ime.text == "çğöd" && ime.selectionStart == 7);
    rule.host().keyDown(Key::Backspace);
    rule.host().textInput("xyz");
    rule.waitForIdle();
    CHECK(code.peek() == "çğö");
    int before = told;
    rule.host().textEdit({"çğöa", 7, 7, 6, 7});  // a word being composed, kept as it is
    rule.waitForIdle();
    CHECK(code.peek() == "çğöa" && told == before);
    // Capitals, Turkish: i → İ, ı → I; only what was typed (text set in code stays as it is).
    rule.host().keyDown(Key::Tab);
    rule.host().textInput("istanbul ılık");
    rule.waitForIdle();
    std::string caps = "İSTANBUL ILIK";
    CHECK((name->text() == caps && name->selection() == TextRange{int(caps.size()), int(caps.size())}));
    CHECK(ime.text == caps && ime.selectionEnd == int(caps.size()));
    rule.host().keyDown(Key::Home);
    rule.host().textInput("ç");
    rule.waitForIdle();
    CHECK((name->text() == "Ç" + caps && name->selection() == TextRange{2, 2}));  // the caret after the capital
    name->setTextAndPlaceCursorAtEnd("küçük");
    rule.waitForIdle();
    CHECK(name->text() == "küçük");
    rule.host().textInput("ş");
    rule.waitForIdle();
    CHECK(name->text() == "küçükŞ");
    name->edit([](TextFieldBuffer& b) {  // "ç" before "ü": they share a first byte, only "ç" was typed
        b.replace(0, b.length(), "üzüm");
        b.placeCursorBeforeCharAt(0);
    });
    rule.waitForIdle();
    rule.host().textInput("ç");
    rule.waitForIdle();
    CHECK(name->text() == "Çüzüm");
    // Digits only, then at most five.
    rule.host().keyDown(Key::Tab);
    rule.host().textInput("3");
    rule.host().textInput("a");
    rule.waitForIdle();
    CHECK(digits->text() == "123");
    rule.host().textInput("45");
    rule.host().textInput("6");
    rule.waitForIdle();
    CHECK(digits->text() == "12345" && ime.text == "12345");
    rule.host().keyDown(Key::Home);
    rule.host().textInput("x");  // refused: the caret stays where it was
    rule.waitForIdle();
    CHECK(digits->text() == "12345" && (digits->selection() == TextRange{0, 0}));
    // byValue's own text replaces the proposed one, the caret at its end.
    auto noSpaces = InputTransformation::byValue([](const std::string&, const std::string& proposed) {
        std::string out = proposed;
        std::erase(out, ' ');
        return out;
    });
    TextFieldBuffer pasted("", {0, 0}, " x", {0, 0});
    noSpaces.transformInput(pasted);
    CHECK(pasted.text() == "x" && (pasted.selection() == TextRange{1, 1}));
}


// ---- Multi-touch ----------------------------------------------------------------------------

namespace {
PointerEvent twoFingers(Offset a0, Offset a1, Offset b0, Offset b1) {
    PointerEvent e;
    for (auto [id, from, to] : {std::tuple{1, a0, a1}, std::tuple{2, b0, b1}}) {
        PointerInputChange c;
        c.id = id;
        c.previousPosition = from;
        c.position = to;
        c.pressed = c.previousPressed = true;
        e.changes.push_back(c);
    }
    e.change = e.changes.back();
    return e;
}
// Moves fingers 1 and 2 from their start to their end in `steps` frames.
void pinch(KompozTestRule& rule, Offset a0, Offset a1, Offset b0, Offset b1, int steps = 10, bool lift = true) {
    KompozHost& h = rule.host();
    h.pointerDown(a0, -1, 1);
    h.pointerDown(b0, -1, 2);
    for (int i = 1; i <= steps; ++i) {
        rule.advanceFrame();
        float t = float(i) / float(steps);
        h.pointerMove({a0.x + (a1.x - a0.x) * t, a0.y + (a1.y - a0.y) * t}, -1, 1);
        h.pointerMove({b0.x + (b1.x - b0.x) * t, b0.y + (b1.y - b0.y) * t}, -1, 2);
    }
    if (!lift) return;
    h.pointerUp(a1, -1, 1);
    h.pointerUp(b1, -1, 2);
    rule.advanceFrame();
}
} // namespace

TEST(multi_touch_helpers_measure_zoom_rotation_and_pan) {
    PointerEvent spread = twoFingers({50, 0}, {0, 0}, {150, 0}, {200, 0});  // 100 apart -> 200 apart
    CHECK(near(calculateZoom(spread) * 100, 200) && near(calculateRotation(spread), 0));
    CHECK(near(calculatePan(spread).x, 0) && near(calculateCentroid(spread).x, 100));
    PointerEvent turn = twoFingers({-50, 0}, {0, -50}, {50, 0}, {0, 50});  // a quarter turn clockwise on screen
    CHECK(near(calculateRotation(turn), 90) && near(calculateZoom(turn) * 100, 100));
    PointerEvent move = twoFingers({0, 0}, {10, 20}, {100, 0}, {110, 20});
    CHECK(near(calculatePan(move).x, 10) && near(calculatePan(move).y, 20) && near(calculateZoom(move) * 100, 100));
    PointerEvent one = twoFingers({0, 0}, {10, 0}, {0, 0}, {0, 0});
    one.changes.pop_back();
    CHECK(calculateZoom(one) == 1 && calculateRotation(one) == 0 && near(calculatePan(one).x, 10));
}

TEST(detect_transform_gestures_reports_pinch_and_twist) {
    auto zoom = std::make_shared<float>(1.f), rotation = std::make_shared<float>(0.f);
    KompozTestRule rule([&] {
        Box(Modifier().size(400).pointerInput(0, [zoom, rotation](PointerInputScope& s) -> Task {
            co_await detectTransformGestures(s, [zoom, rotation](Offset, Offset, float z, float r) {
                *zoom *= z;
                *rotation += r;
            });
        }));
    }, {400, 800});
    pinch(rule, {150, 200}, {50, 200}, {250, 200}, {350, 200});  // apart from 100 to 300
    CHECK(*zoom > 2.2f && *zoom < 3.01f && std::abs(*rotation) < 1);
    // A quarter turn clockwise (on screen, y down) around (200, 200), the fingers on a circle.
    *zoom = 1;
    KompozHost& h = rule.host();
    auto onCircle = [](float degrees) {
        float a = degrees * std::numbers::pi_v<float> / 180;
        return Offset{200 + 100 * std::cos(a), 200 + 100 * std::sin(a)};
    };
    h.pointerDown(onCircle(-90), -1, 1);
    h.pointerDown(onCircle(90), -1, 2);
    for (int i = 1; i <= 18; ++i) {
        rule.advanceFrame();
        h.pointerMove(onCircle(-90 + 5.f * float(i)), -1, 1);
        h.pointerMove(onCircle(90 + 5.f * float(i)), -1, 2);
    }
    h.pointerUp(onCircle(0), -1, 1);
    h.pointerUp(onCircle(180), -1, 2);
    CHECK(*rotation > 80 && *rotation < 91 && std::abs(*zoom - 1) < 0.02f);  // less what went into the slop
}

TEST(transformable_pinches_but_leaves_one_finger_to_the_scroll) {
    ScrollState scroll;
    auto scale = mutableStateOf(1.f);
    auto offset = mutableStateOf(Offset{});
    KompozTestRule rule([&] {
        auto state = rememberTransformableState([&](float zoom, Offset pan, float) {
            scale.set(std::clamp(scale.peek() * zoom, 1.f, 5.f));
            offset.set({offset.peek().x + pan.x, offset.peek().y + pan.y});
        });
        Column(Modifier().fillMaxSize().verticalScroll(scroll).testTag("sayfa"), [=] {
            Box(Modifier().fillMaxWidth().height(400).transformable(state, [&](Offset) { return scale.peek() > 1; }));
            Box(Modifier().height(2000));
        });
    }, {400, 800});
    slowDrag(rule, {200, 300}, {200, 100});  // one finger, not zoomed: the page scrolls
    CHECK(scroll.value() > 150 && near(offset.peek().y, 0));
    scroll.scrollTo(0);
    rule.waitForIdle();
    pinch(rule, {150, 200}, {100, 200}, {250, 200}, {300, 200});  // two fingers: zoom, the page stays
    CHECK(scale.peek() > 1.5f && near(scroll.value(), 0));
    slowDrag(rule, {200, 300}, {200, 200});  // zoomed in: one finger pans
    CHECK(offset.peek().y < -80 && near(scroll.value(), 0));
    // Not zoomed, the first finger drifts past the slop (the page starts scrolling) and the
    // second one lands a moment later: the pinch takes the gesture after all.
    scale.set(1);
    rule.waitForIdle();
    KompozHost& h = rule.host();
    h.pointerDown({150, 200}, -1, 1);
    for (int i = 1; i <= 3; ++i) {
        rule.advanceFrame();
        h.pointerMove({150, 200 - 5.f * float(i)}, -1, 1);
    }
    CHECK(scroll.value() > 0);  // it was scrolling
    pinch(rule, {150, 185}, {100, 185}, {250, 185}, {300, 185});
    CHECK(scale.peek() > 1.5f);
    // The same down at the top: the page's stretch, let go when the pinch takes over.
    scale.set(1);
    scroll.scrollTo(0);
    rule.waitForIdle();
    h.pointerDown({150, 200}, -1, 1);
    for (int i = 1; i <= 3; ++i) {
        rule.advanceFrame();
        h.pointerMove({150, 200 + 5.f * float(i)}, -1, 1);
    }
    CHECK(stretchOf(rule.onNodeWithTag("sayfa").node(), 0) > 0);
    pinch(rule, {150, 215}, {100, 215}, {250, 215}, {300, 215});
    rule.waitForIdle();
    CHECK(scale.peek() > 1.5f && stretchOf(rule.onNodeWithTag("sayfa").node(), 0) == 0);
    // Too late (the page has been scrolling for a while): the second finger joins the scroll.
    scale.set(1);
    scroll.scrollTo(0);
    rule.waitForIdle();
    h.pointerDown({150, 300}, -1, 1);
    for (int i = 1; i <= 20; ++i) {
        rule.advanceFrame();
        h.pointerMove({150, 300 - 5.f * float(i)}, -1, 1);
    }
    pinch(rule, {150, 200}, {100, 200}, {250, 200}, {300, 200});
    CHECK(near(scale.peek(), 1));
    // The mouse and touchpads: Ctrl+wheel and pinches zoom what is under the pointer.
    CHECK(h.zoom({200, 150}, 1.5f) && near(scale.peek(), 1.5f));
    CHECK(!h.zoom({200, 700}, 1.5f) && near(scale.peek(), 1.5f));  // below the box: nothing to zoom
    CHECK(h.zoom({200, 150}, 1, 30) && near(scale.peek(), 1.5f));      // Ctrl+Shift+wheel: a turn, no zoom
    CHECK(!h.zoom({200, 150}, 1, 0));                                    // nothing to do
}

TEST(two_finger_tap_is_no_click_and_the_next_finger_leads) {
    auto clicks = std::make_shared<int>(0);
    auto pans = std::make_shared<std::vector<Offset>>();
    KompozTestRule rule([&] {
        Column([=] {
            Box(Modifier().size(200).clickable([clicks] { ++*clicks; }).testTag("button"));
            Box(Modifier().size(300).pointerInput(0, [pans](PointerInputScope& s) -> Task {
                co_await detectTransformGestures(s, [pans](Offset, Offset pan, float, float) { pans->push_back(pan); });
            }));
        });
    }, {400, 800});
    KompozHost& h = rule.host();
    h.pointerDown({50, 50}, -1, 1);
    h.pointerDown({150, 50}, -1, 2);
    h.pointerUp({50, 50}, -1, 1);
    h.pointerUp({150, 50}, -1, 2);
    rule.waitForIdle();
    CHECK(*clicks == 0);
    rule.onNodeWithTag("button").performClick();
    CHECK(*clicks == 1);
    // Pinch, lift the first finger: the second one goes on panning.
    pinch(rule, {100, 350}, {80, 350}, {200, 350}, {220, 350}, 5, false);
    h.pointerUp({80, 350}, -1, 1);
    size_t before = pans->size();
    for (int i = 1; i <= 5; ++i) {
        rule.advanceFrame();
        h.pointerMove({220, 350 + 10.f * float(i)}, -1, 2);
    }
    h.pointerUp({220, 400}, -1, 2);
    rule.advanceFrame();
    float down = 0;
    for (size_t i = before; i < pans->size(); ++i) down += (*pans)[i].y;
    CHECK(pans->size() > before && near(down, 50));
}


// ---- Pull to refresh ------------------------------------------------------------------------

TEST(pull_to_refresh_refreshes_past_the_threshold) {
    auto refreshing = mutableStateOf(false);
    auto refreshes = std::make_shared<int>(0);
    LazyListState list;
    std::optional<PullToRefreshState> state;
    KompozTestRule rule([&] {
        auto s = rememberPullToRefreshState();
        state = s;
        PullToRefreshBox(refreshing.get(), [&] {
            ++*refreshes;
            refreshing.set(true);
        }, Modifier().fillMaxSize(), arg::state = s, [&] {
            LazyColumn(Modifier().fillMaxSize(), kompoz::state = list, [] {
                items(50, [](int i) { Text("Satır " + std::to_string(i), Modifier().height(50)); });
            });
        });
    }, {400, 800});
    // 100 dp of pull (the indicator half that, after the slop): short of 80 dp, it springs back.
    slowDrag(rule, {200, 100}, {200, 200});
    rule.waitForIdle();
    CHECK(*refreshes == 0 && near(state->distanceFraction() * 80, 0));
    // 300 dp: past it. One refresh; the indicator waits at the threshold, spinning, until it's done.
    slowDrag(rule, {200, 100}, {200, 400});
    CHECK(*refreshes == 1 && refreshing.peek());
    rule.waitForIdle();
    CHECK(near(state->distanceFraction() * 80, 80) && rule.onNodeWithContentDescription("Refreshing").exists());
    refreshing.set(false);
    rule.waitForIdle();
    CHECK(near(state->distanceFraction() * 80, 0) && !rule.onNodeWithContentDescription("Refreshing").exists());
    // Scrolled down, a drag down scrolls the list back instead.
    slowDrag(rule, {200, 600}, {200, 100});
    int index = list.firstVisibleItemIndex();
    CHECK(index > 5);
    slowDrag(rule, {200, 200}, {200, 350});
    CHECK(list.firstVisibleItemIndex() < index && near(state->distanceFraction(), 0) && *refreshes == 1);
}

TEST(pull_to_refresh_goes_back_in_before_the_list_scrolls) {
    LazyListState list;
    std::optional<PullToRefreshState> state;
    auto refreshes = std::make_shared<int>(0);
    KompozTestRule rule([&] {
        auto s = rememberPullToRefreshState();
        state = s;
        PullToRefreshBox(false, [refreshes] { ++*refreshes; }, Modifier().fillMaxSize(), arg::state = s, [&] {
            LazyColumn(Modifier().fillMaxSize(), kompoz::state = list, [] {
                items(50, [](int i) { Text("Satır " + std::to_string(i), Modifier().height(50)); });
            });
        });
    }, {400, 800});
    KompozHost& h = rule.host();
    h.pointerDown({200, 100});
    for (int i = 1; i <= 20; ++i) {  // down 200: the first 10 start the drag, the indicator takes half of 190
        rule.advanceFrame();
        h.pointerMove({200, 100 + 10.f * float(i)});
    }
    // 95 dp is past the threshold: the last 15 slow down (80 + 80 * (t - t² / 4), t = 15 / 80).
    CHECK(near(state->distanceFraction() * 80, 94.3f, 0.1f));
    for (int i = 1; i <= 10; ++i) {  // back up 100: the indicator goes in by 50, the list stays
        rule.advanceFrame();
        h.pointerMove({200, 300 - 10.f * float(i)});
    }
    CHECK(near(state->distanceFraction() * 80, 45) && list.firstVisibleItemIndex() == 0 && near(list.firstVisibleItemScrollOffset(), 0));
    rule.advanceTimeBy(200);
    h.pointerUp({200, 200});
    rule.waitForIdle();
    CHECK(*refreshes == 0 && near(state->distanceFraction(), 0));  // short of the threshold: no refresh, even with refreshing left false
}

TEST(pull_to_refresh_modifier_slows_past_the_threshold_and_can_be_turned_off) {
    auto refreshing = mutableStateOf(false);
    auto enabled = mutableStateOf(true);
    auto refreshes = std::make_shared<int>(0);
    LazyListState list;
    PullToRefreshState state;
    KompozTestRule rule([&] {
        Box(Modifier().fillMaxSize().pullToRefresh(refreshing.get(), state, [&] {
            ++*refreshes;
            refreshing.set(true);
        }, enabled.get(), 100), [=, &list, &state] {
            LazyColumn(Modifier().fillMaxSize(), kompoz::state = list, [] {
                items(50, [](int i) { Text("Satır " + std::to_string(i), Modifier().height(50)); });
            });
            PullToRefreshDefaults::Indicator(state, refreshing.get(), Modifier().align(Alignment::TopCenter));
        });
    }, {400, 800});
    KompozHost& h = rule.host();
    auto pullTo = [&](float y) {  // from y = 100, holding on
        h.pointerDown({200, 100});
        for (int i = 1; i <= 20; ++i) {
            rule.advanceFrame();
            h.pointerMove({200, 100 + (y - 100) * float(i) / 20});
        }
    };
    auto letGo = [&](float y) {
        rule.advanceTimeBy(200);
        h.pointerUp({200, y});
        rule.waitForIdle();
    };
    // 190 dp past the slop: 95 of a 100 dp threshold. Let go short of it: no refresh.
    pullTo(300);
    CHECK(near(state.distanceFraction(), 0.95f, 0.01f));
    letGo(300);
    CHECK(*refreshes == 0 && near(state.distanceFraction(), 0));
    // 400 in steps of 20 (the first starts the drag): 190, slowed to 100 + 100 * (0.9 - 0.9² / 4).
    pullTo(500);
    CHECK(near(state.distanceFraction(), 1.6975f, 0.01f));
    // Much further, it stops at twice the threshold.
    rule.advanceFrame();
    h.pointerMove({200, 790});
    rule.advanceFrame();
    CHECK(near(state.distanceFraction(), 2, 0.001f));
    letGo(790);
    CHECK(*refreshes == 1 && near(state.distanceFraction(), 1));
    // Refreshing: a pull doesn't move the state (nor does letting go), scrolls go by to the list.
    slowDrag(rule, {200, 100}, {200, 300});
    rule.waitForIdle();
    CHECK(near(state.distanceFraction(), 1, 0.001f) && *refreshes == 1);
    slowDrag(rule, {200, 600}, {200, 100});
    rule.waitForIdle();
    CHECK(list.firstVisibleItemIndex() > 5 && near(state.distanceFraction(), 1, 0.001f));
    list.scrollToItem(0);
    refreshing.set(false);
    rule.waitForIdle();
    CHECK(near(state.distanceFraction(), 0));
    // Turned off: a pull does nothing.
    enabled.set(false);
    rule.waitForIdle();
    pullTo(500);
    CHECK(near(state.distanceFraction(), 0));
    letGo(500);
    CHECK(*refreshes == 1 && near(state.distanceFraction(), 0));
}

TEST(pull_to_refresh_ignores_pulls_while_its_state_animates) {
    PullToRefreshState state;
    KompozTestRule rule([&] {
        Box(Modifier().fillMaxSize().pullToRefresh(false, state, [] {}), [=] {
            LazyColumn(Modifier().fillMaxSize(), [] {
                items(50, [](int i) { Text("Satır " + std::to_string(i), Modifier().height(50)); });
            });
        });
    }, {400, 800});
    KompozHost& h = rule.host();
    slowDrag(rule, {200, 100}, {200, 200});  // 45 dp out, then going back in
    float before = state.distanceFraction();
    CHECK(before > 0.3f && state.isAnimating());
    h.pointerDown({200, 100});
    for (int i = 1; i <= 4; ++i) {  // pulled again while it goes in: it keeps going in
        rule.advanceFrame();
        h.pointerMove({200, 100 + 30.f * float(i)});
        CHECK(state.distanceFraction() < before);
        before = state.distanceFraction();
    }
    h.pointerUp({200, 220});
    rule.waitForIdle();
    CHECK(near(state.distanceFraction(), 0));
}

TEST(pull_to_refresh_lets_an_animation_the_app_starts_win_over_the_finger) {
    PullToRefreshState state;
    LazyListState list;
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] {
        scope = rememberCoroutineScope();
        Box(Modifier().fillMaxSize().pullToRefresh(false, state, [] {}), [=, &list, &state] {
            LazyColumn(Modifier().fillMaxSize(), kompoz::state = list, [] {
                items(50, [](int i) { Text("Satır " + std::to_string(i), Modifier().height(50)); });
            });
        });
    }, {400, 800});
    KompozHost& h = rule.host();
    h.pointerDown({200, 100});
    for (int i = 1; i <= 20; ++i) {
        rule.advanceFrame();
        h.pointerMove({200, 100 + 10.f * float(i)});
    }
    scope->launch([state]() -> Task { co_await state.animateToHidden(); });
    for (int i = 1; i <= 5; ++i) {  // back up 50 while it goes: the list scrolls, the pull stays out of it
        rule.advanceFrame();
        h.pointerMove({200, 300 - 10.f * float(i)});
    }
    float scrolled = float(list.firstVisibleItemIndex()) * 50 + list.firstVisibleItemScrollOffset();
    CHECK(state.isAnimating() && scrolled > 40);
    h.pointerUp({200, 250});
    rule.waitForIdle();
}

TEST(pull_to_refresh_keeps_a_fling_down_from_the_list) {
    PullToRefreshState state;
    KompozTestRule rule([&] {
        Box(Modifier().fillMaxSize().pullToRefresh(false, state, [] {}), [=] {
            LazyColumn(Modifier().fillMaxSize().testTag("list"), [] {
                items(50, [](int i) { Text("Satır " + std::to_string(i), Modifier().height(50)); });
            });
        });
    }, {400, 800});
    KompozHost& h = rule.host();
    LayoutNode* list = rule.onNodeWithTag("list").node();
    h.pointerDown({200, 100});
    for (int i = 1; i <= 10; ++i) {
        rule.advanceFrame();
        h.pointerMove({200, 100 + 20.f * float(i)});
    }
    h.pointerUp({200, 300});  // still moving down: the pull takes the fling, the list doesn't bounce at its top
    float most = 0;
    for (int i = 0; i < 30; ++i) {
        rule.advanceFrame();
        most = std::max(most, std::abs(stretchOf(list, 1)) + std::abs(stretchOf(list, 0)));
    }
    CHECK(most == 0);
    rule.waitForIdle();
    CHECK(near(state.distanceFraction(), 0));
}

TEST(pull_to_refresh_box_can_be_turned_off) {
    PullToRefreshState state;
    auto refreshes = std::make_shared<int>(0);
    KompozTestRule rule([&] {
        PullToRefreshBox(false, [refreshes] { ++*refreshes; }, Modifier().fillMaxSize(), arg::state = state, arg::enabled = false, [&] {
            LazyColumn(Modifier().fillMaxSize(), [] {
                items(50, [](int i) { Text("Satır " + std::to_string(i), Modifier().height(50)); });
            });
        });
    }, {400, 800});
    slowDrag(rule, {200, 100}, {200, 300});
    CHECK(near(state.distanceFraction(), 0));
    slowDrag(rule, {200, 100}, {200, 500});
    rule.waitForIdle();
    CHECK(*refreshes == 0 && near(state.distanceFraction(), 0));
}

TEST(pull_to_refresh_starts_where_is_refreshing_says) {
    auto shown = mutableStateOf(false);
    PullToRefreshState state;
    KompozTestRule rule([&] {
        if (shown.get()) Box(Modifier().fillMaxSize().pullToRefresh(true, state, [] {}), [] {});
    }, {400, 800});
    shown.set(true);
    rule.advanceFrame();
    CHECK(state.distanceFraction() == 1 && !state.isAnimating());  // put there, not animated
}

TEST(pull_to_refresh_indicator_comes_out_from_under_the_top_edge) {
    auto refreshing = mutableStateOf(false);
    PullToRefreshState state;
    KompozTestRule rule([&] {
        Box(Modifier().fillMaxSize().padding(0, 50, 0, 0), [=, &state] {
            PullToRefreshDefaults::Indicator(state, refreshing.get(), Modifier().align(Alignment::TopCenter));
        });
    }, {400, 800});
    auto draw = [&] {
        auto canvas = std::make_shared<testing::RecordingCanvas>();
        rule.host().draw(*canvas);
        return canvas;
    };
    const ColorScheme& cs = colorScheme();
    auto sameColor = [](Color a, Color b) { return near(a.red(), b.red(), 0.003f) && near(a.green(), b.green(), 0.003f) && near(a.blue(), b.blue(), 0.003f) && near(a.alpha(), b.alpha(), 0.003f); };
    // Hidden: no shadow (only the circle's own color), no arc.
    auto hidden = draw();
    CHECK(hidden->arcs.empty() && hidden->paths.empty() && !hidden->rectColors.empty());
    for (Color c : hidden->rectColors) CHECK(sameColor(c, cs.surfaceContainerHigh));
    // A quarter of the way: 20 dp of 80 out (the circle 40 dp tall moves up by 20), clipped at the
    // edge it rests under, and its arc not yet started (the first 40% shows nothing).
    state.snapTo(0.25f);
    rule.waitForIdle();
    auto quarter = draw();
    bool layer = false;
    for (const Matrix& m : quarter->transforms) layer |= near(placedOf(m).moved.y, 20 - 40, 0.01f);
    bool clipped = false;
    for (const Rect& c : quarter->clips) clipped |= near(c.y, 50) && c.x < -1000 && c.right() > 1000;
    CHECK(layer && clipped && quarter->arcs.empty());
    CHECK(rule.onNodeWithContentDescription("Pull to refresh").exists());
    // Halfway past that, 70% of the way: an arc of (0.7 - 0.4) * 5/3 * 0.8 of a turn, faint, with
    // its arrowhead, in onSurfaceVariant.
    state.snapTo(0.7f);
    rule.waitForIdle();
    auto pulled = draw();
    CHECK(pulled->arcs.size() == 1 && pulled->paths.size() == 1);
    if (pulled->arcs.size() == 1) {
        const testing::RecordingCanvas::Arc& a = pulled->arcs[0];
        CHECK(near(a.sweep, 0.4f * 360, 0.1f) && near(a.strokeWidth, 2.5f) && near(a.oval.width, 13.5f, 0.01f));
        CHECK(sameColor(a.color, cs.onSurfaceVariant.copy(0.3f)));
        // Its start turns with the pull: (-0.25 + 0.4 * 0.5) / 2 of a turn.
        CHECK(near(a.start, -0.025f * 360, 0.01f));
    }
    // Past the threshold it shows in full.
    state.snapTo(1.2f);
    rule.waitForIdle();
    auto past = draw();
    CHECK(past->arcs.size() == 1 && sameColor(past->arcs[0].color, cs.onSurfaceVariant));
    // The whole arc (0.8 of a turn), turned on by the overshoot: (-0.25 + 0.4 + (0.2 - 0.2² / 4)) / 2.
    if (past->arcs.size() == 1) CHECK(near(past->arcs[0].sweep, 288, 0.1f) && near(past->arcs[0].start, 0.17f * 360, 0.1f));
    // Refreshing: a spinner in its place, at the threshold.
    refreshing.set(true);
    state.snapTo(1);
    rule.advanceTimeBy(1000);
    auto spinning = draw();
    CHECK(spinning->arcs.size() == 1 && spinning->paths.empty() && near(spinning->arcs[0].strokeWidth, 2.5f));
    CHECK(rule.onNodeWithContentDescription("Refreshing").exists());
}


// ---- Sticky headers -------------------------------------------------------------------------

TEST(sticky_headers_stay_at_the_top_until_the_next_one_pushes) {
    LazyListState list;
    auto taps = std::make_shared<std::vector<int>>();
    KompozTestRule rule([&] {
        LazyColumn(Modifier().fillMaxWidth().height(400), state = list, [taps] {
            for (int section = 0; section < 6; ++section) {  // 40 + 10 * 50 = 540 dp each
                stickyHeader(section, [section, taps] {
                    Text("Bölüm " + std::to_string(section),
                         Modifier().fillMaxWidth().height(40).clickable([section, taps] { taps->push_back(section); })
                             .testTag("h" + std::to_string(section)));
                });
                items(10, [section](int i) { Text(std::format("{}.{}", section, i), Modifier().height(50)); });
            }
        });
    }, {400, 800});
    auto top = [&](int header) { return rule.onNodeWithTag("h" + std::to_string(header)).bounds().y; };
    CHECK(near(top(0), 0));
    list.scrollToItem(3);  // inside section 0: its header stays
    rule.waitForIdle();
    CHECK(near(top(0), 0));
    list.scrollBy(380);  // section 1's header comes to 20 dp: it pushes section 0's up
    rule.waitForIdle();
    CHECK(near(top(1), 20) && near(top(0), -20));
    list.scrollBy(30);  // past the top: section 1's header takes over
    rule.waitForIdle();
    CHECK(near(top(1), 0));
    list.scrollToItem(4 * 11 + 8);  // deep in section 4: its header is composed although far above
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("h4").exists() && near(top(4), 0));
    tap(rule, {200, 20});  // the pinned header is on top of the items under it
    CHECK((*taps == std::vector<int>{4}));
}


// ---- Search bar -----------------------------------------------------------------------------

TEST(search_bar_expands_searches_and_closes) {
    auto query = mutableStateOf(std::string());
    auto expanded = mutableStateOf(false);
    auto searched = std::make_shared<std::vector<std::string>>();
    const std::vector<std::string> cities = {"Ankara", "Antalya", "Bursa", "İstanbul", "İzmir"};
    KompozTestRule rule([&] {
        Column([=, &cities] {
            SearchBar(
                [&] {
                    SearchBarDefaults::InputField({.query = query.get(),
                                                   .onQueryChange = [&](std::string v) { query.set(std::move(v)); },
                                                   .onSearch = [&](std::string q) { searched->push_back(q); expanded.set(false); },
                                                   .expanded = expanded.get(),
                                                   .onExpandedChange = [&](bool v) { expanded.set(v); },
                                                   .placeholder = "Şehir ara"});
                },
                expanded.get(), [&](bool v) { expanded.set(v); }, Modifier().fillMaxWidth().testTag("bar"), [&] {
                    for (const std::string& city : cities)
                        if (city.starts_with(query.get()))
                            Text(city, Modifier().fillMaxWidth().height(48).clickable([&, city] {
                                query.set(city);
                                expanded.set(false);
                            }));
                });
            Text("Sayfa", Modifier().testTag("page"));
        });
    }, {400, 800});
    CHECK(rule.onNodeWithContentDescription("Şehir ara").exists() && !rule.onNodeWithText("Ankara").exists());
    rule.onNodeWithContentDescription("Şehir ara").performClick();  // expands: suggestions over the page, field focused
    rule.waitForIdle();
    CHECK(expanded.peek() && rule.onNodeWithText("Bursa").exists() && rule.host().overlayCount() == 1);
    CHECK(rule.host().focusedNode() && rule.host().focusedNode()->modifier.find<FocusableElement>());
    rule.host().textInput("An");
    rule.waitForIdle();
    CHECK(query.peek() == "An" && rule.onNodeWithText("Antalya").exists() && !rule.onNodeWithText("Bursa").exists());
    rule.host().imeAction(ImeAction::Search);  // the keyboard's search key
    rule.waitForIdle();
    CHECK((*searched == std::vector<std::string>{"An"}) && !expanded.peek() && rule.host().overlayCount() == 0);
    CHECK(rule.onNodeWithContentDescription("An").exists());  // collapsed, showing the query
    rule.onNodeWithContentDescription("An").performClick();
    rule.waitForIdle();
    rule.onNodeWithText("Antalya").performClick();  // a suggestion fills the query and closes
    rule.waitForIdle();
    CHECK(query.peek() == "Antalya" && !expanded.peek());
    rule.onNodeWithContentDescription("Antalya").performClick();
    rule.waitForIdle();
    CHECK(expanded.peek());
    rule.host().keyDown(Key::Escape);  // back closes it
    rule.waitForIdle();
    CHECK(!expanded.peek() && rule.host().overlayCount() == 0);
}

TEST(multi_line_field_paragraphs_go_their_own_way) {
    auto value = mutableStateOf(std::string("abc\nאבג!"));  // the "!" ends the Hebrew paragraph: on its left
    TextEditState ime;
    KompozTestRule rule([&] {
        BasicTextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().width(200).testTag("alan"));
    }, {400, 800});
    rule.host().setCallbacks({.textInputChanged = [&](const TextEditState& s) { ime = s; }});
    Rect field = rule.onNodeWithTag("alan").bounds();
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::map<std::string, std::pair<float, bool>> at;
    for (size_t i = 0; i < canvas.texts.size(); ++i) at[canvas.texts[i]] = {canvas.baselines[i].x - field.x, canvas.rtl[i]};
    // The Latin paragraph from the left, the Hebrew one from the right, right to left.
    CHECK(at.count("abc") && at["abc"].first < 2 && !at["abc"].second);
    CHECK(at.count("אבג!") && at["אבג!"].first > 150 && at["אבג!"].second);
    // A tap at the right end of the Hebrew line puts the caret before its first letter (not after
    // the "!", as a left-to-right paragraph would have it).
    rule.host().pointerDown({field.right() - 3, field.y + 36});
    rule.host().pointerUp({field.right() - 3, field.y + 36});
    rule.waitForIdle();
    CHECK(ime.selectionStart == 4 && ime.selectionEnd == 4);
}

TEST(basic_text_field_is_just_the_text) {
    auto value = mutableStateOf(std::string());
    KompozTestRule rule([&] {
        BasicTextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().width(200).testTag("f"),
                       singleLine = true, placeholder = "yaz");
    });
    CHECK(near(rule.onNodeWithTag("f").bounds().height, 24));  // one line of bodyLarge, no padding
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.rects.empty() && (canvas.texts == std::vector<std::string>{"yaz"}));  // no container, the placeholder
    rule.onNodeWithTag("f").performClick();
    rule.host().textInput("merhaba");
    rule.waitForIdle();
    CHECK(value.peek() == "merhaba");
}


TEST(docked_search_bar_opens_in_place) {
    auto query = mutableStateOf(std::string());
    auto expanded = mutableStateOf(false);
    const std::vector<std::string> cities = {"Ankara", "Antalya", "Bursa", "İstanbul", "İzmir"};
    KompozTestRule rule([&] {
        Column(Modifier().padding(20), [=, &cities] {
            Text("Üstte", Modifier().height(100));
            DockedSearchBar(
                [&] {
                    SearchBarDefaults::InputField({.query = query.get(),
                                                   .onQueryChange = [&](std::string v) { query.set(std::move(v)); },
                                                   .expanded = expanded.get(),
                                                   .onExpandedChange = [&](bool v) { expanded.set(v); },
                                                   .placeholder = "Şehir ara"});
                },
                expanded.get(), [&](bool v) { expanded.set(v); }, Modifier().fillMaxWidth().testTag("bar"), [&] {
                    for (const std::string& city : cities)
                        if (city.starts_with(query.get()))
                            Text(city, Modifier().fillMaxWidth().height(48).clickable([&, city] {
                                query.set(city);
                                expanded.set(false);
                            }));
                });
            Text("Sayfa", Modifier().testTag("page"));
        });
    }, {400, 800});
    Rect bar = rule.onNodeWithTag("bar").bounds();
    float pageY = rule.onNodeWithTag("page").bounds().y;
    CHECK(!rule.onNodeWithText("Ankara").exists() && rule.host().overlayCount() == 0);
    rule.onNodeWithContentDescription("Şehir ara").performClick();
    rule.waitForIdle();
    CHECK(expanded.peek() && rule.host().overlayCount() == 1 && rule.host().focusedNode());
    // Under the field, at the bar's width, over the page (which stays put).
    Rect ankara = rule.onNodeWithText("Ankara").bounds();
    CHECK(near(ankara.x, bar.x) && near(ankara.width, bar.width) && ankara.y >= bar.bottom() && ankara.y < bar.bottom() + 8);
    CHECK(near(rule.onNodeWithTag("page").bounds().y, pageY));
    rule.host().textInput("An");
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Antalya").exists() && !rule.onNodeWithText("Bursa").exists());
    rule.onNodeWithText("Antalya").performClick();
    CHECK(query.peek() == "Antalya" && !expanded.peek() && rule.host().overlayCount() == 0);
    rule.onNodeWithContentDescription("Antalya").performClick();  // open again, then tap outside
    rule.waitForIdle();
    CHECK(expanded.peek());
    rule.host().pointerDown({200, 790});
    rule.host().pointerUp({200, 790});
    rule.waitForIdle();
    CHECK(!expanded.peek() && rule.host().overlayCount() == 0);
}

TEST(tooltip_box_goes_on_the_side_its_position_says) {
    auto side = mutableStateOf(TooltipAnchorPosition::Above);
    auto rtl = mutableStateOf(false);
    auto anchorX = mutableStateOf(300.f);
    auto spacing = mutableStateOf(4.f);
    std::optional<TooltipState> state;
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [&] {
            Box(Modifier().fillMaxSize(), [=, &state] {
                Box(Modifier().offset(anchorX.get(), 300), [=, &state] {  // from the start edge
                    auto s = rememberTooltipState(true, true);
                    state = s;
                    TooltipBox(TooltipDefaults::rememberTooltipPositionProvider(side.get(), spacing.get()),
                               [] {  // three lines tall
                                   PlainTooltip([] { Text("Bu ipucu üç satıra yayılacak kadar uzun bir açıklama"); }, Modifier().testTag("ipucu"),
                                                TooltipDefaults::caretSize);
                               },
                               s, Modifier(),
                               [] { Box(Modifier().size(48).testTag("çapa")); });
                });
            });
        });
    }, {800, 800});
    auto at = [&](TooltipAnchorPosition p) {
        side.set(p);
        rule.waitForIdle();
        return std::pair{rule.onNodeWithTag("ipucu").bounds(), rule.onNodeWithTag("çapa").bounds()};
    };
    auto caret = [&] {  // the caret's bounds, as drawn
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        return canvas.paths.empty() ? Rect{} : canvas.paths.back();
    };
    // 4 dp off and a caret's 8 more; centered on the anchor across.
    auto [above, a] = at(TooltipAnchorPosition::Above);
    CHECK(near(above.bottom(), a.y - 12) && near(above.center().x, a.center().x) && near(caret().y, above.bottom() - 0.5f, 1));
    auto [below, b] = at(TooltipAnchorPosition::Below);
    CHECK(near(below.y, b.bottom() + 12) && near(below.center().x, b.center().x) && near(caret().bottom(), below.y + 0.5f, 1));
    auto [left, l] = at(TooltipAnchorPosition::Left);
    Rect c = caret();
    CHECK(near(left.right(), l.x - 12) && near(left.center().y, l.center().y) && near(c.x, left.right() - 0.5f, 1) && near(c.right(), left.right() + 8, 1));
    CHECK(left.height >= 40 && near(c.center().y, left.center().y, 1));  // the caret at the anchor's middle (two lines: not the top end)
    auto [right, r] = at(TooltipAnchorPosition::Right);
    c = caret();
    CHECK(near(right.x, r.right() + 12) && near(right.center().y, r.center().y) && near(c.right(), right.x + 0.5f, 1) && near(c.x, right.x - 8, 1));
    // Start and End as the layout goes.
    CHECK(near(at(TooltipAnchorPosition::Start).first.right(), l.x - 12) && near(at(TooltipAnchorPosition::End).first.x, r.right() + 12));
    rtl.set(true);  // (the anchor now 300 dp from the right)
    auto [start, s1] = at(TooltipAnchorPosition::Start);
    auto [end, e1] = at(TooltipAnchorPosition::End);
    CHECK(near(start.x, s1.right() + 12) && near(end.right(), e1.x - 12) && near(s1.right(), 800 - 300));
    rtl.set(false);
    // No room on its side: the other one.
    anchorX.set(8);
    auto [flipped, f] = at(TooltipAnchorPosition::Left);
    CHECK(near(flipped.x, f.right() + 12));
    anchorX.set(792 - 48);
    auto [back, g] = at(TooltipAnchorPosition::Right);
    CHECK(near(back.right(), g.x - 12));
    // Farther off, as asked.
    anchorX.set(300);
    spacing.set(10);
    auto [far, h] = at(TooltipAnchorPosition::Above);
    CHECK(near(far.bottom(), h.y - 18));
}

TEST(tooltip_box_shows_on_long_press_and_hover) {
    int clicks = 0;
    std::optional<TooltipState> state;
    KompozTestRule rule([&] {
        Row(Modifier().padding(150, 300, 0, 0), [=, &clicks, &state] {
            auto s = rememberTooltipState();
            state = s;
            TooltipBox([] { PlainTooltip([] { Text("Favorilere ekle"); }); }, s, Modifier(), [&] {
                IconButton([&] { ++clicks; }, [] { Icon(Icons::Filled::Favorite, "Favori"); });
            });
        });
    }, {400, 800});
    auto& host = rule.host();
    Rect anchor = rule.onNodeWithContentDescription("Favori").bounds();
    auto touch = [&](int holdMillis) {  // a finger: it doesn't hover
        host.pointerDown(anchor.center());
        rule.advanceTimeBy(holdMillis);
        host.pointerUp(anchor.center());
        host.pointerExit();
        rule.advanceFrame();
    };
    touch(100);  // a tap still clicks
    rule.advanceTimeBy(1000);
    CHECK(clicks == 1 && !state->isVisible());
    // A long press shows it above the anchor, centered, and doesn't click.
    touch(500);
    CHECK(state->isVisible() && host.overlayCount() == 1 && clicks == 1);
    Rect tip = rule.onNodeWithText("Favorilere ekle").bounds();
    CHECK(tip.bottom() < anchor.y && std::abs(tip.center().x - anchor.center().x) < 2);
    rule.advanceTimeBy(1600);  // goes away by itself
    CHECK(!state->isVisible() && host.overlayCount() == 0);
    // A mouse resting on it shows it while it stays; leaving hides it.
    host.pointerMove(anchor.center());
    rule.advanceTimeBy(300);
    CHECK(!state->isVisible());
    rule.advanceTimeBy(300);
    CHECK(state->isVisible());
    rule.advanceTimeBy(2000);
    CHECK(state->isVisible());
    host.pointerMove({20, 20});
    rule.advanceFrame();
    CHECK(!state->isVisible());
}

const KompozitionLocal<int> LocalTestNumber{0};

void LocalNumberReader(int i, std::vector<int>* counts, CallSite site = CallSite::current()) {
    kompozable(site, i, counts, [=] {
        (void)LocalTestNumber.current();
        ++(*counts)[size_t(i)];
    });
}

// A local's readers are its provider's: one that gives another value recomposes those that read it
// from it, not those under a provider of their own; readers going in numbers leave the rest as
// they were (their places closed up).
TEST(kompozition_local_readers_are_their_providers) {
    auto outer = mutableStateOf(1), readers = mutableStateOf(40);
    std::vector<int> counts(41, 0);
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalTestNumber.provides(outer.get())}, [&] {
            for (int i = 0; i < readers.get(); ++i) key(i, [&, i] { LocalNumberReader(i, &counts); });
            KompozitionLocalProvider({LocalTestNumber.provides(7)}, [&] { LocalNumberReader(40, &counts); });  // its own
        });
    });
    auto ran = [&](int from, int to) {  // each of these readers ran once since, the rest not
        bool all = true;
        for (int i = 0; i <= 40; ++i) all = all && counts[size_t(i)] == (i >= from && i < to ? 1 : 0);
        std::fill(counts.begin(), counts.end(), 0);
        return all;
    };
    std::fill(counts.begin(), counts.end(), 0);
    outer.set(2);
    rule.waitForIdle();
    CHECK(ran(0, 40));  // not the one under its own provider
    readers.set(8);  // most of them go
    rule.waitForIdle();
    std::fill(counts.begin(), counts.end(), 0);
    outer.set(3);
    rule.waitForIdle();
    CHECK(ran(0, 8));
    readers.set(30);  // and come back
    rule.waitForIdle();
    std::fill(counts.begin(), counts.end(), 0);
    outer.set(4);
    rule.waitForIdle();
    CHECK(ran(0, 30));
}

// A list scrolled moves what is in it without measuring it: the places inside are worked out where
// they are asked for (a popup's anchor, a hit) and written down where they are drawn, also out of
// the tree's order (the shared transition overlay's).
TEST(a_scrolled_lists_places_are_worked_out_where_they_are_asked_for) {
    ScrollState scroll;
    Color yellow = Color::hex(0xffff00);
    KompozTestRule rule([&] {
        SharedTransitionLayout(Modifier().fillMaxSize(), [&](const SharedTransitionScope& shared) {
            Column(Modifier().fillMaxSize().verticalScroll(scroll), [=, &yellow] {
                Box(Modifier().height(100));
                Box(Modifier().padding(10), [=, &yellow] {  // (nested: what is in it is placed from it)
                    Box(Modifier().size(20).renderInSharedTransitionScopeOverlay(shared, [] { return true; }).background(yellow).testTag("üstte"));
                });
                Box(Modifier().padding(5).size(30).testTag("çapa"), [=] {
                    Popup({.position = [](const Rect& anchor, Size, Size) { return Offset{anchor.right(), anchor.y}; }, .focusable = false},
                          [] { Box(Modifier().size(10).testTag("açılır")); });
                });
                Box(Modifier().height(2000));
            });
        });
    }, {400, 800});
    auto check = [&](float scrolled) {
        Rect box = rule.onNodeWithTag("üstte").bounds(), anchor = rule.onNodeWithTag("çapa").bounds(), popup = rule.onNodeWithTag("açılır").bounds();
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        auto drawn = std::find(canvas.rectColors.begin(), canvas.rectColors.end(), yellow);
        Rect at = drawn == canvas.rectColors.end() ? Rect{} : canvas.rects[size_t(drawn - canvas.rectColors.begin())];
        return near(box.y, 110 - scrolled) && near(anchor.y, 140 - scrolled) && near(popup.x, anchor.right()) && near(popup.y, anchor.y) &&
               near(at.y, box.y) && near(at.x, box.x);
    };
    CHECK(check(0));
    for (float to : {37.f, 12.f, 80.f}) {  // (whole px: places are)
        scroll.scrollTo(to);
        rule.waitForIdle();
        CHECK(check(to));
    }
}

// A kept node records what its images hold now: one drawn into since is a change to draw again.
TEST(kept_nodes_draw_what_their_images_hold_now) {
    ImageBitmap bitmap = ImageBitmap::fromPixels(4, 4, std::vector<uint8_t>(64, 255));
    KompozTestRule rule([&] { Image(bitmap, "", Modifier().size(40)); });
    int before = detail::keepCheckMismatches();
    uint64_t version = bitmap.version();
    detail::bitmaps::store(bitmap, std::vector<uint8_t>(64, 128), true);  // drawn into (a Canvas(ImageBitmap)'s)
    rule.advanceFrame();
    CHECK(bitmap.version() != version && detail::keepCheckMismatches() == before);
}

// An item of a scrolled list dragged away is drawn under the finger from where it is, though
// nothing in the list was drawn again since it scrolled.
TEST(a_dragged_item_of_a_scrolled_list_is_drawn_from_where_it_is) {
    ScrollState scroll;
    Color green = Color::hex(0x00a000);
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize().verticalScroll(scroll), [=, &green] {
            Box(Modifier().height(200));
            Box(Modifier().padding(2), [=, &green] {  // (nested twice: placed from what is placed from what scrolls)
                Box(Modifier().padding(2), [=, &green] {
                    Box(Modifier().size(80, 40).background(green).dragAndDropSource([](Offset) -> std::optional<DragAndDropTransferData> {
                        return DragAndDropTransferData{.text = "elma"};
                    }));
                });
            });
            Box(Modifier().height(2000));
        });
    }, {400, 800});
    int before = detail::keepCheckMismatches();
    scroll.scrollTo(50);
    rule.waitForIdle();
    rule.host().pointerDown({40, 174});  // (204 - 50 + 20)
    rule.advanceTimeBy(500);
    for (int i = 1; i <= 8; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({40 + 25.f * float(i), 174 + 25.f * float(i)});
    }
    scroll.scrollTo(80);  // and the list scrolls under it meanwhile (in code)
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(detail::keepCheckMismatches() == before);
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    int at = 0;  // the item where it is and its faded copy (the layer moves it under the finger)
    for (size_t i = 0; i < canvas.rects.size(); ++i)
        if (canvas.rectColors[i] == green) at += near(canvas.rects[i].y, 124) && near(canvas.rects[i].x, 4);
    CHECK(at == 2);
    rule.host().pointerUp({240, 374});
    rule.waitForIdle();
}

// Frame times on the display's beat (Choreographer's): whole periods after the last, the nearest
// to now, never going back.
// Image assets: decoded once wherever they are used and however often their screen comes back,
// as Android's resources; the least recently used go past the host's budget.
TEST(image_assets_are_decoded_once_wherever_they_are_used) {
    auto shown = mutableStateOf(0);  // 0 nothing, 1 a and b twice, 2 two large ones, 3 a again
    std::vector<std::string> decoded;
    KompozTestRule rule([&] {
        if (shown.get() == 1) {
            ImageBitmap first = imageResource("a.png"), second = imageResource("a.png");
            Image(first, "a");
            Image(second, "a again");
            Image(imageResource("b.png"), "b");
            CHECK(first.id() == second.id());
        }
        if (shown.get() == 2) {
            Image(imageResource("c.png"), "c");
            Image(imageResource("d.png"), "d");
        }
        if (shown.get() == 3) Image(imageResource("a.png"), "a");
    });
    rule.host().setCallbacks({.loadImage = [&](std::string_view path) {
        decoded.emplace_back(path);
        int side = path == "c.png" || path == "d.png" ? 2048 : 8;  // 16 MB each: past the budget with the others
        return ImageBitmap::fromPixels(side, side, std::vector<uint8_t>(size_t(side) * size_t(side) * 4, 255));
    }});
    shown.set(1);
    rule.waitForIdle();
    CHECK((decoded == std::vector<std::string>{"a.png", "b.png"}));
    shown.set(0);  // the screen goes and comes back: nothing decoded again
    rule.waitForIdle();
    shown.set(1);
    rule.waitForIdle();
    CHECK(decoded.size() == 2);
    shown.set(2);  // 32 MB more: a, used least recently, goes
    rule.waitForIdle();
    shown.set(3);
    rule.waitForIdle();
    CHECK((decoded == std::vector<std::string>{"a.png", "b.png", "c.png", "d.png", "a.png"}));
}

TEST(frame_times_fall_on_the_displays_beat) {
    CHECK(detail::frameTimeOnBeat(-1, 1000, 100) == 1000);  // the first: now
    CHECK(detail::frameTimeOnBeat(1000, 1090, 100) == 1100);  // started a little early in its period
    CHECK(detail::frameTimeOnBeat(1100, 1149, 100) == 1100);  // within half a period: the same frame time
    CHECK(detail::frameTimeOnBeat(1100, 1240, 100) == 1200);  // late in its period
    CHECK(detail::frameTimeOnBeat(1200, 1460, 100) == 1500);  // two refreshes missed: three periods on
    CHECK(detail::frameTimeOnBeat(1500, 1300, 100) == 1500);  // (a clock behind it: never back)
    CHECK(detail::frameTimeOnBeat(1500, 1600, 0) == 1600);   // no period known: now
}

TEST(a_lifted_finger_hovers_nothing) {
    // A platform that doesn't say the finger left (no pointerExit after it): what it lifted over
    // isn't hovered, however many frames are drawn after (and none of them hit tests for hover).
    std::optional<TooltipState> state;
    KompozTestRule rule([&] {
        Row(Modifier().padding(150, 300, 0, 0), [=, &state] {
            auto s = rememberTooltipState();
            state = s;
            TooltipBox([] { PlainTooltip([] { Text("Favorilere ekle"); }); }, s, Modifier(), [&] {
                IconButton([] {}, [] { Icon(Icons::Filled::Favorite, "Favori"); });
            });
        });
    }, {400, 800});
    auto& host = rule.host();
    Rect anchor = rule.onNodeWithContentDescription("Favori").bounds();
    host.pointerMove(anchor.center());  // a mouse rests on it: it is the hovered clickable
    rule.advanceFrame();
    LayoutNode* button = rule.onNodeWithContentDescription("Favori").node();
    while (button && !button->modifier.find<ClickableElement>()) button = button->parent;
    CHECK(button && button->hovered);
    host.pointerDown(anchor.center());  // then a finger taps it
    rule.advanceTimeBy(100);
    host.pointerUp(anchor.center());
    rule.advanceFrame();
    CHECK(!button->hovered);
    rule.advanceTimeBy(1500);  // the ripple drawn all along
    CHECK(!state->isVisible() && !button->hovered);
}

TEST(rich_tooltip_stays_until_a_tap_outside) {
    std::optional<TooltipState> state;
    KompozTestRule rule([&] {
        Column(Modifier().padding(0, 20, 0, 0), [=, &state] {  // no room above: it opens below
            auto s = rememberTooltipState(false, true);
            state = s;
            TooltipBox(
                [s] {
                    RichTooltip({.title = [] { Text("Yedekleme"); },
                                 .text = [] { Text("Fotoğraflar her gece yedeklenir."); },
                                 .action = [s] { TextButton([s] { s.dismiss(); }, [] { Text("Anladım"); }); }});
                },
                s, Modifier(), [] { Icon(Icons::Filled::Info, "Bilgi"); });
        });
    }, {400, 800});
    Rect anchor = rule.onNodeWithContentDescription("Bilgi").bounds();
    rule.host().pointerDown(anchor.center());
    rule.advanceTimeBy(500);
    rule.host().pointerUp(anchor.center());
    rule.advanceTimeBy(3000);
    CHECK(state->isVisible() && rule.onNodeWithText("Yedekleme").bounds().y > anchor.bottom());
    rule.onNodeWithText("Anladım").performClick();
    CHECK(!state->isVisible());
    state->show();
    rule.waitForIdle();
    rule.host().pointerDown({380, 780});  // outside
    rule.host().pointerUp({380, 780});
    rule.waitForIdle();
    CHECK(!state->isVisible());
}

TEST(tooltips_as_compose_1_4) {
    std::optional<TooltipState> state;
    KompozTestRule rule([&] {
        Column(Modifier().padding(0, 300, 0, 0), [=, &state] {
            auto s = rememberTooltipState(false, true);
            state = s;
            TooltipBox(
                [s] {
                    RichTooltip({.title = [] { Text("Yedekleme"); }, .text = [] { Text("Her gece"); },
                                 .action = [s] { TextButton([s] { s.dismiss(); }, [] { Text("Anladım"); }); }},
                                Modifier().testTag("kart"));
                },
                s, Modifier(), [] { Icon(Icons::Filled::Info, "Bilgi"); });
        });
    }, {400, 800});
    // In: growing from 80% and fading in.
    state->show();
    rule.advanceFrame();
    rule.advanceFrame();
    rule.advanceFrame();
    testing::RecordingCanvas coming;
    rule.host().draw(coming);
    bool growing = std::ranges::any_of(coming.transforms, [](const Matrix& m) { return placedOf(m).scaleX > 0.8f && placedOf(m).scaleX < 0.99f; });
    bool fading = std::ranges::any_of(coming.layerAlphas, [](float a) { return a > 0.01f && a < 0.99f; });
    CHECK(growing && fading);
    rule.waitForIdle();
    // The title's baseline 28 dp down, the text's 24 under the title; 16 dp at the start.
    Rect card = rule.onNodeWithTag("kart").bounds();
    LayoutNode* title = rule.onNodeWithText("Yedekleme").node();
    LayoutNode* text = rule.onNodeWithText("Her gece").node();
    CHECK(near(title->bounds().y + title->alignmentLine(FirstBaseline), card.y + 28) && near(title->bounds().x, card.x + 16));
    CHECK(near(text->bounds().y + text->alignmentLine(FirstBaseline), title->bounds().bottom() + 24));
    // 3 dp up.
    testing::RecordingCanvas shown;
    rule.host().draw(shown);
    float up = 0;
    for (const auto& e : shown.elevationShadows)
        if (near(e.bounds.center().x, card.center().x, 2)) up = std::max(up, e.elevation());
    CHECK(near(up, 3, 1e-4f));
    // Out: still there while it fades, then gone.
    state->dismiss();
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(rule.onNodeWithTag("kart").exists());
    rule.waitForIdle();
    CHECK(!rule.onNodeWithTag("kart").exists());
}

TEST(basic_tooltip_box_shows_at_its_position_at_once) {
    std::optional<BasicTooltipState> first, second, quiet;
    KompozTestRule rule([&] {
        auto a = rememberBasicTooltipState();
        auto b = rememberBasicTooltipState();
        auto c = rememberBasicTooltipState();
        first = a, second = b, quiet = c;
        // Right of the anchor, its top lined up with it.
        TooltipPosition right = [](const Rect& anchor, Size, Size) { return Offset{anchor.right() + 10, anchor.y}; };
        Column(Modifier().padding(0, 100, 0, 0), [=] {
            BasicTooltipBox(right, [] { Box(Modifier().size(50, 20).testTag("ipucu1")); }, a, Modifier(), [] { Box(Modifier().size(40).testTag("çapa1")); });
            BasicTooltipBox(right, [] { Box(Modifier().size(50, 20).background(colors::Black).testTag("ipucu2")); }, b, Modifier(), [] { Box(Modifier().size(40).testTag("çapa2")); });
            BasicTooltipBox(right, [] { Box(Modifier().size(50, 20).testTag("ipucu3")); }, c, Modifier(), [] { Box(Modifier().size(40).testTag("çapa3")); },
                            true, false);
        });
    }, {400, 800});
    // A long press shows it where told, at once (no growing, no fading); persistent by default.
    Rect anchor = rule.onNodeWithTag("çapa1").bounds();
    rule.host().pointerDown(anchor.center());
    rule.advanceTimeBy(600);
    rule.host().pointerUp(anchor.center());
    rule.advanceFrame();
    CHECK(first->isVisible() && first->isPersistent());
    Rect tip = rule.onNodeWithTag("ipucu1").bounds();
    CHECK(near(tip.x, anchor.right() + 10) && near(tip.y, anchor.y));
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(std::ranges::none_of(canvas.layerAlphas, [](float a) { return a < 0.999f; }));
    rule.advanceTimeBy(3000);
    CHECK(first->isVisible());
    // One shows at a time: showing another dismisses it. It shows whole on its first frame.
    second->show();
    rule.advanceFrame();
    testing::RecordingCanvas at;
    rule.host().draw(at);
    Rect second2 = rule.onNodeWithTag("ipucu2").bounds();
    bool whole = false;
    for (size_t i = 0; i < at.rects.size(); ++i) whole |= sameRect(at.rects[i], second2) && at.rectColors[i] == colors::Black;
    CHECK(whole && std::ranges::none_of(at.layerAlphas, [](float a) { return a < 0.999f; }) &&
          std::ranges::none_of(at.layerTransforms, [](const LayerTransform& t) { return t.scaleX < 0.999f; }));
    rule.waitForIdle();
    CHECK(second->isVisible() && !first->isVisible() && !rule.onNodeWithTag("ipucu1").exists());
    second->dismiss();
    rule.waitForIdle();
    // Without user input a long press does nothing.
    Rect still = rule.onNodeWithTag("çapa3").bounds();
    rule.host().pointerDown(still.center());
    rule.advanceTimeBy(600);
    rule.host().pointerUp(still.center());
    rule.waitForIdle();
    CHECK(!quiet->isVisible());
}

TEST(tooltip_caret_points_at_the_anchor) {
    auto top = mutableStateOf(300.f), left = mutableStateOf(150.f), side = mutableStateOf(40.f);
    auto rich = mutableStateOf(false), withCaret = mutableStateOf(true);
    std::optional<TooltipState> state;
    Color inverse, container;
    KompozTestRule rule([&] {
        inverse = colorScheme().inverseSurface;
        container = colorScheme().surfaceContainer;
        Row(Modifier().padding(left.get(), top.get(), 0, 0), [=, &state] {
            auto s = rememberTooltipState(true, true);
            state = s;
            Size caret = withCaret.get() ? TooltipDefaults::caretSize : Size{};
            TooltipBox(
                [&] {
                    if (rich.get())
                        RichTooltip({.text = [] { Text("Fotoğraflar her gece yedeklenir."); }}, Modifier().testTag("tip"), caret);
                    else
                        PlainTooltip([] { Text("Favorilere ekle"); }, Modifier().testTag("tip"), caret);
                },
                s, Modifier(), [&] { Box(Modifier().size(side.get()).testTag("anchor")); });
        });
    }, {400, 800});
    state->show();
    rule.waitForIdle();
    auto drawn = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        return canvas;
    };
    auto caretOf = [&](const testing::RecordingCanvas& c, Color color) -> std::optional<Rect> {
        for (size_t i = 0; i < c.paths.size(); ++i)
            if (c.pathColors[i] == color && c.pathStrokes[i] == 0) return c.paths[i];
        return std::nullopt;
    };
    Rect anchor = rule.onNodeWithTag("anchor").bounds();
    // Above: 4 dp and the caret's height off the anchor, the caret under it pointing down at the
    // anchor's middle, 4 dp short of it.
    Rect tip = rule.onNodeWithTag("tip").bounds();
    CHECK(near(tip.bottom(), anchor.y - 12));
    auto c = caretOf(drawn(), inverse);
    CHECK(c && near(c->center().x, anchor.center().x) && near(c->width, 16) && near(c->bottom(), anchor.y - 4));
    CHECK(c && c->y < tip.bottom() && c->y > tip.bottom() - 1);  // a little into the tooltip: no seam
    // No room above: under the anchor, the caret on top pointing up.
    top.set(10);
    rule.waitForIdle();
    anchor = rule.onNodeWithTag("anchor").bounds();
    tip = rule.onNodeWithTag("tip").bounds();
    CHECK(near(tip.y, anchor.bottom() + 12));
    c = caretOf(drawn(), inverse);
    CHECK(c && near(c->center().x, anchor.center().x) && near(c->y, anchor.bottom() + 4) && c->bottom() > tip.y);
    // Near the window's edge the tooltip is pushed in; the caret still points at the anchor.
    left.set(0);
    rule.waitForIdle();
    anchor = rule.onNodeWithTag("anchor").bounds();
    tip = rule.onNodeWithTag("tip").bounds();
    c = caretOf(drawn(), inverse);
    CHECK(near(tip.x, 8) && tip.center().x > anchor.center().x + 10);
    CHECK(c && near(c->center().x, anchor.center().x));
    // An anchor closer in than that: the caret stays clear of the tooltip's rounded corner.
    side.set(8);
    rule.waitForIdle();
    c = caretOf(drawn(), inverse);
    CHECK(c && near(c->x, rule.onNodeWithTag("tip").bounds().x + 4));
    side.set(40);
    // A rich tooltip's caret has its color, and a shadow as the card's (of its outline): drawn
    // after the card's shadow and before its background, it covers the seams.
    rich.set(true);
    top.set(300);
    left.set(150);
    rule.waitForIdle();
    auto d = drawn();
    anchor = rule.onNodeWithTag("anchor").bounds();
    c = caretOf(d, container);
    CHECK(c && near(c->center().x, anchor.center().x) && near(c->bottom(), anchor.y - 4));
    int caretAt = -1, background = -1;
    std::vector<int> shadows;
    size_t nthRect = 0, nthPath = 0;
    for (int i = 0; i < int(d.order.size()); ++i) {
        char kind = d.order[size_t(i)];
        if (kind == 'e') shadows.push_back(i);
        if (kind != 'r' && kind != 'p') continue;
        Color color = kind == 'r' ? d.rectColors[nthRect++] : d.pathColors[nthPath++];
        if (kind == 'p' && color == container) caretAt = i;
        if (kind == 'r' && color == container && caretAt >= 0 && background < 0) background = i;
    }
    CHECK(shadows.size() == 2 && shadows[1] < caretAt && background > caretAt);  // the card's, the caret's
    if (d.elevationShadows.size() == 2) {
        const auto& caretShadow = d.elevationShadows[1];
        CHECK(caretShadow.outline.kind == Outline::Kind::Generic && near(caretShadow.elevation(), 3, 1e-4f) && c &&
              near(caretShadow.bounds.center().x, c->center().x, 0.6f));
    }
    // None asked for: no caret, 4 dp off.
    withCaret.set(false);
    rich.set(false);
    rule.waitForIdle();
    CHECK(!caretOf(drawn(), inverse));
    CHECK(near(rule.onNodeWithTag("tip").bounds().bottom(), anchor.y - 4));
}

TEST(exposed_dropdown_menu_picks_an_option) {
    auto open = mutableStateOf(false);
    auto choice = mutableStateOf(std::string("Ankara"));
    std::vector<std::string> cities;
    for (int i = 0; i < 30; ++i) cities.push_back("Şehir " + std::to_string(i));
    cities[1] = "Bursa";
    KompozTestRule rule([&] {
        Column(Modifier().padding(20), [=, &cities] {
            ExposedDropdownMenuBox(open.get(), [&](bool v) { open.set(v); }, Modifier().testTag("box"), [=, &cities] {
                TextField(choice.get(), [&](std::string v) { choice.set(std::move(v)); }, Modifier().fillMaxWidth(),
                          label = "Şehir", trailingIcon = [&] { ExposedDropdownMenuDefaults::TrailingIcon(open.get()); },
                          readOnly = true);
                ExposedDropdownMenu(open.get(), [&] { open.set(false); }, [=, &cities] {
                    for (const std::string& city : cities)
                        DropdownMenuItem([city] { Text(city); }, [&, city] {
                            choice.set(city);
                            open.set(false);
                        });
                });
            });
        });
    }, {400, 800});
    Rect box = rule.onNodeWithTag("box").bounds();
    rule.onNodeWithText("Ankara").performClick();  // the field
    CHECK(open.peek() && rule.host().overlayCount() == 1 && rule.onNodeWithContentDescription("Close").exists());  // the arrow turned
    // Under the field, at its width; it scrolls rather than run off the window.
    LayoutNode* item = rule.onNodeWithText("Bursa").node()->parent->parent;
    LayoutNode* menu = item->parent;
    CHECK(near(item->bounds().width, box.width) && near(item->bounds().x, box.x) && menu->bounds().y >= box.bottom() - 1);
    CHECK(menu->bounds().height <= 800 / 2 - 64 + 1);
    // Read-only: focused, but typing changes nothing.
    rule.host().textInput("x");
    rule.waitForIdle();
    CHECK(choice.peek() == "Ankara" && rule.host().focusedNode());
    rule.onNodeWithText("Bursa").performClick();  // the menu's item
    CHECK(choice.peek() == "Bursa" && !open.peek() && rule.host().overlayCount() == 0);
    rule.onNodeWithText("Bursa").performClick();  // now the field: opens...
    CHECK(open.peek());
    rule.onNodeWithText("Bursa").performClick();  // ...and closes (the field comes before the menu's item)
    CHECK(!open.peek() && rule.host().overlayCount() == 0 && choice.peek() == "Bursa");
}

TEST(exposed_dropdown_menu_filters_as_you_type) {
    auto open = mutableStateOf(false);
    auto query = mutableStateOf(std::string());
    const std::vector<std::string> cities = {"Adana", "Ankara", "Antalya", "Bursa", "İzmir"};
    KompozTestRule rule([&] {
        ExposedDropdownMenuBox(open.get(), [&](bool v) { open.set(v); }, Modifier().padding(20), [=, &cities] {
            TextField(query.get(), [&](std::string v) {
                query.set(std::move(v));
                open.set(true);  // typing shows the matches
            }, Modifier().fillMaxWidth().testTag("field"), label = "Şehir");
            ExposedDropdownMenu(open.get(), [&] { open.set(false); }, [=, &cities] {
                for (const std::string& city : cities)
                    if (city.starts_with(query.get())) DropdownMenuItem([city] { Text(city); }, [&, city] { query.set(city); open.set(false); });
            });
        });
    }, {400, 800});
    rule.onNodeWithTag("field").performTextInput("A");
    CHECK(open.peek() && rule.onNodeWithText("Adana").exists() && !rule.onNodeWithText("Bursa").exists());
    rule.host().textInput("n");  // the field keeps the keyboard while the menu is open
    rule.waitForIdle();
    CHECK(query.peek() == "An" && rule.onNodeWithText("Antalya").exists() && !rule.onNodeWithText("Adana").exists());
    rule.onNodeWithText("Antalya").performClick();
    CHECK(query.peek() == "Antalya" && !open.peek());
}

// As Compose writes it now: the field marked menuAnchor(PrimaryNotEditable) opens the menu, which hangs from the field
// (not the whole box) at its width; the field is a dropdown list to accessibility services. The keyboard on it: Down
// opens the menu and moves through its enabled items, Enter picks the one marked, Escape closes it.
TEST(exposed_dropdown_menu_anchor_and_its_keyboard) {
    auto open = mutableStateOf(false);
    auto choice = mutableStateOf(std::string("Ankara"));
    const std::vector<std::string> cities = {"Adana", "Ankara", "Bursa", "İzmir"};
    KompozTestRule rule([&] {
        ExposedDropdownMenuBox(open.get(), [&](bool v) { open.set(v); }, Modifier().padding(20).testTag("box"), [&] {
            Column([&] {
                Text("Nereye?", Modifier().height(40));  // (in the box, above the anchor)
                TextField(choice.get(), [](std::string) {}, Modifier().width(240).testTag("field")
                    .menuAnchor(ExposedDropdownMenuAnchorType::PrimaryNotEditable), label = "Şehir", readOnly = true);
            });
            ExposedDropdownMenu(open.get(), [&] { open.set(false); }, [&] {
                for (const std::string& city : cities)
                    DropdownMenuItem([city] { Text(city); }, [&, city] { choice.set(city); open.set(false); }, enabled = city != "Bursa");
            });
        });
    }, {400, 800});
    rule.onNodeWithText("Nereye?").performClick();  // the box but not its anchor: nothing
    CHECK(!open.peek());
    auto dropdownLists = [&](const char* state) {
        int n = 0;
        for (const SemanticsNode& s : rule.host().semanticsTree()) n += s.role == SemanticsRole::DropdownList && s.stateDescription == state;
        return n;
    };
    CHECK(dropdownLists("Collapsed") == 1);  // (open, the menu is all accessibility services see: it takes the input)
    Rect field = rule.onNodeWithTag("field").bounds();
    rule.onNodeWithTag("field").performClick();
    CHECK(open.peek() && rule.host().overlayCount() == 1);
    LayoutNode* item = rule.onNodeWithText("Adana").node()->parent->parent;
    LayoutNode* menu = item->parent;
    CHECK(near(item->bounds().width, field.width) && near(item->bounds().x, field.x) && menu->bounds().y >= field.bottom() - 1);
    rule.onNodeWithTag("field").performClick();  // the anchor closes it again (its press isn't the menu's outside one)
    CHECK(!open.peek());
    rule.waitForIdle();
    // The keyboard: Down opens it; Down, Down: Adana, Ankara; Down: İzmir (Bursa is disabled); Up: Ankara; Enter picks it.
    CHECK(rule.host().keyDown(Key::Down));
    rule.waitForIdle();
    CHECK(open.peek());
    for (int i = 0; i < 3; ++i) rule.host().keyDown(Key::Down);
    rule.waitForIdle();
    rule.host().keyDown(Key::Up);
    rule.host().keyDown(Key::Enter);
    rule.waitForIdle();
    CHECK(choice.peek() == "Ankara" && !open.peek());
    rule.host().keyDown(Key::Enter);  // closed, read-only: Enter opens it (nothing marked), Escape closes it
    rule.waitForIdle();
    CHECK(open.peek());
    CHECK(rule.host().keyDown(Key::Escape));
    rule.waitForIdle();
    CHECK(!open.peek() && choice.peek() == "Ankara");
}

// An autocomplete: an editable anchor (PrimaryEditable) keeps the keyboard while the menu is open; the menu lets
// presses through, one outside it dismissing it and still reaching what is there. Down and Up mark the items in the
// order the menu shows them, Enter picks the marked one.
TEST(exposed_dropdown_menu_autocomplete) {
    auto open = mutableStateOf(false);
    auto query = mutableStateOf(std::string());
    int outside = 0;
    const std::vector<std::string> cities = {"Adana", "Ankara", "Antalya", "Bursa"};
    KompozTestRule rule([&] {
        Column(Modifier().padding(20), [&] {
            ExposedDropdownMenuBox(open.get(), [&](bool v) { open.set(v); }, Modifier(), [&] {
                TextField(query.get(), [&](std::string v) { query.set(std::move(v)); open.set(true); },
                          Modifier().fillMaxWidth().testTag("field").menuAnchor(ExposedDropdownMenuAnchorType::PrimaryEditable), label = "Şehir",
                          singleLine = true);
                ExposedDropdownMenu(open.get(), [&] { open.set(false); }, [&] {
                    for (const std::string& city : cities)
                        if (city.starts_with(query.get())) DropdownMenuItem([city] { Text(city); }, [&, city] { query.set(city); open.set(false); });
                });
            });
            Spacer(Modifier().height(400));
            Button([&] { ++outside; }, Modifier().testTag("dış"), [] { Text("Dışarıda"); });
        });
    }, {400, 800});
    rule.onNodeWithTag("field").performTextInput("An");
    CHECK(open.peek() && rule.onNodeWithText("Ankara").exists() && !rule.onNodeWithText("Adana").exists());
    CHECK(rule.host().overlayCount() == 1);
    int expanded = 0;  // (the menu doesn't take the input: the field is still there to accessibility services)
    for (const SemanticsNode& s : rule.host().semanticsTree()) expanded += s.role == SemanticsRole::DropdownList && s.stateDescription == "Expanded";
    CHECK(expanded == 1);
    rule.host().textInput("t");
    rule.waitForIdle();
    CHECK(query.peek() == "Ant" && open.peek());
    rule.host().textInput("x");  // no match: the menu is empty, Down marks nothing
    rule.waitForIdle();
    rule.host().keyDown(Key::Down);
    rule.waitForIdle();
    CHECK(query.peek() == "Antx");
    rule.host().keyDown(Key::Backspace);
    rule.host().keyDown(Key::Backspace);
    rule.waitForIdle();
    CHECK(query.peek() == "An" && rule.onNodeWithText("Antalya").exists());
    rule.host().keyDown(Key::Up);  // from the end: Antalya
    rule.host().keyDown(Key::Enter);
    rule.waitForIdle();
    CHECK(query.peek() == "Antalya" && !open.peek());
    // Typing again opens it; a press outside closes it and reaches the button there.
    rule.host().textInput("!");
    rule.waitForIdle();
    rule.host().keyDown(Key::Backspace);
    rule.waitForIdle();
    CHECK(open.peek() && query.peek() == "Antalya");
    rule.onNodeWithTag("dış").performClick();
    CHECK(!open.peek() && outside == 1);
}

// ---- Number field ---------------------------------------------------------------------------

namespace {
// The (only) editable node's text, as accessibility services read it.
std::string fieldText(KompozTestRule& rule) {
    for (const SemanticsNode& n : rule.host().semanticsTree())
        if (n.editable) return n.value;
    return "?";
}
} // namespace

// An Int's field: − and + step it within its range (and stop at the ends), typing is digits only, the text typed
// becomes the value as Enter is pressed (kept in the range), Up/Down and Page Up/Page Down step it from the keyboard,
// and accessibility services see the range and set it.
TEST(number_field_steps_types_and_keeps_to_its_range) {
    auto count = mutableStateOf(5);
    int told = 0;
    KompozTestRule rule([&] {
        NumberField(count.get(), [&](int v) { ++told; count.set(v); }, Modifier().testTag("n"), valueRange = std::pair(0, 10), label = "Adet");
    }, {400, 800});
    CHECK(fieldText(rule) == "5");
    rule.onNodeWithContentDescription("Increase").performClick();
    CHECK(count.peek() == 6 && fieldText(rule) == "6");
    rule.onNodeWithContentDescription("Decrease").performClick();
    rule.onNodeWithContentDescription("Decrease").performClick();
    CHECK(count.peek() == 4 && told == 3);
    // Typed: letters and a separator refused; 12 kept to 10 as Enter makes it the value; + is then disabled.
    rule.onNodeWithTag("n").performClick();
    rule.host().keyDown(Key::A, {.ctrl = true});
    rule.host().textInput("1a,2");
    rule.waitForIdle();
    CHECK(fieldText(rule) == "12" && count.peek() == 4);  // (not yet the value)
    rule.host().keyDown(Key::Enter);
    rule.waitForIdle();
    CHECK(count.peek() == 10 && fieldText(rule) == "10");
    rule.onNodeWithContentDescription("Increase").assertIsNotEnabled();
    // The keyboard: Down, Down; Page Down (ten) stops at 0.
    rule.onNodeWithTag("n").performClick();
    rule.host().keyDown(Key::Down);
    rule.host().keyDown(Key::Down);
    rule.waitForIdle();
    CHECK(count.peek() == 8);
    rule.host().keyDown(Key::PageDown);
    rule.waitForIdle();
    CHECK(count.peek() == 0 && fieldText(rule) == "0");
    // Accessibility: its range and value, set from there (rounded to a whole number).
    auto semantics = detail::semanticsOf(rule.onNodeWithTag("n").node()->modifier);
    CHECK(semantics && semantics->progressBarRangeInfo && semantics->progressBarRangeInfo->rangeEnd == 10 &&
          semantics->progressBarRangeInfo->current == 0 && semantics->setProgress);
    if (semantics && semantics->setProgress) semantics->setProgress(6.6f);
    rule.waitForIdle();
    CHECK(count.peek() == 7);
    // A value set elsewhere is shown (not being edited).
    rule.host().clearFocus();  // (left)
    count.set(3);
    rule.waitForIdle();
    CHECK(fieldText(rule) == "3");
}

// A Double's field in Turkish: the decimal comma (a dot typed becomes one), places as many as the step has, the
// text typed read and rounded as the focus leaves the field; a + held steps on by itself, its release adding none.
TEST(number_field_decimals_and_a_held_button) {
    auto weight = mutableStateOf(2.5);
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalStrings.provides(Strings::turkish())}, [&] {
            Column([&] {
                OutlinedNumberField(weight.get(), [&](double v) { weight.set(v); }, Modifier().testTag("w"), valueRange = std::pair(0.0, 20.0),
                                    arg::step = 0.5, suffix = "kg");
                TextField(std::string(), [](std::string) {}, Modifier().testTag("başka"), label = "Not");
            });
        });
    }, {400, 800});
    CHECK(fieldText(rule) == "2,5");
    rule.onNodeWithTag("w").performClick();
    rule.host().keyDown(Key::A, {.ctrl = true});
    rule.host().textInput("3.26");
    rule.waitForIdle();
    CHECK(fieldText(rule) == "3,26");
    rule.onNodeWithTag("başka").performClick();  // the focus goes to another field: read, rounded to one place
    rule.waitForIdle();
    CHECK(std::abs(weight.peek() - 3.3) < 1e-9 && fieldText(rule) == "3,3");
    // Held: one step at 400 ms, then one every 60 ms; the release's click adds none.
    Offset plus = rule.onNodeWithContentDescription("Artır").bounds().center();
    rule.host().pointerDown(plus);
    rule.advanceTimeBy(400 + 60 * 4 + 30);
    rule.host().pointerUp(plus);
    rule.waitForIdle();
    CHECK(std::abs(weight.peek() - (3.3 + 5 * 0.5)) < 1e-9);
    rule.onNodeWithContentDescription("Artır").performClick();  // a click: one step
    CHECK(std::abs(weight.peek() - (3.3 + 6 * 0.5)) < 1e-9 && fieldText(rule) == "6,3");
}

// ---- Masks and one-time codes ---------------------------------------------------------------

// A mask over a value field: the characters typed in its places, its own parts between them as far as the text goes;
// the caret steps over what it adds. The same as a TextFieldState's output transformation.
TEST(mask_visual_transformation_shows_the_text_in_its_places) {
    VisualTransformation phone = MaskVisualTransformation("(###) ### ## ##");
    TransformedText t = phone.filter(AnnotatedString("5551234567"));
    CHECK(t.text.text() == "(555) 123 45 67");
    CHECK(t.offsetMapping.originalToTransformed(0) == 1 && t.offsetMapping.originalToTransformed(3) == 6 &&
          t.offsetMapping.originalToTransformed(10) == 15);
    CHECK(t.offsetMapping.transformedToOriginal(0) == 0 && t.offsetMapping.transformedToOriginal(5) == 3 &&
          t.offsetMapping.transformedToOriginal(15) == 10);
    CHECK(phone.filter(AnnotatedString("555")).text.text() == "(555");  // (not past what was typed)
    CHECK(phone.filter(AnnotatedString("5551")).text.text() == "(555) 1");
    CHECK(phone.filter(AnnotatedString("")).text.text().empty());
    // A mask's own parts in UTF-8, and characters beyond its places.
    TransformedText iban = MaskVisualTransformation("TR## ####").filter(AnnotatedString("123456789"));
    CHECK(iban.text.text() == "TR12 345678" + std::string("9"));
    TransformedText money = MaskVisualTransformation("₺ ###").filter(AnnotatedString("250"));
    CHECK(money.text.text() == "₺ 250" && money.offsetMapping.originalToTransformed(0) == 4);
    // The output transformation of a field's state: the text shown so, the state's text as typed.
    TextFieldBuffer card("4111111111111111", TextRange{16, 16});
    MaskOutputTransformation("#### #### #### ####").transformOutput(card);
    CHECK(card.text() == "4111 1111 1111 1111");
    TextFieldBuffer part("41111", TextRange{5, 5});
    MaskOutputTransformation("#### #### #### ####").transformOutput(part);
    CHECK(part.text() == "4111 1");
}

// A one-time code: digits only (the rest dropped), as many as there are boxes; onComplete as the last box fills;
// Backspace empties the last; a code pasted fills them at once.
TEST(otp_field_takes_a_code_in_boxes) {
    auto code = mutableStateOf(std::string());
    std::vector<std::string> completed;
    KompozTestRule rule([&] {
        OtpField(code.get(), [&](std::string v) { code.set(std::move(v)); }, Modifier().testTag("kod"), arg::length = 4,
                 onComplete = [&](std::string c) { completed.push_back(std::move(c)); });
    }, {400, 800});
    rule.onNodeWithTag("kod").performTextInput("1a2");
    CHECK(code.peek() == "12" && completed.empty());
    rule.host().textInput("3");
    rule.host().textInput("4");
    rule.waitForIdle();
    CHECK(code.peek() == "1234" && completed == std::vector<std::string>{"1234"});
    rule.host().textInput("5");  // full: nothing more
    rule.waitForIdle();
    CHECK(code.peek() == "1234" && completed.size() == 1);
    rule.host().keyDown(Key::Backspace);
    rule.waitForIdle();
    CHECK(code.peek() == "123");
    rule.host().keyDown(Key::A, {.ctrl = true});
    rule.host().textInput("98-76-54");  // pasted: the digits, as many as fit
    rule.waitForIdle();
    CHECK(code.peek() == "9876" && completed.size() == 2 && completed[1] == "9876");
    // The boxes show the characters; accessibility services read the field once, not each box.
    int editable = 0, boxes = 0;
    for (const SemanticsNode& n : rule.host().semanticsTree()) editable += n.editable, boxes += n.label == "9";
    CHECK(editable == 1 && boxes == 0 && fieldText(rule) == "9876");
}

// ---- Chip text field ------------------------------------------------------------------------

// Enter makes a chip of what was typed (none when onSubmit makes none), clearing it; Backspace with nothing typed
// removes the last chip; a chip's × removes it; a chip is edited where it is, and Backspace removes it emptied.
TEST(chip_text_field_makes_chips_of_what_is_typed) {
    std::optional<ChipTextFieldState<Chip>> state;
    KompozTestRule rule([&] {
        auto s = rememberChipTextFieldState<Chip>();
        state = s;
        OutlinedChipTextField(arg::state = s, onSubmit = [](std::string text) -> std::optional<Chip> {
            if (text == "yok") return std::nullopt;
            return Chip(text);
        }, label = "Etiketler", modifier = Modifier().testTag("alan").width(360));
    }, {400, 800});
    auto typed = [&] {  // the text field after the chips (the last editable node: the chips are fields too)
        std::string last = "?";
        for (const SemanticsNode& n : rule.host().semanticsTree())
            if (n.editable) last = n.value;
        return last;
    };
    auto texts = [&] {
        std::vector<std::string> out;
        for (const Chip& c : state->chips()) out.push_back(c.text());
        return out;
    };
    rule.onNodeWithTag("alan").performTextInput("kotlin");
    rule.host().keyDown(Key::Enter);
    rule.waitForIdle();
    CHECK(texts() == std::vector<std::string>{"kotlin"} && typed() == "");
    rule.host().textInput("cpp");
    rule.waitForIdle();
    rule.host().keyDown(Key::Enter);
    rule.waitForIdle();
    rule.host().textInput("yok");  // onSubmit makes none: nothing added, the text stays
    rule.waitForIdle();
    rule.host().keyDown(Key::Enter);
    rule.waitForIdle();
    CHECK(texts() == (std::vector<std::string>{"kotlin", "cpp"}) && typed() == "yok");
    rule.host().keyDown(Key::A, {.ctrl = true});
    rule.host().keyDown(Key::Backspace);
    rule.waitForIdle();
    rule.host().keyDown(Key::Backspace);  // nothing typed: the last chip goes
    rule.waitForIdle();
    CHECK(texts() == std::vector<std::string>{"kotlin"} && state->isTextFieldFocused());
    // Edited where it is.
    rule.host().textInput("rust");
    rule.waitForIdle();
    rule.host().keyDown(Key::Enter);
    rule.waitForIdle();
    rule.onNodeWithText("kotlin").performClick();
    CHECK(state->focusedChipIndex() == 0);
    rule.host().keyDown(Key::A, {.ctrl = true});
    rule.host().textInput("java");
    rule.waitForIdle();
    CHECK(texts() == (std::vector<std::string>{"java", "rust"}));
    rule.host().keyDown(Key::A, {.ctrl = true});
    rule.host().keyDown(Key::Backspace);  // emptied...
    rule.waitForIdle();
    rule.host().keyDown(Key::Backspace);  // ...and removed
    rule.waitForIdle();
    CHECK(texts() == std::vector<std::string>{"rust"});
    // Its ×.
    rule.onNodeWithContentDescription("Remove").performClick();
    CHECK(texts().empty());
    // Typed and Enter in the same frame (an input method's commit and its Enter together): still a chip.
    rule.onNodeWithTag("alan").performClick();
    rule.host().textInput("hızlı");
    rule.host().keyDown(Key::Enter);
    rule.waitForIdle();
    CHECK(texts() == std::vector<std::string>{"hızlı"} && typed() == "");
    // Chips set from code; the label stays up over them.
    state->setChips({Chip("a"), Chip("b"), Chip("c")});
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("b").exists() && rule.onAllNodesWithContentDescription("Remove").size() == 3);
}

// ---- Disclosure -----------------------------------------------------------------------------

// The button opens and closes it (a click, Enter); its content is composed while it is open, and gone once it has
// gone out; to accessibility services the button is expanded or collapsed, with the action that changes it.
TEST(disclosure_opens_and_closes_its_content) {
    auto open = mutableStateOf(false);
    KompozTestRule rule([&] {
        Disclosure(open.get(), [&](bool v) { open.set(v); }, Modifier(), [&] {
            DisclosureButton(Modifier().testTag("düğme"), [] { Text("Ayrıntılar"); });
            DisclosedContent([] { Text("Gizli metin"); });
        });
    }, {400, 800});
    CHECK(!rule.onNodeWithText("Gizli metin").exists());
    auto semantics = detail::semanticsOf(rule.onNodeWithTag("düğme").node()->modifier);
    CHECK(semantics && semantics->role == SemanticsRole::Button && semantics->stateDescription == "Collapsed" &&
          semantics->customActions.size() == 1 && semantics->customActions[0].label == "Expand");
    rule.onNodeWithTag("düğme").performClick();
    rule.waitForIdle();
    CHECK(open.peek() && rule.onNodeWithText("Gizli metin").exists());
    semantics = detail::semanticsOf(rule.onNodeWithTag("düğme").node()->modifier);
    CHECK(semantics && semantics->stateDescription == "Expanded" && semantics->customActions[0].label == "Collapse");
    if (semantics) semantics->customActions[0].action();  // (accessibility services' collapse)
    rule.waitForIdle();
    CHECK(!open.peek() && !rule.onNodeWithText("Gizli metin").exists());
    // The keyboard: Tab to the button, Enter.
    rule.host().keyDown(Key::Tab);
    rule.host().keyDown(Key::Enter);
    rule.host().keyUp(Key::Enter);
    rule.waitForIdle();
    CHECK(open.peek());
}

// ---- Placeholder and shimmer ----------------------------------------------------------------

// compose-placeholder's highlights: a fade (its color at the progress as its alpha) and a shimmer (a radial glow from
// the top start corner, twice the longer side at the end, brightest at progressForMaxAlpha); Material 3's defaults.
TEST(placeholder_highlights_and_defaults) {
    PlaceholderHighlight fade = PlaceholderHighlight::fade(colors::White);
    CHECK(fade.alpha(0.25f) == 0.25f && fade.animationSpec == PlaceholderDefaults::fadeAnimationSpec());
    PlaceholderHighlight shimmer = PlaceholderHighlight::shimmer(colors::White, PlaceholderDefaults::shimmerAnimationSpec(), 0.6f);
    CHECK(near(shimmer.alpha(0.3f), 0.5f) && near(shimmer.alpha(0.6f), 1.f) && near(shimmer.alpha(0.8f), 0.5f) && near(shimmer.alpha(1.f), 0.f));
    CHECK(shimmer == PlaceholderHighlight::shimmer(colors::White, PlaceholderDefaults::shimmerAnimationSpec(), 0.6f) && !(shimmer == fade));
    CHECK(PlaceholderDefaults::shimmerAnimationSpec() == infiniteRepeatable(tween(1700, 200), RepeatMode::Restart));
    // A shimmer's sweep: 0 to 1 in 800 ms, then 1 for 1.5 s.
    AnimationSpec sweep = shimmerSpec(800, 1500);
    bool done = false;
    CHECK(near(sweep.valueAt(400, 0, 1, done), 0.5f) && near(sweep.valueAt(800, 0, 1, done), 1.f) && near(sweep.valueAt(2000, 0, 1, done), 1.f));
    CHECK(defaultShimmerTheme().blendMode == BlendMode::DstIn && defaultShimmerTheme().rotation == 15 && defaultShimmerTheme().shimmerWidth == 400);
    // Material 3's colors: the surface's content at 10% over it; the shimmer's inverseSurface at 75%.
    KompozTestRule rule([&] {
        ColorScheme cs = colorScheme();
        CHECK(PlaceholderDefaults::color() == cs.onSurface.copy(0.1f).compositeOver(cs.surface));
        CHECK(PlaceholderDefaults::shimmerHighlightColor() == cs.inverseSurface.copy(0.75f));
        Text("x");
    });
}

// A placeholder over a node while visible, its content back as it goes; a shimmer over a skeleton (each node its own,
// and a window's shared).
TEST(placeholder_and_shimmer_compose_and_go) {
    auto loading = mutableStateOf(true);
    KompozTestRule rule([&] {
        Column([&] {
            Text("Ada Lovelace", Modifier().testTag("ad").placeholder(arg::visible = loading.get(), arg::highlight = PlaceholderHighlight::shimmer()));
            Box(Modifier().size(80, 20).placeholder(loading.get()));
            Shimmer shared = rememberShimmer(arg::shimmerBounds = ShimmerBounds::Window);
            Box(Modifier().size(120, 16).shimmer(shared).background(colors::LightGray));
            Box(Modifier().size(60, 16).shimmer().background(colors::LightGray));
        });
    }, {400, 800});
    CHECK(rule.onNodeWithTag("ad").exists());  // (laid out as it will be: the placeholder takes its room)
    rule.advanceTimeBy(500);
    loading.set(false);
    rule.advanceTimeBy(1000);
    CHECK(rule.onNodeWithText("Ada Lovelace").exists());
}

// ---- Toasts ---------------------------------------------------------------------------------

// compose-sonner's: a toast shown goes by itself after its duration (told to onToastDismissed); one of the same id
// updates it; its action and its × work; swiped down far enough it goes; up to three shown, the newest in front.
TEST(toaster_shows_updates_and_dismisses_toasts) {
    std::optional<ToasterState> toaster;
    std::vector<std::string> gone;
    int undone = 0;
    KompozTestRule rule([&] {
        auto t = rememberToasterState([&](const Toast& x) { gone.push_back(x.message); });
        toaster = t;
        Box(Modifier().fillMaxSize());
        Toaster(t, Modifier(), arg::showCloseButton = true, arg::richColors = true);
    }, {400, 800});
    toaster->show("Bir");
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Bir").exists());
    rule.advanceTimeBy(4000 + 400);  // its 4 s, then its way out
    CHECK(!rule.onNodeWithText("Bir").exists() && gone == std::vector<std::string>{"Bir"});
    // The same id: updated in place.
    toaster->show("Yükleniyor", arg::id = "yükleme");
    rule.waitForIdle();
    toaster->show("Yüklendi", arg::id = "yükleme", arg::type = ToastType::Success);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Yüklendi").exists() && !rule.onNodeWithText("Yükleniyor").exists() &&
          rule.onNodeWithContentDescription("Success").exists());
    // Its ×.
    rule.onNodeWithContentDescription("Close").performClick();
    rule.advanceTimeBy(400);
    CHECK(!rule.onNodeWithText("Yüklendi").exists() && gone.back() == "Yüklendi");
    // An action.
    toaster->show("Silindi", arg::action = TextToastAction("Geri al", [&](const Toast&) { ++undone; }), arg::duration = std::chrono::seconds(8));
    rule.waitForIdle();
    rule.onNodeWithText("Geri al").performClick();
    CHECK(undone == 1);
    // Swiped down: gone.
    Rect r = rule.onNodeWithText("Silindi").bounds();
    Offset at = r.center();
    rule.host().pointerDown(at);
    for (int i = 1; i <= 10; ++i) {
        rule.advanceTimeBy(16);
        rule.host().pointerMove({at.x, at.y + float(i) * 12});
    }
    rule.host().pointerUp({at.x, at.y + 120});
    rule.advanceTimeBy(500);
    CHECK(!rule.onNodeWithText("Silindi").exists() && gone.back() == "Silindi");
    // Four at once: the newest three shown, the first one gone on in time.
    for (const char* m : {"1", "2", "3", "4"}) toaster->show(m);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("4").exists() && rule.onNodeWithText("2").exists());
    toaster->dismissAll();
    rule.advanceTimeBy(600);
    CHECK(!rule.onNodeWithText("4").exists() && !rule.onNodeWithText("1").exists());
}

// ---- Zoomable --------------------------------------------------------------------------------

namespace {
// Two fingers from a0, b0 to a1, b1, held still a moment before they are lifted (no fling).
void pinchAndHold(KompozTestRule& rule, Offset a0, Offset a1, Offset b0, Offset b1) {
    pinch(rule, a0, a1, b0, b1, 10, false);
    rule.advanceTimeBy(200);
    rule.host().pointerUp(a1, -1, 1);
    rule.host().pointerUp(b1, -1, 2);
    rule.waitForIdle();
}
void tapAt(KompozTestRule& rule, Offset p) {
    rule.host().pointerDown(p);
    rule.advanceFrame();
    rule.host().pointerUp(p);
    rule.advanceFrame();
}
} // namespace

TEST(zoomable_zooms_pans_and_keeps_the_content_in_bounds) {
    ScrollState scroll;
    std::optional<ZoomableState> state;
    std::optional<CoroutineScope> scope;
    auto clicks = std::make_shared<std::vector<Offset>>();
    auto longClicks = std::make_shared<int>(0);
    auto haptics = std::make_shared<std::vector<HapticFeedbackType>>();
    FocusRequester focus;
    KompozTestRule rule([&] {
        state = rememberZoomableState(ZoomSpec(4.f));
        scope = rememberCoroutineScope();
        Column(Modifier().fillMaxSize().verticalScroll(scroll), [&] {
            Box(Modifier().size(400).focusRequester(focus).zoomable(*state, ZoomableOptions{
                .onClick = [clicks](Offset at) { clicks->push_back(at); },
                .onLongClick = [longClicks](Offset) { ++*longClicks; }}));
            Box(Modifier().height(2000));
        });
    }, {400, 800});
    rule.host().setCallbacks({.hapticFeedback = [haptics](HapticFeedbackType t) { haptics->push_back(t); }});
    KompozHost& h = rule.host();
    auto t = [&] { return state->contentTransformation(); };
    auto reset = [&] {
        scope->launch([s = *state]() -> Task { co_await s.resetZoom(snap()); });
        rule.waitForIdle();
    };
    CHECK(t().isSpecified && near(t().scale.scaleX, 1) && t().offset == Offset{} && state->zoomFraction() == 0.f);

    // Not zoomed in: a finger's drag is the page's.
    slowDrag(rule, {200, 300}, {200, 200});
    CHECK(scroll.value() > 80 && near(t().scale.scaleX, 1));
    scroll.scrollTo(0);
    rule.waitForIdle();

    // Two fingers 100 dp apart to 200 around (200, 200): twice the size, that point where it was.
    pinchAndHold(rule, {150, 200}, {100, 200}, {250, 200}, {300, 200});
    CHECK(near(t().scale.scaleX, 2, 0.02f) && near(t().offset.x, -200, 3) && near(t().offset.y, -200, 3) && near(scroll.value(), 0));
    CHECK(near(*state->zoomFraction(), 1.f / 3, 0.01f));  // (1 to 4)
    // Zoomed in, a finger pans (the slop's first 5 dp aside), as far as the content's edge.
    slowDrag(rule, {200, 200}, {300, 200});
    CHECK(t().offset.x > -110 && t().offset.x < -100 && near(scroll.value(), 0));
    slowDrag(rule, {100, 200}, {390, 200});
    CHECK(near(t().offset.x, 0, 0.01f));
    reset();
    CHECK(near(t().scale.scaleX, 1) && near(t().offset.x, 0, 0.01f));

    // Past the maximum it stretches (rubber banding), then springs back to it with a buzz.
    pinch(rule, {175, 200}, {0, 200}, {225, 200}, {400, 200}, 10, false);
    float stretched = t().scale.scaleX;
    rule.advanceTimeBy(200);
    h.pointerUp({0, 200}, -1, 1);
    h.pointerUp({400, 200}, -1, 2);
    rule.waitForIdle();
    CHECK(stretched > 4.01f && stretched < 5.61f && near(t().scale.scaleX, 4, 0.01f));
    CHECK(!haptics->empty() && haptics->back() == HapticFeedbackType::Reject);
    reset();

    // A double tap zooms in to the maximum around it, another one back out; neither is a click.
    tapAt(rule, {100, 100});
    rule.advanceTimeBy(100);
    tapAt(rule, {100, 100});
    rule.waitForIdle();
    CHECK(near(t().scale.scaleX, 4, 0.01f) && near(t().offset.x, -300, 0.5f) && near(t().offset.y, -300, 0.5f));
    rule.advanceTimeBy(500);
    tapAt(rule, {100, 100});
    rule.advanceTimeBy(100);
    tapAt(rule, {100, 100});
    rule.waitForIdle();
    CHECK(near(t().scale.scaleX, 1, 0.01f) && clicks->empty());
    // A tap is a click (once no second one comes), a long press a long click.
    rule.advanceTimeBy(500);
    tapAt(rule, {50, 60});
    rule.advanceTimeBy(400);
    CHECK(clicks->size() == 1 && near(clicks->front().x, 50) && near(clicks->front().y, 60));
    h.pointerDown({50, 60});
    rule.advanceTimeBy(600);
    h.pointerUp({50, 60});
    rule.waitForIdle();
    CHECK(*longClicks == 1 && clicks->size() == 1);

    // A double tap held and dragged down zooms in (quick zoom), no double tap's jump.
    rule.advanceTimeBy(500);
    tapAt(rule, {200, 200});
    rule.advanceTimeBy(100);
    h.pointerDown({200, 200});
    for (int i = 1; i <= 20; ++i) {
        rule.advanceFrame();
        h.pointerMove({200, 200 + 5.f * float(i)});
    }
    h.pointerUp({200, 300});
    rule.waitForIdle();
    CHECK(t().scale.scaleX > 1.3f && t().scale.scaleX < 1.6f && near(scroll.value(), 0));
    reset();

    // The keyboard, while it has the focus: Ctrl and = zooms in by a fifth, Ctrl and - out (not
    // below the minimum), an arrow pans 50 dp (within the bounds).
    focus.requestFocus();
    rule.waitForIdle();
    CHECK(h.keyDown(Key::Equals, {.ctrl = true}));
    rule.waitForIdle();
    CHECK(near(t().scale.scaleX, 1.2f, 0.001f) && near(t().offset.x, -40, 0.01f));
    CHECK(h.keyDown(Key::Right));
    rule.waitForIdle();
    CHECK(near(t().offset.x, -80, 0.01f));  // (-90 asked: 80 is as far as it goes)
    CHECK(h.keyDown(Key::Minus, {.ctrl = true}));
    rule.waitForIdle();
    CHECK(near(t().scale.scaleX, 1, 0.001f));
    CHECK(!h.keyDown(Key::Minus));  // (without Ctrl: not its)
    // The mouse: Alt and the wheel zoom in around the pointer, Ctrl and the wheel (a touchpad's
    // pinch) too, as transformable here.
    h.setKeyboardModifiers({.alt = true});
    h.scroll({200, 200}, 1);
    h.setKeyboardModifiers({});
    rule.waitForIdle();
    CHECK(near(t().scale.scaleX, 1.1f, 0.001f) && near(scroll.value(), 0));
    CHECK(h.zoom({200, 200}, 1.5f));
    rule.waitForIdle();
    CHECK(near(t().scale.scaleX, 1.65f, 0.001f));
}

TEST(zoomable_content_location_and_saved_state) {
    // An image 200 x 100 (Inside, centered) in 400 x 400, fit to it: twice its size, in the middle.
    std::optional<ZoomableState> state;
    auto shown = mutableStateOf(true);
    auto height = mutableStateOf(400.f);
    auto location = mutableStateOf(ZoomableContentLocation::scaledInsideAndCenterAligned(Size{200, 100}));
    auto app = [&] {
        return [&] {
            if (!shown.get()) return;
            state = rememberZoomableState(ZoomSpec(4.f));
            state->setContentLocation(location.get());
            Box(Modifier().width(400).height(height.get()).zoomable(*state));
        };
    };
    {
        KompozTestRule rule(app(), {400, 800});
        auto t = state->contentTransformation();
        CHECK(t.isSpecified && near(t.scale.scaleX, 2, 0.001f) && near(t.offset.x, -200, 0.01f) && near(t.offset.y, -200, 0.01f));
        CHECK(near(t.scaleMetadata.initialScale.scaleX, 2, 0.001f) && near(t.scaleMetadata.userZoom, 1, 0.001f));
        // Not known yet: hidden (scale 0) and no zoom fraction.
        location.set(ZoomableContentLocation::Unspecified);
        rule.waitForIdle();
        CHECK(!state->contentTransformation().isSpecified && !state->zoomFraction());
        location.set(ZoomableContentLocation::SameAsLayoutBounds);
        rule.waitForIdle();
        // Zoomed in twice around the middle, then saved.
        pinchAndHold(rule, {150, 200}, {100, 200}, {250, 200}, {300, 200});
        t = state->contentTransformation();
        CHECK(near(t.scale.scaleX, 2, 0.02f) && near(t.offset.x, -200, 3));
        std::vector<uint8_t> bytes = rule.host().saveState();
        float scale = t.scale.scaleX;
        Offset offset = t.offset;
        shown.set(false);
        // Restored in the same viewport: as it was.
        {
            KompozTestRule again(app(), {400, 800});
            again.host().restoreState(bytes);
            shown.set(true);
            again.waitForIdle();
            auto r = state->contentTransformation();
            CHECK(near(r.scale.scaleX, scale, 0.001f) && near(r.offset.x, offset.x, 0.01f) && near(r.offset.y, offset.y, 0.01f));
        }
        // In a shorter one: the same zoom, the point that was in the middle in the middle again.
        shown.set(false);
        height.set(300);
        KompozTestRule shorter(app(), {400, 800});
        shorter.host().restoreState(bytes);
        shown.set(true);
        shorter.waitForIdle();
        auto r = state->contentTransformation();
        float anchorY = (200 - offset.y) / scale;  // (the content's point that was at the middle)
        CHECK(near(r.scale.scaleY, scale, 0.001f) && near(r.offset.y, 150 - anchorY * scale, 0.05f) && near(r.offset.x, offset.x, 0.01f));
    }
}

// ---- Rating bar ------------------------------------------------------------------------------

TEST(rating_bar_rates_by_presses_and_drags_and_shows_fractions) {
    // compose-ratingbar's star slots: 32 dp stars, 6 dp on each side between them, 44 dp a slot.
    CHECK(detail::calculateStars(0, 6, 5, StepSize::ONE, 32) == 0 && detail::calculateStars(10, 6, 5, StepSize::ONE, 32) == 1 &&
          detail::calculateStars(50, 6, 5, StepSize::ONE, 32) == 2 && detail::calculateStars(50, 6, 5, StepSize::HALF, 32) == 1.5f &&
          detail::calculateStars(70, 6, 5, StepSize::HALF, 32) == 2 && detail::calculateStars(219, 6, 5, StepSize::ONE, 32) == 5);
    // Its colors (amber, at 40% when inactive; gray outlines).
    CHECK(RatingBarStyle::Fill{}.activeColor == Color::argb(0xFFFFCA00) && RatingBarStyle::Fill{}.inActiveColor == Color::argb(0x66FFCA00) &&
          RatingBarStyle::Stroke{}.strokeColor == Color::argb(0xFF888888) && RatingBarStyle::Default == RatingBarStyle(RatingBarStyle::Stroke{}));
    auto rating = mutableStateOf(0.f);
    auto changed = std::make_shared<std::vector<float>>();
    auto options = mutableStateOf(RatingBarOptions{});
    auto rtl = mutableStateOf(false);
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [&] {
            Box(Modifier().fillMaxWidth(), [&] {
                detail::RatingBar(rating.get(), Modifier().testTag("puan"), options.get(), [&](float v) { rating.set(v); },
                                  [changed](float v) { changed->push_back(v); });
            });
        });
    }, {400, 800});
    KompozHost& h = rule.host();
    auto bounds = [&] { return rule.onNodeWithTag("puan").node()->bounds(); };
    CHECK(near(bounds().width, 5 * 32 + 8 * 6) && rule.onAllNodesWithTag("RatingStar").size() == 5);
    // A press: that star, at once; let go: reported.
    h.pointerDown({50, 16});
    rule.advanceFrame();
    CHECK(rating.peek() == 2 && changed->empty());
    h.pointerUp({50, 16});
    rule.waitForIdle();
    CHECK(changed->size() == 1 && changed->back() == 2);
    // A drag across: the rating follows it; reported once, where it ended.
    slowDrag(rule, {10, 16}, {200, 16});
    CHECK(rating.peek() == 5 && changed->size() == 2 && changed->back() == 5);
    // By halves.
    options.set(RatingBarOptions{.stepSize = StepSize::HALF});
    rule.waitForIdle();
    rule.onNodeWithTag("puan").performClick();  // (its middle: 104 dp, the third star's first half)
    CHECK(rating.peek() == 2.5f && changed->back() == 2.5f);
    // To accessibility services: a slider of 0 to 5 by halves, set to the nearest half.
    auto semantics = detail::semanticsOf(rule.onNodeWithTag("puan").node()->modifier);
    CHECK(semantics && semantics->role == SemanticsRole::Slider && semantics->stateDescription == "2.5 / 5" && semantics->progressBarRangeInfo &&
          semantics->progressBarRangeInfo->rangeEnd == 5 && semantics->progressBarRangeInfo->steps == 9 && semantics->setProgress);
    CHECK(semantics->setProgress(3.4f) && rating.peek() == 3.5f && changed->back() == 3.5f);
    // Right to left: the first star at the right.
    rtl.set(true);
    rule.waitForIdle();
    float right = bounds().right();
    tapAt(rule, {right - 10, 16});  // (the first star's first half, by halves)
    rule.waitForIdle();
    CHECK(rating.peek() == 0.5f && changed->back() == 0.5f);
    tapAt(rule, {right - 30, 16});
    rule.waitForIdle();
    CHECK(rating.peek() == 1 && changed->back() == 1);
    rtl.set(false);
    // An indicator shows a fraction of a star and can't be changed; hiding the inactive stars
    // leaves only those with some of the rating.
    rating.set(3.3f);
    options.set(RatingBarOptions{.isIndicator = true});
    rule.waitForIdle();
    size_t before = changed->size();
    tapAt(rule, {10, 16});
    rule.waitForIdle();
    CHECK(rating.peek() == 3.3f && changed->size() == before);
    semantics = detail::semanticsOf(rule.onNodeWithTag("puan").node()->modifier);
    CHECK(semantics && semantics->role == SemanticsRole::None && semantics->stateDescription == "3.3 / 5" && !semantics->setProgress);
    options.set(RatingBarOptions{.hideInactiveStars = true});
    rule.waitForIdle();
    CHECK(rule.onAllNodesWithTag("RatingStar").size() == 4);
}

// ---- Stepper (KotStep) -----------------------------------------------------------------------

TEST(kotstep_shows_states_progress_and_labels) {
    // Where a step is, and how far its line has filled (KotStep's step items').
    CHECK(detail::stepStateOf(1.5f, 0, false) == StepState::Done && detail::stepStateOf(1.5f, 1, false) == StepState::Current &&
          detail::stepStateOf(1.5f, 2, false) == StepState::Todo && detail::stepStateOf(-1, 0, false) == StepState::Todo);
    CHECK(detail::stepStateOf(1, 1, true) == StepState::Done && detail::stepStateOf(1, 2, true) == StepState::Todo);  // (a timeline)
    CHECK(detail::stepProgressOf(1.5f, 0) == 1 && detail::stepProgressOf(1.5f, 1) == 0.5f && detail::stepProgressOf(1.5f, 2) == 0 &&
          detail::stepProgressOf(-1, 0) == 0);
    // Its styles' defaults.
    CHECK(StepStyle::defaultCurrent().stepColor == colors::Blue && StepStyle::defaultDone().stepSize == 24 &&
          StepStyles::default_(StepStyle{.stepColor = colors::Red}).onTodo.stepColor == colors::Red &&
          StepStyles::default_().onDone == StepStyle::defaultDone() && LineStyle::defaultCurrent().progressColor == colors::Blue &&
          LineStyle{}.lineType == LineType::Solid && LineType(LineType::Dashed{4, 4}) != LineType::Solid);

    auto current = mutableStateOf(1.5f);
    auto clicked = std::make_shared<std::vector<int>>();
    auto layout = mutableStateOf(StepLayoutStyle::Vertical);
    KompozTestRule rule([&] {
        KotStepStyle style{.stepLayoutStyle = layout.get()};
        detail::KotStep(Modifier(), [&] { return current.get(); }, style, [&](KotStepScope& s) {
            s.step("1", [] { Text("kısa"); }, [clicked] { clicked->push_back(0); }, [] {}, [] { Text("Sepet"); });
            s.step(Icons::Filled::Home, [] { Text("çok daha uzun"); }, [clicked] { clicked->push_back(1); }, [] {}, [] { Text("Kargo"); }, true);
            s.step();
        });
    }, {400, 800});
    auto stateOf = [&](int i) {
        auto sem = detail::semanticsOf(rule.onNodeWithTag("kotstep_indicator_" + std::to_string(i)).node()->modifier);
        return sem ? sem->stateDescription + " / " + sem->contentDescription : std::string("?");
    };
    CHECK(stateOf(0) == "Completed / Step: 1" && stateOf(1) == "Current step / Step" && stateOf(2) == "Not completed / Step");
    // The leading labels lined up: the indicators one under another, past the longest label.
    Rect a = rule.onNodeWithTag("kotstep_indicator_0").node()->bounds(), b = rule.onNodeWithTag("kotstep_indicator_1").node()->bounds();
    Rect longest = rule.onNodeWithText("çok daha uzun").node()->bounds();
    CHECK(near(a.x, b.x) && a.x >= longest.right() - 0.5f && b.y > a.bottom());
    CHECK(near(a.width, 24) && rule.onNodeWithText("Sepet").exists());
    // A click is the step's; a collapsible one's labels close (and open again).
    rule.onNodeWithTag("kotstep_step_0").performClick();
    rule.onNodeWithTag("kotstep_step_1").performClick();
    rule.advanceTimeBy(400);
    CHECK((*clicked == std::vector<int>{0, 1}) && !rule.onNodeWithText("Kargo").exists() && rule.onNodeWithText("Sepet").exists());
    rule.onNodeWithTag("kotstep_step_1").performClick();
    rule.advanceTimeBy(400);
    CHECK(rule.onNodeWithText("Kargo").exists());
    // Moving on: the states follow.
    current.set(2);
    rule.advanceTimeBy(400);
    CHECK(stateOf(1) == "Completed / Step" && stateOf(2) == "Current step / Step");
    // Horizontal: one after another, the trailing labels under them.
    layout.set(StepLayoutStyle::Horizontal);
    rule.advanceTimeBy(400);
    a = rule.onNodeWithTag("kotstep_indicator_0").node()->bounds(), b = rule.onNodeWithTag("kotstep_indicator_1").node()->bounds();
    Rect label = rule.onNodeWithText("Sepet").node()->bounds();
    CHECK(near(a.y, b.y) && b.x > a.right() && label.y >= a.bottom() - 0.5f);
}

// ---- Breadcrumb bar ----------------------------------------------------------------------------

TEST(breadcrumb_bar_folds_what_does_not_fit_into_a_menu) {
    static const std::vector<std::string> path = {"Home", "Documents", "Design", "Northwind", "Images", "Folder1", "Folder2", "Folder3"};
    auto width = mutableStateOf(1200.f);
    auto overflow = mutableStateOf(OverflowPosition::Start);
    auto opened = std::make_shared<std::vector<int>>();
    std::optional<VisualStateScheme<Color>> scheme;
    KompozTestRule rule([&] {
        scheme = BreadcrumbBarDefaults::breadcrumbItemColors(arg::hovered = colors::Red);
        Box(Modifier().width(width.get()), [&] {
            detail::BreadcrumbBar(Modifier().testTag("yol"), overflow.get(), Arrangement::Start, Alignment::CenterVertically,
                                  detail::defaultOverflowAction, [opened](OverflowRowScope& s) {
                s.items(int(path.size()), [opened](const OverflowRowItemScope& scope, int i) {
                    if (scope.isOverflow) OverflowBreadcrumbBarItem(arg::onClick = [opened, i] { opened->push_back(i); }, arg::content = [i] { Text(path[size_t(i)]); });
                    else BreadcrumbBarItem(arg::onClick = [opened, i] { opened->push_back(i); }, arg::content = [i] { Text(path[size_t(i)]); },
                                           arg::chevronVisible = i < int(path.size()) - 1);
                });
            });
        });
    }, {1200, 800});
    // Room for all: every crumb, no "…".
    for (const auto& p : path) CHECK(rule.onNodeWithText(p).exists());
    CHECK(!rule.onNodeWithContentDescription("More options").exists());
    rule.onNodeWithText("Design").performClick();
    CHECK(opened->back() == 2);
    // Narrow: the last ones kept, the first folded behind "…" at the start, which opens them in a menu.
    width.set(260);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Folder3").exists() && !rule.onNodeWithText("Home").exists() && rule.onNodeWithContentDescription("More options").exists());
    Rect tag = rule.onNodeWithContentDescription("More options").node()->bounds(), last = rule.onNodeWithText("Folder3").node()->bounds();
    CHECK(tag.x < last.x && rule.onNodeWithTag("yol").node()->bounds().width <= 260.5f);
    rule.onNodeWithContentDescription("More options").performClick();
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Home").exists() && rule.onNodeWithText("Documents").exists());
    rule.onNodeWithText("Home").performClick();
    CHECK(opened->back() == 0);
    // At the end: the first ones kept.
    rule.host().keyDown(Key::Escape);
    overflow.set(OverflowPosition::End);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Home").exists() && !rule.onNodeWithText("Folder3").exists());
    CHECK(rule.onNodeWithContentDescription("More options").node()->bounds().x > rule.onNodeWithText("Home").node()->bounds().x);
    // The defaults' colors: the theme's text, the variant for the tag.
    CHECK(scheme && scheme->hovered == colors::Red && scheme->schemeFor(VisualState::Hovered) == colors::Red &&
          scheme->schemeFor(VisualState::Focused) == scheme->default_ && scheme->default_ == lightColorScheme().onSurface);
}

// ---- Color picker ------------------------------------------------------------------------------

TEST(color_picker_picks_from_the_wheel_and_the_sliders) {
    CHECK(detail::hexCode(colors::Red) == "ffff0000" && detail::hexCode(Color::argb(0x80123456)) == "80123456");
    auto hsv = detail::toHSV(Color::hsv(200, 0.5f, 0.8f));
    CHECK(near(hsv[0], 200, 0.5f) && near(hsv[1], 0.5f, 0.01f) && near(hsv[2], 0.8f, 0.01f));
    std::optional<ColorPickerController> controller;
    auto changes = std::make_shared<std::vector<ColorEnvelope>>();
    auto finished = std::make_shared<std::vector<ColorEnvelope>>();
    auto withAlpha = mutableStateOf(true);
    KompozTestRule rule([&] {
        controller = rememberColorPickerController();
        Column([&] {
            HsvColorPicker(arg::modifier = Modifier().size(200), arg::controller = *controller,
                           arg::onColorChanged = [changes](const ColorEnvelope& e) { changes->push_back(e); },
                           arg::onColorPickingFinished = [finished](const ColorEnvelope& e) { finished->push_back(e); });
            BrightnessSlider(arg::modifier = Modifier().width(200).height(30).testTag("parlaklık"), arg::controller = *controller);
            if (withAlpha.get()) AlphaSlider(arg::modifier = Modifier().width(200).height(30), arg::controller = *controller);
            HueSlider(arg::modifier = Modifier().width(200).height(30).testTag("ton"), arg::controller = *controller);
            AlphaTile(arg::modifier = Modifier().size(40), arg::controller = *controller);
        });
    }, {400, 800});
    ColorPickerController c = *controller;
    // At first the middle: white.
    CHECK(near(c.selectedPoint().x, 100) && near(c.selectedPoint().y, 100) && c.selectedColor() == Color::hsv(0, 0, 1));
    // A tap 90 dp right of the middle: hue 0 (red) at 90% saturation, reported as a tap.
    rule.host().pointerDown({190, 100});
    rule.advanceFrame();
    rule.host().pointerUp({190, 100});
    rule.waitForIdle();
    Color picked = c.selectedColor();
    CHECK(near(picked.red(), 1, 0.01f) && near(picked.green(), 0.1f, 0.01f) && near(picked.blue(), 0.1f, 0.01f));
    CHECK(!finished->empty() && finished->back().source == ColorChangeSource::Tap && finished->back().fromUser);
    CHECK(!changes->empty() && changes->back().color == picked && changes->back().hexCode == detail::hexCode(picked));
    // Beyond the rim: kept on it (full saturation), the angle as it was (below the middle: hue 270).
    slowDrag(rule, {100, 150}, {100, 260});
    CHECK(near(c.selectedPoint().x, 100, 0.5f) && near(c.selectedPoint().y, 200, 0.5f) && near(detail::toHSV(c.selectedColor())[0], 270, 1));
    CHECK(finished->back().source == ColorChangeSource::Drag);
    // By color: blue's point (hue 240 at full saturation); the brightness slider halves it.
    c.selectByColor(colors::Blue, false);
    rule.waitForIdle();
    CHECK(near(c.selectedPoint().x, 50, 0.5f) && near(c.selectedPoint().y, 186.6f, 0.5f) && c.selectedColor() == colors::Blue);
    c.setBrightness(0.5f, false);
    CHECK(c.selectedColor() == Color::hsv(240, 1, 0.5f));
    // A tap at the brightness slider's start (its thumb's 12 dp inset): black.
    Rect bright = rule.onNodeWithTag("parlaklık").node()->bounds();
    rule.host().pointerDown({bright.x + 12, bright.y + 15});
    rule.advanceFrame();
    rule.host().pointerUp({bright.x + 12, bright.y + 15});
    rule.waitForIdle();
    CHECK(near(detail::toHSV(c.selectedColor())[2], 0, 0.01f));
    c.setBrightness(1, false);
    // Alpha, while an alpha slider is there; back to opaque once it goes.
    c.setAlpha(0.5f, false);
    CHECK(near(c.selectedColor().alpha(), 0.5f, 0.01f));
    withAlpha.set(false);
    rule.waitForIdle();
    CHECK(near(c.selectedColor().alpha(), 1, 0.01f));
    // The hue slider's middle: cyan.
    Rect hue = rule.onNodeWithTag("ton").node()->bounds();
    rule.host().pointerDown({hue.x + hue.width / 2, hue.y + 15});
    rule.advanceFrame();
    rule.host().pointerUp({hue.x + hue.width / 2, hue.y + 15});
    rule.waitForIdle();
    CHECK(near(detail::toHSV(c.selectedColor())[0], 180, 1) && near(c.selectedColor().green(), 1, 0.01f) && near(c.selectedColor().red(), 0, 0.01f));
    // Not enabled: nothing changes.
    c.setEnabled(false);
    Color before = c.selectedColor();
    c.selectByColor(colors::Red, false);
    CHECK(c.selectedColor() == before);
}

// ---- Date picker ----------------------------------------------------------------------------

TEST(date_picker_picks_days_months_and_years) {
    using namespace std::chrono;
    std::optional<DatePickerState> state;
    KompozTestRule rule([&] {
        auto s = rememberDatePickerState(std::nullopt, year{2026} / August);
        state = s;
        DatePicker(s, Modifier(), {.strings = DatePickerStrings::turkish(), .today = year{2026} / August / 4});
    }, {400, 800});
    CHECK(rule.onNodeWithText("Ağustos 2026").exists() && rule.onNodeWithText("Tarih seçilmedi").exists());
    // 1 August 2026 is a Saturday: weeks start on Monday, so the 3rd opens the next row.
    Rect first = rule.onNodeWithContentDescription("1 Ağustos 2026").bounds();
    Rect third = rule.onNodeWithContentDescription("3 Ağustos 2026").bounds();
    CHECK(near(third.y, first.y + 48) && third.x < first.x);
    rule.onNodeWithContentDescription("17 Ağustos 2026").performClick();
    CHECK(state->selectedDate() == year{2026} / August / 17 && rule.onNodeWithText("17 Ağu 2026").exists());
    // The day first, then the month and year: they take the picked day along.
    rule.onNodeWithContentDescription("Sonraki ay").performClick();  // the arrow icon
    rule.waitForIdle();
    CHECK(state->displayedMonth() == year{2026} / September && rule.onNodeWithText("Eylül 2026").exists());
    CHECK(state->selectedDate() == year{2026} / September / 17 && rule.onNodeWithText("17 Eyl 2026").exists());
    float y = rule.onNodeWithContentDescription("16 Eylül 2026").bounds().center().y;
    rule.swipe({60, y}, {360, y}, 20);  // back a month
    rule.waitForIdle();
    CHECK(state->displayedMonth() == year{2026} / August && state->selectedDate() == year{2026} / August / 17);
    rule.onNodeWithText("Ağustos 2026").performClick();  // the year grid, around 2026
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("2030").exists() && !rule.onNodeWithContentDescription("1 Ağustos 2026").exists());
    rule.onNodeWithText("2030").performClick();
    rule.waitForIdle();
    CHECK(state->displayedMonth() == year{2030} / August && rule.onNodeWithText("Ağustos 2030").exists() &&
          rule.onNodeWithContentDescription("31 Ağustos 2030").exists());
    CHECK(state->selectedDate() == year{2030} / August / 17 && rule.onNodeWithText("17 Ağu 2030").exists());
    rule.onNodeWithContentDescription("31 Ağustos 2030").performClick();
    rule.onNodeWithContentDescription("Sonraki ay").performClick();  // September has no 31st: its last day
    rule.waitForIdle();
    CHECK(state->selectedDate() == year{2030} / September / 30);
    state->setDisplayedMonth(year{2031} / January);  // from code: only shows the month
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Ocak 2031").exists() && state->selectedDate() == year{2030} / September / 30);
}

TEST(date_picker_takes_a_typed_date_in_input_mode) {
    using namespace std::chrono;
    std::optional<DatePickerState> state;
    KompozTestRule rule([&] {
        auto s = rememberDatePickerState(std::nullopt, year{2026} / August, {2000, 2030});
        state = s;
        DatePicker(s, Modifier(), {.strings = DatePickerStrings::turkish(), .today = year{2026} / August / 4});
    }, {400, 800});
    auto shows = [&](std::string_view text) {
        auto texts = rule.drawnTexts();
        return std::find(texts.begin(), texts.end(), text) != texts.end();
    };
    auto says = [&](std::string_view text) {  // across the lines it wraps over
        std::string all;
        for (const auto& t : rule.drawnTexts()) all += t + " ";
        return all.find(text) != std::string::npos;
    };
    rule.onNodeWithContentDescription("Metin girişine geç").performClick();  // the pencil by the headline
    rule.waitForIdle();
    CHECK(state->displayMode() == DisplayMode::Input && rule.onNodeWithText("Girilen tarih").exists() && !rule.onNodeWithText("Ağustos 2026").exists());
    LayoutNode* field = rule.onNodeWithContentDescription("Tarih").node();
    CHECK(field != nullptr);
    tap(rule, rule.onNodeWithContentDescription("Tarih").bounds().center());
    rule.host().textInput("1508");  // half typed: the separators show, nothing picked yet
    rule.waitForIdle();
    CHECK(shows("15.08.") && !state->selectedDate());
    rule.host().textInput("2026");
    rule.waitForIdle();
    CHECK(shows("15.08.2026") && state->selectedDate() == year{2026} / August / 15 && shows("15 Ağu 2026"));
    rule.host().textInput("7");  // a ninth digit: refused
    rule.waitForIdle();
    CHECK(shows("15.08.2026") && state->selectedDate() == year{2026} / August / 15);
    rule.host().keyDown(Key::Backspace);  // a digit short again: nothing picked
    rule.waitForIdle();
    CHECK(shows("15.08.202") && !state->selectedDate());
    rule.host().keyDown(Key::A, {.ctrl = true});
    rule.host().textInput("31022026");  // no such day
    rule.waitForIdle();
    CHECK(!state->selectedDate() && says("Tarih beklenen kalıpla eşleşmiyor: DD.MM.YYYY"));
    rule.host().keyDown(Key::A, {.ctrl = true});
    rule.host().textInput("01012040");  // past the year range
    rule.waitForIdle();
    CHECK(!state->selectedDate() && says("Tarih beklenen yıl aralığının dışında: 2000 - 2030"));
    rule.host().keyDown(Key::A, {.ctrl = true});
    rule.host().textInput("09122027");
    rule.waitForIdle();
    rule.onNodeWithContentDescription("Takvime geç").performClick();  // back to the calendar, on the typed month
    rule.waitForIdle();
    CHECK(state->displayMode() == DisplayMode::Picker && state->selectedDate() == year{2027} / December / 9 &&
          rule.onNodeWithText("Aralık 2027").exists());
}

TEST(date_picker_dialog_confirms_the_date) {
    using namespace std::chrono;
    auto open = mutableStateOf(true);
    std::optional<year_month_day> confirmed;
    KompozTestRule rule([&] {
        if (!open.get()) return;
        auto s = rememberDatePickerState(year{2026} / March / 5);
        DatePickerDialog([&] { open.set(false); },
                         [&, s] { TextButton([&, s] { confirmed = s.selectedDate(); open.set(false); }, [] { Text("Tamam"); }); },
                         [&] { TextButton([&] { open.set(false); }, [] { Text("Vazgeç"); }); },
                         [&] { DatePicker(s, Modifier().testTag("seçici"), {.strings = DatePickerStrings::turkish()}); });
    }, {400, 800});
    CHECK(rule.onNodeWithText("5 Mar 2026").exists() && rule.onNodeWithText("Mart 2026").exists());
    Rect picker = rule.onNodeWithTag("seçici").bounds();
    CHECK(near(picker.width, 360) && near(picker.x, 20));  // 360 dp, as Compose's (not 48 dp in from the sides)
    rule.onNodeWithContentDescription("20 Mart 2026").performClick();
    rule.onNodeWithText("Tamam").performClick();
    rule.waitForIdle();
    CHECK(confirmed == year{2026} / March / 20 && !open.peek() && rule.host().overlayCount() == 0);
}


TEST(date_range_picker_takes_typed_dates_in_input_mode) {
    using namespace std::chrono;
    std::optional<DateRangePickerState> state;
    KompozTestRule rule([&] {
        auto s = rememberDateRangePickerState(std::nullopt, std::nullopt, year{2026} / August, {1900, 2100}, DisplayMode::Input);
        state = s;
        DateRangePicker(s, Modifier(), {.strings = DatePickerStrings::turkish()});
    }, {360, 800});
    auto says = [&](std::string_view text) {
        std::string all;
        for (const auto& t : rule.drawnTexts()) all += t + " ";
        return all.find(text) != std::string::npos;
    };
    auto type = [&](const char* field, const char* digits) {
        tap(rule, rule.onNodeWithContentDescription(field).bounds().center());
        rule.host().keyDown(Key::A, {.ctrl = true});
        rule.host().textInput(digits);
        rule.waitForIdle();
    };
    CHECK(rule.onNodeWithContentDescription("Başlangıç").exists() && rule.onNodeWithContentDescription("Bitiş").exists());
    type("Başlangıç", "10082026");
    CHECK(state->selectedStartDate() == year{2026} / August / 10 && !state->selectedEndDate());
    type("Bitiş", "05082026");  // before the start: said, not picked
    CHECK(says("Geçersiz tarih aralığı girişi") && !state->selectedEndDate());
    type("Bitiş", "20082026");
    CHECK(!says("Geçersiz tarih aralığı girişi") && state->selectedEndDate() == year{2026} / August / 20);
    type("Başlangıç", "25082026");  // after the end: the start isn't picked; the end typed stays its own
    CHECK(says("Geçersiz tarih aralığı girişi") && !state->selectedStartDate());
    type("Başlangıç", "12082026");  // fixed: the range again, with the end typed before
    CHECK(state->selectedStartDate() == year{2026} / August / 12 && state->selectedEndDate() == year{2026} / August / 20);
    rule.onNodeWithContentDescription("Takvime geç").performClick();
    rule.waitForIdle();
    CHECK(state->displayMode() == DisplayMode::Picker && rule.onNodeWithText("Ağustos 2026").exists());
    // Two long dates in the headline: they give way, the mode button stays in the picker at its end.
    Rect button = rule.onNodeWithContentDescription("Metin girişine geç").bounds();
    CHECK(near(button.right(), 360 - 12 - 12) && near(button.width, 24));  // its icon, all of it, 12 dp in its button's end
    // The start all of it (and the end cut off first, if they don't both fit).
    CHECK(near(rule.onNodeWithText("12 Ağu 2026").bounds().width, 11 * 11));
}

TEST(date_range_picker_picks_a_range) {
    using namespace std::chrono;
    std::optional<DateRangePickerState> state;
    KompozTestRule rule([&] {
        auto s = rememberDateRangePickerState(std::nullopt, std::nullopt, year{2026} / August);
        state = s;
        DateRangePicker(s, Modifier(), {.strings = DatePickerStrings::turkish(), .today = year{2026} / August / 4});
    }, {400, 800});
    auto day = [&](const char* d) { return rule.onNodeWithContentDescription(d); };
    auto stateOf = [&](const char* d) {
        auto* n = day(d).node();
        auto* s = n ? n->modifier.find<SemanticsElement>() : nullptr;
        return s ? s->properties.stateDescription : std::string("?");
    };
    auto next = [&] {
        rule.onNodeWithContentDescription("Sonraki ay").performClick();
        rule.waitForIdle();
    };
    auto pickYear = [&](const char* shown, const char* y) {
        rule.onNodeWithText(shown).performClick();
        rule.waitForIdle();
        rule.onNodeWithText(y).performClick();
        rule.waitForIdle();
    };
    CHECK(rule.onNodeWithText("Başlangıç").exists() && rule.onNodeWithText("Bitiş").exists() && rule.onNodeWithText("Ağustos 2026").exists());
    // The start like a DatePicker: the day first, then the month and the year take it along.
    day("12 Ağustos 2026").performClick();
    CHECK(state->selectedStartDate() == year{2026} / August / 12 && !state->selectedEndDate() && rule.onNodeWithText("12 Ağu 2026").exists());
    next();
    CHECK(state->selectedStartDate() == year{2026} / September / 12);
    pickYear("Eylül 2026", "2027");
    CHECK(state->selectedStartDate() == year{2027} / September / 12 && rule.onNodeWithText("12 Eyl 2027").exists());
    // Then the end, on its tab: days before the start can't be picked.
    rule.onNodeWithContentDescription("Bitiş").performClick();
    day("1 Eylül 2027").performClick();
    CHECK(!state->selectedEndDate());
    day("20 Eylül 2027").performClick();
    CHECK(state->selectedEndDate() == year{2027} / September / 20 && stateOf("15 Eylül 2027") == "Aralıkta");
    next();  // takes the end along, not the start
    CHECK(state->selectedStartDate() == year{2027} / September / 12 && state->selectedEndDate() == year{2027} / October / 20);
    CHECK(stateOf("15 Ekim 2027") == "Aralıkta" && stateOf("21 Ekim 2027").empty() && rule.onNodeWithText("20 Eki 2027").exists());
    // Back on the start's tab, its month shows; a start moved past the end drops the end.
    rule.onNodeWithContentDescription("Başlangıç").performClick();
    rule.waitForIdle();
    CHECK(state->displayedMonth() == year{2027} / September && stateOf("12 Eylül 2027") == "Seçili");
    pickYear("Eylül 2027", "2028");
    CHECK(state->selectedStartDate() == year{2028} / September / 12 && !state->selectedEndDate() && rule.onNodeWithText("Bitiş").exists());
    state->setSelection(year{2026} / May / 9, year{2026} / May / 1);  // an end before the start is dropped
    CHECK(state->selectedStartDate() == year{2026} / May / 9 && !state->selectedEndDate());
}

TEST(time_picker_dial_picks_hours_then_minutes) {
    std::optional<TimePickerState> state;
    KompozTestRule rule([&] {
        auto s = rememberTimePickerState(9, 30);
        state = s;
        TimePicker(s, Modifier(), {.hourLabel = "Saat", .minuteLabel = "Dakika", .layoutType = TimePickerLayoutType::Vertical});
    }, {400, 800});
    // 24-hour dial: 12, 1..11 outside, 00, 13..23 inside.
    Rect twelve = rule.onNodeWithText("12").bounds(), zero = rule.onNodeWithText("00").bounds();
    CHECK(rule.onNodeWithText("09").exists() && near(twelve.center().x, zero.center().x) && near(zero.y - twelve.y, 32));
    rule.onNodeWithText("15").performClick();  // the inner ring
    rule.waitForIdle();
    CHECK(state->hour() == 15 && state->selection() == TimePickerSelectionMode::Minute);
    CHECK(rule.onNodeWithText("55").exists() && !rule.onNodeWithText("23").exists());  // the minutes now
    // Drag round to 22 past: the minute follows the finger; letting go keeps to the minutes.
    Offset top = rule.onNodeWithText("00").bounds().center(), left = rule.onNodeWithText("45").bounds().center();
    Offset center{top.x, left.y};
    auto onDial = [&](float minute, float r) {
        float a = minute * std::numbers::pi_v<float> / 30;
        return Offset{center.x + r * std::sin(a), center.y - r * std::cos(a)};
    };
    rule.swipe(onDial(15, 90), onDial(22.2f, 90), 10);
    rule.waitForIdle();
    CHECK(state->minute() == 22 && state->selection() == TimePickerSelectionMode::Minute);
    Offset beside40 = onDial(41.4f, 101);  // a tap beside 40 picks 40
    rule.host().pointerDown(beside40);
    rule.host().pointerUp(beside40);
    rule.waitForIdle();
    CHECK(state->minute() == 40);
    // Back to the hours with the hour box; a drag that ends on the outer 3 picks 3 and moves on.
    rule.onNodeWithContentDescription("Saat").performClick();
    CHECK(state->selection() == TimePickerSelectionMode::Hour && rule.onNodeWithText("23").exists());
    rule.swipe(onDial(30, 70), onDial(15, 100), 10);
    rule.waitForIdle();
    CHECK(state->hour() == 3 && state->minute() == 40 && state->selection() == TimePickerSelectionMode::Minute);
    CHECK(rule.onNodeWithText("03").exists() && rule.onNodeWithText("40").exists());
}

TEST(time_picker_lays_out_side_by_side_in_landscape) {
    KompozTestRule rule([&] { TimePicker(rememberTimePickerState(9, 30, false)); }, {800, 400});
    Rect hour = rule.onNodeWithText("09").bounds(), minute = rule.onNodeWithText("30").bounds();
    Rect am = rule.onNodeWithText("AM").bounds(), twelve = rule.onNodeWithText("12").bounds();
    CHECK(near(hour.y, minute.y) && minute.x > hour.right());  // the time in a row...
    CHECK(am.y > hour.bottom() && twelve.x > minute.right() + 52);  // ...over the period, the dial beside
}

TEST(time_picker_twelve_hour_clock) {
    std::optional<TimePickerState> state;
    KompozTestRule rule([&] {
        auto s = rememberTimePickerState(21, 5, false);
        state = s;
        TimePicker(s, Modifier(), {.am = "ÖÖ", .pm = "ÖS", .layoutType = TimePickerLayoutType::Vertical});
    }, {400, 800});
    CHECK(rule.onNodeWithText("09").exists() && rule.onNodeWithText("05").exists() && !rule.onNodeWithText("00").exists());
    rule.onNodeWithText("ÖÖ").performClick();
    CHECK(state->hour() == 9);
    rule.onNodeWithText("12").performClick();  // 12 in the morning
    rule.waitForIdle();
    CHECK(state->hour() == 0 && rule.onNodeWithText("12").exists() && state->selection() == TimePickerSelectionMode::Minute);
    rule.onNodeWithText("ÖS").performClick();
    CHECK(state->hour() == 12);
}

TEST(library_strings_follow_the_hosts_language_and_local_overrides) {
    CHECK(Strings::forLanguage("tr") == Strings::turkish() && Strings::forLanguage("tr_TR.UTF-8") == Strings::turkish());
    CHECK(Strings::forLanguage("TR-tr") == Strings::turkish() && Strings::forLanguage("en") == Strings::english());
    CHECK(Strings::forLanguage("trk") == Strings::english() && Strings::forLanguage("t") == Strings::english() &&
          Strings::forLanguage("th") == Strings::english() && Strings::forLanguage("") == Strings::english());
    CHECK(Strings::forLanguage(std::string_view("trk", 2)) == Strings::turkish());  // only the view's two letters
    CHECK(Strings::turkish().language == "tr" && Strings::english().language == "en" && !(Strings::turkish() == Strings::english()));
    Strings mine = Strings::english();
    mine.open = "Unfold";
    KompozTestRule rule([&] {
        Column(Modifier(), [=, &mine] {
            ExposedDropdownMenuDefaults::TrailingIcon(false);
            KompozitionLocalProvider({LocalStrings.provides(mine)}, [] { ExposedDropdownMenuDefaults::TrailingIcon(false); });
        });
    });
    CHECK(rule.onAllNodesWithContentDescription("Open").size() == 1 && rule.onNodeWithContentDescription("Unfold").exists());  // English by default
    rule.host().setStrings(Strings::turkish());  // a Turkish system
    rule.waitForIdle();
    CHECK(rule.onNodeWithContentDescription("Aç").exists() && !rule.onNodeWithContentDescription("Open").exists() && rule.onNodeWithContentDescription("Unfold").exists());
    rule.host().setStrings(Strings::forLanguage("en-US"));
    rule.waitForIdle();
    CHECK(rule.onNodeWithContentDescription("Open").exists() && !rule.onNodeWithContentDescription("Aç").exists());
}

TEST(pickers_take_their_texts_from_local_strings_unless_given) {
    using namespace std::chrono;
    auto turkish = mutableStateOf(false);
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalStrings.provides(turkish.get() ? Strings::turkish() : Strings::english())}, [&] {
            Column(Modifier(), [=] {
                DatePicker(rememberDatePickerState(year{2026} / August / 17, year{2026} / August), Modifier(),
                           {.today = year{2026} / August / 4});
                TimePicker(rememberTimePickerState(21, 5, false), Modifier(),
                           {.pm = "Akşam", .minuteLabel = "Dk", .layoutType = TimePickerLayoutType::Vertical});
                TimeInput(rememberTimePickerState(10, 30), Modifier().testTag("input"));
                DateRangePicker(rememberDateRangePickerState(std::nullopt, std::nullopt, year{2026} / March), Modifier().height(500));
            });
        });
    }, {400, 2400});
    auto stateOf = [&](const char* d) {
        auto* n = rule.onNodeWithContentDescription(d).node();
        auto* s = n ? n->modifier.find<SemanticsElement>() : nullptr;
        return s ? s->properties.stateDescription : std::string("?");
    };
    CHECK(rule.onNodeWithText("August 2026").exists() && rule.onNodeWithContentDescription("Next month").exists() && stateOf("August 17, 2026") == "Selected");
    CHECK(rule.onNodeWithText("AM").exists() && rule.onNodeWithText("Akşam").exists() && !rule.onNodeWithText("PM").exists());
    CHECK(rule.onNodeWithContentDescription("Hour").exists() && rule.onNodeWithContentDescription("Dk").exists());
    CHECK(rule.onAllNodesWithText("Hour").size() > 0);  // TimeInput's field label
    CHECK(rule.onNodeWithText("March 2026").exists() && rule.onNodeWithText("Select dates").exists());
    turkish.set(true);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Ağustos 2026").exists() && rule.onNodeWithContentDescription("Sonraki ay").exists() && stateOf("17 Ağustos 2026") == "Seçili");
    CHECK(rule.onNodeWithText("ÖÖ").exists() && rule.onNodeWithText("Akşam").exists() && !rule.onNodeWithText("AM").exists());
    CHECK(rule.onNodeWithContentDescription("Saat").exists() && rule.onNodeWithContentDescription("Dk").exists());
    CHECK(rule.onAllNodesWithText("Saat").size() > 0 && !rule.onNodeWithText("Hour").exists() && !rule.onNodeWithContentDescription("Hour").exists());
    CHECK(rule.onNodeWithText("Mart 2026").exists() && !rule.onNodeWithText("Select dates").exists());
}

TEST(time_input_types_hours_and_minutes) {
    std::optional<TimePickerState> state;
    KompozTestRule rule([&] {
        auto s = rememberTimePickerState(9, 30);
        state = s;
        TimeInput(s, Modifier(), {.hourLabel = "Saat", .minuteLabel = "Dakika"});
    }, {400, 800});
    CHECK(rule.onNodeWithText("Saat").exists() && rule.onNodeWithText("Dakika").exists());
    auto retype = [&](const char* shown, const char* typed) {
        auto field = rule.onNodeWithText(shown);
        field.performClick().performKey(Key::End).performKey(Key::Backspace).performKey(Key::Backspace);
        field.performTextInput(typed);
    };
    retype("09", "14");
    CHECK(state->hour() == 14);
    rule.onNodeWithText("14").performTextInput("7");  // "147": typing into a full field starts it over
    CHECK(state->hour() == 7 && rule.onNodeWithText("7").exists());
    rule.onNodeWithText("7").performTextInput("5");  // 75 isn't an hour: 5
    CHECK(state->hour() == 5 && rule.onNodeWithText("5").exists());
    retype("30", "45");  // leaving the hour field writes it out in full
    CHECK(state->minute() == 45 && rule.onNodeWithText("05").exists());
    rule.onNodeWithText("45").performTextInput("9");
    CHECK(state->minute() == 9);
    rule.onNodeWithText("9").performTextInput("5");  // 95 isn't a minute either; 5 is
    CHECK(state->minute() == 5);
    rule.onNodeWithText("5").performKey(Key::Backspace);  // emptied: the time stays as it was
    CHECK(state->minute() == 5 && !rule.onNodeWithText("5").exists());
    rule.host().textInput("x");  // not a digit
    rule.waitForIdle();
    CHECK(state->minute() == 5 && !rule.onNodeWithText("x").exists());
    rule.host().textInput("7");
    rule.waitForIdle();
    CHECK(state->minute() == 7 && rule.onNodeWithText("7").exists());
}

TEST(time_picker_dialog_switches_modes_and_confirms) {
    auto open = mutableStateOf(true);
    std::optional<std::pair<int, int>> confirmed;
    KompozTestRule rule([&] {
        if (!open.get()) return;
        auto s = rememberTimePickerState(8, 15);
        auto typing = remember([] { return mutableStateOf(false); });
        TimePickerDialog([&] { open.set(false); },
                         {.title = [] { Text("Saat seçin"); },
                          .confirmButton = [&, s] {
                              TextButton([&, s] { confirmed = std::pair(s.hour(), s.minute()); open.set(false); }, [] { Text("Tamam"); });
                          },
                          .dismissButton = [&] { TextButton([&] { open.set(false); }, [] { Text("İptal"); }); },
                          .modeToggleButton = [typing] {
                              IconButton([typing] { typing.set(!typing.get()); },
                                         [typing] { Icon(typing.get() ? Icons::Filled::Schedule : Icons::Filled::Keyboard, "Mod"); });
                          }},
                         [&] {
                             if (typing.get())
                                 TimeInput(s, Modifier(), {.hourLabel = "Saat", .minuteLabel = "Dakika"});
                             else
                                 TimePicker(s, Modifier(), {.hourLabel = "Saat", .minuteLabel = "Dakika", .layoutType = TimePickerLayoutType::Vertical});
                         });
    }, {400, 800});
    CHECK(rule.onNodeWithText("Saat seçin").exists() && rule.onNodeWithText("12").exists());
    rule.onNodeWithText("20").performClick();
    rule.waitForIdle();
    rule.onNodeWithContentDescription("Mod").performClick();
    CHECK(!rule.onNodeWithText("12").exists() && rule.onNodeWithText("Dakika").exists() && rule.onNodeWithText("20").exists());
    rule.onNodeWithText("Tamam").performClick();
    CHECK(confirmed == std::pair(20, 15) && !open.peek() && rule.host().overlayCount() == 0);
}

TEST(lifecycle_steps_through_its_events_and_new_observers_catch_up) {
    using S = LifecycleState;
    using E = LifecycleEvent;
    Lifecycle lifecycle;
    std::vector<E> first, second;
    auto a = lifecycle.addObserver([&](E e) { first.push_back(e); });
    CHECK(a && first.empty() && lifecycle.currentState() == S::Initialized);  // the handle is something: `if (handle)` holds
    lifecycle.setCurrentState(S::Resumed);  // one step at a time
    CHECK((first == std::vector{E::OnCreate, E::OnStart, E::OnResume}) && lifecycle.currentStateFlow().value() == S::Resumed);
    lifecycle.setCurrentState(S::Created);
    CHECK((first == std::vector{E::OnCreate, E::OnStart, E::OnResume, E::OnPause, E::OnStop}));
    auto b = lifecycle.addObserver([&](E e) { second.push_back(e); });  // brought up to now at once
    CHECK((second == std::vector{E::OnCreate}));
    lifecycle.setCurrentState(S::Initialized);  // no way back: it stays created
    CHECK(lifecycle.currentState() == S::Created && first.size() == 5);
    a.reset();  // removed
    lifecycle.setCurrentState(S::Started);
    CHECK(first.size() == 5 && (second == std::vector{E::OnCreate, E::OnStart}));
    lifecycle.setCurrentState(S::Destroyed);
    CHECK((second == std::vector{E::OnCreate, E::OnStart, E::OnStop, E::OnDestroy}) && lifecycle.currentState() == S::Destroyed);
    lifecycle.setCurrentState(S::Resumed);  // destroyed is for good
    std::vector<E> late;
    auto c = lifecycle.addObserver([&](E e) { late.push_back(e); });
    CHECK(lifecycle.currentState() == S::Destroyed && second.size() == 4 && late.empty());
    Lifecycle never;  // never created: destroying it tells nothing
    auto d = never.addObserver([&](E e) { late.push_back(e); });
    never.setCurrentState(S::Destroyed);
    CHECK(late.empty() && never.currentState() == S::Destroyed);
}

TEST(lifecycle_effects_follow_the_app_lifecycle) {
    std::vector<std::string> log;
    int resumed = 0;
    auto shown = mutableStateOf(true);
    auto label = mutableStateOf(std::string("a"));
    KompozTestRule rule([&] {
        static const char* names[] = {"destroyed", "initialized", "created", "started", "resumed"};
        Text(names[int(currentLifecycleOwner()->lifecycle().currentStateAsState())]);
        if (!shown.get()) return;
        std::string l = label.get();
        LifecycleEventEffect(LifecycleEvent::OnResume, [&resumed] { ++resumed; });
        LifecycleStartEffect(0, [&log, l]() -> std::function<void()> {
            log.push_back("start " + l);
            return [&log, l] { log.push_back("stop " + l); };
        });
        LifecycleResumeEffect(0, [&log, l]() -> std::function<void()> {
            log.push_back("resume " + l);
            return [&log, l] { log.push_back("pause " + l); };
        });
    });
    CHECK(rule.onNodeWithText("resumed").exists() && resumed == 1 && (log == std::vector<std::string>{"start a", "resume a"}));
    log.clear();
    rule.host().setLifecycleState(LifecycleState::Started);  // told at once, not on the next frame
    CHECK((log == std::vector<std::string>{"pause a"}) && resumed == 1);
    rule.host().setLifecycleState(LifecycleState::Created);
    CHECK((log == std::vector<std::string>{"pause a", "stop a"}));
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("created").exists());
    label.set("b");  // the latest effect runs (keyed the same, not restarted)
    rule.waitForIdle();
    log.clear();
    rule.host().setLifecycleState(LifecycleState::Resumed);
    CHECK((log == std::vector<std::string>{"start b", "resume b"}) && resumed == 2);
    log.clear();
    shown.set(false);  // leaving the composition while resumed: stopped
    rule.waitForIdle();
    CHECK(log.size() == 2 && std::ranges::count(log, "pause b") == 1 && std::ranges::count(log, "stop b") == 1);
    log.clear();
    rule.host().setLifecycleState(LifecycleState::Started);
    CHECK(log.empty() && resumed == 2);
}

TEST(collect_as_state_with_lifecycle_stops_collecting_in_the_background) {
    MutableStateFlow<int> flow(1);
    KompozTestRule rule([&] {
        Text(std::format("değer {}", collectAsStateWithLifecycle(StateFlow<int>(flow))));
        Text(std::format("ön {}", collectAsStateWithLifecycle(StateFlow<int>(flow), LifecycleState::Resumed)));
    });
    CHECK(rule.onNodeWithText("değer 1").exists() && flow.subscriptionCount() == 2);
    flow.setValue(2);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("değer 2").exists() && rule.onNodeWithText("ön 2").exists());
    rule.host().setLifecycleState(LifecycleState::Started);  // paused: the Resumed one lets go
    CHECK(flow.subscriptionCount() == 1);
    flow.setValue(3);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("değer 3").exists() && rule.onNodeWithText("ön 2").exists());
    rule.host().setLifecycleState(LifecycleState::Created);  // in the background: neither collects
    CHECK(flow.subscriptionCount() == 0);
    flow.setValue(4);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("değer 3").exists() && rule.onNodeWithText("ön 2").exists());
    rule.host().setLifecycleState(LifecycleState::Resumed);  // back: they catch up
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("değer 4").exists() && rule.onNodeWithText("ön 4").exists() && flow.subscriptionCount() == 2);
}

TEST(nav_entries_have_lifecycles_capped_by_the_nav_host) {
    using S = LifecycleState;
    std::optional<NavController> controller;
    auto hosted = mutableStateOf(true);
    std::vector<std::string> log;
    std::shared_ptr<const NavBackStackEntry> a, b;
    {
        KompozTestRule rule([&] {
            auto nav = rememberNavController();
            controller = nav;
            if (!hosted.get()) return;
            NavHost(nav, "a", Modifier().fillMaxSize(), [&](NavGraphBuilder& graph) {
                graph.kompozable("a", [&](const NavBackStackEntry& e) {
                    CHECK(currentLifecycleOwner().get() == static_cast<const LifecycleOwner*>(&e));  // the entry's
                    LifecycleResumeEffect(0, [&log]() -> std::function<void()> {
                        log.push_back("a resume");
                        return [&log] { log.push_back("a pause"); };
                    });
                    Text("ekran a");
                });
                graph.kompozable("b", [&](const NavBackStackEntry&) {
                    LifecycleStartEffect(0, [&log]() -> std::function<void()> {
                        log.push_back("b start");
                        return [&log] { log.push_back("b stop"); };
                    });
                    Text("ekran b");
                });
                graph.kompozable("c", [](const NavBackStackEntry&) { Text("ekran c"); });
            });
        });
        NavController nav = *controller;
        a = nav.currentBackStackEntry();
        CHECK(a->lifecycle().currentState() == S::Resumed && (log == std::vector<std::string>{"a resume"}));
        nav.navigate("b");
        rule.advanceTimeBy(16);  // the transition runs: both started
        b = nav.currentBackStackEntry();
        CHECK(a->lifecycle().currentState() == S::Started && b->lifecycle().currentState() == S::Started);
        CHECK((log == std::vector<std::string>{"a resume", "a pause", "b start"}));
        rule.waitForIdle();  // done: b resumed, a waits on the back stack
        CHECK(a->lifecycle().currentState() == S::Created && b->lifecycle().currentState() == S::Resumed);
        // The app going to the background takes the entries with it, at once; back, only up to theirs.
        rule.host().setLifecycleState(S::Created);
        CHECK(b->lifecycle().currentState() == S::Created && log.back() == "b stop");
        rule.host().setLifecycleState(S::Resumed);
        CHECK(b->lifecycle().currentState() == S::Resumed && a->lifecycle().currentState() == S::Created && log.back() == "b start");
        nav.popBackStack();
        rule.waitForIdle();  // popped and gone: destroyed
        CHECK(b->lifecycle().currentState() == S::Destroyed && a->lifecycle().currentState() == S::Resumed);
        CHECK(log.back() == "a resume" && std::ranges::count(log, "b stop") == 2);
        // A stack saved (tabs) waits created, not destroyed: restored, the same entry resumes.
        nav.navigate("b");
        rule.waitForIdle();
        auto saved = nav.currentBackStackEntry();
        nav.navigate("c", {.popUpTo = "a", .saveState = true});
        rule.waitForIdle();
        CHECK(saved->lifecycle().currentState() == S::Created && nav.currentBackStackEntry()->lifecycle().currentState() == S::Resumed);
        auto c = nav.currentBackStackEntry();
        nav.navigate("b", {.popUpTo = "a", .saveState = true, .restoreState = true});
        rule.waitForIdle();
        CHECK(nav.currentBackStackEntry() == saved && saved->lifecycle().currentState() == S::Resumed && c->lifecycle().currentState() == S::Created);
        nav.popBackStack();
        rule.waitForIdle();
        hosted.set(false);  // the NavHost leaves: its screens are no longer shown
        rule.waitForIdle();
        CHECK(a->lifecycle().currentState() == S::Created && log.back() == "a pause");
        hosted.set(true);
        rule.waitForIdle();
        CHECK(a->lifecycle().currentState() == S::Resumed);
    }
    CHECK(a->lifecycle().currentState() == S::Destroyed);  // with the app
}

namespace {
Offset centerOf(const Rect& r) { return {r.x + r.width / 2, r.y + r.height / 2}; }
// Collects a source's interactions (while composed) into `log`.
void LogInteractions(const MutableInteractionSource& source, std::vector<Interaction::Type>& log, CallSite site = CallSite::current()) {
    kompozable(site, [&] {
        LaunchedEffect(source, [source, &log]() -> Task {
            co_await source.interactions().collect([&log](const Interaction& i) { log.push_back(i.type); });
        });
    });
}
} // namespace

TEST(interaction_source_hears_presses_releases_cancels_and_keyboard_clicks) {
    using T = Interaction::Type;
    MutableInteractionSource source;
    std::vector<T> log;
    int clicks = 0;
    auto shown = mutableStateOf(true);
    KompozTestRule rule([&] {
        LogInteractions(source, log);
        Column([=, &clicks, &source] {
            if (shown.get())
                Button([&] { ++clicks; }, Modifier().testTag("düğme"), interactionSource = source,
                       [=, &source] { Text(source.collectIsPressedAsState() ? "basılı" : "serbest"); });
            Box(Modifier().size(100).testTag("boş"));
        });
    });
    Offset c = centerOf(rule.onNodeWithTag("düğme").bounds());
    rule.host().pointerDown(c);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("basılı").exists() && (log == std::vector{T::Press}));
    rule.host().pointerUp(c);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("serbest").exists() && (log == std::vector{T::Press, T::Release}) && clicks == 1);
    log.clear();
    Offset away = centerOf(rule.onNodeWithTag("boş").bounds());
    rule.host().pointerDown(c);  // slid off before letting go: a cancel, no click
    rule.host().pointerMove(away);
    rule.host().pointerUp(away);
    rule.waitForIdle();
    CHECK((log == std::vector{T::Press, T::Cancel}) && clicks == 1 && !source.collectIsPressedAsState());
    log.clear();
    rule.host().keyDown(Key::Tab);  // the keyboard: focused, then Enter is a press and its release
    rule.host().keyDown(Key::Enter);
    rule.waitForIdle();
    CHECK((log == std::vector{T::Focus, T::Press, T::Release}) && clicks == 2 && source.collectIsFocusedAsState());
    rule.host().pointerDown(away);  // pointing elsewhere ends the keyboard focus
    rule.host().pointerUp(away);
    rule.waitForIdle();
    CHECK(log.back() == T::Unfocus && !source.collectIsFocusedAsState());
    log.clear();
    rule.host().keyDown(Key::Tab);  // gone while focused: an unfocus
    rule.waitForIdle();
    shown.set(false);
    rule.waitForIdle();
    CHECK((log == std::vector{T::Focus, T::Unfocus}) && !source.collectIsFocusedAsState());
    shown.set(true);
    rule.waitForIdle();
    log.clear();
    rule.host().pointerDown(c);  // gone while pressed: a cancel
    rule.waitForIdle();
    shown.set(false);
    rule.waitForIdle();
    CHECK((log == std::vector{T::Press, T::Cancel}) && !source.collectIsPressedAsState());
    rule.host().pointerUp(c);
    // One's own: a press, then its release, by the same id.
    Interaction press = Interaction::press({3, 4});
    source.tryEmit(press);
    CHECK(source.collectIsPressedAsState() && source.pressPosition().x == 3 && press.release().id == press.id);
    source.tryEmit(Interaction::press());
    source.tryEmit(press.release());
    CHECK(source.collectIsPressedAsState());  // the other press goes on
}

TEST(hover_interactions_follow_the_mouse_only) {
    MutableInteractionSource box, button;
    KompozTestRule rule([&] {
        Column([=, &box, &button] {
            Box(Modifier().size(200).hoverable(box).testTag("kutu"), [=, &button] {
                Button([] {}, Modifier().testTag("düğme"), interactionSource = button, [] { Text("bas"); });
            });
            Box(Modifier().size(100).testTag("dışarı"));
            Text(std::format("kutu {} düğme {}", box.collectIsHoveredAsState(), button.collectIsHoveredAsState()));
        });
    });
    Rect k = rule.onNodeWithTag("kutu").bounds();
    Offset onButton = centerOf(rule.onNodeWithTag("düğme").bounds()), inBox{k.x + 190, k.y + 190}, out = centerOf(rule.onNodeWithTag("dışarı").bounds());
    rule.host().pointerMove(inBox);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("kutu true düğme false").exists());
    rule.host().pointerMove(onButton);  // over both
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("kutu true düğme true").exists());
    rule.host().pointerMove(out);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("kutu false düğme false").exists());
    rule.host().pointerMove(onButton);
    rule.host().pointerExit();  // the mouse left the window
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("kutu false düğme false").exists());
    rule.host().pointerMove(onButton);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("kutu true düğme true").exists());
    rule.host().pointerDown(onButton);  // a finger: no hover (and the mouse's ends)
    rule.host().pointerUp(onButton);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("kutu false düğme false").exists());
}

TEST(a_press_in_a_scrollable_shows_after_the_tap_timeout) {
    using T = Interaction::Type;
    MutableInteractionSource inList, outside;
    std::vector<T> listLog, outsideLog;
    int clicks = 0;
    KompozTestRule rule([&] {
        LogInteractions(inList, listLog);
        LogInteractions(outside, outsideLog);
        Column([=, &clicks, &inList, &outside] {
            Column(Modifier().height(300).verticalScroll(rememberScrollState()), [=, &clicks, &inList] {
                Box(Modifier().size(200, 60).testTag("içeride").clickable([&] { ++clicks; }, {.interactionSource = inList}));
                Box(Modifier().height(1000));
            });
            Box(Modifier().size(200, 60).testTag("dışarıda").clickable([] {}, {.interactionSource = outside}));
        });
    });
    // Held in a scrollable: shown once the tap timeout (100 ms) is over.
    Offset in = rule.onNodeWithTag("içeride").bounds().center();
    rule.host().pointerDown(in, -1, 0, KompozHost::PointerType::Touch);
    rule.advanceTimeBy(50);
    CHECK(listLog.empty());  // (a frame on, it would be heard: see outside)
    rule.advanceTimeBy(80);
    CHECK((listLog == std::vector{T::Press}));
    rule.host().pointerUp(in);
    rule.waitForIdle();
    CHECK((listLog == std::vector{T::Press, T::Release}) && clicks == 1);
    // A quick tap: pressed and let go at once, and clicked.
    listLog.clear();
    rule.host().pointerDown(in, -1, 0, KompozHost::PointerType::Touch);
    rule.host().pointerUp(in);
    rule.waitForIdle();
    CHECK((listLog == std::vector{T::Press, T::Release}) && clicks == 2);
    // Waited for: the press's own deadline wakes it.
    listLog.clear();
    rule.host().pointerDown(in, -1, 0, KompozHost::PointerType::Touch);
    rule.waitForIdle();
    CHECK((listLog == std::vector{T::Press}));
    rule.host().pointerUp(in);
    rule.waitForIdle();
    // Outside a scrollable, or with a mouse: at once.
    Offset out = rule.onNodeWithTag("dışarıda").bounds().center();
    rule.host().pointerDown(out, -1, 0, KompozHost::PointerType::Touch);
    rule.advanceFrame();  // (heard a frame on: well within the timeout)
    CHECK((outsideLog == std::vector{T::Press}));
    rule.host().pointerUp(out);
    rule.waitForIdle();
    listLog.clear();
    rule.host().pointerDown(in, -1, 0, KompozHost::PointerType::Mouse);
    rule.advanceFrame();
    CHECK((listLog == std::vector{T::Press}));
    rule.host().pointerUp(in);
    rule.waitForIdle();
}

TEST(scrollable_states_hear_the_users_drags) {
    using T = Interaction::Type;
    LazyListState list;
    std::optional<PagerState> pager;
    MutableInteractionSource item, own;
    std::vector<T> listLog, itemLog, ownLog;
    KompozTestRule rule([&] {
        auto p = rememberPagerState(0, [] { return 3; });
        pager = p;
        LogInteractions(list.interactionSource(), listLog);
        LogInteractions(item, itemLog);
        LogInteractions(own, ownLog);
        Column([=, &item, &list, &own] {
            Text(std::format("liste {} sayfa {}", list.interactionSource().collectIsDraggedAsState(), p.interactionSource().collectIsDraggedAsState()));
            LazyColumn(Modifier().fillMaxWidth().height(300).testTag("liste"), state = list, [&] {
                kompoz::item([&] { Button([] {}, Modifier().testTag("öğe"), interactionSource = item, [] { Text("öğe"); }); });
                items(50, [](int i) { Text(std::format("satır {}", i), Modifier().height(40)); });
            });
            HorizontalPager(p, Modifier().fillMaxWidth().height(200).testTag("sayfalar"), [](int page) { Text(std::format("sayfa {}", page)); });
            Box(Modifier().fillMaxWidth().height(100).scrollable(rememberScrollableState([](float d) { return d; }), Orientation::Vertical, true,
                                                                 false, own).testTag("kendi"));
        });
    });
    Offset start = centerOf(rule.onNodeWithTag("öğe").bounds());
    rule.host().pointerDown(start);
    for (int i = 1; i <= 6; ++i) rule.host().pointerMove({start.x, start.y - 10.f * float(i)});
    rule.waitForIdle(0);
    CHECK(rule.onNodeWithText("liste true sayfa false").exists());
    CHECK((listLog == std::vector{T::DragStart}) && itemLog.empty());  // dragged before the tap timeout: the press under it never shows
    rule.host().pointerUp({start.x, start.y - 60});
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("liste false sayfa false").exists() && (listLog == std::vector{T::DragStart, T::DragStop}));
    Offset page = centerOf(rule.onNodeWithTag("sayfalar").bounds());
    rule.host().pointerDown(page);
    for (int i = 1; i <= 6; ++i) rule.host().pointerMove({page.x - 15.f * float(i), page.y});
    rule.waitForIdle(0);
    CHECK(rule.onNodeWithText("liste false sayfa true").exists());
    rule.host().pointerUp({page.x - 90, page.y});
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("liste false sayfa false").exists() && pager->currentPage() == 1);
    // A scrollable modifier's own source.
    Offset at = centerOf(rule.onNodeWithTag("kendi").bounds());
    slowDrag(rule, at, {at.x, at.y - 40}, 10);
    rule.waitForIdle();
    CHECK((ownLog == std::vector{T::DragStart, T::DragStop}));
}

TEST(text_field_interaction_source_tells_presses_and_focus) {
    MutableInteractionSource source;
    auto open = mutableStateOf(false);
    KompozTestRule rule([&] {
        LaunchedEffect(source, [source, open]() -> Task {  // a read-only field that opens a picker when tapped
            co_await source.interactions().collect([open](const Interaction& i) {
                if (i.type == Interaction::Type::Release) open.set(true);
            });
        });
        Column([=, &source] {
            OutlinedTextField("05.10.2026", [](std::string) {}, Modifier().testTag("tarih"),
                              label = "Tarih", readOnly = true, interactionSource = source);
            if (open.get()) Text("seçici açık");
            Text(source.collectIsFocusedAsState() ? "odakta" : "odakta değil");
        });
    });
    Offset c = centerOf(rule.onNodeWithTag("tarih").bounds());
    rule.host().pointerDown(c);
    rule.waitForIdle(0);  // not as long as a long press (that selects a word)
    CHECK(source.collectIsPressedAsState() && !rule.onNodeWithText("seçici açık").exists());
    rule.host().pointerUp(c);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("seçici açık").exists() && rule.onNodeWithText("odakta").exists() && !source.collectIsPressedAsState());
}

TEST(slider_tells_its_interaction_source_presses_drags_and_hovers) {
    using T = Interaction::Type;
    MutableInteractionSource source, off;
    std::vector<T> log, offLog;
    auto value = mutableStateOf(0.f);
    auto shown = mutableStateOf(true);
    KompozTestRule rule([&] {
        LogInteractions(source, log);
        LogInteractions(off, offLog);
        Column([=, &off, &source] {
            if (shown.get())
                Slider(value.get(), [value](float v) { value.set(v); }, Modifier().width(220).testTag("kaydırıcı"),
                       valueFrom = 0, valueTo = 100, interactionSource = source);
            Slider(50, [](float) {}, Modifier().width(220).testTag("kapalı"), enabled = false, interactionSource = off);
            Text(std::format("basılı {} sürükleniyor {}", source.collectIsPressedAsState(), source.collectIsDraggedAsState()));
        });
    });
    // The track runs from 10 to 210: x = 10 + 2 * value.
    rule.host().pointerDown({60, 22});
    rule.waitForIdle(0);
    CHECK((log == std::vector{T::Press}) && rule.onNodeWithText("basılı true sürükleniyor false").exists() && near(value.peek(), 25));
    rule.host().pointerMove({63, 22});  // under the touch slop: still a press
    rule.waitForIdle(0);
    CHECK((log == std::vector{T::Press}));
    for (float x = 70; x <= 160; x += 10) rule.host().pointerMove({x, 22});
    rule.waitForIdle(0);
    CHECK((log == std::vector{T::Press, T::DragStart}) && rule.onNodeWithText("basılı true sürükleniyor true").exists() && near(value.peek(), 75));
    rule.host().pointerUp({160, 22});
    rule.waitForIdle();
    CHECK((log == std::vector{T::Press, T::DragStart, T::DragStop, T::Release}) && rule.onNodeWithText("basılı false sürükleniyor false").exists());
    log.clear();
    tap(rule, {110, 22});  // a tap: a press and its release, no drag
    rule.waitForIdle();
    CHECK((log == std::vector{T::Press, T::Release}) && near(value.peek(), 50));
    log.clear();
    // Gone while dragged: both cancelled.
    rule.host().pointerDown({110, 22});
    for (float x = 120; x <= 160; x += 10) rule.host().pointerMove({x, 22});
    rule.waitForIdle(0);
    shown.set(false);
    rule.waitForIdle(0);
    CHECK((log == std::vector{T::Press, T::DragStart, T::DragCancel, T::Cancel}) && !source.collectIsPressedAsState() &&
          !source.collectIsDraggedAsState());
    rule.host().pointerUp({160, 22});
    shown.set(true);
    rule.waitForIdle();
    log.clear();
    // The mouse over it: hovered (only then).
    rule.host().pointerMove({100, 22});
    rule.waitForIdle();
    CHECK(source.collectIsHoveredAsState() && (log == std::vector{T::HoverEnter}));
    Rect disabled = rule.onNodeWithTag("kapalı").bounds();
    rule.host().pointerMove({100, disabled.y + 22});
    rule.waitForIdle();
    CHECK(!source.collectIsHoveredAsState() && (log == std::vector{T::HoverEnter, T::HoverExit}));
    // A disabled one tells nothing.
    tap(rule, {100, disabled.y + 22});
    rule.waitForIdle();
    CHECK(offLog.empty());
}

TEST(slider_takes_only_touches_not_taken_and_keeps_those_it_takes) {
    using T = Interaction::Type;
    MutableInteractionSource source;
    std::vector<T> log;
    auto value = mutableStateOf(50.f);
    auto thumbTakes = mutableStateOf(0);  // what the thumb's own handler takes: 0 nothing, 1 moves, 2 presses
    ScrollState across, down;
    int outerClicks = 0;
    KompozTestRule rule([&] {
        LogInteractions(source, log);
        Column(Modifier().fillMaxSize().verticalScroll(down), [=, &across, &outerClicks, &source] {
            Row(Modifier().fillMaxWidth().horizontalScroll(across), [=, &outerClicks, &source] {
                Box(Modifier().clickable([&] { ++outerClicks; }), [=, &source] {
                    Slider(value.get(), [value](float v) { value.set(v); }, Modifier().width(220),
                           valueFrom = 0, valueTo = 100, interactionSource = source, thumb = [&](const SliderState& st) {
                                int takes = thumbTakes.get();
                                SliderDefaults::CircleThumb(st);
                                Box(Modifier().matchParentSize().pointerInput(takes, [takes](PointerInputScope& sc) -> Task {
                                    while (true) {
                                        PointerEvent e = co_await sc.awaitPointerEvent();
                                        if ((takes == 1 && e.type == PointerEventType::Move) || (takes == 2 && e.type == PointerEventType::Press))
                                            e.change.consume();
                                    }
                                }));
                            });
                });
                Box(Modifier().size(1000, 48));
            });
            Box(Modifier().fillMaxWidth().height(2000));
        });
    });
    // The track runs from 10 to 210: x = 10 + 2 * value. A drag along it moves the thumb, not the
    // row it is in; a tap on it isn't the box's around it.
    slowDrag(rule, {60, 22}, {160, 22}, 20);
    CHECK(near(value.peek(), 75) && near(across.value(), 0));
    tap(rule, {110, 22});
    rule.waitForIdle();
    CHECK(near(value.peek(), 50) && outerClicks == 0);
    // Moves the thumb itself takes, it doesn't follow; a press the thumb takes, it doesn't take.
    thumbTakes.set(1);
    rule.waitForIdle();
    slowDrag(rule, {110, 22}, {190, 22}, 20);
    CHECK(near(value.peek(), 50));
    thumbTakes.set(2);
    rule.waitForIdle();
    log.clear();
    slowDrag(rule, {110, 22}, {190, 22}, 20);
    CHECK(near(value.peek(), 50) && log.empty());
    // A drag the column around it takes (down): the press is cancelled, not released.
    thumbTakes.set(0);
    rule.waitForIdle();
    log.clear();
    slowDrag(rule, {60, 22}, {60, 4}, 20);
    CHECK(down.value() > 0 && (log == std::vector{T::Press, T::Cancel}));
}

TEST(navigation_rail_items_take_their_options) {
    using T = Interaction::Type;
    ColorScheme cs;
    MutableInteractionSource own;
    std::vector<T> log;
    int clicks = 0;
    KompozTestRule rule([&] {
        cs = colorScheme();
        LogInteractions(own, log);
        NavigationRail(Modifier(), [=, &clicks, &own] {
            NavigationRailItem(false, [&] { ++clicks; }, [] { Icon(Icons::Filled::Home, "ev", Modifier().testTag("simge")); },
                               Modifier().testTag("kapalı"), label = [] { Text("Kapalı"); }, enabled = false);
            NavigationRailItem(false, [] {}, [] { Icon(Icons::Filled::List, "liste"); }, Modifier().testTag("kendi"), label = [] { Text("Kendi"); },
                               interactionSource = own);
        });
    }, {400, 600});
    // The icon 4 dp down the item; disabled: onSurface at 38%, and a tap does nothing.
    Rect off = rule.onNodeWithTag("kapalı").bounds();
    CHECK(near(rule.onNodeWithTag("simge").bounds().y, off.y + 4));
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    Color label{};
    for (size_t i = 0; i < canvas.texts.size(); ++i)
        if (canvas.texts[i] == "Kapalı") label = canvas.colors[i];
    CHECK(near(label.alpha(), cs.onSurface.alpha() * 0.38f, 0.01f));
    tap(rule, off.center());
    rule.waitForIdle();
    CHECK(clicks == 0);
    // Its own interaction source hears its presses.
    tap(rule, rule.onNodeWithTag("kendi").bounds().center());
    rule.waitForIdle();
    CHECK(!log.empty() && log.front() == T::Press);
}

TEST(range_slider_tells_each_thumbs_source) {
    using T = Interaction::Type;
    MutableInteractionSource start, end;
    std::vector<T> startLog, endLog;
    auto range = mutableStateOf(std::pair(20.f, 80.f));
    KompozTestRule rule([&] {
        LogInteractions(start, startLog);
        LogInteractions(end, endLog);
        RangeSlider(range.get(), [range](std::pair<float, float> v) { range.set(v); }, Modifier().width(220),
                    valueFrom = 0, valueTo = 100, interactionSource = start, endInteractionSource = end);
    });
    auto x = [](float v) { return 10 + 2 * v; };
    tap(rule, {x(30), 22});  // nearer the start
    rule.waitForIdle();
    CHECK((startLog == std::vector{T::Press, T::Release}) && endLog.empty());
    startLog.clear();
    rule.swipe({x(70), 22}, {x(90), 22});  // the end, dragged
    rule.waitForIdle();
    CHECK(startLog.empty() && (endLog == std::vector{T::Press, T::DragStart, T::DragStop, T::Release}));
    CHECK(near(range.peek().first, 30) && near(range.peek().second, 90));
    endLog.clear();
    range.set({50, 50});  // together: the press is told once the drag's direction picks a thumb
    rule.waitForIdle();
    rule.host().pointerDown({x(50), 22});
    rule.waitForIdle(0);
    CHECK(startLog.empty() && endLog.empty());
    for (float d = 5; d <= 40; d += 5) rule.host().pointerMove({x(50) - d, 22});
    rule.waitForIdle(0);
    CHECK((startLog == std::vector{T::Press, T::DragStart}) && endLog.empty() && start.collectIsDraggedAsState());
    rule.host().pointerUp({x(50) - 40, 22});
    rule.waitForIdle();
    CHECK((startLog == std::vector{T::Press, T::DragStart, T::DragStop, T::Release}) && endLog.empty());
    CHECK(near(range.peek().first, 30) && near(range.peek().second, 50));
}

TEST(draggable_tells_its_drags_and_clickable_can_leave_out_the_indication) {
    using T = Interaction::Type;
    MutableInteractionSource source;
    std::vector<T> log;
    float moved = 0;
    KompozTestRule rule([&] {
        LogInteractions(source, log);
        auto drag = rememberDraggableState([&](float d) { moved += d; });
        Column([=, &source] {
            Box(Modifier().size(100).draggable(drag, Orientation::Horizontal, true, source).testTag("sürgü"));
            Box(Modifier().size(60).clickable([] {}, {.indication = false}).testTag("sade"));
            Box(Modifier().size(60).clickable([] {}).testTag("normal"));
        });
    });
    Offset c = centerOf(rule.onNodeWithTag("sürgü").bounds());
    rule.host().pointerDown(c);
    for (int i = 1; i <= 5; ++i) rule.host().pointerMove({c.x + 10.f * float(i), c.y});
    rule.waitForIdle(0);
    CHECK(source.collectIsDraggedAsState() && (log == std::vector{T::DragStart}) && moved > 0);
    rule.host().pointerUp({c.x + 50, c.y});
    rule.waitForIdle();
    CHECK(!source.collectIsDraggedAsState() && (log == std::vector{T::DragStart, T::DragStop}));
    auto overlaid = [&](const char* tag) {  // pressed: is anything (the ripple) drawn over it?
        Rect b = rule.onNodeWithTag(tag).bounds();
        testing::RecordingCanvas before, pressed;
        rule.host().draw(before);
        rule.host().pointerDown(centerOf(b));
        rule.advanceTimeBy(100);
        rule.host().draw(pressed);
        rule.host().pointerUp(centerOf(b));
        rule.waitForIdle();
        return pressed.rects.size() > before.rects.size();
    };
    CHECK(!overlaid("sade") && overlaid("normal"));
}

TEST(draggable_anchors_and_state_without_a_screen) {
    DraggableAnchors<int> anchors{{0, 0}, {1, 100}, {2, 250}};
    anchors.at(1, 120);  // replaced
    CHECK(anchors.size() == 3 && anchors.positionOf(1) == 120.f && !anchors.positionOf(5) && anchors.minPosition() == 0 && anchors.maxPosition() == 250);
    CHECK(anchors.closestAnchor(70) == 1 && anchors.closestAnchor(50) == 0 && anchors.closestAnchor(70, false) == 0 && anchors.closestAnchor(130, true) == 2);
    CHECK(!anchors.closestAnchor(260, true) && anchors.closestAnchor(260, false) == 2);
    AnchoredDraggableState<int> state(0, DraggableAnchors<int>{{0, 0}, {1, 100}});
    CHECK(state.offset() == 0 && state.currentValue() == 0 && state.targetValue() == 0);
    CHECK(state.dispatchRawDelta(25) == 25 && near(state.progress(0, 1), 0.25f) && state.targetValue() == 1 && state.currentValue() == 0);
    CHECK(state.dispatchRawDelta(1000) == 75 && state.offset() == 100 && state.currentValue() == 1);  // kept within; on an anchor: its value
    CHECK(state.dispatchRawDelta(-30) == -30 && state.targetValue() == 0 && state.settledValue() == 0);  // settled only by settling
    state.snapTo(1);
    CHECK(state.offset() == 100 && state.settledValue() == 1 && state.targetValue() == 1);
    AnchoredDraggableState<int> three(0, anchors);
    three.dispatchRawDelta(90);  // nearer the next anchor, not on it: still the first value
    CHECK(three.currentValue() == 0 && three.targetValue() == 1);
    three.dispatchRawDelta(85);  // 175: past `to`, the progress stays 1
    CHECK(near(three.progress(0, 1), 1, 0.001f) && near(three.progress(1, 2), 55.f / 130.f, 0.001f));
    AnchoredDraggableState<int> later(1);  // no anchors yet: no offset, its value waits
    CHECK(std::isnan(later.offset()) && later.requireOffset() == 0 && later.dispatchRawDelta(10) == 0);
    later.updateAnchors({{0, 0}, {1, 80}});
    CHECK(later.offset() == 80 && later.currentValue() == 1);
    auto restored = Saver<AnchoredDraggableState<int>>::restore(Saver<AnchoredDraggableState<int>>::save(later));  // its value is saved
    CHECK(restored && restored->currentValue() == 1);
}

TEST(anchored_draggable_follows_the_finger_and_settles_on_an_anchor) {
    enum class Spot { Start, Middle, End };
    std::optional<AnchoredDraggableState<Spot>> state;
    std::optional<CoroutineScope> scope;
    auto width = mutableStateOf(356.f);
    KompozTestRule rule([&] {
        auto s = rememberAnchoredDraggableState(Spot::Start, {.confirmValueChange = [](const Spot& v) { return v != Spot::End; }});
        state = s;
        scope = rememberCoroutineScope();
        Column([=] {
            Box(Modifier().width(width.get()).height(56).onSizeChanged([s](Size size) {
                s.updateAnchors({{Spot::Start, 0}, {Spot::Middle, (size.width - 56) / 2}, {Spot::End, size.width - 56}});
            }), [=] {
                Box(Modifier().offset([s] { return Offset{s.requireOffset(), 0}; }).anchoredDraggable(s, Orientation::Horizontal).size(56),
                    [] { Box(Modifier().fillMaxSize().testTag("tutamak")); });
            });
            Text(std::format("şimdi {} hedef {}", int(s.currentValue()), int(s.targetValue())));
        });
    });
    AnchoredDraggableState<Spot> s = *state;
    auto x = [&] { return rule.onNodeWithTag("tutamak").bounds().x; };
    auto drag = [&](std::initializer_list<float> steps) {  // then held still: released without speed
        Offset c{x() + 28, 28};
        rule.host().pointerDown(c);
        for (float d : steps) rule.host().pointerMove({c.x + d, c.y});
        rule.advanceTimeBy(150);
        return Offset{c.x + *(steps.end() - 1), c.y};
    };
    CHECK(x() == 0 && s.anchors().positionOf(Spot::End) == 300.f);
    Offset up = drag({20, 40, 60});  // the first step is the touch slop: 40 dp
    CHECK(near(x(), 40) && rule.onNodeWithText("şimdi 0 hedef 1").exists());
    rule.host().pointerUp(up);  // not half way: back
    rule.waitForIdle();
    CHECK(x() == 0 && s.currentValue() == Spot::Start && rule.onNodeWithText("şimdi 0 hedef 0").exists());
    up = drag({20, 60, 120});  // 100 of 150: on to the middle
    rule.host().pointerUp(up);
    rule.waitForIdle();
    CHECK(x() == 150 && s.currentValue() == Spot::Middle && s.settledValue() == Spot::Middle);
    up = drag({20, 60, 120});  // past half way to the end, which isn't allowed: back
    rule.host().pointerUp(up);
    rule.waitForIdle();
    CHECK(x() == 150 && s.currentValue() == Spot::Middle);
    rule.swipe({x() + 28, 28}, {x() - 2, 28}, 3);  // flung: 20 dp is enough
    rule.waitForIdle();
    CHECK(x() == 0 && s.currentValue() == Spot::Start && s.lastVelocity() < -125);
    rule.host().scroll({x() + 28, 28}, 0, -5);  // the wheel doesn't move it
    CHECK(s.offset() == 0);
    scope->launch([s]() -> Task { co_await s.animateTo(Spot::Middle); });
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(s.isAnimationRunning() && s.offset() > 0);
    drag({-20, -30});  // the user takes over: the animation stops
    CHECK(!s.isAnimationRunning());
    rule.host().pointerUp({x() + 28, 28});
    rule.waitForIdle();
    CHECK(x() == 0 && s.currentValue() == Spot::Start);
    scope->launch([s]() -> Task { co_await s.animateTo(Spot::End); });  // from code: no confirmation asked
    rule.advanceFrame();
    CHECK(s.isAnimationRunning() && s.targetValue() == Spot::End && s.currentValue() == Spot::Start);
    rule.waitForIdle();
    CHECK(x() == 300 && s.currentValue() == Spot::End && !s.isAnimationRunning());
    s.snapTo(Spot::Middle);
    rule.waitForIdle();
    CHECK(x() == 150 && rule.onNodeWithText("şimdi 1 hedef 1").exists());
    width.set(200);  // new anchors: it stays at its value, where that is now (not the anchor nearest 150)
    rule.waitForIdle();
    CHECK(x() == 72 && s.currentValue() == Spot::Middle);
}

TEST(anchored_draggable_keeps_its_drag_from_the_scrollables_around_it) {
    std::optional<AnchoredDraggableState<int>> state;
    ScrollState scroll;
    KompozTestRule rule([&] {
        auto s = rememberAnchoredDraggableState(0);
        state = s;
        Row(Modifier().fillMaxWidth().horizontalScroll(scroll), [=] {
            Box(Modifier().width(200).height(56), [=] {
                Box(Modifier().offset([s] { return Offset{s.requireOffset(), 0}; }).anchoredDraggable(s, Orientation::Horizontal).size(56),
                    [] { Box(Modifier().fillMaxSize().testTag("tutamak")); });
            });
            Box(Modifier().width(800).height(56));
        });
        s.updateAnchors({{0, 0}, {1, 144}});
    });
    rule.host().pointerDown({28, 28});
    for (float d : {20.f, -20.f, -60.f, -100.f}) rule.host().pointerMove({28 + d, 28});  // past its start: nothing left for the row
    CHECK(state->offset() == 0 && scroll.value() == 0);
    for (float d : {-60.f, 40.f, 120.f, 400.f}) rule.host().pointerMove({28 + d, 28});  // past its end too
    CHECK(state->offset() == 144 && scroll.value() == 0);
    rule.host().pointerUp({428, 28});
    rule.waitForIdle();
    CHECK(state->currentValue() == 1 && scroll.value() == 0);
}

TEST(ripple_spreads_from_the_press_and_fades_once_let_go) {
    KompozTestRule rule([&] {
        Column([=] {
            Box(Modifier().size(200, 100).clickable([] {}).testTag("kutu"));
            Box(Modifier().size(100).clickable([] {}, {.indication = ripple(false, 30)}).testTag("sınırsız"));
            Box(Modifier().size(100).clickable([] {}, {.indication = Indication::Kind::StateLayer}).testTag("düz"));
            KompozitionLocalProvider({LocalIndication.provides(false)}, [] { Box(Modifier().size(100).clickable([] {}).testTag("yok")); });
        });
    });
    float alpha = 0;  // the last ripple's, as drawn
    auto circles = [&] {  // the ripples drawn now (squares round as circles)
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        std::vector<Rect> out;
        for (size_t i = 0; i < canvas.rects.size(); ++i)
            if (const Rect& r = canvas.rects[i]; near(r.width, r.height, 0.01f) && r.width > 0) {
                out.push_back(r);
                alpha = canvas.rectColors[i].alpha();
            }
        return std::pair(out, canvas);
    };
    Rect b = rule.onNodeWithTag("kutu").bounds();
    rule.host().pointerDown({b.x + 20, b.y + 20});
    rule.advanceFrame();
    rule.advanceFrame();
    auto [early, _] = circles();
    CHECK(early.size() == 1);
    if (early.size() == 1) {  // small, near the press
        Offset c = centerOf(early[0]);
        CHECK(early[0].width / 2 < 80 && early[0].width / 2 >= 60 && c.x < b.x + 60 && c.y < b.y + 45);
    }
    rule.advanceTimeBy(300);  // spread: to the farthest corner, around the middle; held, it stays (and nothing moves)
    auto [spread, canvas] = circles();
    CHECK(spread.size() == 1 && !rule.host().hasPendingWork());
    if (spread.size() == 1) {
        Offset c = centerOf(spread[0]);
        CHECK(near(spread[0].width / 2, std::hypot(200.f, 100.f) / 2, 0.5f) && near(c.x, b.x + 100) && near(c.y, b.y + 50));
    }
    CHECK(std::ranges::any_of(canvas.clips, [&](const Rect& r) { return near(r.x, b.x) && near(r.width, b.width); }));  // clipped to it
    float held = alpha;
    rule.host().pointerUp({b.x + 20, b.y + 20});
    rule.advanceTimeBy(80);
    CHECK(circles().first.size() == 1 && alpha < held * 0.8f && alpha > 0);  // fading
    rule.waitForIdle();
    CHECK(circles().first.empty() && !rule.host().hasPendingWork());
    rule.host().keyDown(Key::Tab);  // the keyboard: Enter's ripple comes from the middle
    rule.host().keyDown(Key::Enter);
    rule.advanceFrame();
    rule.advanceFrame();
    auto [keyed, keyCanvas] = circles();
    CHECK(keyed.size() == 1 && near(centerOf(keyed.empty() ? Rect{} : keyed[0]).x, b.x + 100, 2));
    rule.waitForIdle();
    CHECK(circles().first.empty());
    rule.host().pointerDown({b.x + 20, b.y + 90});  // ends the keyboard focus
    rule.host().pointerUp({b.x + 20, b.y + 90});
    rule.waitForIdle();
    Rect u = rule.onNodeWithTag("sınırsız").bounds();  // unbounded: from the middle, its own radius, not clipped
    rule.host().pointerDown({u.x + 10, u.y + 10});
    rule.advanceFrame();
    rule.advanceFrame();
    auto [start, startCanvas] = circles();  // from the middle at once, not from the press
    CHECK(start.size() == 1 && near(centerOf(start.empty() ? Rect{} : start[0]).x, u.x + 50, 1));
    rule.advanceTimeBy(300);
    auto [wide, wideCanvas] = circles();
    CHECK(wide.size() == 1 && wideCanvas.clips.empty());
    if (wide.size() == 1) CHECK(near(wide[0].width / 2, 30, 0.5f) && near(centerOf(wide[0]).x, u.x + 50) && near(centerOf(wide[0]).y, u.y + 50));
    rule.host().pointerUp({u.x + 10, u.y + 10});
    rule.waitForIdle();
    Rect f = rule.onNodeWithTag("düz").bounds();  // a state layer: the whole of it, no circle
    rule.host().pointerDown(centerOf(f));
    rule.advanceTimeBy(100);
    testing::RecordingCanvas flat;
    rule.host().draw(flat);
    auto whole = [&](const Rect& r) { return near(r.x, f.x) && near(r.y, f.y) && near(r.width, f.width); };
    CHECK(std::ranges::any_of(flat.rects, whole) && std::ranges::all_of(circles().first, whole));
    rule.host().pointerUp(centerOf(f));
    rule.waitForIdle();
    Rect n = rule.onNodeWithTag("yok").bounds();  // LocalIndication says none
    testing::RecordingCanvas before, after;
    rule.host().draw(before);
    rule.host().pointerDown(centerOf(n));
    rule.advanceTimeBy(100);
    rule.host().draw(after);
    CHECK(after.rects.size() == before.rects.size());
    rule.host().pointerUp(centerOf(n));
    rule.waitForIdle();
}

TEST(a_lifted_finger_leaves_no_hover_highlight) {
    KompozTestRule rule([&] { Box(Modifier().size(100).clickable([] {}).testTag("kutu")); });
    Rect b = rule.onNodeWithTag("kutu").bounds();
    auto highlighted = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        return std::ranges::any_of(canvas.rects, [&](const Rect& r) { return near(r.x, b.x) && near(r.y, b.y) && near(r.width, b.width); });
    };
    rule.host().pointerDown(centerOf(b));  // a tap with a finger
    rule.host().pointerUp(centerOf(b));
    rule.waitForIdle();
    CHECK(!highlighted());
    rule.host().pointerMove(centerOf(b));  // the mouse over it
    rule.waitForIdle();
    CHECK(highlighted());
}

TEST(lazy_list_layout_info_tells_what_is_in_view) {
    LazyListState state, headed;
    int compositions = 0;
    KompozTestRule rule([&] {
        Column([=, &compositions, &headed, &state] {
            auto info = state.layoutInfo();
            ++compositions;
            int last = info.visibleItemsInfo.empty() ? -1 : info.visibleItemsInfo.back().index;
            Text(std::format("son {} / {}", last, info.totalItemsCount));
            LazyColumn(Modifier().fillMaxWidth().height(200), kompoz::state = state, contentPadding = PaddingValues{0, 10, 0, 10}, verticalArrangement = Arrangement::spacedBy(4), [&] {
                item("başlık", "header", [] { Box(Modifier().height(40)); });
                items(30, [](int i) { return size_t(i); }, [](int) { return size_t(7); }, [](int) { Box(Modifier().height(36)); });
            });
            LazyColumn(Modifier().fillMaxWidth().height(100), kompoz::state = headed, [&] {
                stickyHeader([] { Box(Modifier().height(20)); });
                items(20, [](int) { Box(Modifier().height(30)); });
            });
        });
    });
    LazyListLayoutInfo info = state.layoutInfo();
    CHECK(info.totalItemsCount == 31 && info.viewportStartOffset == -10 && info.viewportEndOffset == 190 && info.beforeContentPadding == 10 &&
          info.afterContentPadding == 10 && info.mainAxisItemSpacing == 4 && info.orientation == Orientation::Vertical && info.viewportSize.height == 200);
    CHECK(info.visibleItemsInfo.size() == 5 && rule.onNodeWithText("son 4 / 31").exists());  // 164..200 shows in the bottom padding
    if (info.visibleItemsInfo.size() == 5) {
        const auto& v = info.visibleItemsInfo;
        CHECK(v[0].index == 0 && v[0].offset == 0 && v[0].size == 40 && v[0].contentType == LazyListScope::typeHash("header"));
        CHECK(v[1].index == 1 && v[1].offset == 44 && v[1].size == 36 && v[1].contentType == 7 && v[4].offset == 164);
        CHECK(v[1].key != v[2].key);
    }
    state.scrollToItem(10, 6);  // partly scrolled out at the top: a negative offset
    rule.waitForIdle();
    info = state.layoutInfo();
    CHECK(!info.visibleItemsInfo.empty() && info.visibleItemsInfo[0].index == 10 && info.visibleItemsInfo[0].offset == -6);
    CHECK(rule.onNodeWithText("son 14 / 31").exists());  // 154..190 is the last in view
    int before = compositions;
    rule.waitForIdle();  // nothing moved: nothing told
    CHECK(compositions == before);
    headed.scrollToItem(5);  // the pinned header comes first, at the top
    rule.waitForIdle();
    auto h = headed.layoutInfo().visibleItemsInfo;
    CHECK(h.size() >= 2 && h[0].index == 0 && h[0].offset == 0 && h[1].index == 5);
}

TEST(text_measurer_lays_text_out_for_drawing) {
    std::optional<TextLayoutMeasurer> measurer;
    std::optional<TextLayoutResult> drawn;
    KompozTestRule rule([&] {
        auto m = rememberTextMeasurer();
        measurer = m;
        Canvas(Modifier().size(200, 100).testTag("tuval"), [m, &drawn](DrawScope& d) {
            drawn = m.measure("Merhaba dünya", {.fontSize = 20});
            d.drawText(*drawn, std::nullopt, {10, 20});
            d.drawText(*drawn, Color::hex(0xD32F2F), {10, 60});
            d.drawText(m, "kısa", {150, 0}, {.fontSize = 10});
        });
    });
    // The fake measurer: a code point is half the font size wide; ascent 0.8, line height 1.25 of it.
    TextLayoutResult one = measurer->measure("Merhaba dünya", {.fontSize = 20});
    CHECK(one.size().width == 130 && one.size().height == 25 && one.lineCount() == 1 && one.firstBaseline() == 16 && !one.hasVisualOverflow());
    TextLayoutResult two = measurer->measure("Merhaba dünya", {.fontSize = 20, .textAlign = TextAlign::Center}, 80);
    CHECK(two.lineCount() == 2 && two.size().width == 80 && two.size().height == 50);  // wrapped: as wide as it may be
    CHECK(two.getLineStart(0) == 0 && two.getLineEnd(0) == 7 && two.getLineStart(1) == 8 && two.getLineEnd(1) == 14);
    CHECK(two.getLineTop(1) == 25 && two.getLineBottom(1) == 50 && two.getLineBaseline(1) == 41 && two.lastBaseline() == 41);
    CHECK(two.getLineLeft(0) == 5 && two.getLineLeft(1) == 15 && two.getLineRight(1) == 65);  // centered in 80
    CHECK(two.getLineForOffset(3) == 0 && two.getLineForOffset(10) == 1 && two.getLineForOffset(14) == 1);
    CHECK(two.getLineForVerticalPosition(10) == 0 && two.getLineForVerticalPosition(30) == 1 && two.getLineForVerticalPosition(99) == 1);
    CHECK(two.getOffsetForPosition({20, 30}) == 8 && two.getOffsetForPosition({16, 5}) == 1 && two.getOffsetForPosition({200, 30}) == 14);
    Rect d = two.getBoundingBox(8), u = two.getBoundingBox(9);  // "d", then "ü" (two bytes)
    CHECK(d.x == 15 && d.y == 25 && d.width == 10 && d.height == 25 && u.x == 25 && u.width == 10);
    Rect caret = two.getCursorRect(9);
    CHECK(caret.x == 25 && caret.y == 25 && caret.height == 25 && caret.width == 0);
    auto selected = two.getSelectionRects(3, 10);  // "hab", the line break's mark, "dü"
    CHECK(selected.size() == 3 && two.getBoundingBox(14).width == 0);
    if (selected.size() == 3) CHECK(selected[0].x == 35 && selected[0].width == 40 && selected[2].x == 15 && selected[2].y == 25 && selected[2].width == 20);
    TextLayoutResult cut = measurer->measure("Merhaba dünya", {.fontSize = 20, .maxLines = 1, .overflow = TextOverflow::Ellipsis}, 80);
    CHECK(cut.lineCount() == 1 && cut.isLineEllipsized(0) && cut.didOverflowHeight() && !cut.didOverflowWidth() && cut.hasVisualOverflow());
    TextLayoutResult wide = measurer->measure("Merhaba dünya", {.fontSize = 20, .softWrap = false}, 80);
    CHECK(wide.didOverflowWidth() && !wide.didOverflowHeight() && wide.lineCount() == 1);
    TextLayoutResult tall = measurer->measure("a\nb\nc", {.fontSize = 20}, kInfinity, 60);
    CHECK(tall.lineCount() == 3 && tall.didOverflowHeight() && !tall.isLineEllipsized(2));
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    Rect at = rule.onNodeWithTag("tuval").bounds();
    std::vector<size_t> where;
    for (size_t i = 0; i < canvas.texts.size(); ++i)
        if (canvas.texts[i] == "Merhaba dünya" || canvas.texts[i] == "kısa") where.push_back(i);
    CHECK(where.size() == 3);
    if (where.size() == 3) {
        CHECK(near(canvas.baselines[where[0]].x, at.x + 10) && near(canvas.baselines[where[0]].y, at.y + 36));
        CHECK(canvas.colors[where[1]] == Color::hex(0xD32F2F) && near(canvas.baselines[where[1]].y, at.y + 76));
        CHECK(canvas.fonts[where[2]].size == 10 && near(canvas.baselines[where[2]].x, at.x + 150));
    }
}

TEST(text_tells_how_it_was_laid_out) {
    int calls = 0;
    std::optional<TextLayoutResult> last;
    auto width = mutableStateOf(100.f);
    auto cut = mutableStateOf(false);
    auto other = mutableStateOf(0);
    KompozTestRule rule([&] {
        Column([=, &calls, &last] {
            other.get();
            Text("bir iki üç dört beş altı yedi sekiz dokuz on", Modifier().width(width.get()),
                 fontSize = 10, maxLines = 2, overflow = TextOverflow::Ellipsis, onTextLayout = [&, cut](const TextLayoutResult& r) {
                     ++calls;
                     last = r;
                     cut.set(r.hasVisualOverflow());
                 });
            if (cut.get()) Text("devamını oku");
        });
    });
    CHECK(calls == 1 && last && last->lineCount() == 2 && last->isLineEllipsized(1) && rule.onNodeWithText("devamını oku").exists());
    other.set(1);  // composed again, laid out the same: not told again
    rule.waitForIdle();
    CHECK(calls == 1);
    width.set(400);  // all of it fits now
    rule.waitForIdle();
    CHECK(calls == 2 && last->lineCount() == 1 && !last->hasVisualOverflow() && !rule.onNodeWithText("devamını oku").exists());
    CHECK(last->getLineForOffset(int(last->text().size())) == 0 && last->size().width == 400);  // as wide as its node
}

TEST(flings_go_along_androids_spline) {
    ScrollState scroll;
    KompozTestRule rule([&] {
        Column(Modifier().size(200, 400).verticalScroll(scroll), [] { Box(Modifier().fillMaxWidth().height(20000)); });
    });
    auto flick = [&](float distance, int frames) {  // a steady finger up, let go: how far the fling went, and for how long
        scroll.scrollTo(0);
        rule.waitForIdle();
        rule.swipe({100, 380}, {100, 380 - distance}, frames);
        float released = scroll.value(), last = released;
        int ms = 0, still = 0;
        while (still < 3 && ms < 10000) {  // till it stops moving
            rule.advanceFrame();
            ms += 16;
            still = scroll.value() == last ? still + 1 : 0;
            last = scroll.value();
        }
        return std::pair{scroll.value() - released, ms - 3 * 16};
    };
    auto [slow, slowMs] = flick(160, 16);   // 625 dp/s
    auto [fast, fastMs] = flick(320, 8);    // 2500 dp/s
    // As far and as long as the spline says for those speeds (as the finger's speed is measured,
    // a little under): four times as fast, eleven times as far (an exponential decay: four).
    float slowSpline = detail::splineFlingDistance(625), fastSpline = detail::splineFlingDistance(2500);
    CHECK(near(slow, slowSpline, 0.15f * slowSpline) && near(fast, fastSpline, 0.1f * fastSpline) && fast > 9 * slow);
    CHECK(std::abs(slowMs - detail::splineFlingDurationMillis(625)) < 50 && std::abs(fastMs - detail::splineFlingDurationMillis(2500)) < 50);
}

TEST(animatable_carries_a_velocity_into_springs_and_decays) {
    DecayAnimationSpec decay = exponentialDecay();
    CHECK(near(decay.velocityAt(420, 0), 420) && near(decay.calculateTargetValue(0, 420), 100, 0.05f) && near(decay.durationMillis(420), 1987, 2));
    CHECK(near(decay.valueAt(10, -420, 1e6f), -90, 0.05f) && decay.durationMillis(0.05f) == 0);
    // Android's fling spline (OverScroller's numbers, in dp): it starts at the velocity given and
    // goes much further the faster it is.
    DecayAnimationSpec fling = splineBasedDecay();
    CHECK(near(fling.calculateTargetValue(0, 3200), 1464.1f, 1) && near(fling.durationMillis(3200), 1307, 2) && near(fling.velocityAt(3200, 0), 3200, 10));
    CHECK(near(fling.valueAt(0, 3200, 1400), 1464.1f, 1) && near(fling.calculateTargetValue(100, -2000), 100 - 647.4f, 1) && fling.velocityAt(3200, 1400) == 0);
    CHECK(fling.valueAt(0, 3200, 300) > 600 && fling.velocityAt(3200, 300) < 3200 && fling.velocityAt(3200, 300) > 0);
    CHECK(near(fling.valueAt(0, 3200, 0.995f * fling.durationMillis(3200)), 1464.1f, 2));  // all but there at the very end
    CHECK(fling.calculateTargetValue(0, 8000) > 10 * fling.calculateTargetValue(0, 2000) && near(fling.calculateTargetValue(0, 1000), 194.3f, 0.5f));
    float x = 0, v = 0;
    spring().springMotion(10, 0, 100, x, v);  // from rest at the target, pushed: it moves that way first
    CHECK(x > 0 && v > 0);
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] { scope = rememberCoroutineScope(); });
    Animatable<float> a(0.f);
    scope->launch([a]() -> Task { co_await a.animateDecay(1000, exponentialDecay()); });
    rule.advanceFrame();
    rule.advanceFrame();
    float v1 = a.velocity(), p1 = a.peek();
    rule.advanceTimeBy(200);
    CHECK(p1 > 0 && v1 > 0 && a.velocity() < v1 && a.peek() > p1 && a.isRunning());
    rule.advanceTimeBy(3000);
    CHECK(!a.isRunning() && a.velocity() == 0 && near(a.peek(), 1000 / 4.2f, 0.5f) && near(a.targetValue(), 1000 / 4.2f, 0.5f));
    a.snapTo(0);
    a.updateBounds(0.f, 100.f);  // a bound ends it there
    scope->launch([a]() -> Task { co_await a.animateDecay(1000, exponentialDecay()); });
    rule.advanceTimeBy(500);
    CHECK(!a.isRunning() && a.peek() == 100 && a.velocity() == 0 && a.targetValue() == 100);
    a.snapTo(250);
    CHECK(a.peek() == 100);  // kept within
    a.updateBounds(std::nullopt, std::nullopt);
    a.snapTo(0);
    float most = 0;  // thrown from the target: a spring carries it out and back
    scope->launch([a]() -> Task { co_await a.animateTo(0.f, spring(), 2000.f); });
    for (int i = 0; i < 60; ++i) {
        rule.advanceFrame();
        most = std::max(most, a.peek());
    }
    CHECK(most > 15 && a.peek() == 0 && !a.isRunning());  // v0 / (e * sqrt(stiffness)): about 19 dp
    scope->launch([a]() -> Task { co_await a.animateTo(100.f, tween(160)); });  // a tween's speed, measured
    rule.advanceFrame();
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(a.velocity() > 100);
    rule.waitForIdle();
    CHECK(a.peek() == 100 && a.velocity() == 0);
}

TEST(velocity_tracker_measures_the_last_stretch) {
    VelocityTracker t;
    for (int i = 0; i <= 5; ++i) t.addPosition(1000 + i * 10, {float(i) * 10, float(i) * -5});
    Offset v = t.calculateVelocity();
    CHECK(near(v.x, 1000, 1) && near(v.y, -500, 1));
    t.addPosition(1200, {50, -25});  // stood still for a while: nothing
    CHECK(t.calculateVelocity().x == 0 && t.calculateVelocity().y == 0);
    for (int i = 1; i <= 20; ++i) t.addPosition(1200 + i * 10, {50 + float(std::max(0, i - 10)) * 20.f, -25});  // only the last 100 ms count
    CHECK(near(t.calculateVelocity().x, 2000, 5));
    t.resetTracking();
    t.addPosition(5, {1, 1});
    CHECK(t.calculateVelocity().x == 0);
    VelocityTracker paused;  // moved, then held 45 ms (within the 100): the pause ends it
    for (int i = 0; i <= 5; ++i) paused.addPosition(i * 10, {float(i) * 10, 0});
    paused.addPosition(95, {50, 0});
    CHECK(paused.calculateVelocity().x == 0);
}

TEST(draggable_tells_the_velocity_it_was_let_go_with) {
    float velocity = -1;
    int plain = 0;
    KompozTestRule rule([&] {
        Column([=, &plain, &velocity] {
            Box(Modifier().size(300, 60).draggable(rememberDraggableState([](float) {}, [&](float v) { velocity = v; }), Orientation::Horizontal)
                    .testTag("hızlı"));
            Box(Modifier().size(300, 60).draggable(rememberDraggableState([](float) {}, [&] { ++plain; }), Orientation::Vertical).testTag("düz"));
        });
    });
    Rect b = rule.onNodeWithTag("hızlı").bounds();
    rule.swipe({b.x + 20, b.y + 30}, {b.x + 220, b.y + 30}, 5);  // 200 dp in 80 ms
    CHECK(velocity > 1500 && velocity < 4000);
    velocity = -1;
    rule.host().pointerDown({b.x + 200, b.y + 30});  // then held still: none
    for (float d : {-20.f, -40.f, -60.f}) rule.host().pointerMove({b.x + 200 + d, b.y + 30});
    rule.advanceTimeBy(200);
    rule.host().pointerUp({b.x + 140, b.y + 30});
    rule.waitForIdle();
    CHECK(velocity == 0);
    Rect p = rule.onNodeWithTag("düz").bounds();
    rule.swipe({p.x + 20, p.y + 5}, {p.x + 20, p.y + 55}, 5);
    CHECK(plain == 1);
}

TEST(anchored_draggable_settles_with_the_flings_speed_within_its_ends) {
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] { scope = rememberCoroutineScope(); });
    auto make = [] { return AnchoredDraggableState<int>(0, DraggableAnchors<int>{{0, 0}, {1, 100}}); };
    AnchoredDraggableState<int> slow = make(), fast = make();
    slow.dispatchRawDelta(60);
    fast.dispatchRawDelta(60);
    scope->launch([slow]() -> Task { co_await slow.settle(0); });
    scope->launch([fast]() -> Task { co_await fast.settle(6000); });
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(fast.offset() > slow.offset());  // it goes on at the speed it was flung
    float most = 0;
    for (int i = 0; i < 60; ++i) {
        rule.advanceFrame();
        most = std::max(most, fast.offset());
    }
    CHECK(most <= 100 && fast.offset() == 100 && slow.offset() == 100 && fast.currentValue() == 1 && fast.lastVelocity() == 6000);
}

TEST(keyframes_go_through_their_frames) {
    AnimationSpec k = keyframes(400, {{300, 1.2f}, {100, 0.5f, FastOutSlowInEasing}});  // sorted by time
    bool done = false;
    CHECK(near(k.progress(0, done), 0, 0.001f) && near(k.progress(50, done), 0.25f, 0.001f) && near(k.progress(100, done), 0.5f, 0.001f));
    float mid = k.progress(200, done);  // eased from 0.5 to 1.2: past the linear middle
    CHECK(mid > 0.85f && mid < 1.2f && near(k.progress(300, done), 1.2f, 0.001f) && near(k.progress(350, done), 1.1f, 0.001f) && !done);
    CHECK(k.progress(400, done) == 1 && done);
    AnimationSpec start = keyframes(200, {{0, 0.5f}, {200, 0.8f}});  // frames at the ends replace 0 and 1
    CHECK(near(start.progress(0, done), 0.5f, 0.001f) && near(start.progress(100, done), 0.65f, 0.001f));
    AnimationSpec back = repeatable(2, keyframes(100, {{50, 1}}), RepeatMode::Reverse);  // up, then the frames backwards
    CHECK(near(back.progress(50, done), 1, 0.001f) && near(back.progress(125, done), 1, 0.001f) && near(back.progress(175, done), 0.5f, 0.001f));
    CHECK(near(keyframes(100, {{50, 1}}, 20).progress(10, done), 0, 0.001f));  // waits its delay
    // For floats the values are values: a pulse from 1 to 1 through 1.3 and 0.9.
    AnimationSpec pulse = keyframes(400, {{100, 1.3f}, {250, 0.9f}});
    CHECK(near(pulse.valueAt(0, 1, 1, done), 1, 0.001f) && near(pulse.valueAt(100, 1, 1, done), 1.3f, 0.001f) &&
          near(pulse.valueAt(175, 1, 1, done), 1.1f, 0.001f) && near(pulse.valueAt(325, 1, 1, done), 0.95f, 0.001f) && !done);
    CHECK(pulse.valueAt(500, 1, 1, done) == 1 && done);
    CHECK(near(tween(100, 0, LinearEasing).valueAt(25, 10, 20, done), 12.5f, 0.001f));  // the others along the progress
    AnimationSpec swing = repeatable(2, keyframes(100, {{50, 5}}), RepeatMode::Reverse);
    CHECK(near(swing.valueAt(25, 0, 10, done), 2.5f, 0.001f) && near(swing.valueAt(175, 0, 10, done), 2.5f, 0.001f) &&
          near(swing.valueAt(130, 0, 10, done), 7, 0.001f) && swing.valueAt(250, 0, 10, done) == 0);  // back at 70 ms: 5 to 10, 2/5 on
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] { scope = rememberCoroutineScope(); });
    Animatable<float> scale(1.f);
    float most = 1;
    scope->launch([scale]() -> Task { co_await scale.animateTo(1.f, keyframes(400, {{100, 1.3f}, {250, 0.9f}})); });
    for (int i = 0; i < 30; ++i) {
        rule.advanceFrame();
        most = std::max(most, scale.peek());
    }
    CHECK(most > 1.25f && scale.peek() == 1 && !scale.isRunning());
    auto to = mutableStateOf(0.f);  // animateFloatAsState too: from 0 to 10 through 5 (not halfway's 50)
    float seen = 0, peak = 0;
    KompozTestRule state([&] {
        seen = animateFloatAsState(to.get(), keyframes(400, {{100, 5}, {200, 5}}));
        peak = std::max(peak, seen);
    });
    to.set(10);
    state.waitForIdle();
    CHECK(seen == 10 && peak == 10);  // 5, 5, then up to 10
    to.set(0);
    state.advanceTimeBy(150);
    CHECK(near(seen, 5, 0.3f));
}

TEST(animated_content_picks_its_transition_from_the_states_and_animates_its_size) {
    auto n = mutableStateOf(5);
    auto big = mutableStateOf(false);
    auto sized = mutableStateOf(true);
    KompozTestRule rule([&] {
        Column([=] {
            // Up: faded in from 0.2; down: from 0.6 (to tell them apart).
            AnimatedContent(n.get(), [](const int& v) { Text(std::format("sayı {}", v)); }, Modifier().testTag("sayaç"),
                                 [](const int& from, const int& to) {
                                     return togetherWith(fadeIn(to > from ? 0.2f : 0.6f, tween(300)), fadeOut(0, tween(300)));
                                 });
            AnimatedContent(big.get(), [](const bool& b) { Box(Modifier().size(b ? 300.f : 100.f, b ? 150.f : 50.f)); },
                                  Modifier().testTag("kutu"),
                                  sized.get() ? togetherWith(fadeIn(0, tween(300)), fadeOut(0, tween(300))).withSizeTransform(SizeTransform{.spec = tween(320)})
                                              : togetherWith(fadeIn(0, tween(300)), fadeOut(0, tween(300))).withSizeTransform(std::nullopt));
        });
    });
    auto firstAlpha = [&](const char* text) {  // the alpha of the layer the newest text is drawn in
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        float a = -1;
        for (float alpha : canvas.layerAlphas) a = alpha;
        (void)text;
        return a;
    };
    n.set(6);
    rule.advanceFrame();
    float up = firstAlpha("sayı 6");
    rule.waitForIdle();
    n.set(4);
    rule.advanceFrame();
    float down = firstAlpha("sayı 4");
    rule.waitForIdle();
    CHECK(up > 0.15f && up < 0.4f && down > 0.55f && down < 0.8f);
    CHECK(rule.onNodeWithTag("kutu").bounds().width == 100);
    big.set(true);
    rule.advanceFrame();
    rule.advanceTimeBy(160);
    Rect half = rule.onNodeWithTag("kutu").bounds();
    CHECK(half.width > 110 && half.width < 290 && half.height > 55 && half.height < 145);
    testing::RecordingCanvas clipped;
    rule.host().draw(clipped);
    CHECK(std::ranges::any_of(clipped.clips, [&](const Rect& r) { return near(r.x, half.x) && near(r.width, half.width); }));
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("kutu").bounds().width == 300 && rule.onNodeWithTag("kutu").bounds().height == 150);
    sized.set(false);  // no SizeTransform: as big as the contents shown (both, while they cross)
    big.set(false);
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(rule.onNodeWithTag("kutu").bounds().width == 300);
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("kutu").bounds().width == 100);
}

TEST(animated_content_aligns_its_contents_and_keeps_same_key_content) {
    auto big = mutableStateOf(false);
    struct Screen {
        int kind;  // 0 loading, 1 loaded
        int data;
        bool operator==(const Screen&) const = default;
    };
    auto screen = mutableStateOf(Screen{0, 0});
    auto composedLoaded = std::make_shared<int>(0);
    KompozTestRule rule([&] {
        Column([=] {
            AnimatedContent(big.get(), [](const bool& b) { Box(Modifier().size(b ? 200.f : 100.f, b ? 80.f : 40.f).testTag(b ? "büyük" : "küçük")); },
                                  Modifier().testTag("ortalı"),
                                  togetherWith(fadeIn(0, tween(300)), fadeOut(0, tween(300))).withSizeTransform(SizeTransform{.clip = false, .spec = tween(300)}),
                                  AnimatedContentOptions<bool>{.contentAlignment = Alignment::Center});
            AnimatedContent(screen.get(), [composedLoaded](const Screen& s) {
                if (s.kind == 0) {
                    Text("Yükleniyor");
                    return;
                }
                auto seen = remember([composedLoaded] { return ++*composedLoaded; });  // once per content shown
                Text(std::format("veri {} ({})", s.data, seen));
            }, Modifier().testTag("ekran"), defaultContentTransform(), AnimatedContentOptions<Screen>{.contentKey = [](const Screen& s) { return uint64_t(s.kind); }});
        });
    });
    Rect box = rule.onNodeWithTag("ortalı").bounds();
    CHECK(near(box.width, 100) && near(box.height, 40));
    big.set(true);
    rule.advanceFrame();
    rule.advanceTimeBy(150);
    // Half way: the box between the sizes, both contents centered in it (the big one sticks out).
    box = rule.onNodeWithTag("ortalı").bounds();
    Rect small = rule.onNodeWithTag("küçük").bounds(), large = rule.onNodeWithTag("büyük").bounds();
    CHECK(box.width > 110 && box.width < 190);
    auto centered = [](float space, float size) { return std::floor((space - size) / 2 + 0.5f); };  // (whole px, a half up)
    CHECK(box.width == std::floor(box.width) && small.x - box.x == centered(box.width, 100) && small.y - box.y == centered(box.height, 40));
    CHECK(large.x - box.x == centered(box.width, 200) && large.y - box.y == centered(box.height, 80));
    rule.waitForIdle();
    box = rule.onNodeWithTag("ortalı").bounds();
    large = rule.onNodeWithTag("büyük").bounds();
    CHECK(near(box.width, 200) && near(large.x, box.x) && !rule.onNodeWithTag("küçük").exists());
    // Loading → loaded is new content (a transition); new data on the loaded screen is not.
    screen.set({1, 7});
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(rule.onNodeWithText("Yükleniyor").exists() && rule.onNodeWithText("veri 7 (1)").exists());  // crossing
    screen.set({1, 8});  // new data half way: the loaded content takes it, the leaving one stays as it was
    rule.advanceFrame();
    CHECK(rule.onNodeWithText("Yükleniyor").exists() && rule.onNodeWithText("veri 8 (1)").exists() && !rule.onNodeWithText("veri 8 (2)").exists());
    rule.waitForIdle();
    CHECK(!rule.onNodeWithText("Yükleniyor").exists());
    screen.set({1, 9});
    rule.advanceFrame();
    CHECK(rule.onNodeWithText("veri 9 (1)").exists() && !rule.onNodeWithText("veri 8 (1)").exists());  // in place, state kept
    CHECK(!rule.host().hasPendingWork());
    screen.set({0, 9});  // back to loading: a transition again
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(rule.onNodeWithText("Yükleniyor").exists() && rule.onNodeWithText("veri 9 (1)").exists());
    rule.waitForIdle();
    screen.set({1, 10});
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("veri 10 (2)").exists());  // a new loaded content
}

TEST(transitions_compose_their_caller_as_they_start_and_end) {
    auto page = mutableStateOf(0);
    auto shown = mutableStateOf(true);
    int composed = 0;
    KompozTestRule rule([&] {
        Column([=, &composed] {  // (the caller: this block, a scope of its own)
            ++composed;
            AnimatedContent(page.get(), [](const int& p) { Box(Modifier().size(100, 40).testTag("sayfa" + std::to_string(p))); }, Modifier(),
                            togetherWith(fadeIn(0, tween(320)), fadeOut(0, tween(200))));
            AnimatedVisibility(shown.get(), Modifier(), fadeIn(0, tween(300)) + expandVertically(tween(300)),
                               fadeOut(0, tween(300)) + shrinkVertically(tween(300)),
                               [](const AnimatedVisibilityScope&) { Box(Modifier().size(100, 40).testTag("kutu")); });
            Box(Modifier().size(100, 10).testTag("alt"));
        });
    });
    auto alphas = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        return canvas.layerAlphas;
    };
    float below = rule.onNodeWithTag("alt").bounds().y;
    page.set(1);
    shown.set(false);
    rule.advanceFrame();  // composed with the new targets
    int before = composed;
    rule.advanceTimeBy(96);
    // On their way, laid out and drawn as they go, composed neither.
    auto a = alphas();
    CHECK(composed == before && rule.onNodeWithTag("sayfa0").exists() && rule.onNodeWithTag("sayfa1").exists());
    CHECK(a.size() == 3 && std::all_of(a.begin(), a.end(), [](float x) { return x > 0.05f && x < 0.95f; }));
    float y = rule.onNodeWithTag("alt").bounds().y;
    CHECK(y < below - 5 && y > below - 35);  // what is under the shrinking box comes up with it
    rule.advanceTimeBy(128);  // the page that left is out (at 200 ms), the rest still on their way
    CHECK(composed == before + 1 && !rule.onNodeWithTag("sayfa0").exists() && rule.onNodeWithTag("kutu").exists());
    rule.waitForIdle();
    // There: composed as each got there (the page out at 200 ms, the box at 300, the page in at 320).
    CHECK(!rule.onNodeWithTag("sayfa0").exists() && rule.onNodeWithTag("sayfa1").exists() && !rule.onNodeWithTag("kutu").exists());
    CHECK(composed == before + 3 && alphas().empty() && near(rule.onNodeWithTag("alt").bounds().y, below - 40));
    // Turned back on its way: composed as it turns and when it gets back, not when it would have arrived.
    shown.set(true);
    rule.advanceTimeBy(160);
    shown.set(false);
    rule.advanceFrame();
    before = composed;
    rule.advanceTimeBy(200);  // past where the way in would have ended, not yet out
    CHECK(composed == before && rule.onNodeWithTag("kutu").exists());
    rule.waitForIdle();
    CHECK(composed == before + 1 && !rule.onNodeWithTag("kutu").exists());
}

TEST(animate_enter_exit_gives_children_their_own_transitions) {
    auto open = mutableStateOf(false);
    auto later = mutableStateOf(false);
    KompozTestRule rule([&] {
        Column([=] {
            AnimatedVisibility(open.get(), Modifier(), EnterTransition::None, ExitTransition::None, [&](const AnimatedVisibilityScope& s) {
                Column([=] {
                    Box(Modifier().size(100, 40).then(s.animateEnterExit(fadeIn(0, tween(300)), fadeOut(0, tween(300)))).testTag("perde"));
                    Box(s.animateEnterExit(slideInVertically(1, tween(600)), slideOutVertically(1, tween(600))).size(100, 40),
                        [] { Box(Modifier().fillMaxSize().testTag("sayfa")); });
                });
            });
            // Shown from the start (composed after the rule has settled, to see its first frames): no entrance.
            if (later.get())
                AnimatedVisibility(true, Modifier(), EnterTransition::None, ExitTransition::None, [&](const AnimatedVisibilityScope& s) {
                    Box(Modifier().size(100, 40).then(s.animateEnterExit(fadeIn(0, tween(300)), fadeOut(0, tween(300)))).testTag("baştan"));
                });
        });
    });
    auto alphas = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        return canvas.layerAlphas;
    };
    later.set(true);
    rule.advanceFrame();
    rule.advanceTimeBy(48);
    CHECK(!rule.onNodeWithTag("perde").exists() && rule.onNodeWithTag("baştan").exists() && alphas().empty());
    open.set(true);
    rule.advanceFrame();
    rule.advanceTimeBy(48);
    // The content came in at once (EnterTransition::None); its children come in their own ways.
    auto a = alphas();
    CHECK(a.size() == 1 && a[0] > 0 && a[0] < 0.5f);
    Rect perde = rule.onNodeWithTag("perde").bounds();
    float rest = perde.bottom();  // where the sliding one ends up
    CHECK(near(rule.onNodeWithTag("sayfa").bounds().y, rest + 40, 4));  // a whole height down
    rule.advanceTimeBy(350);
    CHECK(alphas().empty());  // the fade is done
    float y = rule.onNodeWithTag("sayfa").bounds().y;
    CHECK(y > rest + 1 && y < rest + 39);  // the slide is not
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("sayfa").bounds().y, rest));
    // Hidden: the content stays until both are out.
    open.set(false);
    rule.advanceFrame();
    CHECK(rule.onNodeWithTag("perde").exists() && rule.onNodeWithTag("sayfa").exists());
    rule.advanceTimeBy(350);
    y = rule.onNodeWithTag("sayfa").bounds().y;
    CHECK(rule.onNodeWithTag("perde").exists() && y > rest + 1 && y < rest + 39);
    rule.waitForIdle();
    CHECK(!rule.onNodeWithTag("perde").exists() && !rule.onNodeWithTag("sayfa").exists());
    // Shown again half way out: they turn back from where they are.
    open.set(true);
    rule.waitForIdle();
    open.set(false);
    rule.advanceFrame();
    rule.advanceTimeBy(300);
    float turned = rule.onNodeWithTag("sayfa").bounds().y;
    open.set(true);
    rule.advanceFrame();  // turned at this frame, from where it is then (a frame further out)
    float back = rule.onNodeWithTag("sayfa").bounds().y;
    rule.advanceTimeBy(48);
    y = rule.onNodeWithTag("sayfa").bounds().y;
    CHECK(back <= turned + 4 && y > rest && y < back);  // (eased: slow at first)
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("perde").exists() && near(rule.onNodeWithTag("sayfa").bounds().y, rest));
}

TEST(animated_content_waits_for_its_childrens_exits) {
    auto page = mutableStateOf(0);
    KompozTestRule rule([&] {
        AnimatedContent(page.get(), [](const AnimatedContentScope& s, const int& p) {
            Box(s.animateEnterExit(slideInHorizontally(1, tween(500)), slideOutHorizontally(-1, tween(500))).size(100, 40),
                [=] { Box(Modifier().fillMaxSize().testTag(std::format("sayfa {}", p))); });
        }, Modifier(), togetherWith(fadeIn(0, tween(100)), fadeOut(0, tween(100))));
    });
    float rest = rule.onNodeWithTag("sayfa 0").bounds().x;
    page.set(1);
    rule.advanceFrame();
    CHECK(rule.onNodeWithTag("sayfa 1").bounds().x > rest + 90);  // coming in from the right
    rule.advanceTimeBy(300);
    // The old page's own fade is over; its child still slides out, so it stays.
    CHECK(rule.onNodeWithTag("sayfa 0").exists() && rule.onNodeWithTag("sayfa 0").bounds().x < rest - 1);
    rule.waitForIdle();
    CHECK(!rule.onNodeWithTag("sayfa 0").exists() && near(rule.onNodeWithTag("sayfa 1").bounds().x, rest));
}

namespace {
// Skipped while its modifier is the same as last time.
void ActionBox(Modifier m, CallSite site = CallSite::current()) {
    kompozable(site, m, [=] { Box(m.size(10)); });
}
} // namespace

TEST(semantics_ranges_live_regions_custom_actions_and_order) {
    auto value = mutableStateOf(50.f);
    auto finished = std::make_shared<int>(0);
    auto said = std::make_shared<std::vector<std::string>>();
    auto round = mutableStateOf(0);
    KompozTestRule rule([&] {
        Column([=] {
            Slider(value.get(), [&](float v) { value.set(v); }, Modifier().testTag("ayar"),
                   valueFrom = 0, valueTo = 100, steps = 3, onValueChangeFinished = [finished] { ++*finished; });
            Slider(0.5f, [](float) {}, Modifier().testTag("kapalı"), enabled = false);
            LinearProgressIndicator(0.3f, Modifier().testTag("yükleme"));
            CircularProgressIndicator(Modifier().testTag("bekleme"));
            Text(std::format("{} yeni ileti", round.get()), Modifier().testTag("sayaç").semantics({.liveRegion = LiveRegionMode::Polite}));
            ActionBox(Modifier().testTag("ileti").semantics({.contentDescription = "İleti",
                                                              .customActions = {{"Arşivle", [said, n = round.get()] {
                                                                                     said->push_back(std::format("arşivle {}", n));
                                                                                     return true;
                                                                                 }},
                                                                                {"Sil", [] { return false; }}}}));
            // Two semantics on one node: their actions together, the first range, live region and index.
            Box(Modifier()
                    .size(10)
                    .semantics({.contentDescription = "iki", .progressBarRangeInfo = ProgressBarRangeInfo{1, 0, 2},
                                .customActions = {{"bir", [] { return true; }}}})
                    .semantics({.progressBarRangeInfo = ProgressBarRangeInfo{9, 0, 9}, .setProgress = [](float) { return true; },
                                .liveRegion = LiveRegionMode::Assertive, .customActions = {{"iki", [] { return true; }}}, .traversalIndex = 3}));
            // Read in the order their traversal indexes give: b, c, then a and what is inside it.
            Column(Modifier().semantics({.contentDescription = "sıra"}), [] {
                Column(Modifier().semantics({.contentDescription = "a", .traversalIndex = 2}), [] { Text("a1"); });
                Text("b", Modifier().semantics({.traversalIndex = -1}));
                Text("c");
            });
        });
    }, {400, 800});
    auto tree = [&] { return rule.host().semanticsTree(); };
    auto node = [&](const std::string& label) {
        for (const SemanticsNode& n : tree())
            if (n.label == label) return n;
        return SemanticsNode{.id = -1};
    };
    auto byTag = [&](const char* tag) {  // the node under a tagged one's middle
        Offset at = rule.onNodeWithTag(tag).bounds().center();
        SemanticsNode best{.id = -1};
        for (const SemanticsNode& n : tree())
            if (n.bounds.contains(at) && (best.id < 0 || n.bounds.width * n.bounds.height <= best.bounds.width * best.bounds.height)) best = n;
        return best;
    };
    // A slider: its value in its range with its steps; set to 70 it snaps to 75 (the steps are 25 apart).
    SemanticsNode slider = byTag("ayar");
    CHECK((slider.role == SemanticsRole::Slider && slider.range == ProgressBarRangeInfo{50, 0, 100, 3} && slider.settable));
    CHECK(rule.host().performSemanticsAction(slider.id, SemanticsAction::SetProgress, 70));
    rule.waitForIdle();
    CHECK(value.get() == 75 && *finished == 1 && byTag("ayar").range->current == 75);
    CHECK(!byTag("kapalı").settable && byTag("kapalı").range.has_value());  // disabled: shown, not set
    CHECK(!rule.host().performSemanticsAction(byTag("kapalı").id, SemanticsAction::SetProgress, 0.2f));
    // Progress bars.
    CHECK((byTag("yükleme").range == ProgressBarRangeInfo{0.3f, 0, 1} && byTag("bekleme").range == ProgressBarRangeInfo::Indeterminate));
    // A live region.
    CHECK(node("0 yeni ileti").liveRegion == LiveRegionMode::Polite && node("İleti").liveRegion == LiveRegionMode::None);
    // Custom actions: offered by label, done by index; the latest composition's are the ones called.
    SemanticsNode message = node("İleti");
    CHECK((message.customActions == std::vector<std::string>{"Arşivle", "Sil"}));
    round.set(1);
    rule.waitForIdle();
    message = node("İleti");
    CHECK(rule.host().performSemanticsAction(message.id, SemanticsAction::CustomAction, 0));
    CHECK(!rule.host().performSemanticsAction(message.id, SemanticsAction::CustomAction, 1));  // it said it couldn't
    CHECK(!rule.host().performSemanticsAction(message.id, SemanticsAction::CustomAction, 2));  // there is none
    CHECK((*said == std::vector<std::string>{"arşivle 1"}));
    SemanticsNode two = node("iki");
    CHECK((two.customActions == std::vector<std::string>{"bir", "iki"} && two.range == ProgressBarRangeInfo{1, 0, 2} && two.settable &&
           two.liveRegion == LiveRegionMode::Assertive));
    // Traversal order among the nodes of a parent.
    std::vector<std::string> order;
    int parent = node("sıra").id;
    std::function<void(int)> walk = [&](int p) {
        for (const SemanticsNode& n : tree())
            if (n.parent == p) {
                order.push_back(n.label);
                walk(n.id);
            }
    };
    walk(parent);
    CHECK((order == std::vector<std::string>{"b", "c", "a", "a1"}));
    // ...and in the list itself, parents before what is inside them, in that order ("iki", with
    // its index of 3, after "sıra" among the column's nodes).
    std::vector<std::string> listed;
    bool in = false;
    for (const SemanticsNode& n : tree()) {
        if (n.label == "sıra") in = true;
        else if (in) listed.push_back(n.label);
    }
    CHECK((listed == std::vector<std::string>{"b", "c", "a", "a1", "iki"}));
}

TEST(on_layout_rect_changed_debounces_and_throttles) {
    struct Told {
        char who;
        float y, visible;
    };
    auto told = std::make_shared<std::vector<Told>>();
    auto shown = mutableStateOf(true);
    ScrollState scroll;
    KompozTestRule rule([&] {
        auto report = [told](char who) {
            return [told, who](const RelativeLayoutBounds& b) { told->push_back({who, b.positionInWindow().y, b.fractionVisibleInWindow()}); };
        };
        Column(Modifier().fillMaxSize().verticalScroll(scroll), [=] {
            Box(Modifier().fillMaxWidth().height(200));
            if (shown.get()) Box(Modifier().fillMaxWidth().height(100).onLayoutRectChanged(report('a')));       // at 200: debounced 64 ms
            Box(Modifier().fillMaxWidth().height(100).onLayoutRectChanged(report('b'), 100, 0));                // at 300: throttled
            Box(Modifier().fillMaxWidth().height(100).onLayoutRectChanged(report('c'), 0, 0));                  // at 400: at once
            Box(Modifier().fillMaxWidth().height(1000));
        });
    }, {400, 450});
    auto of = [&](char who) {
        std::vector<Told> out;
        for (const Told& t : *told)
            if (t.who == who) out.push_back(t);
        return out;
    };
    // Laid out (the rule waits until all is still): each told once, c half in the window.
    CHECK(of('a').size() == 1 && of('b').size() == 1 && of('c').size() == 1);
    CHECK(near(of('a')[0].y, 200) && near(of('a')[0].visible, 1) && near(of('c')[0].y, 400) && near(of('c')[0].visible, 0.5f));
    // Scrolled 10 dp a frame (16 ms) for 12 frames: c each frame; b at once, then not for 100 ms
    // (the 8th frame, 112 ms on); a not while it moves.
    rule.advanceTimeBy(200);
    told->clear();
    for (int i = 1; i <= 12; ++i) {
        scroll.scrollTo(10.f * float(i));
        rule.advanceFrame();
    }
    CHECK(of('c').size() == 12 && near(of('c').back().y, 400 - 120) && near(of('c').back().visible, 1));
    CHECK(of('b').size() == 2 && near(of('b')[0].y, 300 - 10) && near(of('b')[1].y, 300 - 80) && of('a').empty());
    rule.waitForIdle();  // stopped: a told where it stopped, b its last place once the throttle lets it
    CHECK(of('a').size() == 1 && near(of('a')[0].y, 200 - 120) && of('b').size() == 3 && near(of('b')[2].y, 300 - 120));
    CHECK(of('c').size() == 12);
    // Leaving the layout, even while its new place waits to be told: nothing told (b and c move
    // up, and are told).
    told->clear();
    scroll.scrollTo(130);
    rule.advanceFrame();
    shown.set(false);
    rule.waitForIdle();
    CHECK(of('a').empty() && of('c').size() == 2 && near(of('c').back().y, 300 - 130));
    CHECK(of('b').size() == 1 && near(of('b')[0].y, 200 - 130));  // its throttle still running at the scroll: the latest place only
}

TEST(system_gesture_exclusion_keeps_the_rects_in_view) {
    auto shown = mutableStateOf(true);
    ScrollState scroll;
    KompozTestRule rule([&] {
        Column([=, &scroll] {
            if (shown.get()) Box(Modifier().size(100, 50).systemGestureExclusion());  // 0..50, all of it
            // Only its first 30 dp across (a slider's edge, say).
            Box(Modifier().size(200, 60).systemGestureExclusion([](const LayoutCoordinates& c) { return Rect{0, 0, 30, c.size().height}; }));
            Column(Modifier().fillMaxWidth().height(100).verticalScroll(scroll), [] {  // what is scrolled out of it is not kept
                Box(Modifier().fillMaxWidth().height(80));
                Box(Modifier().size(50, 80).systemGestureExclusion());
                Box(Modifier().size(50, 80).systemGestureExclusion());  // 160..240: never in view
            });
            Box(Modifier().size(40));
        });
    }, {400, 800});
    auto rects = [&] { return rule.host().systemGestureExclusion(); };
    auto same = [](const Rect& a, Rect b) { return near(a.x, b.x) && near(a.y, b.y) && near(a.width, b.width) && near(a.height, b.height); };
    auto r = rects();
    CHECK(r.size() == 3 && same(r[0], {0, 0, 100, 50}) && same(r[1], {0, 50, 30, 60}) && same(r[2], {0, 110 + 80, 50, 20}));
    scroll.scrollTo(60);  // more of the last one in view
    rule.waitForIdle();
    r = rects();
    CHECK(r.size() == 3 && same(r[2], {0, 110 + 20, 50, 80}));
    shown.set(false);  // gone, and the others up 50 dp
    rule.waitForIdle();
    r = rects();
    CHECK(r.size() == 2 && same(r[0], {0, 0, 30, 60}) && same(r[1], {0, 60 + 20, 50, 80}));
}

TEST(gradient_tile_modes_go_on_past_the_ends) {
    Color a{1, 0, 0, 1}, b{0, 0, 1, 1};
    auto at = [&](TileMode mode, float x) {  // 0..10 dp from red to blue, painting 0..100
        return Brush::horizontalGradient({a, b}, 0, 10, mode).colorAt({x, 5}, {0, 0, 100, 10});
    };
    auto same = [](Color p, Color q) { return near(p.red(), q.red(), 0.01f) && near(p.blue(), q.blue(), 0.01f) && near(p.alpha(), q.alpha(), 0.01f); };
    Color quarter = alongGradient(a, b, 0.25f);
    CHECK(same(at(TileMode::Clamp, 2.5f), quarter) && same(at(TileMode::Clamp, 32.5f), b) && same(at(TileMode::Clamp, -5), a));
    CHECK(same(at(TileMode::Repeated, 12.5f), quarter) && same(at(TileMode::Repeated, 32.5f), quarter) && same(at(TileMode::Repeated, -7.5f), quarter));
    CHECK(same(at(TileMode::Mirror, 12.5f), alongGradient(a, b, 0.75f)) && same(at(TileMode::Mirror, 22.5f), quarter) && same(at(TileMode::Mirror, -2.5f), quarter));
    CHECK(same(at(TileMode::Decal, 2.5f), quarter) && at(TileMode::Decal, 12.5f).alpha() == 0 && at(TileMode::Decal, -1).alpha() == 0);
    // A radial one too; and the mode makes brushes differ.
    Brush rings = Brush::radialGradient({a, b}, Offset{50, 50}, 10, TileMode::Repeated);
    CHECK(same(rings.colorAt({50 + 12.5f, 50}, {0, 0, 100, 100}), quarter));
    CHECK(!(Brush::horizontalGradient({a, b}, 0, 10, TileMode::Mirror) == Brush::horizontalGradient({a, b}, 0, 10)));
}

// Compose's shaders: gradients at their stops (or evenly) as their tile modes say; an image
// bilinearly from its pixels, tiled each way; a composite by its blend mode; through transforms,
// its own first; equal by what they are.
TEST(shaders_are_composes) {
    Color red{1, 0, 0, 1}, blue{0, 0, 1, 1}, green{0, 1, 0, 1};
    auto same = [](Color p, Color q) { return near(p.red(), q.red(), 0.01f) && near(p.green(), q.green(), 0.01f) && near(p.blue(), q.blue(), 0.01f) && near(p.alpha(), q.alpha(), 0.01f); };
    Shader even = LinearGradientShader({10, 0}, {30, 0}, {red, green, blue});
    CHECK(even.kind() == Shader::Kind::Linear && even.stops().size() == 3 && near(even.stops()[1].offset, 0.5f, 1e-6f));
    CHECK(same(even.colorAt({15, 7}), alongGradient(red, green, 0.5f)) && same(even.colorAt({0, 0}), red) && same(even.colorAt({40, 0}), blue));
    Shader placed = LinearGradientShader({0, 0}, {0, 100}, {red, blue}, {0.2f, 0.4f}, TileMode::Mirror);
    CHECK(same(placed.colorAt({0, 30}), alongGradient(red, blue, 0.5f)) && same(placed.colorAt({0, 170}), alongGradient(red, blue, 0.5f)));
    CHECK(same(LinearGradientShader({0, 0}, {10, 0}, {red, blue}, {}, TileMode::Repeated).colorAt({12.5f, 0}), alongGradient(red, blue, 0.25f)));
    CHECK(LinearGradientShader({0, 0}, {10, 0}, {red, blue}, {}, TileMode::Decal).colorAt({12, 0}).alpha() == 0);
    Shader radial = RadialGradientShader({50, 50}, 20, {red, blue});
    CHECK(radial.kind() == Shader::Kind::Radial && same(radial.colorAt({50, 60}), alongGradient(red, blue, 0.5f)) && near(radial.radius(), 20, 1e-6f));
    Shader sweep = SweepGradientShader({0, 0}, {red, blue});
    CHECK(same(sweep.colorAt({0, 10}), alongGradient(red, blue, 0.25f)));  // clockwise from 3 o'clock: 6 o'clock a quarter round
    // An image: a pixel a dp, bilinearly between pixel centers (premultiplied: a clear pixel adds no color).
    ImageBitmap img = ImageBitmap::fromPixels(2, 1, {255, 0, 0, 255, 0, 0, 255, 0});
    Shader clamp = ImageShader(img);
    CHECK(same(clamp.colorAt({0.5f, 0.5f}), red) && same(clamp.colorAt({1, 0.5f}), red.copy(0.5f)) && same(clamp.colorAt({-3, 0.5f}), red));
    CHECK(clamp.colorAt({5, 0.5f}).alpha() == 0);
    CHECK(same(ImageShader(img, TileMode::Repeated).colorAt({2.5f, 0.5f}), red) && ImageShader(img, TileMode::Repeated).colorAt({3.5f, 0.5f}).alpha() == 0);
    CHECK(ImageShader(img, TileMode::Mirror).colorAt({2.5f, 0.5f}).alpha() == 0);
    CHECK(same(ImageShader(img, TileMode::Mirror).colorAt({3.5f, 0.5f}), red));
    CHECK(ImageShader(img, TileMode::Decal).colorAt({-0.5f, 0.5f}).alpha() == 0 && same(ImageShader(img, TileMode::Clamp, TileMode::Decal).colorAt({0.5f, 0.75f}), red.copy(0.75f)));
    // A composite: src onto dst.
    Shader both = CompositeShader(LinearGradientShader({0, 0}, {10, 0}, {red, red}), LinearGradientShader({0, 0}, {10, 0}, {blue.copy(0), blue}), BlendMode::SrcOver);
    CHECK(both.kind() == Shader::Kind::Composite && both.blendMode() == BlendMode::SrcOver && both.dst().stops().front().color == red);
    CHECK(same(both.colorAt({5, 0}), blend(blue.copy(0.5f), red, BlendMode::SrcOver)) && same(both.colorAt({10, 0}), blue));
    CHECK(same(CompositeShader(both.dst(), both.src(), BlendMode::DstIn).colorAt({5, 0}), red.copy(0.5f)));
    // Transforms: what it painted at p, at matrix(p); a second after the first.
    Matrix right, twice;
    right.translate(10, 0);
    twice.scale(2, 2);
    Shader moved = even.transformed(right);
    CHECK(moved.transform() && same(moved.colorAt({25, 0}), alongGradient(red, green, 0.5f)) && !even.transform());
    CHECK(same(moved.transformed(twice).colorAt({50, 0}), alongGradient(red, green, 0.5f)));  // (15 + 10) * 2
    CHECK(same(even.transformed(twice).transformed(right).colorAt({40, 0}), alongGradient(red, green, 0.5f)));  // 15 * 2 + 10
    CHECK(even.transformed(Matrix()) == even && !even.transformed(Matrix()).transform());
    // Equal by what they are.
    CHECK(LinearGradientShader({10, 0}, {30, 0}, {red, green, blue}) == even && !(even == moved) && !(radial == RadialGradientShader({50, 50}, 21, {red, blue})));
    CHECK(ImageShader(img) == clamp && !(ImageShader(img, TileMode::Repeated) == clamp) && !(both == CompositeShader(both.dst(), both.src(), BlendMode::DstIn)));
    CHECK(Shader().colorAt({0, 0}).alpha() == 0 && !(Shader() == even));
}

// Brushes as Compose's ShaderBrush: a shader made for the size it paints (made again only for
// another), faded by a paint's alpha, through a transform; composites; intrinsic sizes; lerp.
TEST(shader_brushes_are_composes) {
    Color red{1, 0, 0, 1}, blue{0, 0, 1, 1}, green{0, 1, 0, 1};
    auto same = [](Color p, Color q) { return near(p.red(), q.red(), 0.01f) && near(p.green(), q.green(), 0.01f) && near(p.blue(), q.blue(), 0.01f) && near(p.alpha(), q.alpha(), 0.01f); };
    int made = 0;
    Size madeFor;
    Brush own = Brush::shader([&](Size size) {
        ++made, madeFor = size;
        return LinearGradientShader({0, 0}, {size.width, 0}, {red, blue});
    }, Size{40, 20});
    CHECK(own.kind() == Brush::Kind::Shader && !own.isSolid());
    CHECK(same(own.colorAt({150, 60}, {100, 50, 100, 20}), alongGradient(red, blue, 0.5f)) && made == 1 && near(madeFor.width, 100, 1e-6f));
    CHECK(same(own.colorAt({125, 60}, {100, 50, 100, 20}), alongGradient(red, blue, 0.25f)) && made == 1);  // the same size: not made again
    CHECK(same(own.colorAt({110, 60}, {100, 50, 20, 20}), alongGradient(red, blue, 0.5f)) && made == 2);
    Brush copy = own;
    CHECK(copy == own && !(own == Brush::shader([](Size) { return Shader(); })));
    CHECK(near(own.intrinsicSize().width, 40, 1e-6f) && near(own.intrinsicSize().height, 20, 1e-6f));
    // Faded: what it paints as opaque as the paint's alpha says.
    Brush half = own.faded(0.5f);
    CHECK(near(half.shaderAlpha(), 0.5f, 1e-6f) && same(half.colorAt({150, 60}, {100, 50, 100, 20}), alongGradient(red, blue, 0.5f).copy(0.5f)) && !(half == own));
    CHECK(near(Brush::horizontalGradient({red, blue}).faded(0.5f).shaderAlpha(), 1, 1e-6f));  // (a gradient's alpha is in its stops)
    // One shader whatever the size.
    Shader rings = RadialGradientShader({5, 5}, 5, {red, blue}, {}, TileMode::Repeated);
    Brush fixed = Brush::shader(rings);
    CHECK(fixed.createShader({300, 300}) == rings && same(fixed.colorAt({17.5f, 5}, {0, 0, 300, 300}), alongGradient(red, blue, 0.5f)));
    CHECK(fixed == Brush::shader(RadialGradientShader({5, 5}, 5, {red, blue}, {}, TileMode::Repeated)) &&
          !(fixed == Brush::shader(RadialGradientShader({5, 5}, 6, {red, blue}, {}, TileMode::Repeated))) &&
          !(fixed == Brush::shader([rings](Size) { return rings; })));  // equal by its shader
    // Transforms: a gradient's or a shader's, in the dp of what it paints; a color has none.
    Matrix down;
    down.translate(0, 10);
    Brush h = Brush::horizontalGradient({red, blue}, 0, 20);
    Brush turned = h.withTransform([] {
        Matrix m;
        m.rotateZ(90);
        return m;
    }());
    CHECK(turned.transform() && same(turned.colorAt({100, 55}, {100, 50, 20, 20}), alongGradient(red, blue, 0.25f)));
    CHECK(near(turned.parameterAt({100, 55}, {100, 50, 20, 20}), 0.25f, 1e-4f));
    CHECK(!Brush::solid(red).withTransform(down).transform() && !h.withTransform(Matrix()).transform() && !h.withTransform(std::nullopt).transform());
    CHECK(h.withTransform(down).createShader({20, 20}) == h.createShader({20, 20}).transformed(down));
    CHECK(same(fixed.withTransform(down).colorAt({17.5f, 15}, {0, 0, 300, 300}), alongGradient(red, blue, 0.5f)));
    CHECK(!(h.withTransform(down) == h) && h.withTransform(down) == h.withTransform(down));
    // A brush's shader: a gradient's where it lies on that size; a color's a gradient of it.
    Shader hs = h.createShader({50, 30});
    CHECK(hs.kind() == Shader::Kind::Linear && hs.start() == (Offset{0, 0}) && hs.end() == (Offset{20, 0}) && hs.stops() == h.stops());
    Shader solid = Brush::solid(green).createShader({50, 30});
    CHECK(solid.kind() == Shader::Kind::Linear && same(solid.colorAt({7, 7}), green) && solid.end() == (Offset{0, 30}));
    Shader r = Brush::radialGradient({red, blue}).createShader({50, 30});
    CHECK(r.kind() == Shader::Kind::Radial && r.start() == (Offset{25, 15}) && near(r.radius(), 15, 1e-6f));
    CHECK(Brush::sweepGradient({red, blue}, Offset{3, 4}).createShader({50, 30}).start() == (Offset{3, 4}));
    // Composites (Brush.composite): their two made shaders composited; equal by what they composite.
    Brush over = Brush::composite(Brush::solid(red), Brush::horizontalGradient({blue.copy(0), blue}), BlendMode::SrcOver);
    Shader os = over.createShader({10, 10});
    CHECK(os.kind() == Shader::Kind::Composite && os.blendMode() == BlendMode::SrcOver && os.dst() == Brush::solid(red).createShader({10, 10}));
    CHECK(same(over.colorAt({5, 5}, {0, 0, 10, 10}), blend(blue.copy(0.5f), red, BlendMode::SrcOver)));
    CHECK(over == Brush::composite(Brush::solid(red), Brush::horizontalGradient({blue.copy(0), blue}), BlendMode::SrcOver));
    CHECK(!(over == Brush::composite(Brush::solid(red), Brush::horizontalGradient({blue.copy(0), blue}), BlendMode::Multiply)));
    CHECK(!(over == Brush::composite(Brush::solid(green), Brush::horizontalGradient({blue.copy(0), blue}), BlendMode::SrcOver)));
    // Intrinsic sizes (Compose's): a linear gradient's between its ends where they are given, a radial one's diameter.
    auto unset = [](float v) { return std::isnan(v); };
    Size hz = Brush::horizontalGradient({red, blue}, 5, 25).intrinsicSize();
    CHECK(near(hz.width, 20, 1e-6f) && near(hz.height, 0, 1e-6f));
    Size far = Brush::horizontalGradient({red, blue}, 5).intrinsicSize();
    CHECK(unset(far.width) && near(far.height, 0, 1e-6f));
    CHECK(unset(Brush::linearGradient({red, blue}).intrinsicSize().width) && unset(Brush::linearGradient({red, blue}).intrinsicSize().height));
    CHECK(near(Brush::radialGradient({red, blue}, std::nullopt, 7).intrinsicSize().width, 14, 1e-6f) && unset(Brush::radialGradient({red, blue}).intrinsicSize().height));
    CHECK(unset(Brush::sweepGradient({red, blue}).intrinsicSize().width) && unset(Brush::solid(red).intrinsicSize().width) &&
          unset(Brush::shader(rings).intrinsicSize().width) && unset(over.intrinsicSize().width));
}

// lerp of brushes (Compose's Interpolatable): colors mix; gradients of a kind mix colors, stops and
// geometry; a color with a gradient as that gradient in the color; anything else switches halfway.
TEST(brushes_lerp_as_composes) {
    Color red{1, 0, 0, 1}, blue{0, 0, 1, 1}, green{0, 1, 0, 1};
    auto same = [](Color p, Color q) { return near(p.red(), q.red(), 0.01f) && near(p.green(), q.green(), 0.01f) && near(p.blue(), q.blue(), 0.01f) && near(p.alpha(), q.alpha(), 0.01f); };
    Brush mixed = lerp(Brush::solid(red), Brush::solid(blue), 0.25f);
    CHECK(mixed.isSolid() && same(mixed.stops().front().color, lerp(red, blue, 0.25f)));
    // Two linear gradients: colors index by index, the shorter's last again; ends mixed.
    Brush a = Brush::linearGradient({red, green}, {0, 0}, {10, 0}), b = Brush::linearGradient({blue, blue, red}, {0, 10}, {20, 0});
    Brush ab = lerp(a, b, 0.5f);
    CHECK(ab.kind() == Brush::Kind::Linear && ab.stops().size() == 3);
    CHECK(same(ab.stops()[0].color, lerp(red, blue, 0.5f)) && same(ab.stops()[1].color, lerp(green, blue, 0.5f)) && same(ab.stops()[2].color, lerp(green, red, 0.5f)));
    CHECK(near(ab.stops()[1].offset, 0.5f, 1e-6f));  // (colors spread evenly: evenly again)
    Brush::Geometry g = ab.geometry({0, 0, 100, 100});
    CHECK(g.start == (Offset{0, 5}) && g.end == (Offset{15, 0}));
    // Given stops mix offsets; an end at the far edge switches halfway.
    Brush s1 = Brush::linearGradient(std::vector<ColorStop>{{0, red}, {0.2f, blue}}, {0, 0}, {10, 0});
    Brush s2 = Brush::linearGradient(std::vector<ColorStop>{{0.4f, red}, {0.6f, blue}}, {0, 0}, {kInfinity, 0});
    Brush s12 = lerp(s1, s2, 0.25f);
    CHECK(near(s12.stops()[0].offset, 0.1f, 1e-5f) && near(s12.stops()[1].offset, 0.3f, 1e-5f));
    CHECK(s12.geometry({0, 0, 100, 100}).end == (Offset{10, 0}) && lerp(s1, s2, 0.75f).geometry({0, 0, 100, 100}).end == (Offset{100, 0}));
    // Tile modes and unset centers switch halfway; radii mix.
    Brush r1 = Brush::radialGradient({red, blue}, Offset{10, 10}, 10, TileMode::Repeated), r2 = Brush::radialGradient({red, blue}, Offset{30, 10}, 30);
    Brush r12 = lerp(r1, r2, 0.25f);
    CHECK(r12.tileMode() == TileMode::Repeated && lerp(r1, r2, 0.5f).tileMode() == TileMode::Clamp);
    CHECK(r12.geometry({0, 0, 100, 100}).start == (Offset{15, 10}) && near(r12.geometry({0, 0, 100, 100}).radius, 15, 1e-5f));
    Brush centered = Brush::radialGradient({red, blue});
    CHECK(lerp(r1, centered, 0.25f).geometry({0, 0, 100, 100}).start == (Offset{10, 10}) && lerp(r1, centered, 0.75f).geometry({0, 0, 100, 100}).start == (Offset{50, 50}));
    // A color and a gradient: the gradient, its colors toward the color (either way round).
    Brush toward = lerp(Brush::solid(green), Brush::horizontalGradient({red, blue}, 0, 10), 0.75f);
    CHECK(toward.kind() == Brush::Kind::Linear && same(toward.stops()[0].color, lerp(green, red, 0.75f)) && same(toward.stops()[1].color, lerp(green, blue, 0.75f)));
    CHECK(toward.geometry({0, 0, 100, 100}).end == (Offset{10, 0}));
    Brush back = lerp(Brush::horizontalGradient({red, blue}, 0, 10), Brush::solid(green), 0.25f);
    CHECK(same(back.stops()[0].color, lerp(red, green, 0.25f)));
    // Anything else switches halfway: other kinds, shader brushes.
    Brush sweep = Brush::sweepGradient({red, blue}), own = Brush::shader(SweepGradientShader({0, 0}, {red, blue}));
    CHECK(lerp(a, sweep, 0.49f) == a && lerp(a, sweep, 0.5f) == sweep);
    CHECK(lerp(own, Brush::solid(red), 0.4f) == own && lerp(own, Brush::solid(red), 0.6f) == Brush::solid(red));
    CHECK(lerp(a, a, 0.3f) == a);
}

TEST(keep_screen_on_while_laid_out) {
    auto video = mutableStateOf(false);
    auto popup = mutableStateOf(false);
    KompozTestRule rule([&] {
        Column([=] {
            Text("Tarif");
            if (video.get()) Box(Modifier().size(100).keepScreenOn());
            if (popup.get()) Popup({}, [] { Box(Modifier().size(10).keepScreenOn()); });
        });
    }, {400, 800});
    KompozHost& host = rule.host();
    CHECK(!host.keepScreenOn());
    video.set(true);
    rule.waitForIdle();
    CHECK(host.keepScreenOn());
    video.set(false);
    rule.waitForIdle();
    CHECK(!host.keepScreenOn());
    popup.set(true);  // in a popup too
    rule.waitForIdle();
    CHECK(host.keepScreenOn());
    popup.set(false);
    rule.waitForIdle();
    CHECK(!host.keepScreenOn());
}

TEST(sensitive_content_while_laid_out) {
    auto card = mutableStateOf(false);
    auto taken = mutableStateOf(false);
    auto popup = mutableStateOf(false);
    KompozTestRule rule([&] {
        Column([=] {
            Text("Ödeme");
            if (card.get()) TextField("4111", [](std::string) {}, Modifier().sensitiveContent());
            if (taken.get()) Box(Modifier().size(10).sensitiveContent(false));  // taken back: no hint
            if (popup.get()) Popup({}, [] { Box(Modifier().size(10).sensitiveContent()); });
        });
    }, {400, 800});
    KompozHost& host = rule.host();
    CHECK(!host.sensitiveContent());
    card.set(true);
    rule.waitForIdle();
    CHECK(host.sensitiveContent());
    card.set(false);
    taken.set(true);
    rule.waitForIdle();
    CHECK(!host.sensitiveContent());
    popup.set(true);  // in a popup too
    rule.waitForIdle();
    CHECK(host.sensitiveContent());
    popup.set(false);
    rule.waitForIdle();
    CHECK(!host.sensitiveContent());
    // The same text taking the hint back (not skipped as if nothing changed).
    auto hint = mutableStateOf(true);
    KompozTestRule same([&] { Text("4111", Modifier().sensitiveContent(hint.get())); }, {400, 800});
    CHECK(same.host().sensitiveContent());
    hint.set(false);
    same.waitForIdle();
    CHECK(!same.host().sensitiveContent());
}

TEST(keyboard_insets_follow_its_slide) {
    KompozTestRule rule([&] {
        WindowInsets ime = WindowInsets::ime(), from = WindowInsets::imeAnimationSource(), to = WindowInsets::imeAnimationTarget();
        Column(Modifier().fillMaxSize().imePadding(), [=] {
            Text(std::format("{} {} {} {}", ime.bottom, from.bottom, to.bottom, WindowInsets::isImeVisible()));
            Box(Modifier().fillMaxWidth().weight(1).testTag("içerik"));
        });
    }, {400, 800});
    KompozHost& host = rule.host();
    auto shows = [&](const char* text, float height) {
        rule.waitForIdle();
        return rule.onNodeWithText(text).exists() && near(rule.onNodeWithTag("içerik").bounds().bottom(), height);
    };
    CHECK(shows("0 0 0 false", 800));
    // On its way up, a third of the way: the padding follows it; where it goes is known.
    host.setSystemInsets({.ime = {0, 0, 0, 100}, .imeAnimating = true, .imeVisible = true, .imeAnimationTarget = {0, 0, 0, 300}});
    CHECK(shows("100 0 300 true", 700));
    // Up and still: where it started and where it went are where it is.
    host.setSystemInsets({.ime = {0, 0, 0, 300}, .imeVisible = true, .imeAnimationTarget = {0, 0, 0, 123}});  // (a stale one)
    CHECK(shows("300 300 300 true", 500));
    // On its way down: not up any more.
    host.setSystemInsets({.ime = {0, 0, 0, 200}, .imeAnimating = true, .imeAnimationSource = {0, 0, 0, 300}});
    CHECK(shows("200 300 0 false", 600));
}

TEST(autofill_hears_of_text_fields_and_fills_them) {
    auto user = mutableStateOf(std::string());
    auto form = mutableStateOf(true);
    auto locked = mutableStateOf(false);
    std::optional<TextFieldState> password, code;
    std::vector<std::string> log;
    Rect focusedAt;
    KompozTestRule rule([&] {
        password = rememberTextFieldState();
        code = rememberTextFieldState();
        if (form.get())
            Column([=, &code, &password] {
                TextField(user.get(), [&](std::string v) { user.set(std::move(v)); },
                          Modifier().semantics({.contentType = ContentType::Username + ContentType::EmailAddress}).testTag("kullanıcı"),
                          label = "E-posta");
                SecureTextField(*password, Modifier().semantics({.contentType = ContentType::Password}).testTag("parola"),
                                label = "Parola", keyboardOptions = KeyboardOptions{});  // a plain keyboard: hidden text alone makes it a password
                TextField("sabit", [](std::string) {}, Modifier().testTag("not"),
                          label = "Not", keyboardOptions = KeyboardOptions{.keyboardType = KeyboardType::Password}, readOnly = locked.get());
                TextField(*code, Modifier().semantics({.contentDescription = "Kod"}).semantics({.contentType = ContentType::SmsOtpCode}),
                          keyboardOptions = KeyboardOptions{.keyboardType = KeyboardType::NumberPassword}, inputTransformation = InputTransformation::allCaps());
                Button([autofill = autofillManager()] { autofill.commit(); }, [] { Text("Giriş"); });
                Button([autofill = autofillManager()] { autofill.cancel(); }, [] { Text("Vazgeç"); });
            });
    }, {400, 800});
    KompozHost& host = rule.host();
    host.setCallbacks({.autofillFocus = [&](int id, Rect bounds, bool entered) {
                           log.push_back(std::format("{} {}", entered ? "giriş" : "çıkış", id));
                           if (entered) focusedAt = bounds;
                       },
                       .autofillValue = [&](int id, const std::string& text) { log.push_back(std::format("değer {} {}", id, text)); },
                       .autofillVisibility = [&](int id, bool visible) { log.push_back(std::format("{} {}", visible ? "görünür" : "gitti", id)); },
                       .autofillDone = [&](bool commit) { log.push_back(commit ? "kaydet" : "bırak"); }});
    host.invalidate();
    rule.waitForIdle();
    std::vector<SemanticsNode> fields;
    for (const SemanticsNode& n : host.semanticsTree())
        if (n.editable) fields.push_back(n);
    CHECK(fields.size() == 4);
    int userId = fields[0].id, passwordId = fields[1].id, noteId = fields[2].id, codeId = fields[3].id;
    CHECK((fields[0].contentType == std::vector<std::string>{"username", "emailAddress"}) && !fields[0].password);
    CHECK((fields[1].contentType == std::vector<std::string>{"password"}) && fields[1].password);  // hidden text
    CHECK(fields[2].contentType.empty() && fields[2].password);                                     // a password keyboard
    CHECK((fields[3].contentType == std::vector<std::string>{"smsOTPCode"}) && fields[3].password);  // from its second semantics
    // Each field is told as it comes into the layout.
    CHECK((log == std::vector<std::string>{std::format("görünür {}", userId), std::format("görünür {}", passwordId), std::format("görünür {}", noteId),
                                          std::format("görünür {}", codeId)}));
    log.clear();
    // Focused: entered, where it is; typed into: its text.
    rule.onNodeWithTag("kullanıcı").performTextInput("ay");
    CHECK(log.size() >= 2 && log[0] == std::format("giriş {}", userId) && log.back() == std::format("değer {} ay", userId));
    CHECK(host.focusedNode() && sameRect(focusedAt, host.focusedNode()->bounds()) && focusedAt.width > 100);
    log.clear();
    // Filled by the password manager: the focused one through the input method, the other one directly.
    CHECK(host.performSemanticsAction(userId, SemanticsAction::SetText, "ayse@example.com"));
    CHECK(host.performSemanticsAction(passwordId, SemanticsAction::SetText, "gizli"));
    rule.waitForIdle();
    CHECK(user.get() == "ayse@example.com" && password->text() == "gizli");
    CHECK((log == std::vector<std::string>{std::format("değer {} ayse@example.com", userId), std::format("değer {} gizli", passwordId)}));
    host.textInput("!");  // the input method has the filled text: typing goes on from it
    rule.waitForIdle();
    CHECK(user.get() == "ayse@example.com!");
    CHECK(host.performSemanticsAction(codeId, SemanticsAction::SetText, "ab12"));  // its input transformation still holds
    rule.waitForIdle();
    CHECK(code->text() == "AB12" && code->selection() == (TextRange{4, 4}));  // the caret at its end
    CHECK(!(Modifier().semantics({.contentType = ContentType::Username}) == Modifier().semantics({.contentType = ContentType::Password})));
    CHECK(!host.performSemanticsAction(userId, SemanticsAction::Click, "x") && !host.performSemanticsAction(9999, SemanticsAction::SetText, "x"));
    locked.set(true);
    rule.waitForIdle();
    CHECK(!host.performSemanticsAction(noteId, SemanticsAction::SetText, "x"));  // read-only
    log.clear();
    // Sent or dropped.
    rule.onNodeWithText("Giriş").performClick();
    rule.onNodeWithText("Vazgeç").performClick();
    CHECK(std::find(log.begin(), log.end(), "kaydet") != log.end() && log.back() == "bırak");
    log.clear();
    // The form goes: the focus leaves it, and its fields are gone.
    rule.onNodeWithTag("kullanıcı").performClick();
    log.clear();
    form.set(false);
    rule.waitForIdle();
    CHECK(std::find(log.begin(), log.end(), std::format("çıkış {}", userId)) != log.end());
    CHECK(std::find(log.begin(), log.end(), std::format("gitti {}", userId)) != log.end() &&
          std::find(log.begin(), log.end(), std::format("gitti {}", passwordId)) != log.end());
}

TEST(on_focus_event_and_progress_semantics) {
    auto events = std::make_shared<std::vector<std::string>>();
    auto changes = std::make_shared<std::vector<std::string>>();
    FocusRequester a, b, far;
    auto name = [](FocusState s) { return std::string(s.isFocused ? "focused" : s.hasFocus ? "inside" : "none"); };
    KompozTestRule rule([&] {
        Column([=, &a, &b, &far] {
            Column(Modifier().onFocusEvent([events, name](FocusState s) { events->push_back(name(s)); })
                       .onFocusChanged([changes, name](FocusState s) { changes->push_back(name(s)); }),
                   [=, &a, &b] {
                       Box(Modifier().size(20).focusRequester(a).focusable());
                       Box(Modifier().size(20).focusRequester(b).focusable());
                   });
            Box(Modifier().size(20).focusRequester(far).focusable());
            Box(Modifier().size(50).testTag("ilerleme").progressSemantics(15, 0, 10, 4));  // kept in its range
            Box(Modifier().size(50).testTag("belirsiz").progressSemantics());
        });
    }, {400, 800});
    a.requestFocus();
    rule.waitForIdle();
    b.requestFocus();  // the focus moves inside: an event, no change
    rule.waitForIdle();
    far.requestFocus();  // it leaves
    rule.waitForIdle();
    a.requestFocus();
    rule.waitForIdle();
    rule.host().clearFocus();
    rule.waitForIdle();
    CHECK((*events == std::vector<std::string>{"inside", "inside", "none", "inside", "none"}));
    CHECK((*changes == std::vector<std::string>{"inside", "none", "inside", "none"}));
    // ...and nothing while the focus moves elsewhere.
    events->clear();
    far.requestFocus();
    rule.waitForIdle();
    rule.host().clearFocus();
    rule.waitForIdle();
    CHECK(events->empty());
    auto range = [&](const char* tag) {
        Offset at = rule.onNodeWithTag(tag).bounds().center();
        for (const SemanticsNode& n : rule.host().semanticsTree())
            if (n.bounds.contains(at) && n.range) return n.range;
        return std::optional<ProgressBarRangeInfo>{};
    };
    CHECK((range("ilerleme") == ProgressBarRangeInfo{10, 0, 10, 4} && range("belirsiz") == ProgressBarRangeInfo::Indeterminate));
}

TEST(scroll_containers_clip_along_their_axis_and_leave_room_across) {
    KompozTestRule rule([&] {
        Column(Modifier().padding(40), [=] {
            Column(Modifier().size(200, 100).verticalScroll(rememberScrollState()), [] { Box(Modifier().size(200, 300)); });
            LazyRow(Modifier().size(200, 100), [] { items(10, [](int) { Box(Modifier().size(80, 100)); }); });
        });
    }, {400, 800});
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    auto has = [&](Rect want) { return std::any_of(canvas.clips.begin(), canvas.clips.end(), [&](Rect r) { return sameRect(r, want); }); };
    CHECK(has({40 - 30, 40, 200 + 60, 100}));   // the column: its height, 30 dp more each side across
    CHECK(has({40, 140 - 30, 200, 100 + 60}));  // the row: its width, 30 dp more above and below
}

TEST(bring_into_view_spec_puts_the_focused_item_where_it_says) {
    std::vector<FocusRequester> items(30), row(20), plain(20), scrolled(20);
    FocusRequester big;
    auto rtl = mutableStateOf(false);
    bool sameWith = true, sameWithout = false;  // a scroll modifier with a spec of its own is never taken as the same
    BringIntoViewSpec at100{[](float offset, float, float) { return offset - 100; }};  // its start 100 dp in
    KompozTestRule rule([&] {
        Row(Modifier().fillMaxSize(), [=, &at100, &big, &items, &plain, &row, &sameWith, &sameWithout, &scrolled] {
            KompozitionLocalProvider({LocalBringIntoViewSpec.provides(at100)}, [&] {
                LazyColumn(Modifier().width(100).fillMaxHeight().testTag("liste"), [&] {
                    kompoz::items(30, [&](int i) { Box(Modifier().fillMaxWidth().height(50).focusRequester(items[size_t(i)]).focusable().testTag(std::format("ö{}", i))); });
                });
                ScrollState st;
                sameWith = Modifier().verticalScroll(st) == Modifier().verticalScroll(st);
                Column(Modifier().width(100).fillMaxHeight().verticalScroll(rememberScrollState()), [=, &scrolled] {
                    for (int i = 0; i < 20; ++i)
                        Box(Modifier().fillMaxWidth().height(50).focusRequester(scrolled[size_t(i)]).focusable().testTag(std::format("s{}", i)));
                });
            });
            ScrollState st;
            sameWithout = Modifier().verticalScroll(st) == Modifier().verticalScroll(st);
            // Not under it: just far enough.
            Column(Modifier().width(100).fillMaxHeight().verticalScroll(rememberScrollState()), [=, &big, &plain] {
                for (int i = 0; i < 20; ++i)
                    Box(Modifier().fillMaxWidth().height(50).focusRequester(plain[size_t(i)]).focusable().testTag(std::format("d{}", i)));
                Box(Modifier().fillMaxWidth().height(700).focusRequester(big).focusable().testTag("büyük"));  // taller than the column
            });
            KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr),
                                      LocalBringIntoViewSpec.provides(BringIntoViewSpec{[](float offset, float, float) { return offset - 30; }})},
                                     [&] {
                                         LazyRow(Modifier().width(200).height(50), [&] {
                                             kompoz::items(20, [&](int i) {
                                                 Box(Modifier().width(50).fillMaxHeight().focusRequester(row[size_t(i)]).focusable().testTag(std::format("r{}", i)));
                                             });
                                         });
                                     });
        });
    }, {500, 500});
    CHECK(!sameWith && sameWithout);
    auto top = [&](const std::string& tag) { return rule.onNodeWithTag(tag).bounds().y; };
    items[12].requestFocus();
    rule.waitForIdle();
    CHECK(near(top("ö12"), 100));  // forwards: 100 dp in
    items[8].requestFocus();  // (composed: what is in view and half a view more)
    rule.waitForIdle();
    CHECK(near(top("ö8"), 100));  // back: 100 dp in too
    items[0].requestFocus();
    rule.waitForIdle();
    CHECK(near(top("ö0"), 0));  // as far as the list goes
    scrolled[12].requestFocus();  // a scrolling column under it too
    rule.waitForIdle();
    CHECK(near(top("s12"), 100));
    // The default: the end just shows.
    plain[14].requestFocus();
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("d14").bounds().bottom(), 500));
    big.requestFocus();  // bigger than the view: its start shows, not its end
    rule.waitForIdle();
    CHECK(near(top("büyük"), 0));
    // Along a row: from its start, the right one right to left.
    row[6].requestFocus();  // (composed: within half a view past the view)
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("r6").bounds().x, 300 + 30));  // the row starts at x = 300
    rtl.set(true);
    rule.waitForIdle();
    row[8].requestFocus();  // (composed: just out of view)
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("r8").bounds().right(), 500 - 30));
}

// An indication of the test's own: what it heard, and a mark it draws over the content.
struct HeardIndication final : IndicationNode {
    std::vector<Interaction::Type> heard;
    Color mark;
    std::shared_ptr<int> frames;  // counted by a coroutine of its own from its first press on
    HeardIndication(Color m, std::shared_ptr<int> f) : mark(m), frames(std::move(f)) {}
    void onInteraction(const Interaction& i) override {
        heard.push_back(i.type);
        if (i.type == Interaction::Type::Press && heard.size() == 1)
            coroutineScope().launch([f = frames]() -> Task {
                while (true) {
                    co_await awaitFrame();
                    ++*f;
                }
            });
    }
    void draw(ContentDrawScope& d) override {
        d.drawContent();
        d.drawRect(mark, {}, Size{4, 4});
    }
};
struct HeardFactory final : IndicationNodeFactory {
    Color mark;
    mutable std::vector<std::weak_ptr<HeardIndication>> made;
    std::shared_ptr<int> frames = std::make_shared<int>(0);
    explicit HeardFactory(Color m) : mark(m) {}
    std::shared_ptr<IndicationNode> create() const override {
        auto node = std::make_shared<HeardIndication>(mark, frames);
        made.push_back(node);
        return node;
    }
};

// An indication that draws a mark while its source is pressed, from what it heard (no state).
struct PressMark final : IndicationNode {
    bool pressed = false;
    void onInteraction(const Interaction& i) override {
        if (i.type == Interaction::Type::Press) pressed = true;
        if (i.type == Interaction::Type::Release || i.type == Interaction::Type::Cancel) pressed = false;
    }
    void draw(ContentDrawScope& d) override {
        d.drawContent();
        if (pressed) d.drawRect(Color::hex(0x00ff00), {}, Size{6, 6});
    }
};
struct PressMarkFactory final : IndicationNodeFactory {
    std::shared_ptr<IndicationNode> create() const override { return std::make_shared<PressMark>(); }
};

// What a frame keeps of a node is what drawing it records: the tests check every frame (the keep
// check), so each of these drawing changes fails there if the node isn't drawn again.
TEST(nodes_are_drawn_again_when_what_they_draw_from_changes) {
    auto mark = std::make_shared<PressMarkFactory>();
    MutableInteractionSource shared;
    auto tint = mutableStateOf(Color::hex(0xff0000));
    KompozTestRule rule([&] {
        auto layer = rememberGraphicsLayer();
        Column([=, &shared] {
            Box(Modifier().size(100, 50).clickable([] {}, {.indication = Indication::Kind::StateLayer}).testTag("düz"));
            // Pressed through another's source: only its indication hears of it.
            Box(Modifier().size(100, 50).clickable([] {}, {.interactionSource = shared, .indication = Indication(mark)}));
            Box(Modifier().size(100, 50).clickable([] {}, {.interactionSource = shared, .indication = false}).testTag("kaynak"));
            // Drawn into a layer of its own and that drawn: the nodes in it are drawn there.
            Box(Modifier().size(100, 50).drawWithContent([layer](ContentDrawScope& d) {
                d.record(layer, [&](DrawScope&) { d.drawContent(); });
                d.drawLayer(layer);
            }), [=] {
                Box(Modifier().padding(4), [=] {  // (read while drawing: nothing measured again)
                    Box(Modifier().size(20).drawBehind([tint](DrawScope& d) { d.drawRect(tint.get()); }));
                });
            });
        });
    }, {400, 800});
    int before = detail::keepCheckMismatches();
    // A press, and the screen drawn before the next frame (an accessibility service's, a test's):
    // the press still shows next frame; let go, it goes.
    Offset flat = rule.onNodeWithTag("düz").bounds().center();
    rule.host().pointerDown(flat);
    (void)rule.drawnTexts();
    rule.advanceFrame();
    rule.advanceTimeBy(100);
    rule.host().pointerUp(flat);
    rule.waitForIdle();
    // Pressed again, and a second finger makes it no tap: the press goes.
    rule.host().pointerDown(flat, -1, 0);
    rule.advanceTimeBy(100);
    rule.host().pointerDown({flat.x + 30, flat.y}, -1, 1);
    rule.advanceTimeBy(100);
    rule.host().pointerUp({flat.x + 30, flat.y}, -1, 1);
    rule.host().pointerUp(flat, -1, 0);
    rule.waitForIdle();
    // Its source pressed elsewhere: the mark shows, then goes.
    Offset other = rule.onNodeWithTag("kaynak").bounds().center();
    rule.host().pointerDown(other);
    rule.advanceTimeBy(100);
    rule.host().pointerUp(other);
    rule.waitForIdle();
    // What is drawn into the layer changes, deep in it.
    tint.set(Color::hex(0x0000ff));
    rule.waitForIdle();
    CHECK(detail::keepCheckMismatches() == before);
}

TEST(custom_indication_hears_its_component_and_draws_around_it) {
    auto red = std::make_shared<HeardFactory>(Color::hex(0xff0000)), blue = std::make_shared<HeardFactory>(Color::hex(0x0000ff));
    auto useBlue = mutableStateOf(false), enabled = mutableStateOf(true);
    auto tick = mutableStateOf(0);
    MutableInteractionSource own;
    KompozTestRule rule([&] {
        (void)tick.get();  // recomposed: the same factory keeps its node
        Column([=, &own] {
            Box(Modifier().size(100, 50).clickable([] {}, {.enabled = enabled.get(), .indication = Indication(useBlue.get() ? blue : red)}).testTag("tık"));
            // A component of one's own: its source, drawn by Modifier.indication.
            Box(Modifier().size(100, 50).indication(own, Indication(blue)).testTag("kendi"));
            KompozitionLocalProvider({LocalIndication.provides(Indication(red))}, [&] { Button([] {}, [] { Text("Düğme"); }); });
        });
    }, {400, 800});
    auto clickNode = [&] { return red->made.empty() ? nullptr : red->made.front().lock(); };
    CHECK(red->made.size() == 2 && blue->made.size() == 1);  // the box and the button; the component of one's own
    auto box = clickNode();
    Offset c = rule.onNodeWithTag("tık").bounds().center();
    rule.host().pointerDown(c, -1, 0, KompozHost::PointerType::Touch);  // a tap
    rule.advanceFrame();
    rule.host().pointerUp(c);
    rule.waitForIdle();
    CHECK(box && (box->heard == std::vector<Interaction::Type>{Interaction::Type::Press, Interaction::Type::Release}));
    // A mouse going over it and away.
    rule.host().pointerMove(c);
    rule.waitForIdle();
    rule.host().pointerExit();
    rule.waitForIdle();
    CHECK(box->heard.size() == 4 && box->heard[2] == Interaction::Type::HoverEnter && box->heard[3] == Interaction::Type::HoverExit);
    // The keyboard: focused, then Enter presses it.
    rule.host().keyDown(Key::Tab);
    rule.waitForIdle();
    rule.host().keyDown(Key::Enter);
    rule.waitForIdle();
    CHECK(box->heard.size() == 7 && box->heard[4] == Interaction::Type::Focus && box->heard[5] == Interaction::Type::Press &&
          box->heard[6] == Interaction::Type::Release);
    rule.host().keyDown(Key::Escape);  // (the focus off it)
    rule.waitForIdle();
    // Drawn around the content: its mark over the box (and the button), the other's over the component.
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    auto marks = [&](Color c) { return std::count_if(canvas.rectColors.begin(), canvas.rectColors.end(), [&](Color k) { return k == c; }); };
    CHECK(marks(Color::hex(0xff0000)) == 2 && marks(Color::hex(0x0000ff)) == 1);
    // The component's own source: what is emitted to it.
    Interaction press = Interaction::press({10, 10});
    own.tryEmit(press);
    own.tryEmit(press.cancel());
    rule.waitForIdle();
    auto mine = blue->made.front().lock();
    CHECK(mine && (mine->heard == std::vector<Interaction::Type>{Interaction::Type::Press, Interaction::Type::Cancel}));
    // Recomposed: the same node. Another factory: a new node, the old one gone with its coroutines.
    tick.set(1);
    rule.waitForIdle();
    CHECK(red->made.size() == 2 && clickNode() == box);
    std::weak_ptr<HeardIndication> old = box;
    box.reset();
    useBlue.set(true);
    rule.waitForIdle();
    CHECK(blue->made.size() == 2 && old.expired());
    int counted = *red->frames;  // its coroutines went with it
    for (int i = 0; i < 5; ++i) rule.advanceFrame();
    CHECK(counted > 0 && *red->frames == counted);
    // Disabled: no indication at all, the content as it is.
    enabled.set(false);
    rule.waitForIdle();
    CHECK(blue->made[1].expired());
    testing::RecordingCanvas after;
    rule.host().draw(after);
    CHECK(std::count_if(after.rectColors.begin(), after.rectColors.end(), [](Color k) { return k == Color::hex(0x0000ff); }) == 1);  // the component's only
}

// A text toolbar of the test's own: what it was asked to show, and how often hidden.
struct RecordingToolbar final : TextToolbar {
    int shows = 0, hides = 0;
    Rect rect;
    std::function<void()> copy, paste, cut, selectAll;
    TextToolbarStatus shown = TextToolbarStatus::Hidden;
    void showMenu(Rect r, std::function<void()> onCopy, std::function<void()> onPaste, std::function<void()> onCut,
                  std::function<void()> onSelectAll) override {
        ++shows;
        rect = r;
        copy = std::move(onCopy), paste = std::move(onPaste), cut = std::move(onCut), selectAll = std::move(onSelectAll);
        shown = TextToolbarStatus::Shown;
    }
    void hide() override {
        ++hides;
        shown = TextToolbarStatus::Hidden;
    }
    TextToolbarStatus status() const override { return shown; }
};

TEST(text_toolbar_of_ones_own_is_told_instead_of_kompoz_drawing_one) {
    auto toolbar = std::make_shared<RecordingToolbar>();
    auto value = mutableStateOf(std::string("merhaba güzel dünya"));
    auto locked = mutableStateOf(false);
    std::string clipboard;
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalTextToolbar.provides(std::shared_ptr<TextToolbar>(toolbar))}, [&] {
            Column(Modifier().fillMaxSize(), [=] {
                Box(Modifier().height(200));
                TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().fillMaxWidth().testTag("field"),
                          singleLine = true, readOnly = locked.get());
                SelectionContainer(Modifier().testTag("seçilen"), [] { Text("Seçilebilir metin"); });
                Box(Modifier().fillMaxWidth().height(300).testTag("below"));
            });
        });
    }, {400, 800});
    auto& host = rule.host();
    host.setCallbacks({.getClipboard = [&] { return clipboard; }, .setClipboard = [&](const std::string& c) { clipboard = c; }});
    Rect field = rule.onNodeWithTag("field").bounds();
    auto at = [&](int index) { return Offset{field.x + 16 + 8.5f * float(index), field.y + 28}; };
    auto longPress = [&](Offset p) {
        host.pointerDown(p);
        rule.advanceTimeBy(500);
        host.pointerUp(p);
        rule.waitForIdle();
    };
    longPress(at(10));  // "güzel" selected
    CHECK(host.inTouchSelection() && !rule.onNodeWithText("Copy").exists());  // not Kompoz's own
    CHECK(toolbar->shows == 1 && toolbar->status() == TextToolbarStatus::Shown && toolbar->copy && toolbar->paste && toolbar->cut &&
          toolbar->selectAll);
    // Over the selection: "güzel", characters 8..13, on the field's line.
    CHECK(near(toolbar->rect.x, field.x + 16 + 8.5f * 8) && near(toolbar->rect.width, 8.5f * 5) && toolbar->rect.y >= field.y &&
          toolbar->rect.bottom() <= field.bottom());
    rule.waitForIdle();
    CHECK(toolbar->shows == 1);  // told once while nothing changes
    toolbar->copy();
    rule.waitForIdle();
    CHECK(clipboard == "güzel" && !host.inTouchSelection() && toolbar->hides == 1 && toolbar->status() == TextToolbarStatus::Hidden);
    // Select all from it: told again where the whole text is.
    longPress(at(3));
    CHECK(toolbar->shows == 2);
    toolbar->selectAll();
    rule.waitForIdle();
    CHECK(toolbar->shows == 3 && near(toolbar->rect.x, field.x + 16));
    // A press elsewhere hides it.
    Offset below = rule.onNodeWithTag("below").bounds().center();
    host.pointerDown(below);
    host.pointerUp(below);
    rule.waitForIdle();
    CHECK(toolbar->hides == 2 && toolbar->status() == TextToolbarStatus::Hidden);
    // Made read-only while shown: told again, with copy and select all only.
    longPress(at(3));
    CHECK(toolbar->shows == 4 && toolbar->paste);
    locked.set(true);
    rule.waitForIdle();
    CHECK(toolbar->shows == 5 && toolbar->copy && !toolbar->paste && !toolbar->cut && toolbar->selectAll);
    host.pointerDown(below);
    host.pointerUp(below);
    rule.waitForIdle();
    // A SelectionContainer's text: copy and select all.
    Rect text = rule.onNodeWithTag("seçilen").bounds();
    longPress({text.x + 8, text.y + 8});
    CHECK(toolbar->shows == 6 && toolbar->copy && !toolbar->paste && !toolbar->cut && toolbar->selectAll);
    toolbar->copy();
    rule.waitForIdle();
    CHECK(clipboard == "Seçilebilir" && toolbar->status() == TextToolbarStatus::Hidden);
}

TEST(path_data_arcs_become_cubics) {
    using V = PathCommand::Verb;
    auto cubics = [](const char* data) { return toPath(addPathNodes(data)).commands(); };
    // Each cubic's middle and end `r` from `center` (the arc on the circle all along).
    auto onCircle = [](const std::vector<PathCommand>& c, Offset center, float r) {
        bool all = c.size() > 1;
        for (size_t i = 1; i < c.size(); ++i) {
            if (c[i].verb != V::Cubic) return false;
            Offset a{c[i - 1].x, c[i - 1].y};
            Offset middle{(a.x + 3 * c[i].x1 + 3 * c[i].x2 + c[i].x) / 8, (a.y + 3 * c[i].y1 + 3 * c[i].y2 + c[i].y) / 8};
            for (Offset p : {middle, Offset{c[i].x, c[i].y}}) all = all && near(std::hypot(p.x - center.x, p.y - center.y), r, 0.005f);
        }
        return all;
    };
    // A half circle over the top (y down): four eighths of a turn (as Compose's arcToBezier makes
    // them), the second ending at its top; the handles sin(θ)(√(4 + 3 tan²(θ/2)) - 1)/3 of the
    // radius long, along the circle.
    auto half = cubics("M0,12A12,12 0 0,1 24,12");
    CHECK(half.size() == 5 && onCircle(half, {12, 12}, 12));
    if (half.size() == 5) {
        CHECK(near(half[2].x, 12, 0.001f) && near(half[2].y, 0, 0.001f) && near(half[4].x, 24, 0.001f) && near(half[4].y, 12, 0.001f));
        CHECK(near(half[1].x1, 0, 0.001f) && near(half[1].y1, 8.81862f, 0.001f));
    }
    auto under = cubics("M0,12A12,12 0 0,0 24,12");  // the other way round: under the bottom
    CHECK(under.size() == 5 && onCircle(under, {12, 12}, 12) && near(under[2].x, 12, 0.001f) && near(under[2].y, 24, 0.001f));
    // Relative, its flags run together: the same half circle.
    auto compact = cubics("M0,12a12,12 0 0124,0");
    CHECK(compact.size() == 5 && near(compact[2].x, 12, 0.001f) && near(compact[2].y, 0, 0.001f) && near(compact[4].x, 24, 0.001f));
    // Radii too small to reach: (a hair over) the smallest that does, 5 here.
    auto small = cubics("M0,0A1,1 0 0,1 10,0");
    CHECK(small.size() == 5 && near(small[2].x, 5, 0.05f) && near(small[2].y, -5, 0.05f) && near(small[4].x, 10, 0.001f));
    // The large arc: three quarter turns around (12, 12), six eighths.
    auto large = cubics("M12,0A12,12 0 1,0 24,12");
    CHECK(large.size() == 7 && onCircle(large, {12, 12}, 12) && near(large[2].x, 0, 0.001f) && near(large[2].y, 12, 0.001f) &&
          near(large[6].x, 24, 0.001f) && near(large[6].y, 12, 0.001f));
    auto largeOther = cubics("M12,0A12,12 0 1,1 24,12");  // the other way: around (24, 0)
    CHECK(largeOther.size() == 7 && onCircle(largeOther, {24, 0}, 12) && near(largeOther[2].x, 24, 0.001f) && near(largeOther[2].y, -12, 0.001f) &&
          near(largeOther[4].x, 36, 0.001f) && near(largeOther[4].y, 0, 0.001f));
    // An ellipse turned a quarter: its radii swap places.
    auto turned = cubics("M0,10A10,5 90 0,1 0,30");
    CHECK(turned.size() == 5 && near(turned[2].x, 5, 0.001f) && near(turned[2].y, 20, 0.001f));
    // No radius: a line (as SVG has it). After it the path goes on from its end. The same
    // point: nothing.
    auto flat = cubics("M0,0A0,5 0 0,1 10,0h5");
    CHECK(flat.size() == 3 && flat[1].verb == V::Line && near(flat[2].x, 15));
    CHECK(cubics("M3,3A5,5 0 0,1 3,3").size() == 1);
    // A circle from two arcs: eight eighths.
    CHECK(onCircle(cubics("M2,12a10,10 0 1,0 20,0a10,10 0 1,0 -20,0"), {12, 12}, 10) && cubics("M2,12a10,10 0 1,0 20,0a10,10 0 1,0 -20,0").size() == 9);
}

TEST(vector_drawable_xml_becomes_an_image_vector) {
    const char* xml = R"(<?xml version="1.0" encoding="utf-8"?>
<!-- a test drawable -->
<vector xmlns:android="http://schemas.android.com/apk/res/android" xmlns:aapt="http://schemas.android.com/aapt"
    android:width="48dp" android:height="40dp" android:viewportWidth="24" android:viewportHeight="20" android:autoMirrored="true">
    <path android:fillColor="#FF0000" android:pathData="M0,0h12v12h-12z"/>
    <group android:translateX="12" android:translateY="12">
        <path android:strokeColor="#800000FF" android:strokeWidth="2" android:strokeLineCap="round" android:strokeLineJoin="bevel"
              android:strokeAlpha="0.5" android:pathData="M0,0h6"/>
        <group android:rotation="90" android:pivotX="6" android:pivotY="6" android:scaleX="2">
            <path android:fillColor="#0F0" android:fillType="evenOdd" android:pathData="M6,0L6,6L8,6"/>
        </group>
    </group>
    <clip-path android:pathData="M0,0h24v24h-24z"/>
    <path android:pathData="M0,16h4" android:fillAlpha="0.25">
        <aapt:attr name="android:fillColor">
            <gradient android:startColor="#8FF0" android:endColor="#000000" android:type="linear"/>
        </aapt:attr>
    </path>
</vector>)";
    ImageVector v = ImageVector::fromVectorXml(xml);
    CHECK(!v.empty() && near(v.defaultWidth(), 48) && near(v.defaultHeight(), 40) && near(v.viewportWidth(), 24) && near(v.viewportHeight(), 20) &&
          v.autoMirror() && !v.tintColor() && v.tintBlendMode() == BlendMode::SrcIn && v.name().empty());
    // Its tree as the file has it: a path, a group (a path, a group in it), and the path after
    // the clip-path in a group of its own that clips it.
    const VectorGroup& root = v.root();
    CHECK(root.size() == 3 && root[0].path() && root[1].group() && root[2].group());
    if (root.size() == 3 && root[1].group() && root[2].group()) {
        const VectorGroup& moved = *root[1].group();
        CHECK(near(moved.translationX, 12) && near(moved.translationY, 12) && moved.size() == 2 && moved[0].path() && moved[1].group());
        if (moved.size() == 2 && moved[1].group()) {
            const VectorGroup& turn = *moved[1].group();
            CHECK(near(turn.rotation, 90) && near(turn.pivotX, 6) && near(turn.pivotY, 6) && near(turn.scaleX, 2) && near(turn.scaleY, 1));
        }
        CHECK(root[2].group()->clipPathData == addPathNodes("M0,0h24v24h-24z") && root[2].group()->size() == 1);
    }
    std::vector<PlacedPath> paths = placedPaths(v);
    CHECK(paths.size() == 4);
    if (paths.size() == 4) {
        const VectorPath& square = *paths[0].path;
        CHECK(square.fill && *square.fill == Brush::solid(Color::hex(0xFF0000)) && !square.stroke && square.pathData.size() == 5 &&
              near(square.strokeLineWidth, 1));  // (a stroke's width 1 where it isn't given, as Compose reads it)
        // In its group; its stroke's color half transparent, then half again.
        const VectorPath& line = *paths[1].path;
        CHECK(!line.fill && line.stroke && near(line.stroke->colorAt({}, {}).alpha(), 128 / 255.f, 0.01f) && near(line.strokeAlpha, 0.5f) &&
              near(line.strokeLineWidth, 2) && line.strokeLineCap == StrokeCap::Round && line.strokeLineJoin == StrokeJoin::Bevel);
        std::vector<Offset> at = paths[1].points();
        CHECK(near(at[0].x, 12) && near(at[0].y, 12) && near(at[1].x, 18) && near(at[1].y, 12));
        // Turned a quarter clockwise about its pivot (and stretched along x first), inside the moved group.
        const VectorPath& turned = *paths[2].path;
        CHECK(turned.fill && turned.fill->colorAt({}, {}) == Color::hex(0x00FF00) && turned.pathFillType == Path::FillType::EvenOdd);
        std::vector<Offset> t = paths[2].points();
        CHECK(near(t[0].x, 24) && near(t[0].y, 18) && near(t[1].x, 18) && near(t[1].y, 18) && near(t[2].x, 18) && near(t[2].y, 22));
        // A gradient no longer than a point: its start color (#ARGB), with its own alpha; clipped.
        const VectorPath& faded = *paths[3].path;
        CHECK(faded.fill && faded.fill->kind() == Brush::Kind::Linear && faded.fill->colorAt({}, {}) == Color::hex(0xFFFF00, 0x88 / 255.f) &&
              near(faded.fillAlpha, 0.25f));
        CHECK(paths[3].clips.size() == 1 && near(paths[3].box().x, 0) && near(paths[3].box().y, 16) && near(paths[3].box().width, 4));
    }
    CHECK(ImageVector::fromVectorXml("<shape/>").empty() && ImageVector::fromVectorXml("not xml").empty());
    // Its tint and how (android:tint, android:tintMode), as Compose reads them.
    auto tinted = [](const char* attributes) {
        return ImageVector::fromVectorXml(std::string(R"(<vector xmlns:android="http://schemas.android.com/apk/res/android" android:width="24dp"
            android:height="24dp" android:viewportWidth="24" android:viewportHeight="24" )") + attributes +
                                          R"(><path android:fillColor="#000" android:pathData="M0,0h4v4z"/></vector>)");
    };
    ImageVector atop = tinted(R"(android:tint="#80FF0000" android:tintMode="src_atop")");
    CHECK(atop.tintColor() == Color::hex(0xFF0000, 0x80 / 255.f) && atop.tintBlendMode() == BlendMode::SrcAtop);
    CHECK(tinted(R"(android:tint="#00F")").tintBlendMode() == BlendMode::SrcIn && tinted(R"(android:tint="#00F")").tintColor() == Color::hex(0x0000FF));
    CHECK(tinted(R"(android:tintMode="src_over")").tintBlendMode() == BlendMode::SrcOver && !tinted(R"(android:tintMode="src_over")").tintColor());
    CHECK(tinted(R"(android:tintMode="multiply")").tintBlendMode() == BlendMode::Modulate &&
          tinted(R"(android:tintMode="screen")").tintBlendMode() == BlendMode::Screen && tinted(R"(android:tintMode="add")").tintBlendMode() == BlendMode::Plus &&
          tinted(R"(android:tintMode="src_in")").tintBlendMode() == BlendMode::SrcIn);
    // From an asset: read once through the platform.
    int reads = 0;
    auto shown = mutableStateOf(false);
    KompozTestRule rule([&] {
        if (shown.get()) Image(VectorPainter(vectorResource("vectors/test.xml")), "test", Modifier().testTag("vektör"));
    }, {400, 800});
    rule.host().setCallbacks({.readAsset = [&](std::string_view path) {
        ++reads;
        std::string text = path == "vectors/test.xml" ? xml : "";
        return std::vector<uint8_t>(text.begin(), text.end());
    }});
    shown.set(true);
    rule.waitForIdle();
    rule.host().invalidate();
    rule.waitForIdle();
    CHECK(reads == 1 && near(rule.onNodeWithTag("vektör").bounds().width, 48) && near(rule.onNodeWithTag("vektör").bounds().height, 40));
}

TEST(vector_drawable_gradients_become_brushes) {
    const char* xml = R"(<vector xmlns:android="http://schemas.android.com/apk/res/android" xmlns:aapt="http://schemas.android.com/aapt"
    android:width="48dp" android:height="48dp" android:viewportWidth="24" android:viewportHeight="24">
    <path android:pathData="M0,0h24v24h-24z">
        <aapt:attr name="android:fillColor">
            <gradient android:type="linear" android:startX="0" android:startY="0" android:endX="24" android:endY="0"
                      android:startColor="#FF0000" android:centerColor="#00FF00" android:endColor="#0000FF"/>
        </aapt:attr>
    </path>
    <group android:translateX="4" android:translateY="2">
        <path android:pathData="M0,0h8v8h-8z" android:strokeWidth="1">
            <aapt:attr name="android:strokeColor">
                <gradient android:type="radial" android:centerX="4" android:centerY="4" android:gradientRadius="4" android:tileMode="mirror">
                    <item android:offset="0" android:color="#FFFFFF"/>
                    <item android:offset="0.25" android:color="#FF0000"/>
                    <item android:offset="1" android:color="#000000"/>
                </gradient>
            </aapt:attr>
        </path>
    </group>
    <group android:scaleX="2" android:scaleY="2">
        <path android:pathData="M0,0h4v4h-4z">
            <aapt:attr name="android:fillColor">
                <gradient android:type="sweep" android:centerX="2" android:centerY="2" android:startColor="#FFFF00" android:endColor="#00FFFF"/>
            </aapt:attr>
        </path>
        <path android:pathData="M0,0h4v4h-4z">
            <aapt:attr name="android:fillColor">
                <gradient android:type="radial" android:centerX="2" android:centerY="2" android:gradientRadius="1" android:tileMode="repeat"
                          android:startColor="#000000" android:endColor="#FFFFFF"/>
            </aapt:attr>
        </path>
    </group>
    <path android:pathData="M0,0h4v4h-4z">
        <aapt:attr name="android:fillColor">
            <gradient android:type="radial" android:startColor="#FF0000" android:endColor="#FFFFFF"/>
        </aapt:attr>
    </path>
</vector>)";
    ImageVector v = ImageVector::fromVectorXml(xml);
    std::vector<PlacedPath> paths = placedPaths(v);
    CHECK(paths.size() == 5);
    if (paths.size() != 5) return;
    auto same = [](Color a, Color b) { return near(a.red(), b.red(), 0.01f) && near(a.green(), b.green(), 0.01f) && near(a.blue(), b.blue(), 0.01f) && near(a.alpha(), b.alpha(), 0.01f); };
    const Rect viewport{0, 0, 24, 24};
    // Linear: start, center and end colors from its start point to its end.
    const Brush& linear = *paths[0].path->fill;
    CHECK(linear.kind() == Brush::Kind::Linear && same(linear.colorAt({0, 5}, viewport), Color::hex(0xFF0000)) &&
          same(linear.colorAt({12, 5}, viewport), Color::hex(0x00FF00)) && same(linear.colorAt({24, 5}, viewport), Color::hex(0x0000FF)));
    // Radial, stroking, of its items, back and forth past its radius; in its path's units (its
    // group moves it when it is drawn).
    const VectorPath& ring = *paths[1].path;
    CHECK(!ring.fill && ring.stroke && ring.stroke->kind() == Brush::Kind::Radial && ring.stroke->tileMode() == TileMode::Mirror);
    if (ring.stroke) {
        const Brush& radial = *ring.stroke;
        CHECK(same(radial.colorAt({4, 4}, viewport), colors::White) && same(radial.colorAt({5, 4}, viewport), Color::hex(0xFF0000)) &&
              same(radial.colorAt({4, 8}, viewport), colors::Black) && same(radial.colorAt({11, 4}, viewport), Color::hex(0xFF0000)));
    }
    CHECK(near(paths[1].box().x, 4) && near(paths[1].box().y, 2));
    // Sweep, clockwise from 3 o'clock round its center: left of it, halfway.
    const Brush& sweep = *paths[2].path->fill;
    CHECK(sweep.kind() == Brush::Kind::Sweep && same(sweep.colorAt({4, 2}, viewport), Color::hex(0xFFFF00)) &&
          same(sweep.colorAt({0, 2}, viewport), Color{0.5f, 1, 0.5f, 1}));
    // Repeated past its radius.
    const Brush& rings = *paths[3].path->fill;
    CHECK(rings.tileMode() == TileMode::Repeated && same(rings.colorAt({2.5f, 2}, viewport), Color{0.5f, 0.5f, 0.5f, 1}));
    CHECK(near(paths[3].box().width, 8));  // (its group scales it twice)
    // A radial one without a radius (Android refuses it): its start color.
    CHECK(paths[4].path->fill->kind() == Brush::Kind::Solid && paths[4].path->fill->colorAt({}, {}) == Color::hex(0xFF0000));
    // Drawn into a bitmap twice its viewport: scaled to it, each gradient with its path (a group's
    // transform around what it draws), as Compose draws a vector. Not one color: an Argb8888 one.
    VectorDrawing d;
    drawVectorAt(d, v, {48, 48});
    CHECK(d.image.config() == ImageBitmapConfig::Argb8888 && d.image.width() == 48 && d.bitmap.paths.size() == 5 &&
          same(d.bitmap.pathColors[0], Color::hex(0x00FF00)));  // (the middle of the square in its own units: the middle color)
    CHECK(!d.bitmap.transforms.empty() && near(d.bitmap.transforms[0].values[Matrix::ScaleX], 2) && near(d.bitmap.transforms[0].values[Matrix::ScaleY], 2));
    // The same with stops of one's own: Brush::radialGradient/sweepGradient(ColorStops).
    Brush ownRadial = Brush::radialGradient({{0, colors::Black}, {0.8f, colors::White}}, Offset{10, 10}, 10);
    CHECK(same(ownRadial.colorAt({14, 10}, viewport), Color{0.5f, 0.5f, 0.5f, 1}) && same(ownRadial.colorAt({19, 10}, viewport), colors::White));
    Brush ownSweep = Brush::sweepGradient({{0, colors::Black}, {0.5f, colors::White}}, Offset{10, 10});
    CHECK(same(ownSweep.colorAt({10, 20}, viewport), Color{0.5f, 0.5f, 0.5f, 1}) && same(ownSweep.colorAt({0, 10}, viewport), colors::White));
}

TEST(image_vector_groups_move_and_clip_their_paths) {
    const Color red = Color::hex(0xC03030), blue = Color::hex(0x3050C0);
    auto same = [](Color a, Color b) { return near(a.red(), b.red(), 0.01f) && near(a.green(), b.green(), 0.01f) && near(a.blue(), b.blue(), 0.01f); };
    ImageVector v = ImageVector::Builder(48, 48, 24, 24)
                        .group({.name = "dönen", .rotation = 90, .pivotX = 12, .pivotY = 12, .clipPathData = addPathNodes("M0,0h12v24h-12z")},
                               [&](ImageVector::Builder& b) {
                                   b.addPath({.pathData = addPathNodes("M12,2L12,6"), .stroke = Brush::solid(red), .strokeLineWidth = 2});
                                   b.addGroup({.scaleX = 2, .scaleY = 2, .translationX = 1})
                                       .addPath({.pathData = addPathNodes("M0,0h2v2h-2z"),
                                                 .fill = Brush::linearGradient({colors::Black, colors::White}, {0, 0}, {2, 0}),
                                                 .stroke = Brush::solid(red),
                                                 .strokeLineWidth = 1})
                                       .clearGroup();
                               })
                        .addPath({.pathData = addPathNodes("M0,0h4v4h-4z"), .fill = Brush::solid(blue)})
                        .build();
    // A tree: the group (its path, its group), then the path.
    CHECK(v.root().size() == 2 && v.root()[0].group() && v.root()[0].group()->name == "dönen" && v.root()[0].group()->size() == 2 &&
          v.root()[1].path());
    std::vector<PlacedPath> paths = placedPaths(v);
    CHECK(paths.size() == 3);
    if (paths.size() != 3) return;
    // Turned a quarter clockwise about the middle: its line from the top to the right; its clip
    // (the left half) the top half.
    std::vector<Offset> line = paths[0].points();
    CHECK(near(line[0].x, 22) && near(line[0].y, 12) && near(line[1].x, 18) && near(line[1].y, 12) && near(paths[0].path->strokeLineWidth, 2));
    CHECK(paths[0].clips.size() == 1);
    if (!paths[0].clips.empty()) {
        Rect clip = paths[0].clips[0].bounds();
        CHECK(near(clip.x, 0) && near(clip.y, 0) && near(clip.width, 24) && near(clip.height, 12));
    }
    // Inside a group of its own too: scaled twice, moved, then turned; clipped by the outer group
    // still; its gradient and stroke in its own units (drawn through its groups' transforms).
    Rect at = paths[1].box();
    CHECK(near(at.x, 20) && near(at.y, 1) && near(at.width, 4) && near(at.height, 4) && paths[1].clips.size() == 1);
    CHECK(paths[1].path->fill && same(paths[1].path->fill->colorAt({1, 0}, {0, 0, 24, 24}), Color{0.5f, 0.5f, 0.5f, 1}) &&
          near(paths[1].path->strokeLineWidth, 1));
    // Out of the groups: as it is.
    CHECK(near(paths[2].box().x, 0) && near(paths[2].box().width, 4) && paths[2].clips.empty());
    // Drawn into its bitmap as Compose's groups draw: the root scaled to the bitmap, each group
    // through its matrix and clipped to its clip path, inside the ones it is in.
    VectorDrawing d;
    drawVectorAt(d, v, {48, 48});
    CHECK(d.bitmap.stack == "TTCTtctt" && d.bitmap.transforms.size() == 3 && d.bitmap.clipShapes.size() == 1 && d.bitmap.paths.size() == 4);  // (the square filled and stroked)
    if (d.bitmap.transforms.size() == 3 && d.bitmap.clipShapes.size() == 1) {
        Offset top = d.bitmap.transforms[1].map(Offset{12, 2});  // the group's: (12, 2) to (22, 12)
        Offset inner = d.bitmap.transforms[2].map(Offset{2, 2});  // the inner one's: scaled about 0, moved 1
        CHECK(near(top.x, 22, 0.001f) && near(top.y, 12, 0.001f) && near(inner.x, 5, 0.001f) && near(inner.y, 4, 0.001f));
        CHECK(d.bitmap.clipShapes[0].path && d.bitmap.clipShapes[0].path->bounds() == (Rect{0, 0, 12, 24}));  // in the group's own units
    }
    // A group without a transform or a clip draws what is in it as it is.
    ImageVector plain = ImageVector::Builder(24, 24, 24, 24).addGroup({.name = "boş"}).addPath({.pathData = addPathNodes("M0,0h4v4z"), .fill = Brush::solid(red)}).build();
    VectorDrawing p;
    drawVectorAt(p, plain, {24, 24});
    CHECK(p.bitmap.stack == "Tt" && p.bitmap.paths.size() == 1);
    // From a vector drawable: a <clip-path> clips what comes after it in its group.
    ImageVector xml = ImageVector::fromVectorXml(R"(<vector xmlns:android="http://schemas.android.com/apk/res/android"
        android:width="24dp" android:height="24dp" android:viewportWidth="24" android:viewportHeight="24">
        <group android:name="büyük" android:scaleX="2" android:scaleY="2">
            <clip-path android:name="kırp" android:pathData="M0,0h6v6h-6z"/>
            <path android:strokeColor="#000" android:strokeWidth="1" android:pathData="M1,1h2"/>
            <group android:translateX="1">
                <clip-path android:pathData="M0,0h2v2h-2z"/>
                <path android:fillColor="#000" android:pathData="M0,0h1v1h-1z"/>
            </group>
            <path android:fillColor="#000" android:pathData="M0,0h1v1h-1z"/>
        </group>
        <path android:fillColor="#000" android:pathData="M0,0h1v1h-1z"/>
    </vector>)");
    std::vector<PlacedPath> xp = placedPaths(xml);
    CHECK(xp.size() == 4 && xml.root()[0].group() && xml.root()[0].group()->name == "büyük" && xml.root()[0].group()->size() == 1 &&
          (*xml.root()[0].group())[0].group() && (*xml.root()[0].group())[0].group()->name == "kırp");
    if (xp.size() == 4) {
        CHECK(xp[0].clips.size() == 1 && near(xp[0].clips[0].bounds().width, 12) && near(xp[0].path->strokeLineWidth, 1));
        CHECK(xp[1].clips.size() == 2 && near(xp[1].clips[1].bounds().x, 2) && near(xp[1].clips[1].bounds().width, 4));
        CHECK(xp[2].clips.size() == 1 && xp[3].clips.empty() && near(xp[3].box().width, 1));
    }
}

TEST(vector_paths_trim_and_vectors_come_from_composable_content) {
    // Trimmed: only a piece of a line drawn into the bitmap (in its viewport's units).
    const Color ink = Color::hex(0x2040A0);
    auto drawnBounds = [&](float start, float end, float offset, const char* data = "M0,12h24") {
        ImageVector v = ImageVector::Builder(48, 48, 24, 24)
                            .addPath({.pathData = addPathNodes(data), .stroke = Brush::solid(ink), .strokeLineWidth = 1, .trimPathStart = start,
                                      .trimPathEnd = end, .trimPathOffset = offset})
                            .build();
        VectorDrawing d;
        drawVectorAt(d, v, {48, 48});
        std::optional<Rect> drawn;
        for (size_t i = 0; i < d.bitmap.paths.size(); ++i)
            if (d.bitmap.pathColors[i] == ink && !d.bitmap.pathShapes[i].isEmpty()) drawn = d.bitmap.paths[i];
        return drawn;
    };
    auto spans = [](std::optional<Rect> r, float x0, float x1) { return r && near(r->x, x0, 0.01f) && near(r->right(), x1, 0.01f); };
    CHECK(spans(drawnBounds(0, 1, 0), 0, 24));        // untrimmed
    CHECK(spans(drawnBounds(0, 1, 0.5f), 0, 24));     // (from its start to its end however far moved on)
    CHECK(spans(drawnBounds(0, 0.5f, 0), 0, 12));     // its first half
    CHECK(spans(drawnBounds(0.25f, 0.75f, 0), 6, 18));
    CHECK(spans(drawnBounds(0.25f, 1, 0), 6, 24));    // (an end of 1 comes round to 0: from the start to the end)
    CHECK(spans(drawnBounds(0, 0.5f, 0.5f), 12, 24)); // moved on: its second half
    CHECK(spans(drawnBounds(0.5f, 1, 0.25f), 0, 24)); // 0.75 to 1.25: round its end, both ends drawn
    CHECK(!drawnBounds(0, 0, 0));                     // nothing
    // As Android measures it, its first contour alone: three quarters of the first line (12 long).
    std::optional<Rect> two = drawnBounds(0, 0.75f, 0, "M0,0h12M0,12h24");
    CHECK(two && near(two->width, 9, 0.01f) && near(two->height, 0, 0.01f));
    // From a vector drawable.
    ImageVector xml = ImageVector::fromVectorXml(R"(<vector xmlns:android="http://schemas.android.com/apk/res/android"
        android:width="24dp" android:height="24dp" android:viewportWidth="24" android:viewportHeight="24">
        <path android:name="kısa" android:strokeColor="#000" android:strokeWidth="1" android:pathData="M0,0h4" android:trimPathStart="0.1"
              android:trimPathEnd="0.6" android:trimPathOffset="0.2"/>
    </vector>)");
    std::vector<PlacedPath> xp = placedPaths(xml);
    CHECK(xp.size() == 1 && xp[0].path->name == "kısa" && near(xp[0].path->trimPathStart, 0.1f, 0.01f) && near(xp[0].path->trimPathEnd, 0.6f, 0.01f) &&
          near(xp[0].path->trimPathOffset, 0.2f, 0.01f));
    // Composable content (vector::Group, vector::Path): what it reads makes it again; made the
    // same, the same vector.
    auto turn = mutableStateOf(0.f);
    auto other = mutableStateOf(0);
    Painter seen, red, blue;
    int remembered = 0;
    KompozTestRule rule([&] {
        other.get();
        // Two in one composable: each its own.
        red = rememberVectorPainter(24, 24, 24, 24, [](float, float) {
            vector::Path({.pathData = addPathNodes("M0,0h4v4h-4z"), .fill = Brush::solid(Color::hex(0xFF0000))});
        });
        blue = rememberVectorPainter(24, 24, 24, 24, [](float, float) {
            vector::Path({.pathData = addPathNodes("M0,0h4v4h-4z"), .fill = Brush::solid(Color::hex(0x0000FF))});
        });
        seen = rememberVectorPainter(48, 48, 24, 24, [&](float, float) {
            vector::Group({.rotation = turn.get(), .pivotX = 12, .pivotY = 12}, [&] {
                remembered = remember([] { static int made = 0; return ++made; });  // kept inside it
                vector::Path({.pathData = addPathNodes("M12,2L12,6"), .stroke = Brush::solid(ink), .strokeLineWidth = 2});
            });
        });
        Image(seen, "dönen", Modifier().testTag("dönen"));
    }, {100, 100});
    Painter first = seen, firstRed = red, firstBlue = blue;
    int firstRemembered = remembered;
    other.set(1);
    rule.waitForIdle();
    CHECK(seen == first && remembered == firstRemembered);  // recomposed, made the same
    CHECK(red == firstRed && blue == firstBlue && !(red == blue));
    turn.set(90);
    rule.waitForIdle();
    CHECK(!(seen == first) && remembered == firstRemembered);
    auto turnedLine = [&](float degrees) {  // what it makes, as a vector built so
        return VectorPainter(ImageVector::Builder("VectorRootGroup", 48, 48, 24, 24)
                                 .group({.rotation = degrees, .pivotX = 12, .pivotY = 12},
                                        [&](ImageVector::Builder& b) {
                                            b.addPath({.pathData = addPathNodes("M12,2L12,6"), .stroke = Brush::solid(ink), .strokeLineWidth = 2});
                                        })
                                 .build());
    };
    CHECK(seen == turnedLine(90) && !(seen == turnedLine(0)));
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    bool turned = false;  // its group's matrix now a quarter turn: its line from the right edge in
    for (const ImageBitmap& image : canvas.drawnImages) {
        testing::RecordingCanvas drawn;
        for (const auto& list : detail::bitmaps::pending(image)) list->replay(drawn);
        for (const Matrix& m : drawn.transforms) turned = turned || (near(m.map(Offset{12, 2}).x, 22, 0.001f) && near(m.map(Offset{12, 2}).y, 12, 0.001f));
    }
    CHECK(turned);
    // Its name, tint and mirroring as given; without a viewport, its default size in pixels;
    // what is given to the content the viewport's size. A group's own children aren't added; a
    // group or path outside a vector's content adds nothing.
    Painter named, unsized;
    Size given;
    KompozTestRule more([&] {
        vector::Path({.pathData = addPathNodes("M0,0h1v1z")});
        vector::Group({}, [] {});
        named = rememberVectorPainter(24, 24, 12, 12, "rozet", colors::Black, BlendMode::SrcOver, true, [](float, float) {
            vector::Group({.name = "g", .children = {VectorPath{.pathData = addPathNodes("M9,9h1v1z")}}},
                          [] { vector::Path({.pathData = addPathNodes("M0,0h4v4z"), .fill = Brush::solid(colors::White)}); });
        });
        KompozitionLocalProvider({LocalDensity.provides(Density{2})}, [&] {
            unsized = rememberVectorPainter(24, 16, [&](float width, float height) { given = {width, height}; });
        });
    }, {100, 100});
    ImageVector expected = ImageVector::Builder("rozet", 24, 24, 12, 12, colors::Black, BlendMode::SrcOver, true)
                               .group({.name = "g"}, [](ImageVector::Builder& b) {
                                   b.addPath({.pathData = addPathNodes("M0,0h4v4z"), .fill = Brush::solid(colors::White)});
                               })
                               .build();
    CHECK(named == VectorPainter(expected) && unsized == VectorPainter(ImageVector::Builder("VectorRootGroup", 24, 16, 48, 32).build()) &&
          near(given.width, 48, 0.001f) && near(given.height, 32, 0.001f));
}

// RenderVectorGroup: a vector's tree as vector::Group and vector::Path, each with the config of
// its name in place of its own values where it gives them (Compose's VectorConfig), its cap,
// join, miter, fill type and a group's name its own.
TEST(render_vector_group_draws_a_tree_through_configs) {
    const Color red = Color::hex(0xC03030), blue = Color::hex(0x3050C0);
    ImageVector icon = ImageVector::Builder(24, 24, 24, 24)
                           .group({.name = "dönen", .rotation = 10, .pivotX = 12, .pivotY = 12, .clipPathData = addPathNodes("M0,0h24v24z")},
                                  [&](ImageVector::Builder& b) {
                                      b.addPath({.name = "çizgi", .pathData = addPathNodes("M2,2h20"), .pathFillType = Path::FillType::EvenOdd,
                                                 .stroke = Brush::solid(red), .strokeLineWidth = 2, .strokeLineCap = StrokeCap::Round,
                                                 .strokeLineJoin = StrokeJoin::Bevel, .strokeLineMiter = 2});
                                  })
                           .addPath({.name = "kare", .pathData = addPathNodes("M0,0h4v4z"), .fill = Brush::solid(red)})
                           .build();
    struct Everything final : vector::VectorConfig {
        float getOrDefault(vector::VectorPropertyOf<float> p, float d) const override {
            using P = vector::VectorProperty;
            for (auto [property, value] : {std::pair{P::Rotation, 30.f}, {P::PivotX, 1.f}, {P::PivotY, 2.f}, {P::ScaleX, 3.f}, {P::ScaleY, 4.f},
                                           {P::TranslateX, 5.f}, {P::TranslateY, 6.f}, {P::FillAlpha, 0.5f}, {P::StrokeLineWidth, 7.f},
                                           {P::StrokeAlpha, 0.25f}, {P::TrimPathStart, 0.1f}, {P::TrimPathEnd, 0.9f}, {P::TrimPathOffset, 0.2f}})
                if (p == property) return value;
            return d;
        }
        std::vector<PathNode> getOrDefault(vector::VectorPropertyOf<std::vector<PathNode>>, std::vector<PathNode>) const override {
            return addPathNodes("M1,1h2");
        }
        std::optional<Brush> getOrDefault(vector::VectorPropertyOf<std::optional<Brush>> p, std::optional<Brush> d) const override {
            return p == vector::VectorProperty::Stroke ? std::optional<Brush>(Brush::solid(Color::hex(0x3050C0))) : d;
        }
    };
    struct FillOnly final : vector::VectorConfig {
        using VectorConfig::getOrDefault;
        std::optional<Brush> getOrDefault(vector::VectorPropertyOf<std::optional<Brush>> p, std::optional<Brush> d) const override {
            return p == vector::VectorProperty::Fill ? std::nullopt : d;
        }
    };
    auto all = std::make_shared<Everything>();
    Painter plain, configured;
    KompozTestRule rule([&] {
        plain = rememberVectorPainter(24, 24, 24, 24, [&](float, float) { vector::RenderVectorGroup(icon.root()); });
        configured = rememberVectorPainter(24, 24, 24, 24, [&](float, float) {
            vector::RenderVectorGroup(icon.root(), {{"dönen", all}, {"çizgi", all}, {"kare", std::make_shared<FillOnly>()}});
        });
    }, {100, 100});
    ImageVector asIs = ImageVector::Builder("VectorRootGroup", 24, 24, 24, 24)
                           .group({.name = "dönen", .rotation = 10, .pivotX = 12, .pivotY = 12, .clipPathData = addPathNodes("M0,0h24v24z")},
                                  [&](ImageVector::Builder& b) {
                                      b.addPath({.name = "çizgi", .pathData = addPathNodes("M2,2h20"), .pathFillType = Path::FillType::EvenOdd,
                                                 .stroke = Brush::solid(red), .strokeLineWidth = 2, .strokeLineCap = StrokeCap::Round,
                                                 .strokeLineJoin = StrokeJoin::Bevel, .strokeLineMiter = 2});
                                  })
                           .addPath({.name = "kare", .pathData = addPathNodes("M0,0h4v4z"), .fill = Brush::solid(red)})
                           .build();
    CHECK(plain == VectorPainter(asIs));
    ImageVector through = ImageVector::Builder("VectorRootGroup", 24, 24, 24, 24)
                              .group({.name = "dönen", .rotation = 30, .pivotX = 1, .pivotY = 2, .scaleX = 3, .scaleY = 4, .translationX = 5,
                                      .translationY = 6, .clipPathData = addPathNodes("M1,1h2")},
                                     [&](ImageVector::Builder& b) {
                                         b.addPath({.name = "çizgi", .pathData = addPathNodes("M1,1h2"), .pathFillType = Path::FillType::EvenOdd,
                                                    .fillAlpha = 0.5f, .stroke = Brush::solid(blue), .strokeAlpha = 0.25f, .strokeLineWidth = 7,
                                                    .strokeLineCap = StrokeCap::Round, .strokeLineJoin = StrokeJoin::Bevel, .strokeLineMiter = 2,
                                                    .trimPathStart = 0.1f, .trimPathEnd = 0.9f, .trimPathOffset = 0.2f});
                                     })
                              .addPath({.name = "kare", .pathData = addPathNodes("M0,0h4v4z")})
                              .build();
    CHECK(configured == VectorPainter(through));
}

TEST(animated_vectors_play_their_animations) {
    const char* xml = R"(<?xml version="1.0" encoding="utf-8"?>
<animated-vector xmlns:android="http://schemas.android.com/apk/res/android" xmlns:aapt="http://schemas.android.com/aapt">
    <aapt:attr name="android:drawable">
        <vector android:name="root" android:width="24dp" android:height="24dp" android:viewportWidth="24" android:viewportHeight="24">
            <group android:name="spin" android:pivotX="12" android:pivotY="12">
                <path android:name="dot" android:strokeColor="#000000" android:strokeWidth="1" android:pathData="M12,2L12,6"/>
            </group>
            <path android:name="bar" android:fillColor="#FF0000" android:pathData="M0,0h4v4h-4z"/>
            <path android:name="line" android:strokeColor="#000000" android:strokeWidth="1" android:pathData="M0,20h24"/>
        </vector>
    </aapt:attr>
    <target android:name="spin">
        <aapt:attr name="android:animation">
            <set>
                <objectAnimator android:propertyName="rotation" android:valueFrom="90" android:valueTo="180" android:startOffset="100"
                    android:duration="200" android:interpolator="@android:interpolator/linear"/>
                <objectAnimator android:propertyName="rotation" android:valueFrom="0" android:valueTo="90" android:duration="100"
                    android:interpolator="@android:interpolator/linear"/>
            </set>
        </aapt:attr>
    </target>
    <target android:name="bar">
        <aapt:attr name="android:animation">
            <set android:ordering="sequentially">
                <objectAnimator android:propertyName="fillColor" android:valueFrom="#FF0000" android:valueTo="#0000FF" android:duration="100"
                    android:interpolator="@android:interpolator/linear"/>
                <objectAnimator android:propertyName="pathData" android:valueType="pathType" android:valueFrom="M0,0h4v4h-4z"
                    android:valueTo="M0,0h8v8h-8z" android:duration="100" android:interpolator="@android:anim/linear_interpolator"/>
            </set>
        </aapt:attr>
    </target>
    <target android:name="line">
        <aapt:attr name="android:animation">
            <objectAnimator android:duration="60" android:startOffset="100" android:repeatCount="1" android:repeatMode="reverse"
                android:interpolator="@android:interpolator/linear">
                <propertyValuesHolder android:propertyName="trimPathEnd" android:valueFrom="0.8" android:valueTo="0"/>
                <propertyValuesHolder android:propertyName="strokeWidth" android:valueTo="3"/>
            </objectAnimator>
        </aapt:attr>
    </target>
    <target android:name="root">
        <aapt:attr name="android:animation">
            <objectAnimator android:propertyName="alpha" android:valueFrom="1" android:valueTo="0.5" android:duration="200"
                android:interpolator="@android:interpolator/accelerate_quad"/>
        </aapt:attr>
    </target>
</animated-vector>)";
    AnimatedImageVector avd = AnimatedImageVector::fromAnimatedVectorXml(xml);
    CHECK(!avd.empty() && avd.totalDurationMillis() == 300);  // the group's: its longer animator (together), 100 in and 200 long
    auto same = [](Color a, Color b) { return near(a.red(), b.red(), 0.01f) && near(a.green(), b.green(), 0.01f) && near(a.blue(), b.blue(), 0.01f); };
    std::map<float, ImageVector> kept;  // (what the placed paths point into)
    auto at = [&](float t) { return placedPaths(kept[t] = avd.vectorAt(t)); };
    // As it starts: the drawable as it is.
    CHECK(avd.vectorAt(0) == avd.imageVector() && at(0).size() == 3);
    if (at(0).size() != 3) return;
    CHECK(same(at(0)[1].path->fill->colorAt({}, {}), Color::hex(0xFF0000)) && near(at(0)[1].box().width, 4));
    // Its group turning (linear): 45° at 50; from 100 its second animator (started later, over the
    // first): 112.5° at 150.
    const Offset dot = at(50)[0].points()[0], later = at(150)[0].points()[0];
    CHECK(near(dot.x, 19.07f, 0.05f) && near(dot.y, 4.93f, 0.05f) && near(later.x, 21.24f, 0.05f) && near(later.y, 15.83f, 0.05f));
    // One after the other: the color first (halfway at 50, in Oklab as Compose animates it: ColorTest's
    // red to blue at 0.5; done at 100), then the shape (halfway at 150).
    CHECK(same(at(50)[1].path->fill->colorAt({}, {}), Color::hex(0x8C53A2)) && same(at(100)[1].path->fill->colorAt({}, {}), Color::hex(0x0000FF)));
    CHECK(near(at(100)[1].box().width, 4, 0.01f) && near(at(150)[1].box().width, 6, 0.01f) && near(at(220)[1].box().width, 8, 0.01f));
    // From 100, there and back (repeatMode reverse), holding where it ends; before it starts, its
    // own value. A property without valueFrom starts at its own value.
    CHECK(near(at(99)[2].path->trimPathEnd, 1, 0.001f) && near(at(115)[2].path->trimPathEnd, 0.6f, 0.001f) &&
          near(at(130)[2].path->trimPathEnd, 0.4f, 0.001f) && near(at(130)[2].path->strokeLineWidth, 2, 0.001f));
    CHECK(near(at(175)[2].path->trimPathEnd, 0.2f, 0.001f) && near(at(230)[2].path->trimPathEnd, 0.8f, 0.001f) &&
          near(at(300)[2].path->trimPathEnd, 0.8f, 0.001f) && near(at(300)[2].path->strokeLineWidth, 1, 0.001f));
    // The vector's alpha, accelerating (t²): a quarter of the way at the halfway mark.
    CHECK(near(at(100)[1].path->fillAlpha, 0.875f, 0.005f) && near(at(200)[1].path->fillAlpha, 0.5f, 0.005f));
    CHECK(AnimatedImageVector::fromAnimatedVectorXml("<vector/>").empty() && AnimatedImageVector::fromAnimatedVectorXml("not xml").empty());
    // An arc's flags in between: set while anywhere but 0 (Android interpolates them as numbers).
    AnimatedImageVector arcs = AnimatedImageVector::fromAnimatedVectorXml(R"(<animated-vector xmlns:android="http://schemas.android.com/apk/res/android"
        xmlns:aapt="http://schemas.android.com/aapt"><aapt:attr name="android:drawable"><vector android:width="24dp" android:height="24dp"
        android:viewportWidth="24" android:viewportHeight="24"><path android:name="yay" android:strokeColor="#000" android:pathData="M0,0A5,5 0 0,1 10,0"/>
        </vector></aapt:attr><target android:name="yay"><aapt:attr name="android:animation"><objectAnimator android:propertyName="pathData"
        android:valueType="pathType" android:valueFrom="M0,0A5,5 0 0,1 10,0" android:valueTo="M0,0A5,8 0 1,0 10,0" android:duration="100"
        android:interpolator="@android:interpolator/linear"/></aapt:attr></target></animated-vector>)");
    std::map<float, ImageVector> arcKept;
    auto arcAt = [&](float t) { return placedPaths(arcKept[t] = arcs.vectorAt(t))[0].path->pathData[1]; };
    CHECK(!arcAt(0).isMoreThanHalf && arcAt(0).isPositiveArc && arcAt(50).isMoreThanHalf && arcAt(50).isPositiveArc && near(arcAt(50).values[1], 6.5f, 0.01f));
    CHECK(arcAt(100).isMoreThanHalf && !arcAt(100).isPositiveArc);
    // A vector drawable read the same way, whether in an animated one or not.
    CHECK(ImageVector::fromVectorXml(xml) == avd.imageVector());
    // Painted: at its start, then played to its end, then back.
    auto atEnd = mutableStateOf(false);
    KompozTestRule rule([&] { Image(rememberAnimatedVectorPainter(avd, atEnd.get()), "canlı", Modifier().size(24)); }, {100, 100});
    auto colors = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        return vectorPathColors(canvas);
    };
    auto shows = [&](Color c) {
        std::vector<Color> drawn = colors();
        return std::any_of(drawn.begin(), drawn.end(), [&](Color d) { return same(d, c) && near(d.alpha(), c.alpha(), 0.02f); });
    };
    CHECK(shows(Color::hex(0xFF0000)));
    atEnd.set(true);
    rule.advanceTimeBy(48);
    CHECK(!shows(Color::hex(0xFF0000)) && !shows(Color::hex(0x0000FF).copy(0.5f)));  // on its way
    rule.waitForIdle();
    CHECK(shows(Color::hex(0x0000FF).copy(0.5f)));  // at its end (the vector half transparent)
    atEnd.set(false);
    rule.waitForIdle();
    CHECK(shows(Color::hex(0xFF0000)));  // played back to its start
}

TEST(text_draw_style_strokes_its_glyphs) {
    KompozTestRule rule([&] {
        Column([=] {
            Text("dolu");
            Text("çizgi", style = TextStyle{.drawStyle = Stroke(2, 4, StrokeCap::Butt, StrokeJoin::Round)});
            Text(buildAnnotatedString([&](AnnotatedString::Builder& b) {
                     b.append("bir ");
                     b.withStyle({.drawStyle = Stroke(3, 4, StrokeCap::Butt, StrokeJoin::Round)}, [&] { b.append("hat"); });
                 }),
                 Modifier());
            // Inherited through LocalTextStyle, a span's Fill filling again.
            ProvideTextStyle({.drawStyle = Stroke(1, 4, StrokeCap::Butt, StrokeJoin::Bevel)}, [&] {
                Text(buildAnnotatedString([&](AnnotatedString::Builder& b) {
                         b.append("miras ");
                         b.withStyle({.drawStyle = Fill}, [&] { b.append("dolu"); });
                     }),
                     Modifier());
            });
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    auto fontOf = [&](std::string_view text) -> std::optional<Font> {
        for (size_t i = 0; i < canvas.texts.size(); ++i)
            if (canvas.texts[i] == text) return canvas.fonts[i];
        return std::nullopt;
    };
    CHECK(fontOf("dolu") && near(fontOf("dolu")->strokeWidth, 0, 0.001f));
    CHECK(fontOf("çizgi") && near(fontOf("çizgi")->strokeWidth, 2, 0.001f) && fontOf("çizgi")->strokeJoin == StrokeJoin::Round);
    CHECK(fontOf("bir ") && near(fontOf("bir ")->strokeWidth, 0, 0.001f) && fontOf("hat") && near(fontOf("hat")->strokeWidth, 3, 0.001f) &&
          fontOf("hat")->strokeJoin == StrokeJoin::Round);
    CHECK(fontOf("miras ") && near(fontOf("miras ")->strokeWidth, 1, 0.001f) && fontOf("miras ")->strokeJoin == StrokeJoin::Bevel);
    int filled = 0;  // "dolu" twice: the plain text and the span filled again
    for (size_t i = 0; i < canvas.texts.size(); ++i)
        if (canvas.texts[i] == "dolu" && canvas.fonts[i].strokeWidth == 0) ++filled;
    CHECK(filled == 2);
}

TEST(text_geometric_transform_stretches_and_slants) {
    KompozTestRule rule([&] {
        Column([=] {
            Text("abcd", Modifier().testTag("düz"), fontSize = 20);
            Text("abcd", Modifier().testTag("geniş"), fontSize = 20, style = TextStyle{.textGeometricTransform = TextGeometricTransform{2, 0.25f}});
            Text(buildAnnotatedString([&](AnnotatedString::Builder& b) {
                     b.append("ab");
                     b.withStyle({.textGeometricTransform = TextGeometricTransform{0.5f, -0.5f}}, [&] { b.append("cd"); });
                 }),
                 Modifier().testTag("parça"), fontSize = 20);
        });
    });
    // Its advances stretched: twice as wide; a span half as wide.
    float plain = rule.onNodeWithTag("düz").bounds().width;
    CHECK(near(plain, 40, 0.5f) && near(rule.onNodeWithTag("geniş").bounds().width, 80, 0.5f) &&
          near(rule.onNodeWithTag("parça").bounds().width, 30, 0.5f));
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    bool wide = false, span = false;
    for (size_t i = 0; i < canvas.texts.size(); ++i) {
        const Font& f = canvas.fonts[i];
        wide = wide || (canvas.texts[i] == "abcd" && near(f.scaleX, 2, 0.001f) && near(f.skewX, 0.25f, 0.001f));
        span = span || (canvas.texts[i] == "cd" && near(f.scaleX, 0.5f, 0.001f) && near(f.skewX, -0.5f, 0.001f));
    }
    CHECK(wide && span);
}

TEST(font_variations_pick_a_variable_fonts_instance) {
    using namespace FontVariation;
    CHECK(weight(650) == (Setting{"wght", 650}) && width(80) == (Setting{"wdth", 80}) && slant(-10) == (Setting{"slnt", -10}) &&
          italic(1) == (Setting{"ital", 1}) && grade(50) == (Setting{"GRAD", 50}) && opticalSizing(14) == (Setting{"opsz", 14}));
    std::vector<Setting> s = settings(FontWeight::SemiBold, FontStyle::Italic, {width(75)});
    CHECK(s.size() == 3 && s[0] == weight(600) && s[1] == italic(1) && s[2] == width(75));
    CHECK(settings(FontWeight::Normal, FontStyle::Normal)[1] == italic(0));
    // The same file at two weights: two families' worth of files, told apart by their settings.
    FontFamily light = FontFamily::fromFiles({{"fonts/Flex.ttf", FontWeight::Light, FontStyle::Normal, {weight(300)}}});
    FontFamily heavy = FontFamily::fromFiles({{"fonts/Flex.ttf", FontWeight::Light, FontStyle::Normal, {weight(800)}}});
    FontFamily again = FontFamily::fromFiles({{"fonts/Flex.ttf", FontWeight::Light, FontStyle::Normal, {weight(300)}}});
    CHECK(light.id != heavy.id && light.id == again.id && FontFamily::files(heavy.id)[0].variationSettings == std::vector<Setting>{weight(800)});
}

TEST(image_vector_builder_draws_paths_in_their_own_paints) {
    const Color red = Color::hex(0xC03030), blue = Color::hex(0x3050C0), green = Color::hex(0x30A030);
    ImageVector two = ImageVector::Builder("iki", 48, 48, 24, 24)
                          .addPath({.pathData = addPathNodes("M0,0h12v12h-12z"), .fill = Brush::solid(red)})
                          .addPath({.pathData = addPathNodes("M12,12h12v12h-12z"), .stroke = Brush::solid(blue), .strokeLineWidth = 2})
                          .build();
    ImageVector fills = ImageVector::Builder(24, 24, 24, 24)
                            .addPath({.pathData = addPathNodes("M0,0h12v12h-12z"), .fill = Brush::solid(red)})
                            .addPath({.pathData = addPathNodes("M0,12h12v12h-12z"), .fill = Brush::solid(red), .fillAlpha = 0.5f})
                            .build();
    ImageVector arrow = ImageVector::Builder(24, 24, 24, 24, std::nullopt, BlendMode::SrcIn, true)
                            .addPath({.pathData = addPathNodes("M0,0h12v12h-12z"), .fill = Brush::solid(red)})
                            .build();
    CHECK(two.name() == "iki" && two.root().size() == 2 && !two.autoMirror() && arrow.autoMirror() && !(arrow == fills));
    // Equal by what it is, not by its id: the same built twice.
    ImageVector again = ImageVector::Builder("iki", 48, 48, 24, 24)
                            .addPath({.pathData = addPathNodes("M0,0h12v12h-12z"), .fill = Brush::solid(red)})
                            .addPath({.pathData = addPathNodes("M12,12h12v12h-12z"), .stroke = Brush::solid(blue), .strokeLineWidth = 2})
                            .build();
    CHECK(again == two && again.id() != two.id() && VectorPainter(again) == VectorPainter(two));
    CHECK(!(ImageVector::Builder("üç", 48, 48, 24, 24).build() == ImageVector::Builder("iki", 48, 48, 24, 24).build()) &&
          !(ImageVector::Builder(48, 48, 24, 24, colors::Black).build() == ImageVector::Builder(48, 48, 24, 24).build()) &&
          !(ImageVector::Builder(48, 48, 24, 24, colors::Black, BlendMode::SrcOver).build() == ImageVector::Builder(48, 48, 24, 24, colors::Black).build()) &&
          !(ImageVector::Builder(48, 40, 24, 24).build() == ImageVector::Builder(48, 48, 24, 24).build()) &&
          !(ImageVector::Builder(48, 48, 24, 20).build() == ImageVector::Builder(48, 48, 24, 24).build()));
    auto rtl = mutableStateOf(false);
    KompozTestRule rule([&] {
        Column([=, &arrow, &blue, &fills, &green, &two] {
            Image(VectorPainter(two), "iki", Modifier().testTag("resim"));  // its default size, its own paints
            Icon(two, "ton", Modifier().size(24).testTag("ton"), green);     // tinted, its stroke too
            Icon(fills, "dolgu", Modifier().size(24).testTag("dolgu"), green);  // one color: its alpha alone, in the tint
            Image(VectorPainter(fills), "yarı", Modifier().size(24).testTag("yarı"));
            Image(VectorPainter(two), "süzgeç", Modifier().size(24).testTag("süzgeç"), Alignment::Center, ContentScale::Fit, 1,
                  ColorFilter::tint(blue));  // a filter tints it, its stroke too
            KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)},
                                     [&] { Image(VectorPainter(arrow), "ok", Modifier().size(24).testTag("ok")); });
        });
    }, {400, 800});
    Rect image = rule.onNodeWithTag("resim").bounds();
    CHECK(near(image.width, 48) && near(image.height, 48));
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    // Each drawn as the bitmap it was drawn into: one in its own colors as an image (white, as a
    // filter makes it), a one-color one as a mask in its color (or tinted).
    auto drawnAs = [&](const char* tag) -> std::optional<std::pair<Color, Rect>> {
        Rect b = rule.onNodeWithTag(tag).bounds();
        for (size_t i = 0; i < canvas.vectorBounds.size(); ++i)
            if (near(canvas.vectorBounds[i].x, b.x) && near(canvas.vectorBounds[i].y, b.y)) return std::pair{canvas.vectorColors[i], canvas.vectorBounds[i]};
        return std::nullopt;
    };
    CHECK(canvas.vectors.size() == 6 && std::count(canvas.vectors.begin(), canvas.vectors.end(), two.id()) == 3 &&
          std::count(canvas.vectors.begin(), canvas.vectors.end(), fills.id()) == 2);
    CHECK(drawnAs("resim") && drawnAs("resim")->first == colors::White && near(drawnAs("resim")->second.width, 48));
    CHECK(drawnAs("ton") && drawnAs("ton")->first == green && drawnAs("dolgu") && drawnAs("dolgu")->first == green);
    CHECK(drawnAs("yarı") && drawnAs("yarı")->first == red.copy(1) && drawnAs("süzgeç") && drawnAs("süzgeç")->first == blue);
    CHECK(canvas.maskColors.size() == 3);  // the fills (twice) and the arrow
    // What was drawn into them: in its own paints, twice the viewport (its stroke in the viewport's units).
    VectorDrawing d;
    drawVectorAt(d, two, {48, 48});
    CHECK(d.image.config() == ImageBitmapConfig::Argb8888 && d.bitmap.paths.size() == 2);
    if (d.bitmap.paths.size() == 2) {
        CHECK(d.bitmap.pathColors[0] == red && near(d.bitmap.pathStrokes[0], 0) && near(d.bitmap.paths[0].width, 12));
        CHECK(d.bitmap.pathColors[1] == blue && near(d.bitmap.pathStrokes[1], 2) && near(d.bitmap.paths[1].x, 12));
    }
    VectorDrawing f;
    drawVectorAt(f, fills, {24, 24});
    CHECK(f.image.config() == ImageBitmapConfig::Alpha8 && f.bitmap.paths.size() == 2 && f.bitmap.pathColors.size() == 2 &&
          near(f.bitmap.pathColors[1].alpha(), 0.5f, 0.01f));
    // Its bitmap whole pixels around its size, just its size within a hundredth of a pixel of it;
    // kept for each size and config (the same one again where they are the same).
    VectorDrawing near48, past48, again48, modulated;
    drawVectorAt(near48, fills, {24.002f, 24.002f}, 2);
    drawVectorAt(past48, fills, {24.01f, 24.01f}, 2);
    drawVectorAt(again48, fills, {24.002f, 24.002f}, 2, ColorFilter::tint(green));
    drawVectorAt(modulated, fills, {24.002f, 24.002f}, 2, ColorFilter::tint(green, BlendMode::Modulate));
    CHECK(near48.image.width() == 48 && past48.image.width() == 49 && again48.image == near48.image && again48.bitmap.paths.size() == 2);
    CHECK(modulated.image.config() == ImageBitmapConfig::Argb8888 && !(modulated.image == near48.image));  // (a filter a mask can't take)
    // One color however opaque its paths are (the mask holds how much), drawn in that color
    // opaque; a gradient in a group of its own makes it not one color.
    ImageVector faint = ImageVector::Builder(24, 24, 24, 24).addPath({.pathData = addPathNodes("M0,0h12v12h-12z"), .fill = Brush::solid(red.copy(0.5f))}).build();
    ImageVector mixed = ImageVector::Builder(24, 24, 24, 24)
                            .addPath({.pathData = addPathNodes("M0,0h12v12h-12z"), .fill = Brush::solid(red)})
                            .group({}, [](ImageVector::Builder& b) {
                                b.addPath({.pathData = addPathNodes("M12,12h4v4z"), .fill = Brush::horizontalGradient({colors::Black, colors::White})});
                            })
                            .build();
    VectorDrawing faintDrawn, mixedDrawn;
    drawVectorAt(faintDrawn, faint, {24, 24});
    drawVectorAt(mixedDrawn, mixed, {24, 24});
    CHECK(faintDrawn.image.config() == ImageBitmapConfig::Alpha8 && faintDrawn.screen.maskColors.size() == 1 && faintDrawn.screen.maskColors[0] == red);
    CHECK(mixedDrawn.image.config() == ImageBitmapConfig::Argb8888);
    // Through the painter's filter, else its own tint (a mask still when it is SrcIn or SrcOver),
    // else its color.
    ImageVector tinted = ImageVector::Builder(24, 24, 24, 24, blue, BlendMode::SrcOver)
                             .addPath({.pathData = addPathNodes("M0,0h12v12h-12z"), .fill = Brush::solid(red)})
                             .build();
    ImageVector multiplied = ImageVector::Builder(24, 24, 24, 24, blue, BlendMode::Modulate)
                                 .addPath({.pathData = addPathNodes("M0,0h12v12h-12z"), .fill = Brush::solid(red)})
                                 .build();
    VectorDrawing own, painter, multiply;
    drawVectorAt(own, tinted, {24, 24});
    drawVectorAt(painter, tinted, {24, 24}, 1, ColorFilter::tint(green));
    drawVectorAt(multiply, multiplied, {24, 24});
    CHECK(own.image.config() == ImageBitmapConfig::Alpha8 && own.screen.maskColors.size() == 1 && own.screen.maskColors[0] == blue);
    CHECK(painter.screen.maskColors.size() == 1 && painter.screen.maskColors[0] == green);
    CHECK(multiply.image.config() == ImageBitmapConfig::Argb8888 && multiply.screen.imageFilters.size() == 1 &&
          multiply.screen.imageFilters[0] == std::vector<ColorFilter>{ColorFilter::tint(blue, BlendMode::Modulate)});
    // Mirrored right to left: about its middle.
    auto mirrored = [&] {
        testing::RecordingCanvas c;
        rule.host().draw(c);
        Rect ok = rule.onNodeWithTag("ok").bounds();
        for (const Matrix& m : c.transforms)
            if (near(m.values[Matrix::ScaleX], -1, 0.001f) && near(m.map(Offset{ok.x, ok.y}).x, ok.right(), 0.01f)) return true;
        return false;
    };
    CHECK(!mirrored());
    rtl.set(true);
    rule.waitForIdle();
    CHECK(mirrored());
}

TEST(clip_scrollable_container_clips_along_its_axis) {
    int clicks = 0;
    KompozTestRule rule([&] {
        Column(Modifier().padding(40), [=, &clicks] {
            Box(Modifier().size(200, 100).clipScrollableContainer(Orientation::Vertical), [] { Box(Modifier().size(300, 300)); });
            Box(Modifier().size(200, 100).clipScrollableContainer(Orientation::Horizontal), [=, &clicks] {
                Box(Modifier().offset(0, 100).size(80, 40).clickable([&] { ++clicks; }));  // 10 dp in its 30 below, 30 past
            });
        });
    }, {400, 800});
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    auto has = [&](Rect want) { return std::any_of(canvas.clips.begin(), canvas.clips.end(), [&](Rect r) { return sameRect(r, want); }); };
    CHECK(has({40 - 30, 40, 200 + 60, 100}));   // its height, 30 dp more each side across
    CHECK(has({40, 140 - 30, 200, 100 + 60}));  // its width, 30 dp more above and below
    auto tap = [&](Offset at) {
        rule.host().pointerDown(at, -1, 0, KompozHost::PointerType::Mouse);
        rule.advanceFrame();
        rule.host().pointerUp(at);
        rule.waitForIdle();
    };
    tap({80, 245});  // 240..270 shows
    CHECK(clicks == 1);
    tap({80, 275});  // past it: cut off
    CHECK(clicks == 1);
    // The same text turned the other way clips the other way (not skipped as if nothing changed).
    auto vertical = mutableStateOf(true);
    KompozTestRule turned([&] {
        Text("Kart", Modifier().padding(40).size(200, 100).clipScrollableContainer(vertical.get() ? Orientation::Vertical : Orientation::Horizontal));
    }, {400, 800});
    vertical.set(false);
    turned.waitForIdle();
    testing::RecordingCanvas after;
    turned.host().draw(after);
    CHECK(std::any_of(after.clips.begin(), after.clips.end(), [](Rect r) { return sameRect(r, {40, 40 - 30, 200, 100 + 60}); }));
}

TEST(what_shows_past_a_scroll_container_across_counts_as_shown) {
    std::optional<bool> visible;
    Rect shown;
    int clicks = 0;
    KompozTestRule rule([&] {
        Column(Modifier().padding(40), [=, &clicks, &shown, &visible] {
            // 20 dp out of the column's side, in its 30: all of it shows.
            Column(Modifier().size(200, 100).verticalScroll(rememberScrollState()), [=, &shown, &visible] {
                Box(Modifier().size(50).offset(-20, 0).onVisibilityChanged([&](bool v) { visible = v; }).onGloballyPositioned([&](const LayoutCoordinates& c) {
                    shown = c.boundsInWindow();
                }));
            });
            // Hanging 10 dp under a row: still clicked there (in its 30).
            LazyRow(Modifier().size(200, 100), [&] {
                item([&] { Box(Modifier().size(80, 100), [=, &clicks] { Box(Modifier().offset(0, 100).size(80, 20).clickable([&] { ++clicks; })); }); });
            });
            Spacer(Modifier().height(40));
            // A box cutting off a row 10 dp under it: the row is drawn (its 30 dp across reach into the box).
            Box(Modifier().size(200, 100).clipToBounds(), [=] {
                LazyRow(Modifier().offset(0, 110).size(200, 100), [] { items(3, [](int) { Box(Modifier().size(80, 100)); }); });
            });
        });
    }, {400, 800});
    rule.waitForIdle();
    CHECK(visible == true && near(shown.x, 20) && near(shown.width, 50));
    rule.host().pointerDown({80, 245}, -1, 0, KompozHost::PointerType::Mouse);  // the row 140..240, the part 240..260
    rule.advanceFrame();
    rule.host().pointerUp({80, 245});
    rule.waitForIdle();
    CHECK(clicks == 1);
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(std::any_of(canvas.clips.begin(), canvas.clips.end(), [](Rect r) { return sameRect(r, {40, 390 - 30, 200, 160}); }));  // the inner row at 390
}

TEST(semantics_set_on_a_receiver) {
    // Compose's semantics { … }, semantics(mergeDescendants = true) { … }, clearAndSetSemantics { … }.
    KompozTestRule rule([] {
        Column([] {
            Text("Ayarlar", Modifier().semantics([](SemanticsPropertyReceiver& s) { s.heading(); }));
            Row(Modifier().semantics(arg::mergeDescendants = true, [](SemanticsPropertyReceiver& s) { s.stateDescription = "açık"; }), [] {
                Text("Wi-Fi");
                Text("Bağlı");
            });
            Box(Modifier().clearAndSetSemantics([](SemanticsPropertyReceiver& s) { s.contentDescription = "Puan: 4 / 5"; }), [] { Text("4/5"); });
        });
    });
    auto tree = rule.host().semanticsTree();
    auto find = [&](const std::string& label) -> const SemanticsNode* {
        for (const auto& n : tree)
            if (n.label == label) return &n;
        return nullptr;
    };
    CHECK(find("Ayarlar") && find("Ayarlar")->heading);
    const SemanticsNode* merged = nullptr;
    for (const auto& n : tree)
        if (n.label.find("Wi-Fi") != std::string::npos && n.label.find("Bağlı") != std::string::npos) merged = &n;
    CHECK(merged && merged->stateDescription == "açık");
    CHECK(find("Puan: 4 / 5") && !find("4/5"));
}

TEST(semantics_merge_clear_and_hide) {
    KompozTestRule rule([&] {
        Column([=] {
            Row(Modifier().semantics({.mergeDescendants = true}), [=] {  // read as one
                Icon(Icons::Filled::Star, "Yıldızlı");
                Text("Favoriler");
                Text("gizli", Modifier().hideFromAccessibility());  // not part of it
                Box(Modifier().clearAndSetSemantics({.contentDescription = "3 yorum"}), [] { Text("üç"); });  // its own words only
                Button([] {}, [] { Text("Aç"); });  // interactive: on its own
            });
            Box(Modifier().clearAndSetSemantics({.contentDescription = "Puan: 4 / 5"}), [=] {
                Row([=] {
                    for (int i = 0; i < 4; ++i) Icon(Icons::Filled::Star, "yıldız");
                    Text("4/5");
                    Button([] {}, [] { Text("İç düğme"); });
                });
            });
            Text("Süs", Modifier().hideFromAccessibility());
            Box(Modifier().hideFromAccessibility(), [=] { Button([] {}, [] { Text("Gizli düğme"); }); });
            // Two semantics modifiers on one node: the toggle's role and state, the description after.
            Box(Modifier().size(40).toggleable(true, [](bool) {}, SemanticsRole::Switch).semantics({.contentDescription = "Wi-Fi"}).testTag("anahtar"));
            Text("Düz metin");
            Text("Temizlenen metin", Modifier().clearAndSetSemantics({}));  // says nothing, not even its text
            Text("Süs 2", Modifier().semantics({.heading = true}).hideFromAccessibility());  // hidden by a later modifier
            // The first role and state set win; a state set only later is kept.
            Box(Modifier().size(40).semantics({.role = SemanticsRole::Tab}).semantics({.contentDescription = "Sekme", .role = SemanticsRole::Image}));
            Box(Modifier().size(40).semantics({.contentDescription = "Bildirim"}).toggleable(false, [](bool) {}, SemanticsRole::Switch));
        });
    });
    auto tree = rule.host().semanticsTree();
    auto find = [&](const std::string& label) -> const SemanticsNode* {
        for (const auto& n : tree)
            if (n.label == label) return &n;
        return nullptr;
    };
    auto any = [&](const std::string& part) {
        return std::ranges::any_of(tree, [&](const SemanticsNode& n) { return n.label.find(part) != std::string::npos; });
    };
    const SemanticsNode* row = find("Yıldızlı Favoriler 3 yorum");
    const SemanticsNode* open = find("Aç");
    CHECK(row && open && open->parent == row->id && open->clickable);
    CHECK(!find("Favoriler") && !find("Yıldızlı"));  // merged, not on their own
    const SemanticsNode* rating = find("Puan: 4 / 5");
    CHECK(rating && !any("yıldız") && !any("4/5") && !any("İç düğme"));
    CHECK(!any("Süs") && !any("Gizli düğme"));
    const SemanticsNode* wifi = find("Wi-Fi");
    CHECK(wifi && wifi->role == SemanticsRole::Switch && wifi->checked == true && wifi->clickable);
    CHECK(find("Düz metin"));
    CHECK(!any("gizli") && !any("üç") && !any("Temizlenen metin") && !any("Süs 2"));
    const SemanticsNode* tab = find("Sekme");
    const SemanticsNode* bell = find("Bildirim");
    CHECK(tab && tab->role == SemanticsRole::Tab);
    CHECK(bell && bell->role == SemanticsRole::Switch && bell->checked == false);
    rule.onNodeWithTag("anahtar").assertIsOn().assertContentDescriptionEquals("Wi-Fi");
    CHECK(rule.onNodeWithContentDescription("Wi-Fi").exists() && rule.onNodeWithContentDescription("Puan: 4 / 5").exists());
}

TEST(on_globally_positioned_tells_where_a_node_ended_up) {
    std::vector<LayoutCoordinates> moved, placed, inner, clipped;
    auto wide = mutableStateOf(false);
    auto other = mutableStateOf(0);
    ScrollState scroll;
    KompozTestRule rule([&] {
        other.get();
        Column(Modifier().padding(20), [=, &clipped, &inner, &moved, &placed, &scroll] {
            Box(Modifier().size(wide.get() ? 150.f : 100.f, 50).onGloballyPositioned([&](const LayoutCoordinates& c) { moved.push_back(c); }));
            Box(Modifier().size(50).clip(RoundedCornerShape(8)), [=, &clipped] {  // a child bigger than a clip: only the clip's part shows
                Box(Modifier().requiredSize(100).onGloballyPositioned([&](const LayoutCoordinates& c) { clipped.push_back(c); }));
            });
            Column(Modifier().height(200).fillMaxWidth().verticalScroll(scroll), [=, &inner, &placed] {
                Box(Modifier().height(300));
                Box(Modifier().size(80, 40).padding(10)
                        .onGloballyPositioned([&](const LayoutCoordinates& c) { inner.push_back(c); })
                        .onPlaced([&](const LayoutCoordinates& c) { placed.push_back(c); }));
            });
        });
    });
    CHECK(moved.size() == 1 && inner.size() == 1 && placed.size() == 1);
    if (moved.size() == 1) {
        const LayoutCoordinates& c = moved[0];
        CHECK(c.size().width == 100 && c.size().height == 50 && c.positionInRoot().x == 20 && c.positionInRoot().y == 20 &&
              c.positionInParent().x == 0 && c.positionInParent().y == 0 && c.boundsInRoot().height == 50);
        CHECK(c.localToRoot({5, 5}).x == 25 && c.rootToLocal({25, 25}).y == 5 && c.positionInWindow().y == 20 && c.isAttached());
    }
    if (inner.size() == 1) {  // inside the padding, below the view: nothing of it shows
        const LayoutCoordinates& c = inner[0];
        CHECK(c.size().width == 60 && c.size().height == 20 && c.positionInRoot().x == 30 && c.positionInRoot().y == 430 &&
              c.boundsInRoot().height == 0 && c.positionInParent().y == 310);
    }
    CHECK(clipped.size() == 1 && clipped[0].size().width == 100 && clipped[0].boundsInRoot().width == 50 && clipped[0].boundsInRoot().height == 50);
    other.set(1);  // composed again, nothing moved: not told again
    rule.waitForIdle();
    CHECK(moved.size() == 1 && inner.size() == 1 && placed.size() == 1);
    scroll.scrollTo(150);  // scrolled into view: its place on the screen changes, not in its parent
    rule.waitForIdle();
    CHECK(inner.size() == 2 && placed.size() == 1 && moved.size() == 1);
    if (inner.size() == 2)  // as far as it goes: 340 - 200
        CHECK(inner[1].positionInRoot().y == 290 && inner[1].boundsInRoot().height == 20 && inner[1].positionInParent().y == 310);
    wide.set(true);  // bigger: told
    rule.waitForIdle();
    CHECK(moved.size() == 2 && moved.back().size().width == 150);
}

TEST(selectable_and_toggleable_rows_take_the_tap_for_their_controls) {
    auto choice = mutableStateOf(0);
    auto on = mutableStateOf(false);
    auto tri = mutableStateOf(ToggleableState::Off);
    KompozTestRule rule([&] {
        Column(Modifier().selectableGroup().testTag("grup"), [=] {
            for (int i = 0; i < 3; ++i)
                Row(Modifier().fillMaxWidth().height(56).selectable(choice.get() == i, [choice, i] { choice.set(i); }, SemanticsRole::RadioButton)
                        .testTag(std::format("satır {}", i)),
                    verticalAlignment = Alignment::CenterVertically, [=] {
                        RadioButton(choice.get() == i, nullptr, Modifier().testTag(std::format("düğme {}", i)));
                        Text(std::format("seçenek {}", i));
                    });
            Row(Modifier().fillMaxWidth().height(56).toggleable(on.get(), [on](bool v) { on.set(v); }, SemanticsRole::Switch).testTag("anahtar satırı"),
                verticalAlignment = Alignment::CenterVertically, [=] {
                    Text("Bildirimler");
                    Switch(on.get(), nullptr, Modifier().testTag("anahtar"));
                });
            Row(Modifier().fillMaxWidth().height(56)
                    .triStateToggleable(tri.get(), [tri] { tri.set(tri.peek() == ToggleableState::Off ? ToggleableState::Indeterminate
                                                                 : tri.peek() == ToggleableState::Indeterminate ? ToggleableState::On
                                                                                                                  : ToggleableState::Off); },
                                        SemanticsRole::Checkbox)
                    .testTag("üç"),
                [=] { TriStateCheckbox(tri.get(), nullptr, Modifier().testTag("kutu")); });
        });
    });
    rule.onNodeWithTag("satır 0").assertIsSelected();
    rule.onNodeWithTag("düğme 2").performClick();  // the control has no callback: the row takes the tap
    CHECK(choice.peek() == 2);
    rule.waitForIdle();
    rule.onNodeWithTag("satır 2").assertIsSelected();
    rule.onNodeWithTag("satır 0").assertIsNotSelected();
    rule.onNodeWithText("seçenek 1").performClick();
    CHECK(choice.peek() == 1);
    rule.onNodeWithTag("anahtar").performClick();
    CHECK(on.peek());
    rule.waitForIdle();
    rule.onNodeWithTag("anahtar satırı").assertIsOn();
    rule.onNodeWithTag("kutu").performClick();
    CHECK(tri.peek() == ToggleableState::Indeterminate);
    rule.waitForIdle();
    auto* s = rule.onNodeWithTag("üç").node()->modifier.find<SemanticsElement>();
    CHECK(s && !s->properties.checked && s->properties.stateDescription == "Partially checked" && s->properties.role == SemanticsRole::Checkbox);
    auto* g = rule.onNodeWithTag("grup").node()->modifier.find<SemanticsElement>();
    CHECK(g && g->properties.selectableGroup);
    CHECK(!rule.onNodeWithTag("düğme 0").node()->modifier.find<ClickableElement>());  // no callback, not clickable
}

TEST(match_parent_size_and_fill_parent_max) {
    KompozTestRule rule([&] {
        Column([=] {
            Box(Modifier().testTag("kutu"), [=] {
                Box(Modifier().size(120, 60));
                Box(Modifier().matchParentSize().testTag("arka"), [] { Box(Modifier().size(300)); });  // as big as the others made it, no bigger
            });
            LazyColumn(Modifier().size(200, 300), contentPadding = PaddingValues{0, 20, 0, 20}, [&] {
                item([] { Box(Modifier().fillParentMaxHeight(0.5f).fillParentMaxWidth(0.5f).testTag("yarı")); });
                item([] { Box(Modifier().fillParentMaxSize().testTag("tam")); });
            });
            Box(Modifier().size(200), [] { Box(Modifier().fillParentMaxWidth(0.5f).height(10).testTag("dışarıda")); });  // outside a list: as fillMaxWidth
        });
    });
    Rect box = rule.onNodeWithTag("kutu").bounds(), back = rule.onNodeWithTag("arka").bounds();
    CHECK(box.width == 120 && box.height == 60 && back.width == 120 && back.height == 60 && back.x == box.x);
    Rect half = rule.onNodeWithTag("yarı").bounds(), full = rule.onNodeWithTag("tam").bounds();
    CHECK(half.width == 100 && half.height == 130 && full.width == 200 && full.height == 260);  // the list's viewport past its padding
    CHECK(rule.onNodeWithTag("dışarıda").bounds().width == 100);
}

TEST(snackbars_lay_out_as_compose_and_host_your_own) {
    KompozTestRule rule([&] {
        Column([=] {
            Snackbar( Modifier().testTag("tek"),
                     action = [] { TextButton([] {}, [] { Text("Geri al"); }); },[] { Text("Kaydedildi"); });
            Snackbar( Modifier().width(300).testTag("çift"),
                     action = [] { TextButton([] {}, [] { Text("Tamam"); }); },[] { Text("Uzun bir ileti iki satıra iner çünkü sığmaz bu genişliğe"); });
            Snackbar( Modifier().testTag("yalnız"),[] { Text("Yalnız"); });  // nothing else: still 48
            Snackbar( Modifier().testTag("büyük"), action = [] { Text("EYLEM", fontSize = 28); },[] { Text("Büyük eylemli"); });
            Snackbar( Modifier().width(240).testTag("iki"),
                     action = [] { TextButton([] {}, [] { Text("Tamam"); }); },[] { Text("İki satıra inen bir ileti"); });
            Snackbar( Modifier().testTag("alt"),
                     action = [] { TextButton([] {}, [] { Text("Uzun bir eylem adı"); }); }, actionOnNewLine = true,
                     containerColor = Color{0.1f, 0.2f, 0.3f, 1},[] { Text("Alt satırda eylem"); });
        });
    }, {800, 1000});
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::map<std::string, Offset> at;
    for (size_t i = 0; i < canvas.texts.size(); ++i) at[canvas.texts[i]] = canvas.baselines[i];
    Rect one = rule.onNodeWithTag("tek").bounds(), two = rule.onNodeWithTag("çift").bounds(), below = rule.onNodeWithTag("alt").bounds();
    // One line: 48 dp, 600 wide inside its 16 and 8 dp sides (624, as Compose's), the action on
    // the text's baseline at the end (the button's 12 dp padding around its label).
    CHECK(near(one.width, 624) && near(one.height, 48) && near(at["Kaydedildi"].y, at["Geri al"].y) && near(at["Kaydedildi"].x, one.x + 16));
    CHECK(near(rule.onNodeWithText("Geri al").bounds().right() + 12, one.right() - 8));
    // Two lines: the first baseline 30 down, 68 dp at least.
    LayoutNode* longText = rule.onNodeWithText("Uzun bir ileti iki satıra iner çünkü sığmaz bu genişliğe").node();
    CHECK(longText && near(longText->bounds().y + longText->alignmentLine(FirstBaseline), two.y + 30) && two.height > 69);
    CHECK(near(longText->bounds().bottom() + 6, two.bottom()));  // more than two lines: the text's 6 dp below it
    LayoutNode* twoLines = rule.onNodeWithText("İki satıra inen bir ileti").node();
    CHECK(twoLines && twoLines->alignmentLine(LastBaseline) > twoLines->alignmentLine(FirstBaseline) &&
          near(rule.onNodeWithTag("iki").bounds().height, 68));  // two lines: 68 dp
    CHECK(near(rule.onNodeWithTag("yalnız").bounds().height, 48));
    CHECK(near(at["Büyük eylemli"].y, at["EYLEM"].y, 1));  // a taller action still on the text's baseline (each text at whole px)
    // The action on a line of its own, at the end; its own container color.
    Rect action = rule.onNodeWithText("Uzun bir eylem adı").bounds();
    CHECK(action.y > at["Alt satırda eylem"].y && near(action.right() + 12, below.right() - 8) && near(at["Alt satırda eylem"].y, below.y + 30));
    CHECK(std::ranges::count(canvas.rectColors, Color{0.1f, 0.2f, 0.3f, 1}) == 1);
}

TEST(filled_and_tonal_icon_buttons_as_compose_1_4) {
    const ColorScheme cs = lightColorScheme();
    KompozTestRule rule([&] {
        Row([=] {
            FilledTonalIconButton([] {}, Modifier(), [] { Icon(Icons::Filled::Add, "Tonal"); });
            FilledIconButton([] {}, Modifier(), enabled = false, [] { Icon(Icons::Filled::Add, "Dolu"); });
            FilledTonalIconButton([] {}, Modifier(), enabled = false, [] { Icon(Icons::Filled::Add, "Kapalı"); });
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    // Tonal on secondaryContainer; disabled ones on the surface's text at 10%.
    CHECK((canvas.rectColors == std::vector<Color>{cs.secondaryContainer, cs.onSurface.copy(0.1f), cs.onSurface.copy(0.1f)}));
}

TEST(icon_buttons_take_the_content_color_around_them) {
    Color red{0.8f, 0.1f, 0.1f, 1};
    KompozTestRule rule([&] {
        MaterialTheme(lightColorScheme(), [&] {
            Column([=, &red] {
                KompozitionLocalProvider({LocalContentColor.provides(red)}, [] {
                    IconButton([] {}, [] { Icon(Icons::Filled::Add, "Ekle"); });
                    IconButton([] {}, Modifier(), enabled = false, [] { Icon(Icons::Filled::Add, "Ekleme"); });
                    FilledTonalIconButton([] {}, Modifier(), [] { Icon(Icons::Filled::Add, "Tonal"); });  // its own
                });
                Snackbar(SnackbarData{.message = "Gitti", .withDismissAction = true});  // the close button: inverseOnSurface
            });
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    const ColorScheme cs = lightColorScheme();
    CHECK((canvas.vectorColors == std::vector<Color>{red, red.copy(0.38f), cs.onSecondaryContainer, cs.inverseOnSurface}));
}

TEST(snackbar_hosts_hand_their_data_to_a_snackbar_of_your_own) {
    SnackbarHostState state;
    std::optional<CoroutineScope> scope;
    std::vector<SnackbarResult> results;
    int undone = 0;
    KompozTestRule rule([&] {
        scope = rememberCoroutineScope();
        SnackbarHost(state, Modifier(), [](const SnackbarData& data) {
            Row(Modifier().testTag("kendi"), [=] {
                Text("» " + data.message);
                TextButton([data] { data.performAction(); }, [=] { Text(data.actionLabel); });
                TextButton([data] { data.dismiss(); }, [] { Text("Kapat"); });
            });
        });
    }, {400, 800});
    scope->launch([state, &results]() -> Task {
        results.push_back(co_await state.showSnackbarAsync("Silindi", "Geri al"));
        results.push_back(co_await state.showSnackbarAsync("Taşındı", "Tamam"));
    });
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("» Silindi").exists());
    rule.onNodeWithText("Geri al").performClick();
    rule.waitForIdle();
    CHECK((results == std::vector{SnackbarResult::ActionPerformed}) && rule.onNodeWithText("» Taşındı").exists());
    rule.onNodeWithText("Kapat").performClick();
    rule.waitForIdle();
    CHECK((results == std::vector{SnackbarResult::ActionPerformed, SnackbarResult::Dismissed}));
    state.showSnackbar("Eski usul", "Geri al", [&] { ++undone; });  // performAction runs its callback too
    rule.waitForIdle();
    rule.onNodeWithText("Geri al").performClick();
    rule.waitForIdle();
    CHECK(undone == 1 && !state.current());
}

TEST(snackbar_results_come_back_to_the_coroutine) {
    SnackbarHostState state;
    std::optional<CoroutineScope> scope, cancellable;
    std::vector<SnackbarResult> results;
    KompozTestRule rule([&] {
        scope = rememberCoroutineScope();
        cancellable = rememberCoroutineScope();
        SnackbarHost(state, Modifier());
    });
    using R = SnackbarResult;
    scope->launch([state, &results]() -> Task {
        results.push_back(co_await state.showSnackbarAsync("Silindi", "Geri al"));  // with an action: until answered
        results.push_back(co_await state.showSnackbarAsync("Kısa"));                // without: Short
        results.push_back(co_await state.showSnackbarAsync("Kapatılabilir", {}, SnackbarDuration::Indefinite, true));
    });
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Silindi").exists() && results.empty());
    rule.advanceTimeBy(12000);
    CHECK(rule.onNodeWithText("Silindi").exists() && results.empty());  // no time limit
    rule.onNodeWithText("Geri al").performClick();
    rule.waitForIdle();
    CHECK((results == std::vector{R::ActionPerformed}) && rule.onNodeWithText("Kısa").exists());
    rule.advanceTimeBy(4500);  // timed out
    CHECK((results == std::vector{R::ActionPerformed, R::Dismissed}) && rule.onNodeWithText("Kapatılabilir").exists());
    rule.onNodeWithContentDescription("Dismiss").performClick();  // its close button
    rule.waitForIdle();
    CHECK((results == std::vector{R::ActionPerformed, R::Dismissed, R::Dismissed}));
    cancellable->launch([state, &results]() -> Task {
        results.push_back(co_await state.showSnackbarAsync("Sonra", "Tamam"));
    });
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Sonra").exists());
    cancellable->cancel();  // the coroutine went: its snackbar goes too
    rule.waitForIdle();
    CHECK(!state.current() && results.size() == 3);
    state.showSnackbar("Eski usul", "Tamam");  // the plain one still works
    CHECK(state.current() && state.current()->message == "Eski usul");
}

TEST(modal_bottom_sheet_state_opens_half_way_and_hides_from_code) {
    auto open = mutableStateOf(true);
    auto skip = mutableStateOf(false);
    int dismissed = 0;
    std::optional<ModalBottomSheetState> state, skipping;
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] {
        auto s = rememberModalBottomSheetState();
        auto k = rememberModalBottomSheetState(true);
        state = s;
        skipping = k;
        scope = rememberCoroutineScope();
        if (open.get())
            ModalBottomSheet([&] { ++dismissed; open.set(false); }, skip.get() ? k : s,
                             [] { Box(Modifier().fillMaxWidth().height(600).testTag("içerik")); });
    }, {400, 800});
    rule.waitForIdle();
    ModalBottomSheetState s = *state;
    // 600 + its handle (48) + the corner below (28): 676 of the 752 it may take — over half: half way.
    CHECK(s.currentValue() == SheetValue::PartiallyExpanded && s.isVisible() && s.hasPartiallyExpandedState());
    CHECK(near(s.requireOffset(), 676 - 376.f));
    float half = rule.onNodeWithTag("içerik").bounds().y;
    slowDrag(rule, {200, half - 20}, {200, half - 220});  // up two thirds of the way: all the way up
    rule.waitForIdle();
    CHECK(s.currentValue() == SheetValue::Expanded && near(rule.onNodeWithTag("içerik").bounds().y, half - 300));
    scope->launch([s]() -> Task { co_await s.partialExpand(); });
    rule.waitForIdle();
    CHECK(s.currentValue() == SheetValue::PartiallyExpanded && near(rule.onNodeWithTag("içerik").bounds().y, half));
    scope->launch([s]() -> Task { co_await s.hide(); });  // hidden from code and left there: not dismissed
    rule.waitForIdle();
    CHECK(!s.isVisible() && open.peek() && dismissed == 0);
    scope->launch([s]() -> Task { co_await s.show(); });  // and back
    rule.waitForIdle();
    CHECK(s.currentValue() == SheetValue::PartiallyExpanded && near(rule.onNodeWithTag("içerik").bounds().y, half));
    scope->launch([s, open]() -> Task {  // from code: hidden, then the caller removes it
        co_await s.hide();
        open.set(false);
    });
    rule.waitForIdle();
    CHECK(!s.isVisible() && !open.peek() && dismissed == 0 && !rule.onNodeWithTag("içerik").exists());
    open.set(true);  // again: it slides in again
    rule.advanceTimeBy(48);
    CHECK(rule.onNodeWithTag("içerik").bounds().y > half);
    rule.waitForIdle();
    CHECK(s.currentValue() == SheetValue::PartiallyExpanded && near(rule.onNodeWithTag("içerik").bounds().y, half));
    slowDrag(rule, {200, half + 20}, {200, half + 260});  // pulled down: hidden, onDismissRequest
    rule.waitForIdle();
    CHECK(dismissed == 1 && !open.peek());
    skip.set(true);  // skipPartiallyExpanded: all the way up at once
    open.set(true);
    rule.waitForIdle();
    CHECK(skipping->currentValue() == SheetValue::Expanded && !skipping->hasPartiallyExpandedState() &&
          near(rule.onNodeWithTag("içerik").bounds().y, half - 300));
}

TEST(modal_bottom_sheet_moves_as_compose_1_4) {
    std::optional<ModalBottomSheetState> state;
    std::optional<CoroutineScope> scope;
    ColorScheme cs;
    KompozTestRule rule([&] {
        cs = colorScheme();
        auto s = rememberModalBottomSheetState(true);
        state = s;
        scope = rememberCoroutineScope();
        ModalBottomSheet([] {}, s, [] { Box(Modifier().fillMaxWidth().height(300).testTag("içerik")); });
    }, {400, 800});
    rule.waitForIdle();
    ModalBottomSheetState s = *state;
    float shown = s.requireOffset();
    // Its handle in onSurfaceVariant, unfaded.
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    bool handle = false;
    for (size_t i = 0; i < canvas.rects.size(); ++i) handle |= near(canvas.rects[i].width, 32) && near(canvas.rects[i].height, 4) && canvas.rectColors[i] == cs.onSurfaceVariant;
    CHECK(handle);
    // Hidden on the fast effects spring: nearly all the way in 6 frames.
    scope->launch([s]() -> Task { co_await s.hide(); });
    for (int i = 0; i < 6; ++i) rule.advanceFrame();
    float hidden = s.requireOffset();
    rule.waitForIdle();
    float gone = s.requireOffset();
    CHECK((hidden - shown) / (gone - shown) > 0.9f);
    // Shown on the default spatial spring: about two thirds of the way in 6 frames.
    scope->launch([s]() -> Task { co_await s.show(); });
    for (int i = 0; i < 6; ++i) rule.advanceFrame();
    float coming = (gone - s.requireOffset()) / (gone - shown);
    CHECK(coming > 0.55f && coming < 0.75f);
    rule.waitForIdle();
}

TEST(modal_bottom_sheet_follows_the_back_gesture) {
    auto open = mutableStateOf(true);
    auto tall = mutableStateOf(false);
    auto inner = mutableStateOf(false);
    auto menu = mutableStateOf(false);
    bool keep = false;  // onDismissRequest leaves it composed
    int dismissed = 0, innerBacks = 0;
    std::optional<ModalBottomSheetState> state;
    std::optional<CoroutineScope> scope;
    FocusRequester field;
    KompozTestRule rule([&] {
        auto s = rememberModalBottomSheetState();
        state = s;
        scope = rememberCoroutineScope();
        if (open.get())
            ModalBottomSheet([&] { ++dismissed, open.set(keep); }, s, [=, &field, &innerBacks] {
                BackHandler(inner.get(), [&] { ++innerBacks; });  // one in the sheet comes first
                Box(Modifier().fillMaxWidth().height(tall.get() ? 600.f : 200.f), [=, &field] {
                    Box(Modifier().size(40).focusRequester(field).focusable());
                    DropdownMenu(menu.get(), [&] { menu.set(false); }, [] { Text("seçenek"); });
                });
            });
    }, {400, 800});
    rule.waitForIdle();
    // The sheet's transform (narrower and lower) and its content's (scaled back along the height),
    // and where the sheet scales about down.
    struct Scales {
        float sheetX = 1, sheetY = 1, pivotY = NAN, contentY = 1;
    };
    auto scales = [&] {
        rule.advanceFrame();
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        Scales out;
        for (const Matrix& m : canvas.transforms) {
            Placed t = placedOf(m);
            if (t.scaleX != 1) out.sheetX = t.scaleX, out.sheetY = t.scaleY, out.pivotY = t.pivotY.value_or(NAN);
            else if (t.scaleY != 1) out.contentY = t.scaleY;
        }
        return out;
    };
    ModalBottomSheetState s = *state;
    CHECK(s.currentValue() == SheetValue::Expanded);
    // 200 + its handle (48) + the corner below (28) high, 400 wide: at most 48 dp narrower, 24 lower.
    KompozHost& host = rule.host();
    host.backStarted({0, 400, 0});
    host.backProgressed({60, 400, 0.5f});
    float p = Easing{0.1f, 0.1f, 0.f, 1.f}(0.5f);
    Scales a = scales();
    CHECK(near(a.sheetX, 1 - 48 * p / 400, 0.001f) && near(a.sheetY, 1 - 24 * p / 276, 0.001f));
    CHECK(near(a.pivotY, 800, 0.01f) && near(a.contentY, a.sheetX / a.sheetY, 0.001f));  // from its bottom at the window's
    host.backProgressed({120, 400, 1});
    CHECK(near(scales().sheetX, 1 - 48.f / 400, 0.001f));
    host.backCancelled();  // grows back, stays
    rule.waitForIdle();
    Scales b = scales();
    CHECK(b.sheetX == 1 && b.sheetY == 1 && b.contentY == 1 && s.currentValue() == SheetValue::Expanded && dismissed == 0);
    // The focus in it: still the sheet's gesture. A menu open in it: back closes the menu.
    field.requestFocus();
    rule.waitForIdle();
    host.backStarted({0, 400, 0});
    host.backProgressed({60, 400, 0.5f});
    CHECK(scales().sheetX < 1);
    host.backCancelled();
    rule.waitForIdle();
    menu.set(true);
    rule.waitForIdle();
    CHECK(host.keyDown(Key::Escape));
    rule.waitForIdle();
    CHECK(!menu.peek() && s.currentValue() == SheetValue::Expanded && dismissed == 0);
    // Done: it hides as it is, then onDismissRequest.
    host.backStarted({0, 400, 0});
    host.backProgressed({60, 400, 0.5f});
    rule.waitForIdle();
    CHECK(host.backInvoked());
    rule.advanceTimeBy(48);
    CHECK(near(scales().sheetX, 1 - 48 * p / 400, 0.001f) && s.targetValue() == SheetValue::Hidden);
    rule.waitForIdle();
    CHECK(dismissed == 1 && !open.peek());
    // Expanded with a half way stop: back takes it there, grown back.
    tall.set(true);
    open.set(true);
    rule.waitForIdle();
    scope->launch([s]() -> Task { co_await s.expand(); });
    rule.waitForIdle();
    CHECK(s.currentValue() == SheetValue::Expanded);
    host.backStarted({0, 400, 0});
    host.backProgressed({60, 400, 0.5f});
    CHECK(scales().sheetX < 1);
    CHECK(host.backInvoked());
    rule.waitForIdle();
    CHECK(s.currentValue() == SheetValue::PartiallyExpanded && scales().sheetX == 1 && dismissed == 1);
    // A back handler in the sheet: back goes to it, the sheet stays.
    inner.set(true);
    rule.waitForIdle();
    CHECK(host.keyDown(Key::Escape));
    rule.waitForIdle();
    CHECK(innerBacks == 1 && s.currentValue() == SheetValue::PartiallyExpanded);
    inner.set(false);
    rule.waitForIdle();
    CHECK(host.keyDown(Key::Escape));  // half way: hidden
    rule.waitForIdle();
    CHECK(dismissed == 2 && innerBacks == 1);
    // Hidden by a gesture and left in the composition: shown again, it is whole.
    keep = true;
    open.set(true);
    rule.waitForIdle();
    host.backStarted({0, 400, 0});
    host.backProgressed({60, 400, 0.5f});
    CHECK(host.backInvoked());
    rule.waitForIdle();
    CHECK(dismissed == 3 && open.peek() && !s.isVisible());
    scope->launch([s]() -> Task { co_await s.show(); });
    rule.waitForIdle();
    CHECK(s.isVisible() && scales().sheetX == 1);
    // Hidden from code and kept: a gesture meanwhile leaves it whole for the next showing.
    scope->launch([s]() -> Task { co_await s.hide(); });
    rule.waitForIdle();
    host.backStarted({0, 400, 0});
    host.backProgressed({60, 400, 0.5f});
    host.backInvoked();
    rule.waitForIdle();
    scope->launch([s]() -> Task { co_await s.show(); });
    rule.waitForIdle();
    CHECK(s.isVisible() && scales().sheetX == 1);
}

TEST(back_handlers_in_a_popup_come_before_it_closes) {
    auto log = std::make_shared<std::vector<std::string>>();
    auto open = mutableStateOf(true);
    auto inner = mutableStateOf(true);
    KompozTestRule rule([&] {
        BackHandler(true, [log] { log->push_back("pencere"); });
        if (open.get())
            Dialog([open, log] { log->push_back("kapat"), open.set(false); }, [=] {
                BackHandler(inner.get(), [log] { log->push_back("içeride"); });
                Text("diyalog");
            });
        BackHandler(true, [log] { log->push_back("sonra"); });  // composed later, but the window's: not while the dialog is on top
    });
    KompozHost& host = rule.host();
    CHECK(host.keyDown(Key::Escape));
    host.backStarted({});
    CHECK(host.backInvoked());  // a gesture's end too
    inner.set(false);
    rule.waitForIdle();
    CHECK(host.keyDown(Key::Escape));  // none in it: the dialog closes
    rule.waitForIdle();
    CHECK(host.keyDown(Key::Escape));
    CHECK((*log == std::vector<std::string>{"içeride", "içeride", "kapat", "sonra"}));
}

TEST(half_open_sheet_expands_before_its_list_scrolls) {
    LazyListState list;
    std::optional<ModalBottomSheetState> state;
    KompozTestRule rule([&] {
        auto s = rememberModalBottomSheetState();
        state = s;
        ModalBottomSheet([] {}, s, [=, &list, &state] {
            LazyColumn(Modifier().fillMaxWidth().height(600).testTag("liste"), kompoz::state = list, [] {
                items(60, [](int i) { Text(std::format("Öğe {}", i), Modifier().height(48)); });
            });
        });
    }, {400, 800});
    rule.waitForIdle();
    CHECK(state->currentValue() == SheetValue::PartiallyExpanded);
    float half = rule.onNodeWithTag("liste").bounds().y;
    slowDrag(rule, {200, half + 100}, {200, half - 120});  // pushed up on the list, past half way: the sheet rises, the list stays
    CHECK(list.firstVisibleItemIndex() == 0 && near(list.firstVisibleItemScrollOffset(), 0) && rule.onNodeWithTag("liste").bounds().y < half - 100);
    rule.waitForIdle();
    CHECK(state->currentValue() == SheetValue::Expanded);
    float top = rule.onNodeWithTag("liste").bounds().y;
    slowDrag(rule, {200, top + 300}, {200, top + 100});  // all the way up: now the list scrolls
    CHECK(list.firstVisibleItemIndex() >= 3 && near(rule.onNodeWithTag("liste").bounds().y, top));
}

TEST(pointer_hover_icon_picks_the_innermost_say) {
    MutableInteractionSource box, toggle, radio;
    KompozTestRule rule([&] {
        Column([=, &box, &radio, &toggle] {
            Box(Modifier().size(200, 60).pointerHoverIcon(PointerIcon::Crosshair).testTag("tuval"),
                [] { Box(Modifier().size(40).clickable([] {}).testTag("düğme")); });  // a hand of its own inside
            Box(Modifier().size(200, 60).pointerHoverIcon(Cursor::Move, true),
                [] { Box(Modifier().size(40).clickable([] {}).testTag("ezilen")); });  // overridden
            TextField("", [](std::string) {}, Modifier().testTag("alan"));
            Box(Modifier().size(40).testTag("düz"));
            Text("düz metin", Modifier().testTag("metin"));
            SelectionContainer(Modifier(), [] {
                Column([] {
                    Text("seçilir metin", Modifier().testTag("seçilir"));
                    Box(Modifier().size(40).testTag("boşluk"));
                });
            });
            Box(Modifier().size(40).focusable().testTag("odak"));
            // A link wrapped onto a second line (8 dp a character, 20 dp lines, 80 dp wide).
            Text(buildAnnotatedString([](AnnotatedString::Builder& b) {
                     b.append("ab ");
                     b.withLink([] {}, [&] { b.append("cdefgh ijklm"); });
                 }),
                 Modifier().width(80).testTag("bağ"));
            Row([=, &box, &radio, &toggle] {
                Checkbox(false, [](bool) {}, Modifier().testTag("kutu"), true, box);
                Switch(false, [](bool) {}, Modifier().testTag("anahtar"), enabled = true, interactionSource = toggle);
                RadioButton(false, [] {}, Modifier().testTag("radyo"), false, radio);  // disabled
            });
        });
    });
    auto over = [&](const char* tag, Offset at = {-1, -1}) {
        Rect b = rule.onNodeWithTag(tag).bounds();
        rule.host().pointerMove(at.x < 0 ? centerOf(b) : Offset{b.x + at.x, b.y + at.y});
        rule.waitForIdle();
        return rule.host().cursor();
    };
    CHECK(over("tuval", {150, 30}) == Cursor::Crosshair);
    CHECK(over("düğme") == Cursor::Pointer);
    CHECK(over("ezilen") == Cursor::Move);
    CHECK(over("alan") == Cursor::Text);
    CHECK(over("düz") == Cursor::Default);
    CHECK(over("metin") == Cursor::Default && over("seçilir") == Cursor::Text);  // selectable text: the text cursor
    CHECK(over("boşluk") == Cursor::Default && over("odak") == Cursor::Default);  // (not every focusable is text)
    CHECK(over("bağ", {12, 30}) == Cursor::Pointer && over("bağ", {4, 10}) == Cursor::Default);  // the link's second line, not its text before
    for (auto [tag, source] : {std::pair{"kutu", &box}, std::pair{"anahtar", &toggle}}) {  // the toggles tell their sources
        Offset c = centerOf(rule.onNodeWithTag(tag).bounds());
        rule.host().pointerDown(c);
        rule.waitForIdle(0);
        CHECK(source->collectIsPressedAsState());
        rule.host().pointerUp(c);
        rule.waitForIdle();
        CHECK(!source->collectIsPressedAsState());
    }
    Offset r = centerOf(rule.onNodeWithTag("radyo").bounds());  // a disabled radio button takes no press
    rule.host().pointerDown(r);
    rule.waitForIdle(0);
    CHECK(!radio.collectIsPressedAsState());
    rule.host().pointerUp(r);
}

TEST(center_aligned_bar_clickable_cards_fab_sizes_and_positions) {
    auto title = mutableStateOf(std::string("Başlık"));
    auto position = mutableStateOf(FabPosition::End);
    int clicks = 0;
    KompozTestRule rule([&] {
        Scaffold(Modifier().fillMaxSize(),
                 topBar = [&] {
                     CenterAlignedTopAppBar(kompoz::title = [&] { Text(title.get(), Modifier().testTag("başlık"), maxLines = 1, overflow = TextOverflow::Ellipsis); },
                                            navigationIcon = [] { IconButton([] {}, [] { Icon(Icons::Filled::Menu, "Menü"); }); },
                                            actions = [] {
                                                IconButton([] {}, [] { Icon(Icons::Filled::Search, "Ara"); });
                                                IconButton([] {}, [] { Icon(Icons::Filled::MoreVert, "Diğer"); });
                                            });
                 },
                 bottomBar = [] { Box(Modifier().fillMaxWidth().height(80)); },
                 floatingActionButton = [] { FloatingActionButton([] {}, Modifier().testTag("fab"), [] { Icon(Icons::Filled::Add, "Ekle"); }); },
                 floatingActionButtonPosition = position.get(),
                 [=, &clicks](PaddingValues padding) {
                     Column(Modifier().padding(padding), [=, &clicks] {
                         Card([&] { ++clicks; }, Modifier().testTag("kart"), [] { Text("Kart", Modifier().padding(16)); });
                         Row([] {
                             SmallFloatingActionButton([] {}, Modifier().testTag("küçük"), [] { Icon(Icons::Filled::Add, "Küçük"); });
                             LargeFloatingActionButton([] {}, Modifier().testTag("büyük"), [] { Icon(Icons::Filled::Add, "Büyük"); });
                         });
                     });
                 });
    }, {400, 800});
    Rect t = rule.onNodeWithTag("başlık").bounds();
    CHECK(near(t.x + t.width / 2, 200, 1));  // in the middle of the bar, not of what the icons leave
    title.set("Çok çok uzun bir başlık, simgelerin arasına sığmayacak kadar uzun");
    rule.waitForIdle();
    t = rule.onNodeWithTag("başlık").bounds();
    CHECK(t.x >= 4 + 80 - 0.5f && t.x + t.width <= 396 - 80 + 0.5f && near(t.x + t.width / 2, 200, 1));  // kept between them
    rule.onNodeWithTag("kart").performClick();
    CHECK(clicks == 1);
    CHECK(rule.onNodeWithTag("küçük").bounds().width == 48 && rule.onNodeWithTag("büyük").bounds().width == 96);  // 40 in 48 dp of room
    Rect fab = rule.onNodeWithTag("fab").bounds();
    CHECK(fab.x == 400 - 56 - 16 && fab.y == 800 - 80 - 16 - 56);  // at the end, above the bottom bar
    position.set(FabPosition::Center);
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("fab").bounds().x == 172);
    position.set(FabPosition::Start);
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("fab").bounds().x == 16);
    position.set(FabPosition::EndOverlay);  // over the bottom bar
    rule.waitForIdle();
    fab = rule.onNodeWithTag("fab").bounds();
    CHECK(fab.x == 400 - 56 - 16 && fab.y == 800 - 16 - 56);
}

TEST(snap_fling_behavior_settles_on_an_item) {
    LazyListState start, center;
    KompozTestRule rule([&] {
        Column([=, &center, &start] {
            LazyRow(Modifier().width(300).height(60).testTag("baş"),
                    state = start, horizontalArrangement = Arrangement::spacedBy(10), flingBehavior = rememberSnapFlingBehavior(start, SnapPosition::Start), [] {
                        items(30, [](int i) { Box(Modifier().size(100, 60).testTag(std::format("b{}", i))); });
                    });
            LazyRow(Modifier().width(300).height(60), state = center, horizontalArrangement = Arrangement::spacedBy(10), flingBehavior = rememberSnapFlingBehavior(center),
                    [] { items(30, [](int i) { Box(Modifier().size(100, 60).testTag(std::format("o{}", i))); }); });
        });
    });
    // Dragged 130 dp and held still: the nearest item lines up with the start (item 1 is 110 in).
    slowDrag(rule, {250, 30}, {120, 30});
    rule.advanceTimeBy(200);
    rule.waitForIdle();
    CHECK(start.firstVisibleItemIndex() == 1 && near(start.firstVisibleItemScrollOffset(), 0, 0.5f));
    rule.swipe({280, 30}, {180, 30}, 3);  // flung: on by several items, still lined up
    rule.waitForIdle();
    int far = start.firstVisibleItemIndex();
    CHECK(far >= 4 && near(start.firstVisibleItemScrollOffset(), 0, 0.5f));
    rule.swipe({180, 30}, {280, 30}, 3);  // back the other way
    rule.waitForIdle();
    CHECK(start.firstVisibleItemIndex() < far && near(start.firstVisibleItemScrollOffset(), 0, 0.5f));
    // Centered: an item's middle settles in the list's middle (150).
    slowDrag(rule, {250, 90}, {100, 90});
    rule.advanceTimeBy(200);
    rule.waitForIdle();
    bool centered = false;
    for (int i = 0; i < 30; ++i)
        if (auto n = rule.onNodeWithTag(std::format("o{}", i)); n.exists() && near(n.bounds().x + 50, 150, 0.5f)) centered = true;
    CHECK(centered);
}

TEST(a_hair_short_of_an_item_counts_as_there) {
    LazyListState state;
    KompozTestRule rule([&] {
        LazyRow(Modifier().width(300).height(40), kompoz::state = state, horizontalArrangement = Arrangement::spacedBy(10),
                [] { items(20, [](int) { Box(Modifier().size(100, 40)); }); });
    });
    state.scrollBy(109.99999f);  // float error short of item 1: it is first
    rule.waitForIdle();
    CHECK(state.firstVisibleItemIndex() == 1 && state.firstVisibleItemScrollOffset() == 0);
    state.scrollBy(-0.000005f);  // and a hair back the other way stays there too
    rule.waitForIdle();
    CHECK(state.firstVisibleItemIndex() == 1 && state.firstVisibleItemScrollOffset() == 0);
    state.scrollBy(5);
    rule.waitForIdle();
    CHECK(state.firstVisibleItemIndex() == 1 && near(state.firstVisibleItemScrollOffset(), 5, 0.01f));
}

TEST(indication_shows_a_sources_ripple_on_another_node) {
    MutableInteractionSource source;
    KompozTestRule rule([&] {
        Box(Modifier().size(200, 100).clickable([] {}, {.interactionSource = source, .indication = false}).testTag("alan"), Alignment::Center,
            [=, &source] { Box(Modifier().size(48).clip(CircleShape).indication(source, ripple(true, 0, Color::hex(0xFF0000))).testTag("simge")); });
    });
    Rect area = rule.onNodeWithTag("alan").bounds(), icon = rule.onNodeWithTag("simge").bounds();
    std::vector<std::pair<Rect, float>> last;  // squares drawn (the ripple's circles, the state layer) and their alpha
    Color lastColor;
    auto frames = [&](int n) {  // frames drawn as an app draws them
        for (int k = 0; k < n; ++k) {
            rule.advanceFrame();
            testing::RecordingCanvas canvas;
            rule.host().draw(canvas);
            last.clear();
            for (size_t i = 0; i < canvas.rects.size(); ++i) last.push_back({canvas.rects[i], canvas.rectColors[i].alpha()}), lastColor = canvas.rectColors[i];
        }
    };
    rule.host().pointerDown({area.x + 10, area.y + 10});  // pressed on the area, away from the icon
    frames(3);
    CHECK(last.size() == 1);
    if (last.size() == 1) {  // on the icon (around its middle, its size), not the area
        Offset c = centerOf(last[0].first);
        CHECK(near(c.x, icon.x + 10, 30) && last[0].first.width < area.width && last[0].second > 0);
    }
    frames(20);  // spread and held: nothing moves
    CHECK(last.size() == 1 && !rule.host().hasPendingWork());
    float held = last.empty() ? 0 : last[0].second;
    rule.host().pointerUp({area.x + 10, area.y + 10});
    frames(1);
    CHECK(rule.host().hasPendingWork());  // fading: it asks for the frames
    frames(4);
    CHECK(last.size() == 1 && last[0].second < held);  // fading
    frames(20);
    CHECK(last.empty() && !rule.host().hasPendingWork());
    rule.host().pointerMove(centerOf(area));  // the mouse over the area: the icon shows the hover layer
    frames(2);
    CHECK(last.size() == 1 && near8(last[0].second, 0.08f) && near(last[0].first.width, icon.width));
    CHECK(near(lastColor.red(), 1) && near(lastColor.green(), 0) && near(lastColor.blue(), 0));  // in the indication's own color
}

// The red rects drawn now (where they land on the screen), left to right.
std::vector<Rect> redRects(KompozTestRule& rule, testing::RecordingCanvas* out = nullptr) {
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::vector<Rect> found;
    for (size_t i = 0; i < canvas.rects.size(); ++i)
        if (canvas.rectColors[i] == Color{1, 0, 0, 1}) found.push_back(canvas.rects[i]);
    std::sort(found.begin(), found.end(), [](const Rect& a, const Rect& b) { return a.x < b.x; });
    if (out) *out = std::move(canvas);
    return found;
}

TEST(basic_marquee_scrolls_what_doesnt_fit_and_its_copy_follows) {
    int clicks = 0;
    auto shown = mutableStateOf(false);  // composed later, at a known time
    KompozTestRule rule([&] {
        Column(Modifier().padding(10, 0), [=, &clicks] {
            if (shown.get())
                Box(Modifier().width(100).basicMarquee().testTag("kayan"), [=, &clicks] {
                    Box(Modifier().size(300, 20).background(Color{1, 0, 0, 1}).clickable([&] { ++clicks; }).testTag("içerik"));
                });
            Box(Modifier().padding(0, 20).size(50, 20).background(Color{0, 1, 0, 1}));  // drawn after it, below: not in its clip
        });
    });
    shown.set(true);
    rule.advanceFrame();
    auto drawsNext = [&] { return rule.host().frame(rule.host().frameTime() + 16'000'000); };  // a frame the screen gets
    Rect box = rule.onNodeWithTag("kayan").bounds();
    CHECK(box.x == 10 && box.width == 100 && box.height == 20);  // as wide as it may be, the content wider
    CHECK(rule.onNodeWithTag("içerik").bounds().width == 300);
    testing::RecordingCanvas canvas;
    auto red = redRects(rule, &canvas);
    CHECK(red.size() == 1 && red[0].x == 10 && canvas.translations.empty());  // waits first (1200 ms)
    CHECK(!canvas.clips.empty() && canvas.clips.back().x == 10 && canvas.clips.back().width == 100);  // clipped to its room
    rule.advanceTimeBy(1100);
    CHECK(redRects(rule)[0].x == 10);
    CHECK(!drawsNext());
    rule.advanceTimeBy(1100);  // about a second in, at 30 dp/s
    red = redRects(rule);
    CHECK(red.size() == 1 && near(red[0].x, 10 - 30, 3) && drawsNext());
    tap(rule, {20, 10});  // taps land where it is laid out
    CHECK(clicks == 1);
    // The copy, a third of the room (33.3 dp) behind, comes in once the end has crossed into view.
    rule.advanceTimeBy(7300);
    red = redRects(rule);
    CHECK(red.size() == 2);
    if (red.size() == 2) CHECK(near(red[1].x - red[0].x, 333.33f, 0.01f) && red[1].x < 110 && red[0].right() > 10);
    rule.advanceTimeBy(2200);  // past 300 dp: the content has left, only the copy is drawn
    red = redRects(rule);
    CHECK(red.size() == 1 && near(red[0].x, 10 - 315 + 333.33f, 3));
    // The pass ends where the copy began (the start again), then a pause with no frames.
    rule.advanceTimeBy(1300);
    red = redRects(rule, &canvas);
    CHECK(red.size() == 1 && red[0].x == 10 && canvas.translations.empty() && !rule.host().hasPendingWork() && rule.host().hasTimers());
    // Recorded and replayed: what comes after it isn't clipped with it.
    DisplayList list(rule.host().textMeasurer());
    list.begin({400, 800}, 0.5f);
    rule.host().draw(list);
    list.end();
    testing::RecordingCanvas replayed;
    list.replay(replayed);
    CHECK(std::count(replayed.rectColors.begin(), replayed.rectColors.end(), Color{0, 1, 0, 1}) == 1);
    // Three passes, then it stays.
    rule.advanceTimeBy(2 * (1200 + 11200) + 500);
    CHECK(redRects(rule)[0].x == 10 && !rule.host().hasPendingWork() && !rule.host().hasTimers());
}

TEST(a_marquee_out_of_view_leaves_only_its_timers) {
    // It scrolls as it is drawn (by the frame's time): out of view, only the timers of its
    // passes are left; in view, its pass asks for frames.
    ScrollState scroll;
    auto on = mutableStateOf(false);
    KompozTestRule rule([&] {
        Column(Modifier().height(200).verticalScroll(scroll), [=] {
            Box(Modifier().size(100, 300));
            Box(Modifier().width(100).basicMarquee({.iterations = on.get() ? MarqueeDefaults::Forever : 0, .initialDelayMillis = 0}),
                [=] { Box(Modifier().size(200, 20).background(Color{1, 0, 0, 1})); });
        });
    }, {400, 800});
    DisplayList list(rule.host().textMeasurer());
    auto frame = [&] {
        list.begin({400, 800}, 0.5f);
        rule.host().draw(list);
        return list.end();
    };
    on.set(true);
    rule.advanceTimeBy(100);  // a pass under way
    frame();
    CHECK(!rule.host().hasPendingWork() && rule.host().hasTimers());
    scroll.scrollTo(150);
    rule.advanceFrame();  // (not waiting for idle: that is the pass's end)
    frame();
    CHECK(rule.host().hasPendingWork());
    rule.advanceTimeBy(100);
    CHECK(frame());  // moved on
}

TEST(basic_marquee_leaves_alone_what_fits_and_starts_again_when_it_grows) {
    auto width = mutableStateOf(80.f);
    auto rtl = mutableStateOf(false);
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [&] {
            Box(Modifier().width(100).basicMarquee({.iterations = MarqueeDefaults::Forever, .spacing = 20, .velocity = 50}), [=] {
                Box(Modifier().size(width.get(), 20).background(Color{1, 0, 0, 1}));
            });
        });
    });
    rule.advanceTimeBy(5000);
    auto red = redRects(rule);
    CHECK(red.size() == 1 && red[0].x == 0 && !rule.host().hasPendingWork() && !rule.host().hasTimers());
    rtl.set(true);
    rule.waitForIdle();
    CHECK(redRects(rule)[0].x == 20);  // at the start: the right
    width.set(200);
    rule.waitForIdle(0);
    rule.advanceTimeBy(1200 + 1000);  // right to left: anchored at the right, moving right
    red = redRects(rule);
    CHECK(red.size() == 1 && near(red[0].x, -100 + 50, 3));
    rule.advanceTimeBy(2000);  // 150 dp in: the copy (20 dp gap) comes in from the left
    red = redRects(rule);
    CHECK(red.size() == 2);
    if (red.size() == 2) CHECK(near(red[1].x - red[0].x, 220, 0.01f) && red[1].x > 0 && red[0].right() > 0);
    rule.advanceTimeBy(2000);  // past 220: a pass is done, the pause, and it goes on forever
    CHECK(redRects(rule)[0].x == -100 && rule.host().hasTimers());
}

TEST(basic_marquee_measures_probes_without_writing) {
    // A width taken from the content's natural one probes it first, unlimited: that pass mustn't
    // tell the marquee its room, or every layout would change it twice (and never settle).
    KompozTestRule rule([&] {
        Box(Modifier().widthIn(0, 100).width(IntrinsicSize::Max), [=] {
            Box(Modifier().fillMaxWidth().basicMarquee({.iterations = 0}).testTag("kayan"), [=] {
                Box(Modifier().size(300, 20).background(Color{1, 0, 0, 1}));
            });
        });
    });
    CHECK(rule.onNodeWithTag("kayan").bounds().width == 100 && !rule.host().hasPendingWork());
}

TEST(basic_marquee_backwards_and_while_focused) {
    FocusRequester requester;
    auto shown = mutableStateOf(false);  // composed later: waiting for idle would run it to its end
    KompozTestRule rule([&] {
        Column([=, &requester] {
            if (shown.get())
                Box(Modifier().width(100).basicMarquee({.initialDelayMillis = 0, .spacing = 50, .velocity = -40}), [=] {
                    Box(Modifier().size(150, 20).background(Color{1, 0, 0, 1}));
                });
            Box(Modifier()
                    .width(100)
                    .basicMarquee({.animationMode = MarqueeAnimationMode::WhileFocused, .spacing = 10})
                    .focusRequester(requester)
                    .focusable(),
                [=] { Box(Modifier().size(150, 20).background(Color{0, 0, 1, 1}).testTag("mavi")); });
        });
    });
    auto blue = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        std::vector<float> xs;
        for (size_t i = 0; i < canvas.rects.size(); ++i)
            if (canvas.rectColors[i] == Color{0, 0, 1, 1}) xs.push_back(canvas.rects[i].x);
        return xs;
    };
    shown.set(true);
    rule.advanceFrame();
    rule.advanceTimeBy(1000);  // a negative velocity: no wait asked, moving right
    auto red = redRects(rule);
    CHECK(red.size() == 1 && near(red[0].x, 40, 3));
    rule.advanceTimeBy(1500);  // 100 dp: the copy's end comes in from the left once past the 50 dp gap
    red = redRects(rule);
    CHECK(red.size() == 2);
    if (red.size() == 2) CHECK(near(red[1].x - red[0].x, 200, 0.01f) && red[0].right() > 0);
    CHECK((blue() == std::vector<float>{0}));  // not focused: still
    requester.requestFocus();
    rule.advanceTimeBy(500);  // focused: at once (no wait), a few frames after the focus came
    auto xs = blue();
    CHECK(xs.size() == 1 && near(xs[0], -15, 3));
    rule.host().clearFocus();
    rule.advanceTimeBy(100);
    CHECK((blue() == std::vector<float>{0}));  // back at the start
}

TEST(translations_move_drawn_content_and_are_replayed) {
    auto by = mutableStateOf(10.f);
    KompozTestRule rule([&] {
        Box(Modifier().padding(20).drawWithContent([&](ContentDrawScope& d) {
            float x = by.get();
            d.translate(x, 5, [&](DrawScope& moved) {
                d.drawContent();  // the content moves too
                moved.drawRect(Color{0, 1, 0, 1}, {0, 0}, Size{4, 4});
            });
        }), [=] { Box(Modifier().size(30).background(Color{1, 0, 0, 1})); });
    });
    testing::RecordingCanvas canvas;
    auto red = redRects(rule, &canvas);
    CHECK(red.size() == 1 && red[0].x == 30 && red[0].y == 25);
    CHECK(canvas.rects.size() == 2 && canvas.rects[1].x == 30 && canvas.rects[1].y == 25);  // the scope's own drawing: moved once
    DisplayList list(rule.host().textMeasurer());
    auto frame = [&] {
        list.begin({400, 800}, 0.5f);
        rule.host().draw(list);
        return list.end();
    };
    frame();
    CHECK(!frame());
    testing::RecordingCanvas replayed;
    list.replay(replayed);
    CHECK(replayed.rects.size() == 2 && replayed.rects[0].x == 30 && replayed.translations.size() == 1 && replayed.translation.x == 0);
    by.set(50);
    rule.waitForIdle();
    auto d = frame();
    CHECK(d && d->x <= 30 && d->x >= 28 && d->right() >= 100 && d->right() <= 102);  // where it was and where it is
    testing::RecordingCanvas part;
    list.replay(part, Rect{300, 300, 10, 10});  // away from the box: nothing replayed
    CHECK(part.rects.empty());
}

TEST(letter_spacing_widens_text_and_where_its_carets_are) {
    std::optional<TextLayoutResult> result;
    auto value = mutableStateOf(std::string("xy"));
    KompozTestRule rule([&] {
        Column([=, &result] {
            Text("abc", Modifier().testTag("düz"), fontSize = 10, letterSpacing = 2);  // 3 × (5 + 2)
            Text(buildAnnotatedString([](AnnotatedString::Builder& b) {
                     b.append("a");
                     b.withStyle({.letterSpacing = 4}, [&] { b.append("b"); });
                     b.append("c");
                 }),
                 Modifier().testTag("parça"), fontSize = 10);  // 5 + 9 + 5
            ProvideTextStyle({.letterSpacing = 1}, [&] { Text("ab", Modifier().testTag("yerel"), fontSize = 10); });  // 2 × 6
            auto measurer = rememberTextMeasurer();
            result = measurer.measure("abcd", {.fontSize = 10, .letterSpacing = 3});
            TextField(value.get(), [value](std::string v) { value.set(std::move(v)); }, Modifier(),
                      textStyle = TextStyle{.fontSize = 10, .letterSpacing = 2});
        });
    });
    CHECK(rule.onNodeWithTag("düz").bounds().width == 21);
    CHECK(rule.onNodeWithTag("parça").bounds().width == 19);
    CHECK(rule.onNodeWithTag("yerel").bounds().width == 12);
    CHECK(result && result->size().width == 32 && result->getCursorRect(2).x == 16);
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    bool field = false;
    for (size_t i = 0; i < canvas.texts.size(); ++i)
        if (canvas.texts[i] == "xy" && canvas.fonts[i].letterSpacing == 2) field = true;
    CHECK(field);  // a field's text is spaced too
}

TEST(line_height_spaces_lines_but_not_above_the_first_or_below_the_last) {
    std::optional<TextLayoutResult> result, tightResult;
    KompozTestRule rule([&] {
        Column([=, &result, &tightResult] {
            Text("a\nb\nc", Modifier().testTag("üç"), fontSize = 10, lineHeight = 30);
            Text("tek", Modifier().testTag("tek"), fontSize = 10, lineHeight = 30);
            Text("d\ne", Modifier().testTag("sık"), fontSize = 10, lineHeight = 8);
            ProvideTextStyle({.fontSize = 10, .lineHeight = 20}, [&] { Text("f\ng", Modifier().testTag("yerel")); });
            auto measurer = rememberTextMeasurer();
            result = measurer.measure("a\nb\nc", {.fontSize = 10, .lineHeight = 30});
            tightResult = measurer.measure("d\ne", {.fontSize = 10, .lineHeight = 8});
        });
    });
    // Fake metrics at 10 sp: ascent 8, line 12.5 (descent and leading 4.5 below). 30 dp lines
    // gain 17.5: 64% above, 36% below; the first keeps its top, the last its bottom.
    auto baselines = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        std::map<std::string, float> at;
        for (size_t i = 0; i < canvas.texts.size(); ++i) at[canvas.texts[i]] = canvas.baselines[i].y;
        return at;
    };
    auto at = baselines();
    CHECK(near(at["a"], 8, 0.01f) && near(at["b"], 38, 0.01f) && near(at["c"], 68, 0.01f));  // baseline to baseline: 30
    CHECK(rule.onNodeWithTag("üç").bounds().height == 73);                                  // 18.8 + 30 + 23.7
    CHECK(rule.onNodeWithTag("tek").bounds().height == 13);                                 // one line: as it was
    float tight = rule.onNodeWithTag("sık").bounds().y;
    CHECK(near(at["d"] - tight, 8, 0.01f) && near(at["e"] - at["d"], 8, 0.01f) && rule.onNodeWithTag("sık").bounds().height == 21);
    CHECK(near(at["g"] - at["f"], 20, 0.01f));  // from ProvideTextStyle
    CHECK(result && near(result->getLineBaseline(1), 38, 0.01f) && result->size().height == 73);
    // Where one line ends and the next begins: the 17.5 gained, 36% below the first line (as
    // its descent and leading stand to its height); 4.5 lost, 64% from below it.
    CHECK(result && near(result->getLineBottom(0), 8 + 4.5f + 6.3f, 0.01f) && near(result->getLineTop(1), 18.8f, 0.01f));
    CHECK(tightResult && near(tightResult->getLineBottom(0), 8 + 4.5f - 2.88f, 0.01f));
    // Line heights are sp: they grow with the system font size.
    dynamic_cast<testing::FakeTextMeasurer&>(rule.host().textMeasurer()).scale = 2;
    rule.host().invalidate();
    rule.waitForIdle();
    at = baselines();
    CHECK(near(at["b"] - at["a"], 60, 0.01f));
}

TEST(line_height_style_aligns_and_trims_lines) {
    using LHS = LineHeightStyle;
    auto style = [](float lineHeight, LHS lines) { return TextStyle{.fontSize = 10, .lineHeight = lineHeight, .lineHeightStyle = lines}; };
    KompozTestRule rule([&] {
        Column([=] {
            Text("a\nb", Modifier().testTag("üst"), kompoz::style = style(30, {.alignment = LHS::Alignment::Top, .trim = LHS::Trim::None}));
            Text("c\nd", Modifier().testTag("orta"), kompoz::style = style(30, {.alignment = LHS::Alignment::Center, .trim = LHS::Trim::None}));
            Text("e\nf", Modifier().testTag("alt"), kompoz::style = style(30, {.alignment = LHS::Alignment::Bottom, .trim = LHS::Trim::None}));
            Text("g\nh", Modifier().testTag("ilk"), kompoz::style = style(30, {.alignment = LHS::Alignment::Center, .trim = LHS::Trim::FirstLineTop}));
            Text("i\nj", Modifier().testTag("son"), kompoz::style = style(30, {.alignment = LHS::Alignment::Center, .trim = LHS::Trim::LastLineBottom}));
            Text("k", Modifier().testTag("sabit"), kompoz::style = style(4, {.trim = LHS::Trim::None}));
            Text("l", Modifier().testTag("asgari"), kompoz::style = style(4, {.trim = LHS::Trim::None, .mode = LHS::Mode::Minimum}));
            ProvideTextStyle(style(30, {.alignment = LHS::Alignment::Bottom, .trim = LHS::Trim::None}), [&] { Text("m", Modifier().testTag("yerel")); });
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::map<std::string, float> at;
    for (size_t i = 0; i < canvas.texts.size(); ++i) at[canvas.texts[i]] = canvas.baselines[i].y;
    auto from = [&](const char* text, const char* tag) { return at[text] - rule.onNodeWithTag(tag).bounds().y; };
    // Fake metrics at 10 sp: ascent 8, line 12.5. A 30 dp line gains 17.5: none of it above
    // (Top), half (Center) or all (Bottom); untrimmed, every line is 30 tall.
    CHECK(near(from("a", "üst"), 8, 0.01f) && near(from("b", "üst"), 38, 0.01f) && rule.onNodeWithTag("üst").bounds().height == 60);
    CHECK(near(from("c", "orta"), 16.75f, 0.01f) && near(from("d", "orta"), 46.75f, 0.01f) && rule.onNodeWithTag("orta").bounds().height == 60);
    CHECK(near(from("e", "alt"), 25.5f, 0.01f) && near(from("f", "alt"), 55.5f, 0.01f) && rule.onNodeWithTag("alt").bounds().height == 60);
    // A trimmed first top or last bottom keeps the font's: 8.75 less (51.25, rounded up).
    CHECK(near(from("g", "ilk"), 8, 0.01f) && near(from("h", "ilk"), 38, 0.01f) && rule.onNodeWithTag("ilk").bounds().height == 52);
    CHECK(near(from("i", "son"), 16.75f, 0.01f) && near(from("j", "son"), 46.75f, 0.01f) && rule.onNodeWithTag("son").bounds().height == 52);
    // Shorter than the font: Fixed takes 8.5 off (64% from below, as the ascent stands),
    // Minimum doesn't shrink the line.
    CHECK(rule.onNodeWithTag("sabit").bounds().height == 4 && near(from("k", "sabit"), 4.94f, 0.01f));
    CHECK(rule.onNodeWithTag("asgari").bounds().height == 13 && near(from("l", "asgari"), 8, 0.01f));
    CHECK(near(from("m", "yerel"), 25.5f, 0.01f));  // from ProvideTextStyle
}

TEST(font_weights_match_the_nearest_file_as_css_does) {
    using W = FontWeight;
    std::vector<W> regularAndBold{W::Normal, W::Bold};
    CHECK(W::closest(regularAndBold, W::Medium) == 0 && W::closest(regularAndBold, W::SemiBold) == 1);
    CHECK(W::closest(regularAndBold, W::Light) == 0 && W::closest(regularAndBold, W::Black) == 1);  // none lighter / heavier
    std::vector<W> four{W::Light, W::Normal, W::Medium, W::Bold};
    CHECK(W::closest(four, W::Normal) == 1 && W::closest(four, W{450}) == 2);  // between 400 and 500: up to 500 first
    CHECK(W::closest(four, W{350}) == 0 && W::closest(four, W{550}) == 3);     // lighter go lighter, heavier heavier
    std::vector<W> ends{W::Thin, W::Black};
    CHECK(W::closest(ends, W::Normal) == 0 && W::closest(ends, W::Medium) == 0);  // after 400..500, lighter ones
    CHECK(W::closest({}, W::Normal) == -1);
    // Emboldened: a weight of 600 and up, 200 or more heavier than the file.
    CHECK(W::synthesizesBold(W::Bold, W::Normal) && W::synthesizesBold(W::Bold, W::Medium) && W::synthesizesBold(W::Black, W::Bold));
    CHECK(!W::synthesizesBold(W::SemiBold, W::Medium) && !W::synthesizesBold(W::Medium, W::Light) && !W::synthesizesBold(W::Bold, W::Bold));
    CHECK(W{600} == W::SemiBold && W::W500 == W::Medium && W::Bold > W::Medium && W{}.weight == 400);
    // Material 3's weights: titles and labels medium, the rest regular.
    Typography t;
    CHECK(t.titleMedium.weight == W::Medium && t.titleSmall.weight == W::Medium && t.labelLarge.weight == W::Medium &&
          t.labelSmall.weight == W::Medium);
    CHECK(t.titleLarge.weight == W::Normal && t.headlineMedium.weight == W::Normal && t.bodyLarge.weight == W::Normal &&
          t.displayLarge.weight == W::Normal);
    // A navigation bar's labels are labelMedium selected or not: the color tells them apart.
    KompozTestRule rule([&] {
        NavigationBar(Modifier(), [=] {
            NavigationBarItem(true, [] {}, Icons::Filled::Home, "Ana");
            NavigationBarItem(false, [] {}, Icons::Filled::Search, "Ara");
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    int labels = 0;
    for (size_t i = 0; i < canvas.texts.size(); ++i)
        if (canvas.texts[i] == "Ana" || canvas.texts[i] == "Ara")
            labels += canvas.fonts[i].weight == W::Medium && near(canvas.fonts[i].size, 12) && near(canvas.fonts[i].lineHeight, 16);
    CHECK(labels == 2);
}

TEST(material_type_styles_carry_line_heights_and_letter_spacing) {
    std::string notes = "a\nb";
    KompozTestRule rule([&] {
        MaterialTheme(lightColorScheme(), [&] {
            Column([=, &notes] {
                Text("bir", Modifier().testTag("gövde"));  // bodyLarge: 16 sp, 24 sp lines, 0.5 sp apart
                Text("iki\nsatır", Modifier().testTag("iki"));
                Text("başlık", Modifier().testTag("başlık"), style = typography().headlineSmall);  // 32 sp lines
                Text("etiket", Modifier().testTag("etiket"), style = typography().labelSmall);      // 11 sp in 16
                BasicTextField(notes, [&](std::string s) { notes = std::move(s); }, Modifier().width(200).testTag("alan"),
                               minLines = 3);
            });
        });
    });
    // Each line centered in its 24 (fake metrics at 16 sp: ascent 12.8, line 20), nothing trimmed.
    CHECK(rule.onNodeWithTag("gövde").bounds().height == 24 && rule.onNodeWithTag("iki").bounds().height == 48);
    CHECK(rule.onNodeWithTag("başlık").bounds().height == 32 && rule.onNodeWithTag("etiket").bounds().height == 16);
    CHECK(rule.onNodeWithTag("gövde").bounds().width == 26);  // 3 letters of 8 and 0.5 after each
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::map<std::string, float> at;
    for (size_t i = 0; i < canvas.texts.size(); ++i) at[canvas.texts[i]] = canvas.baselines[i].y;
    float top = rule.onNodeWithTag("gövde").bounds().y;
    CHECK(near(at["bir"] - top, 14.8f, 0.01f));
    // A field's lines are the style's too, the glyphs in their middle: 3 lines of 24.
    Rect field = rule.onNodeWithTag("alan").bounds();
    CHECK(field.height == 72);
    CHECK(near(at["a"] - field.y, 4 + 12.8f, 0.01f) && near(at["b"] - at["a"], 24, 0.01f));
}

// Where each drawn text starts (x), by its text.
std::map<std::string, float> textXs(KompozTestRule& rule) {
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::map<std::string, float> at;
    for (size_t i = 0; i < canvas.texts.size(); ++i) at[canvas.texts[i]] = canvas.baselines[i].x;
    return at;
}

TEST(justified_lines_stretch_at_their_spaces) {
    std::optional<TextLayoutResult> result;
    KompozTestRule rule([&] {
        Column([=, &result] {
            // 5 dp a letter: "aa bb cc" (40) fills the first line, 2 dp short of 42.
            Text("aa bb cc dd ee", Modifier().width(42).testTag("sol"), fontSize = 10, textAlign = TextAlign::Justify);
            Text("אא בב גג דד הה", Modifier().width(42),
                 fontSize = 10, textAlign = TextAlign::Justify);
            Text("ff וו gg hh ii", Modifier().width(42), fontSize = 10, textAlign = TextAlign::Justify);  // mixed: as it is
            Text("jj kk ll mm", Modifier().width(42), fontSize = 10, textAlign = TextAlign::Justify, softWrap = false);
            Text("qq ww  ee rr", Modifier().width(42), fontSize = 10, textAlign = TextAlign::Justify);  // ends in a space: it hangs
            auto measurer = rememberTextMeasurer();
            result = measurer.measure("aa bb cc dd ee", {.fontSize = 10, .textAlign = TextAlign::Justify}, 42);
        });
    });
    auto at = textXs(rule);
    CHECK(at.count("aa ") && at["aa "] == 0 && at["bb "] == 16 && at["cc"] == 32);  // a dp more in each gap
    CHECK(at.count("dd ee") && at["dd ee"] == 0);  // the paragraph's last line: at the start
    CHECK(rule.onNodeWithTag("sol").bounds().width == 42);
    // Right to left: from the right edge, the last line at the right.
    CHECK(at["אא "] == 27 && at["בב "] == 11 && at["גג"] == 0 && at["דד הה"] == 17);
    CHECK(at.count("ff וו gg") && at["ff וו gg"] == 0);
    CHECK(at.count("jj kk ll mm") && at["jj kk ll mm"] == 0);  // not wrapped: nothing to justify
    CHECK(at.count("ww ") && at["ww "] == 27);                // the gap between the words only
    CHECK(result && result->getCursorRect(3).x == 16 && result->getCursorRect(8).x == 42);  // carets follow the words
}

TEST(text_indent_moves_first_and_other_lines_in) {
    std::optional<TextLayoutResult> measured;
    KompozTestRule rule([&] {
        Column([=, &measured] {
            // 40 dp of text wraps once 10 dp in: its paragraph is the whole 42 wide, as it would be unwrapped.
            measured = rememberTextMeasurer().measure("aa bb cc", {.fontSize = 10, .textAlign = TextAlign::End, .textIndent = {10, 0}}, 42);
            Text("aa bb cc dd", Modifier().width(42), fontSize = 10, style = TextStyle{.textIndent = {10, 5}});  // the first line has 32 dp
            Text("pp rr ss tt", Modifier().width(42), fontSize = 10, style = TextStyle{.textIndent = {10, 0}});  // "pp rr ss" (40) only fits later lines
            Text("ee\nff", Modifier(), fontSize = 10, style = TextStyle{.textIndent = {6, 0}});                 // every paragraph's first line
            Text("אא בב", Modifier().width(42), fontSize = 10, style = TextStyle{.textIndent = {10, 0}});
            Text("gg", Modifier().testTag("geniş"), fontSize = 10, style = TextStyle{.textIndent = {10, 0}});  // as wide as its indent and text
            Text("hhhhhhhhhh", Modifier().width(42), fontSize = 10, overflow = TextOverflow::Ellipsis, softWrap = false, style = TextStyle{.textIndent = {10, 0}});  // cut where the indented line ends
        });
    });
    auto at = textXs(rule);
    CHECK(at.count("aa bb") && at["aa bb"] == 10 && at["cc dd"] == 5);
    CHECK(at.count("pp rr") && at["pp rr"] == 10 && at["ss tt"] == 0);
    CHECK(at["ee"] == 6 && at["ff"] == 6);
    CHECK(at.count("אא בב") && at["אא בב"] == 42 - 10 - 25);  // from the right
    CHECK(rule.onNodeWithTag("geniş").bounds().width == 20);
    CHECK(at.count("hhhhh…") && at["hhhhh…"] == 10);
    CHECK(measured && measured->lineCount() == 2 && measured->size().width == 42);
    dynamic_cast<testing::FakeTextMeasurer&>(rule.host().textMeasurer()).scale = 2;  // sp: twice as far in
    rule.host().invalidate();
    rule.waitForIdle();
    CHECK(textXs(rule)["gg"] == 20);
}

TEST(text_shadows_go_under_and_brushes_spread_over_the_text) {
    Shadow soft{Color{0, 0, 0, 0.5f}, {2, 3}, 4};
    Brush redToBlue = Brush::horizontalGradient({Color{1, 0, 0, 1}, Color{0, 0, 1, 1}});
    KompozTestRule rule([&] {
        Column([=, &redToBlue, &soft] {
            Text("gölge", Modifier(), fontSize = 10, style = TextStyle{.shadow = soft});
            Text("degrade", Modifier().testTag("degrade"), fontSize = 10, textDecoration = TextDecoration::Underline, style = TextStyle{.brush = redToBlue});
            Text(buildAnnotatedString([&](AnnotatedString::Builder& b) {
                     b.append("düz ");
                     b.withStyle({.shadow = Shadow{Color{1, 0, 0, 1}, {1, 1}, 0}}, [&] { b.append("kırmızı"); });
                     b.withStyle({.color = Color{0, 1, 0, 1}}, [&] { b.append(" yeşil"); });
                     b.withStyle({.brush = Brush::verticalGradient({Color{0, 1, 0, 1}, Color{0, 0, 0, 1}})}, [&] { b.append(" fırça"); });
                 }),
                 Modifier(), fontSize = 10, style = TextStyle{.brush = redToBlue});
            TextLayoutResult brushed = rememberTextMeasurer().measure("boya", {.fontSize = 10, .brush = redToBlue});
            Canvas(Modifier().size(40, 20), [brushed](DrawScope& d) { d.drawText(brushed, Color{0, 1, 0, 1}); });  // a color given wins
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    // The shadow: moved, its color and blur, drawn before its text.
    CHECK(!canvas.shadowTexts.empty() && canvas.shadowTexts[0] == "gölge" && canvas.shadowColors[0] == soft.color);
    CHECK(!canvas.shadowBlurs.empty() && canvas.shadowBlurs[0] == 4 && canvas.shadowBaselines[0].x == 2 && canvas.shadowBaselines[0].y == 8 + 3);
    CHECK(canvas.textOrder.rfind("st", 0) == 0);
    // The brush spreads over the text's bounds: its middle is half red, half blue.
    Rect bounds = rule.onNodeWithTag("degrade").bounds();
    CHECK(!canvas.brushAreas.empty() && canvas.brushAreas[0].x == bounds.x && canvas.brushAreas[0].y == bounds.y &&
          canvas.brushAreas[0].width == bounds.width);
    auto colorOf = [&](const std::string& text) {
        for (size_t i = 0; i < canvas.texts.size(); ++i)
            if (canvas.texts[i] == text) return canvas.colors[i];
        return Color{};
    };
    Color mid = colorOf("degrade");
    CHECK(near(mid.red(), 0.5f, 0.01f) && near(mid.blue(), 0.5f, 0.01f));
    // Spans: a shadow of their own; a color or brush of their own goes over the text's brush,
    // which spreads over the whole text for each of its pieces.
    CHECK(canvas.shadowTexts.size() == 2 && canvas.shadowTexts[1] == "kırmızı" && canvas.shadowColors[1] == (Color{1, 0, 0, 1}));
    CHECK(colorOf(" yeşil") == (Color{0, 1, 0, 1}) && canvas.brushAreas.size() == 4);  // "degrade", "düz ", "kırmızı", " fırça"
    if (canvas.brushAreas.size() == 4) CHECK(canvas.brushAreas[1].x == canvas.brushAreas[2].x && canvas.brushAreas[1].width == canvas.brushAreas[2].width);
    CHECK(colorOf("boya") == (Color{0, 1, 0, 1}));
    Color own = colorOf(" fırça");
    CHECK(near(own.green(), 0.5f, 0.01f) && own.red() == 0 && own.blue() == 0);
    // Recorded and replayed as they were.
    DisplayList list(rule.host().textMeasurer());
    list.begin({400, 800}, 0.5f);
    rule.host().draw(list);
    list.end();
    testing::RecordingCanvas replayed;
    list.replay(replayed);
    CHECK(replayed.shadowTexts == canvas.shadowTexts && replayed.shadowBlurs == canvas.shadowBlurs && replayed.brushAreas.size() == 4 &&
          replayed.textOrder == canvas.textOrder);
}

// What a path effect makes of a path drawn with `stroke` at a unit a pixel (the path itself if it
// leaves it as it is).
Path effected(const PathEffect& effect, const Path& path, PathStroke stroke = {.width = 1}) {
    Path out;
    return effect.filterPath(out, path, stroke) ? out : path;
}

// A path's commands as text: "M0,0 L10,0 Q… C… Z".
std::string pathText(const Path& path) {
    std::string out;
    auto num = [](float v) { return std::format("{:g}", std::round(v * 100) / 100); };
    for (const PathCommand& c : path.commands()) {
        if (!out.empty()) out += ' ';
        switch (c.verb) {
        case PathCommand::Verb::Move: out += "M" + num(c.x) + "," + num(c.y); break;
        case PathCommand::Verb::Line: out += "L" + num(c.x) + "," + num(c.y); break;
        case PathCommand::Verb::Quad: out += "Q" + num(c.x) + "," + num(c.y); break;
        case PathCommand::Verb::Conic: out += "K" + num(c.x) + "," + num(c.y); break;
        case PathCommand::Verb::Cubic: out += "C" + num(c.x) + "," + num(c.y); break;
        case PathCommand::Verb::Close: out += "Z"; break;
        }
    }
    return out;
}

// Compose's Canvas (Android's): over a DrawScope (drawIntoCanvas), its coordinates from the
// scope's top left; a stack of saves, transforms (each before what is there), clips and layers;
// draws in a Paint as Android draws them; what it leaves saved held for the scope's later
// draws, restored where a block ends and where the scope does.
TEST(canvases_draw_as_composes) {
    Color red{1, 0, 0, 1}, blue{0, 0, 1, 1};
    auto at = [](Offset a, Offset b) { return std::abs(a.x - b.x) < 1e-3f && std::abs(a.y - b.y) < 1e-3f; };
    Paint fill{.color = red};
    Paint half = fill;
    half.setAlpha(0.5f);
    Paint outline{.color = blue, .style = PaintingStyle::Stroke, .strokeWidth = 3, .strokeCap = StrokeCap::Round,
                  .strokeJoin = StrokeJoin::Bevel, .strokeMiterLimit = 7};
    Paint shaded{.shader = LinearGradientShader({0, 0}, {100, 0}, {red, blue})};
    ImageBitmap img = ImageBitmap::fromPixels(4, 2, std::vector<uint8_t>(32, 255));
    graphics::Canvas* seen = nullptr;
    KompozTestRule rule([&] {
        Canvas(Modifier().padding(20, 10, 0, 0).size(200), [&](DrawScope& d) {
            d.drawIntoCanvas([&](graphics::Canvas& c) {
                seen = &c;
                c.drawRect({1, 2, 10, 10}, fill);                  // r0: from the canvas's origin
                c.drawRect(30, 30, 10, 20, half);                  // r1: sorted; the paint's alpha
                c.drawRect({40, 0, 20, 10}, shaded);               // r2: a shader in the canvas's coordinates
                c.drawRect({0, 40, 10, 10}, outline);              // p0: stroked as the paint says
                c.drawLine({0, 60}, {30, 60}, outline);            // p1: a line, round capped
                c.drawLine({0, 70}, {30, 70}, Paint{.color = red, .strokeWidth = 2, .strokeCap = StrokeCap::Square});  // a line (filled paint: stroked)
                c.drawRoundRect(0, 80, 20, 100, 4, 6, fill);       // p2: elliptical corners
                c.drawOval(0, 100, 30, 110, fill);                 // p3
                c.drawCircle({50, 50}, 5, fill);                   // r3: a circle
                c.drawArc({0, 120, 20, 20}, 0, 90, true, fill);    // p4: a pie slice
                c.drawArcRad({0, 120, 20, 20}, std::numbers::pi_v<float> / 2, std::numbers::pi_v<float> / 2, false, outline);  // an arc (the backend's)
                c.drawPath([] { Path p; p.addRect({100, 0, 10, 10}); return p; }(), fill);  // p5
                c.drawImage(img, {60, 60}, Paint{.color = red.copy(0.25f), .filterQuality = FilterQuality::None});
                c.drawImageRect(img, {1, 0}, {2, 2}, {70, 70}, {8, 4}, Paint{});
                c.drawImageRect(img, Paint{});
                c.drawPoints(PointMode::Points, {{150, 150}, {160, 150}}, Paint{.color = red, .strokeWidth = 2});  // p6
                c.drawRawPoints(PointMode::Points, {150, 160, 170, 160, 999}, Paint{.color = red, .strokeWidth = 2});  // p7 (an odd last left out)
                c.enableZ();
                c.disableZ();
            });
        });
    });
    testing::RecordingCanvas r;
    rule.host().draw(r);
    CHECK(seen != nullptr);
    CHECK(r.rects.size() == 4 && r.paths.size() == 8 && r.lines.size() == 1 && r.images.size() == 3 && r.arcs.size() == 1);
    if (r.rects.size() != 4 || r.paths.size() != 8 || r.images.size() != 3 || r.arcs.size() != 1) return;
    CHECK(sameRect(r.rects[0], {21, 12, 10, 10}) && r.rectColors[0] == red);
    CHECK(sameRect(r.rects[1], {30, 30, 20, 10}) && near(r.rectColors[1].alpha(), 0.5f));
    CHECK(r.gradients == 1 && near(r.rectColors[2].red(), 0.5f, 0.02f) && near(r.rectColors[2].blue(), 0.5f, 0.02f));  // at canvas x 50: halfway
    CHECK(r.pathStrokes[0] == 3 && r.pathStrokeStyles[0].join == StrokeJoin::Bevel && r.pathStrokeStyles[0].miter == 7);
    CHECK(r.pathStrokeStyles[1].cap == StrokeCap::Round && r.pathStrokes[1] == 3);
    CHECK(near(r.lines[0].first.y, 80) && near(r.lines[0].first.x, 20));
    CHECK(pathText(r.pathShapes[2]).find('K') != std::string::npos && sameRect(r.paths[2], {20, 90, 20, 20}));
    CHECK(sameRect(r.paths[3], {20, 110, 30, 10}));
    CHECK(sameRect(r.rects[3], {65, 55, 10, 10}) && near(r.rectRadii[3], 5));
    CHECK(pathText(r.pathShapes[4]) == "M10,130 L20,130 K10,140 Z");  // (from the origin it is drawn at)
    CHECK(near(r.arcs[0].start, 90) && near(r.arcs[0].sweep, 90) && near(r.arcs[0].strokeWidth, 3));
    CHECK(sameRect(r.paths[5], {120, 10, 10, 10}));
    CHECK(sameRect(r.imageDestinations[0], {80, 70, 4, 2}) && r.imageQualities[0] == FilterQuality::None && near(r.imageAlphas[0], 0.25f));
    CHECK(sameRect(r.imageSources[1], {1, 0, 2, 2}) && sameRect(r.imageDestinations[1], {90, 80, 8, 4}));
    CHECK(sameRect(r.imageDestinations[2], {20, 10, 4, 2}) && r.imageQualities[2] == DefaultFilterQuality);
    CHECK(near(r.paths[6].width, 12, 1e-3f) && near(r.paths[7].width, 22, 1e-3f) && near(r.paths[7].height, 2, 1e-3f));
    // The stack: saves, transforms before what is there, clips (sorted), layers, restores.
    KompozTestRule stacked([&] {
        Canvas(Modifier().padding(20, 10, 0, 0).size(200), [&](DrawScope& d) {
            d.drawIntoCanvas([&](graphics::Canvas& c) {
                c.translate(1, 1);  // (not saved)
                c.restore();        // nothing saved: nothing
                c.save();
                c.translate(10, 0);
                c.rotate(90);
                c.clipRect(40, 40, 20, 20, ClipOp::Difference);
                c.drawRect({0, 0, 1, 1}, fill);
                c.restore();
                c.saveLayer({50, 50, -20, -10}, Paint{.color = red.copy(0.5f), .blendMode = BlendMode::Multiply,
                                                      .colorFilter = ColorFilter::tint(blue)});
                c.clipPath([] { Path p; p.addOval({0, 0, 10, 10}); return p; }());
                c.restore();
                c.withSave([&] { c.skew(0.5f, 0); });
                c.withSaveLayer({0, 0, 10, 10}, Paint{}, [] {});
                c.scale(2, 3, 5, 5);  // (not restored: held until the scope ends)
            });
            d.drawRect(red, {}, Size{1, 1});
        });
    });
    testing::RecordingCanvas s;
    stacked.host().draw(s);
    std::string inside = s.stack;
    CHECK(inside.find("TTTCcttF") != std::string::npos);  // the first translate kept by both restores
    CHECK(inside.find("FBLCclbf") != std::string::npos);
    CHECK(inside.find("TtLl") != std::string::npos);
    CHECK(inside.find("TTTtttt") != std::string::npos);  // the pivoted scale's three and the first, popped as the scope ends
    CHECK(s.transforms.size() == 7 && s.layerBounds.size() == 2 && s.clipShapes.size() == 2);
    if (s.transforms.size() != 7 || s.layerBounds.size() != 2 || s.clipShapes.size() != 2) return;
    s.transforms.erase(s.transforms.begin());  // (the first: not saved)
    // In the context's coordinates: what a canvas point goes to, the origin (20, 10) taken in and out.
    CHECK(at(s.transforms[0].map(Offset{25, 15}), {35, 15}));  // translate
    CHECK(at(s.transforms[1].map(Offset{30, 10}), {20, 20}));  // a quarter turn clockwise about the origin
    CHECK(sameRect(s.clipShapes[0].bounds, {40, 30, 20, 20}) && s.clipShapes[0].op == ClipOp::Difference);  // (sorted)
    CHECK(sameRect(s.layerBounds[0], {50, 50, 20, 10}) && near(s.layerAlphas[0], 0.5f));
    CHECK(sameRect(s.clipShapes[1].bounds, {20, 10, 10, 10}));
    CHECK(at(s.transforms[2].map(Offset{20, 30}), {30, 30}));  // skew: x + 0.5 y
    CHECK(at(s.transforms[3].map(Offset{25, 15}), {30, 20}) && at(s.transforms[4].map(Offset{21, 11}), {22, 13}));  // scale about (5, 5)
    // concat: the matrix's z row and column left out (Android's 3x3); a skewRad of degrees(radians).
    {
        testing::RecordingCanvas z;
        graphics::Canvas c(z);
        Matrix m;
        m.rotateX(30);
        m.translate(4, 5);
        c.concat(m);
        c.skewRad(0.01f, 0);
        CHECK(z.transforms.size() == 2);
        if (z.transforms.size() == 2) {
            const Matrix& got = z.transforms[0];
            CHECK(got(2, 0) == 0 && got(2, 1) == 0 && got(0, 2) == 0 && got(1, 2) == 0 && got(2, 2) == 1 && got(3, 2) == 0);
            CHECK(near(got(0, 0), m(0, 0), 1e-6f) && near(got(1, 1), m(1, 1), 1e-6f) && near(got(3, 1), m(3, 1), 1e-6f));
            CHECK(near(z.transforms[1](1, 0), 0.01f * 180 / std::numbers::pi_v<float>, 1e-4f));
        }
        c.save();
        c.clipRect({0, 0, 5, 5});
    }  // (gone: what it left restored)
    // A block of the scope restores what the canvas left inside it, before its own; the scope's
    // inset keeps its density.
    Density insetDensity;
    KompozTestRule blocks([&] {
        Canvas(Modifier().size(100), [&](DrawScope& d) {
            d.translate(5, 0, [&](DrawScope& in) { in.drawIntoCanvas([](graphics::Canvas& c) { c.translate(1, 0); }); });
            d.clipRect({}, Size{-10, -10}, [&](DrawScope& in) { in.drawIntoCanvas([](graphics::Canvas& c) { c.save(); c.rotate(5); }); });
            d.inset(10, [&](DrawScope& in) { insetDensity = in.density(); });
        });
    });
    blocks.host().setDensity({2, 1});
    blocks.waitForIdle();
    testing::RecordingCanvas b;
    blocks.host().draw(b);
    CHECK(b.stack.find("MTtmCTtc") != std::string::npos && insetDensity == (Density{2, 1}));
    CHECK(b.clips.size() == 1 && sameRect(b.clips.back(), {-10, -10, 10, 10}));  // sorted
    // A scope over a canvas: from its origin, drawIntoCanvas giving that canvas, what its draws
    // leave on it left there.
    testing::RecordingCanvas o;
    {
        graphics::Canvas c(o, {100, 50});
        DrawScope over(c, {20, 20});
        over.drawRect(red);
        graphics::Canvas* inner = nullptr;
        over.drawIntoCanvas([&](graphics::Canvas& k) { inner = &k; });
        CHECK(inner == &c && o.rects.size() == 1 && sameRect(o.rects[0], {100, 50, 20, 20}));
        c.drawRect({0, 0, 5, 5}, half);
        CHECK(o.rects.size() == 2 && sameRect(o.rects[1], {100, 50, 5, 5}));
    }
    // Fills with a path effect: rounded where it rounds, never dashed (Skia dashes only strokes).
    testing::RecordingCanvas e;
    {
        graphics::Canvas c(e);
        c.drawRect({0, 0, 20, 20}, Paint{.pathEffect = PathEffect::cornerPathEffect(4)});
        c.drawRect({0, 0, 20, 20}, Paint{.pathEffect = PathEffect::dashPathEffect({2, 2})});
        c.drawRect({0, 0, 20, 20}, Paint{.style = PaintingStyle::Stroke, .strokeWidth = 1, .pathEffect = PathEffect::dashPathEffect({2, 2})});
    }
    CHECK(e.pathShapes.size() == 3 && e.rects.empty());
    if (e.pathShapes.size() == 3) {
        CHECK(pathText(e.pathShapes[0]).find('Q') != std::string::npos);
        CHECK(pathText(e.pathShapes[1]) == "M0,0 L20,0 L20,20 L0,20 Z" && e.pathStrokes[1] == 0);
        CHECK(e.pathShapes[2].commands().size() > 10);
    }
    // A paint's alpha is its color's; equal by value.
    Paint p;
    p.setAlpha(2);
    CHECK(p.alpha() == 1 && p.color == colors::Black && p.isAntiAlias && p.filterQuality == DefaultFilterQuality && p.strokeMiterLimit == 4);
    p.setAlpha(-1);
    CHECK(p.alpha() == 0 && !(p == Paint{}) && Paint{} == Paint{});
    // DrawScope's shapes are sorted too, as Skia sorts them.
    KompozTestRule back([&] { Canvas(Modifier().size(100), [&](DrawScope& d) { d.drawRect(red, {30, 30}, Size{-10, -20}); }); });
    testing::RecordingCanvas k;
    back.host().draw(k);
    CHECK(k.rects.size() == 1 && sameRect(k.rects.back(), {20, 10, 10, 20}));
}

// Every draw scope over a node has the screen's density and the node's layout direction, as
// Compose's: drawBehind, drawWithContent, Canvas, drawWithCache's (built again when either
// changes), a recording's, a custom painter's.
TEST(draw_scopes_know_the_density_and_direction) {
    struct Seen {
        Density density;
        LayoutDirection direction = LayoutDirection::Ltr;
    };
    Seen behind, content, canvas, cached, cacheBuilt, recorded, painted;
    int builds = 0;
    // (Made once, outside the composition: its element, and its cache, kept when it recomposes.)
    Modifier cachedModifier = Modifier().size(10).drawWithCache([&](CacheDrawScope& c) {
        ++builds;
        cacheBuilt = {c.density(), c.layoutDirection()};
        return c.onDrawBehind([&](DrawScope& d) { cached = {d.density(), d.layoutDirection()}; });
    });
    Painter own = Painter::custom([&](DrawScope& d) { painted = {d.density(), d.layoutDirection()}; }, Size{10, 10});
    auto rtl = mutableStateOf(true);
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [&] {
            auto layer = rememberGraphicsLayer();
            Column([=, &behind, &cachedModifier, &canvas, &content, &own, &recorded] {
                Box(Modifier().size(10).drawBehind([&](DrawScope& d) { behind = {d.density(), d.layoutDirection()}; }));
                Box(Modifier().size(10).drawWithContent([&, layer](ContentDrawScope& d) {
                    content = {d.density(), d.layoutDirection()};
                    d.record(layer, [&](DrawScope& r) { recorded = {r.density(), r.layoutDirection()}; });
                }));
                Canvas(Modifier().size(10), [&](DrawScope& d) { canvas = {d.density(), d.layoutDirection()}; });
                Box(cachedModifier);
                Image(own, "", Modifier().size(10));
            });
        });
    });
    rule.host().setDensity({2.5f, 1.25f});
    rule.waitForIdle();
    testing::RecordingCanvas r;
    rule.host().draw(r);
    Density want{2.5f, 1.25f};
    for (const Seen* s : {&behind, &content, &canvas, &cached, &cacheBuilt, &recorded, &painted})
        CHECK(s->density == want && s->direction == LayoutDirection::Rtl);
    int before = builds;
    rule.host().draw(r);
    CHECK(builds == before);  // the same: kept
    rtl.set(false);
    rule.waitForIdle();
    rule.host().draw(r);
    CHECK(builds == before + 1 && cacheBuilt.direction == LayoutDirection::Ltr && painted.direction == LayoutDirection::Ltr);
    rule.host().setDensity({3, 1});
    rule.waitForIdle();
    rule.host().draw(r);
    CHECK(builds == before + 2 && cacheBuilt.density == (Density{3, 1}));
}

// Compose's Vertices: triangles in each mode, from indices or as they come (a triangle with an
// index out of range left out), texture coordinates and colors that don't match left out, the
// arrays' form; drawn by a Canvas as Skia draws them (its origin, the paint's shader or opaque
// color, its alpha, filter and blend mode), recorded and replayed by a display list, equal by value.
// A paint not anti-aliased (isAntiAlias false): its draws inside pushAntiAlias(false), every
// kind of them; the display list records it and replays it; a DrawScope's draws stay anti-aliased.
TEST(paints_turn_anti_aliasing_off) {
    Paint sharp{.color = Color{1, 0, 0, 1}, .isAntiAlias = false};
    testing::RecordingCanvas r;
    {
        graphics::Canvas c(r);
        c.drawRect({0, 0, 10, 10}, sharp);
        c.drawLine({0, 0}, {10, 10}, sharp);
        c.drawRoundRect(0, 0, 10, 10, 2, 3, sharp);
        c.drawOval({0, 0, 10, 5}, sharp);
        c.drawCircle({5, 5}, 5, sharp);
        c.drawArc({0, 0, 10, 10}, 0, 90, true, sharp);
        c.drawPath([] { Path p; p.addRect({0, 0, 5, 5}); return p; }(), sharp);
        c.drawImage(ImageBitmap(2, 2), {0, 0}, sharp);
        c.drawPoints(PointMode::Points, {{1, 1}}, sharp);
        c.drawRect({0, 0, 10, 10}, Paint{});  // anti-aliased: nothing pushed
    }
    CHECK(r.stack == "AaAaAaAaAaAaAaAaAa");
    CHECK(r.pathAntiAliased.size() >= 5 && !r.pathAntiAliased[0] && r.antiAliasStack.empty());
    testing::FakeTextMeasurer measurer;
    DisplayList list(measurer);
    list.begin({100, 100}, 1);
    {
        graphics::Canvas c(list);
        c.drawPath([] { Path p; p.addRect({0, 0, 5, 5}); return p; }(), sharp);
    }
    list.end();
    testing::RecordingCanvas replayed;
    list.replay(replayed);
    CHECK(replayed.stack == "Aa" && replayed.pathAntiAliased.size() == 1 && !replayed.pathAntiAliased[0]);
    KompozTestRule rule([&] { Canvas(Modifier().size(10), [](DrawScope& d) { d.drawPath([] { Path p; p.addRect({0, 0, 5, 5}); return p; }(), colors::Black); }); });
    testing::RecordingCanvas scope;
    rule.host().draw(scope);
    CHECK(scope.stack.find('A') == std::string::npos && scope.pathAntiAliased.size() == 1 && scope.pathAntiAliased[0]);
}

TEST(vertices_are_composes) {
    Color red{1, 0, 0, 1}, blue{0, 0, 1, 1};
    std::vector<Offset> five{{0, 0}, {10, 0}, {10, 10}, {0, 10}, {5, 15}};
    using T = std::vector<std::array<int, 3>>;
    CHECK(Vertices(VertexMode::Triangles, five, {}, {}).triangles() == (T{{0, 1, 2}}));
    CHECK(Vertices(VertexMode::TriangleStrip, five, {}, {}).triangles() == (T{{0, 1, 2}, {1, 2, 3}, {2, 3, 4}}));
    CHECK(Vertices(VertexMode::TriangleFan, five, {}, {}).triangles() == (T{{0, 1, 2}, {0, 2, 3}, {0, 3, 4}}));
    CHECK(Vertices(VertexMode::Triangles, five, {}, {}, {0, 2, 3, 0, 9, 1, 4, 3, 2}).triangles() == (T{{0, 2, 3}, {4, 3, 2}}));  // (9: out of range)
    CHECK(Vertices(VertexMode::TriangleFan, five, {}, {}, {4, 0, 1, -1}).triangles() == (T{{4, 0, 1}}));
    Vertices odd(VertexMode::Triangles, five, {{0, 0}}, {red, red, red, red, red});
    CHECK(odd.textureCoordinates().empty() && odd.colors().size() == 5);  // texture coordinates that don't match: left out
    CHECK(Vertices(VertexMode::Triangles, five, five, {red}).colors().empty());
    CHECK(sameRect(odd.bounds(), {0, 0, 10, 15}));
    Vertices raw(VertexMode::TriangleStrip, std::vector<float>{0, 0, 10, 0, 0, 10, 99}, std::vector<float>{0, 0, 1, 0, 0, 1, 7},
                 std::vector<uint32_t>{0x80FF0000, 0xFF0000FF, 0xFFFFFFFF}, std::vector<int16_t>{2, 1, 0});
    CHECK(raw.positions().size() == 3 && raw.positions()[2] == (Offset{0, 10}) && raw.indices() == (std::vector<int>{2, 1, 0}));
    CHECK(raw.textureCoordinates().size() == 3 && raw.textureCoordinates()[1] == (Offset{1, 0}));  // (an odd float left out of each)
    CHECK(Vertices(VertexMode::Triangles, std::vector<float>{0, 0, 10, 0, 0, 10}, std::vector<float>{0, 0}, std::vector<uint32_t>{}).textureCoordinates().empty());
    CHECK(raw.colors().size() == 3 && near(raw.colors()[0].alpha(), 128 / 255.f, 1e-6f) && raw.colors()[0].red() == 1 && raw.colors()[1] == blue);
    CHECK(raw.triangles() == (T{{2, 1, 0}}));
    CHECK(Vertices(VertexMode::Triangles, five, {}, {}) == Vertices(VertexMode::Triangles, five, {}, {}) &&
          !(Vertices(VertexMode::Triangles, five, {}, {}) == Vertices(VertexMode::TriangleFan, five, {}, {})));
    // Drawn by a canvas: at its origin, with the paint's shader (or its color, opaque), alpha, filter and blend mode.
    Vertices mesh(VertexMode::Triangles, {{0, 0}, {20, 0}, {0, 20}}, {{0, 0}, {5, 0}, {0, 5}}, {red, blue, red});
    testing::RecordingCanvas r;
    {
        graphics::Canvas c(r, {30, 40});
        Paint faded{.color = red.copy(0.5f), .blendMode = BlendMode::Multiply, .colorFilter = ColorFilter::tint(blue)};
        c.drawVertices(mesh, BlendMode::Screen, faded);
        c.drawVertices(mesh, BlendMode::Modulate, Paint{.shader = LinearGradientShader({0, 0}, {5, 0}, {red, blue})});
        c.drawVertices(mesh, BlendMode::Modulate, Paint{.color = red.copy(0)});  // invisible: nothing
    }
    CHECK(r.meshes.size() == 2 && r.order == "vv");
    if (r.meshes.size() == 2) {
        const auto& m0 = r.meshes[0];
        CHECK(m0.vertices == mesh && m0.origin == (Offset{30, 40}) && m0.blendMode == BlendMode::Screen && near(m0.alpha, 0.5f));
        CHECK(m0.brush.isSolid() && m0.brush.stops().front().color == red && m0.paintBlend == BlendMode::Multiply && m0.filters.size() == 1);
        CHECK(sameRect(m0.brushArea, {30, 40, 0, 0}));
        CHECK(r.meshes[1].brush.kind() == Brush::Kind::Shader && near(r.meshes[1].alpha, 1));
    }
    // A display list records it, replays it, and sees no change in the same one drawn again.
    testing::FakeTextMeasurer measurer;
    DisplayList list(measurer);
    auto frame = [&](Offset at, Color corner = Color{1, 0, 0, 1}) {
        list.begin({200, 200}, 1);
        list.drawVertices(Vertices(VertexMode::Triangles, {{0, 0}, {20, 0}, {0, 20}}, {}, {corner, blue, red}), at, BlendMode::Screen,
                          Brush::solid(blue), {at.x, at.y, 0, 0}, 0.7f);
        return list.end();
    };
    frame({10, 10});
    CHECK(!frame({10, 10}) && list.size() == 1);
    auto recolored = frame({10, 10}, blue);  // the same place, another color: where it is
    CHECK(recolored && recolored->x <= 10 && recolored->right() >= 30);
    frame({10, 10});
    auto damage = frame({50, 10});
    CHECK(damage && damage->x <= 10 && damage->right() >= 70);
    testing::RecordingCanvas replayed;
    list.replay(replayed);
    CHECK(replayed.meshes.size() == 1 && replayed.meshes[0].origin == (Offset{50, 10}) && replayed.meshes[0].blendMode == BlendMode::Screen &&
          near(replayed.meshes[0].alpha, 0.7f));
}

// Bitmaps as Compose's: clear (black where they have no alpha), read as ARGB and as a pixel map;
// what each config keeps of what is drawn (Alpha8 its alpha, Rgb565 5-6-5 over black, F16 half
// floats); drawn into by a renderer as a canvas goes, or kept until there is one; an Alpha8 one
// drawn as a mask; a bitmap drawn into since is damage on the screen, in an image and in a shader.
TEST(bitmaps_are_composes) {
    auto argbAt = [](const ImageBitmap& b, int x, int y) {
        uint32_t c = 0;
        b.readPixels(&c, x, y, 1, 1);
        return c;
    };
    ImageBitmap clear(4, 3);
    CHECK(clear.config() == ImageBitmapConfig::Argb8888 && clear.hasAlpha() && argbAt(clear, 1, 1) == 0 && clear.version() == 1);
    CHECK(argbAt(ImageBitmap(4, 3, ImageBitmapConfig::Rgb565), 2, 2) == 0xFF000000u && !ImageBitmap(4, 3, ImageBitmapConfig::Rgb565, true).hasAlpha());
    CHECK(argbAt(ImageBitmap(4, 3, ImageBitmapConfig::Argb8888, false), 0, 0) == 0xFF000000u);
    CHECK(argbAt(ImageBitmap(4, 3, ImageBitmapConfig::Alpha8, false), 0, 0) == 0 && ImageBitmap(4, 3, ImageBitmapConfig::Alpha8, false).hasAlpha());
    CHECK(ImageBitmap(0, 3).empty() && ImageBitmap(maxImageDimension + 1, 3).empty());
    ImageBitmap two = ImageBitmap::fromPixels(2, 2, {255, 0, 0, 255, 0, 255, 0, 128, 0, 0, 255, 255, 10, 20, 30, 0});
    std::vector<uint32_t> all(9, 7);
    two.readPixels(all.data(), 0, 0, 2, 2, 1, 3);  // from the second, rows three apart
    CHECK(all[0] == 7 && all[1] == 0xFFFF0000u && all[2] == 0x8000FF00u && all[3] == 7 && all[4] == 0xFF0000FFu && all[5] == 0x000A141Eu);
    two.readPixels(all.data(), 1, 1, 2, 2);  // past its edge: nothing there
    CHECK(all[0] == 0x000A141Eu && all[1] == 0xFFFF0000u);  // ((2, 1): left as it was)
    PixelMap map = two.toPixelMap();
    CHECK(map.width == 2 && map(1, 0) == Color::hex(0x00FF00, 128 / 255.f) && map(0, 1) == Color::hex(0x0000FF));
    // What each config keeps of what is drawn (premultiplied, as a renderer gives it).
    auto stored = [&](ImageBitmapConfig config, bool hasAlpha, std::vector<uint8_t> premultiplied) {
        ImageBitmap b(1, 1, config, hasAlpha);
        detail::bitmaps::store(b, premultiplied, true);
        return std::pair{argbAt(b, 0, 0), b.version()};
    };
    CHECK(stored(ImageBitmapConfig::Argb8888, true, {100, 50, 0, 200}) == (std::pair{0xC8804000u, uint64_t(2)}));  // (straight: 127.5 and 63.75)
    CHECK(stored(ImageBitmapConfig::Gpu, true, {100, 50, 0, 200}).first == 0xC8804000u);
    CHECK(stored(ImageBitmapConfig::Argb8888, false, {100, 50, 0, 200}).first == 0xFF643200u);  // (over black)
    CHECK(stored(ImageBitmapConfig::Alpha8, true, {100, 50, 0, 200}).first == 0xC8000000u);
    CHECK(stored(ImageBitmapConfig::Rgb565, true, {100, 50, 0, 200}).first == 0xFF633100u);  // 12/31, 12/63, 0
    CHECK(stored(ImageBitmapConfig::Rgb565, true, {128, 70, 30, 255}).first == 0xFF844521u);  // rounded (as Skia stores them): 16/31, 17/63, 4/31
    ImageBitmap fine(1, 1, ImageBitmapConfig::F16);
    detail::bitmaps::storeFloats(fine, {0.5004f * 0.5f, 2.f * 0.5f, 0, 0.5f}, true);  // (past 1 too)
    const std::vector<float>& f = detail::bitmaps::floats(fine);
    CHECK(f.size() == 4 && near(f[0], 1025 / 2048.f, 1e-7f) && near(f[1], 2, 1e-6f) && near(f[3], 0.5f, 1e-7f) && argbAt(fine, 0, 0) == 0x8080FF00u);
    // Drawn into: kept while there is no renderer, drawn by one as it comes; by one there, as the canvas goes.
    struct Fake final : detail::BitmapRenderer {
        const ImageBitmap* watched = nullptr;
        std::vector<size_t> drawn;  // each draw's commands (into the watched one: others drawn before are waiting too)
        void draw(const ImageBitmap& b, const DisplayList& draws) override {
            if (!(b == *watched)) return;
            drawn.push_back(draws.size());
            detail::bitmaps::store(b, std::vector<uint8_t>(size_t(b.width()) * size_t(b.height()) * 4, 255), true);
        }
        void readBack(const ImageBitmap&) override {}
    } fake;
    ImageBitmap target(3, 3);
    fake.watched = &target;
    { graphics::Canvas c(target); c.drawRect({0, 0, 1, 1}, Paint{}); c.drawCircle({1, 1}, 1, Paint{}); }
    { graphics::Canvas c(target); }  // (drew nothing: nothing to do)
    CHECK(target.version() == 1 && argbAt(target, 0, 0) == 0);
    detail::setBitmapRenderer(&fake);
    CHECK(fake.drawn == (std::vector<size_t>{2}) && target.version() == 2 && argbAt(target, 0, 0) == 0xFFFFFFFFu);
    { graphics::Canvas c(target); c.drawLine({0, 0}, {3, 3}, Paint{.strokeWidth = 1}); }
    CHECK(fake.drawn == (std::vector<size_t>{2, 1}) && target.version() == 3);
    {  // a scope over it
        graphics::Canvas c(target);
        DrawScope over(c, {3, 3});
        over.drawRect(colors::Black);
    }
    CHECK(fake.drawn.size() == 3);
    detail::setBitmapRenderer(nullptr);
    // An Alpha8 bitmap drawn as a mask (drawImageMask): in black from a DrawScope (as Compose's),
    // in a canvas's paint.
    ImageBitmap mask(4, 4, ImageBitmapConfig::Alpha8);
    testing::RecordingCanvas r;
    {
        DrawScope d(r, {10, 10, 20, 20});
        d.drawImage(mask, {2, 2}, 0.5f);
        graphics::Canvas c(r, {10, 10});
        c.drawImage(mask, {0, 0}, Paint{.color = Color{0, 0, 1, 0.75f}});
        c.drawImage(clear, {0, 0}, Paint{});  // (an Argb8888 one as it is)
    }
    CHECK(r.images.size() == 3 && r.maskColors.size() == 2 && r.rects.empty() && r.stack.empty());
    if (r.maskColors.size() == 2 && r.images.size() == 3) {
        CHECK(r.maskColors[0] == colors::Black && near(r.maskAlphas[0], 0.5f) && sameRect(r.imageDestinations[0], {12, 12, 4, 4}));
        CHECK(r.maskColors[1] == (Color{0, 0, 1, 1}) && near(r.maskAlphas[1], 0.75f) && near(r.imageAlphas[2], 1));
    }
    // A backend without one of its own draws it as the default does: the brush in a layer, the
    // mask over it by DstIn.
    testing::RecordingCanvas byDefault;
    byDefault.GraphicsContext::drawImageMask(mask, {0, 0, 4, 4}, {12, 12, 4, 4}, Brush::solid(Color{0, 0, 1, 1}), {12, 12, 4, 4}, 0.75f,
                                             FilterQuality::Low);
    CHECK(byDefault.stack == "LBbl" && byDefault.rects.size() == 1 && byDefault.images.size() == 1 && byDefault.blendStack.empty());
    if (byDefault.rects.size() == 1 && byDefault.images.size() == 1 && byDefault.layerAlphas.size() == 1) {
        CHECK(byDefault.rectColors[0] == (Color{0, 0, 1, 1}) && sameRect(byDefault.rects[0], {12, 12, 4, 4}) && near(byDefault.layerAlphas[0], 0.75f));
        CHECK(byDefault.order == "r" && byDefault.imageBlends[0] == BlendMode::DstIn && near(byDefault.imageAlphas[0], 1));  // (the brush first)
    }
    // A bitmap drawn into since: a change where it is drawn, as an image and in a shader.
    testing::FakeTextMeasurer measurer;
    DisplayList list(measurer);
    ImageBitmap shown(2, 2);
    auto frame = [&] {
        list.begin({100, 100}, 1);
        list.drawImage(shown, {0, 0, 2, 2}, {10, 10, 20, 20}, 1);
        list.fillGradient({50, 50, 10, 10}, CornerRadii(), Brush::shader(ImageShader(shown)), {50, 50, 10, 10});
        return list.end();
    };
    frame();
    CHECK(!frame());
    detail::bitmaps::store(shown, std::vector<uint8_t>(16, 255), true);
    auto damage = frame();
    CHECK(damage && damage->x <= 10 && damage->right() >= 60);
    CHECK(!frame());
    // A color filter's copy of a bitmap made again when it is drawn into.
    ColorFilter invert = ColorFilter::colorMatrix(ColorMatrix{{-1, 0, 0, 0, 1, 0, -1, 0, 0, 1, 0, 0, -1, 0, 1, 0, 0, 0, 1, 0}});
    CHECK(invert.apply(shown).pixels()[0] == 0);  // (white: black)
    detail::bitmaps::store(shown, std::vector<uint8_t>{0, 0, 0, 255, 0, 0, 0, 255, 0, 0, 0, 255, 0, 0, 0, 255}, true);
    CHECK(invert.apply(shown).pixels()[0] == 255);
}

TEST(path_effects_dash_and_round_strokes) {
    auto dash = PathEffect::dashPathEffect({10, 5});
    KompozTestRule rule([&] {
        Canvas(Modifier().size(100), [&](DrawScope& d) {
            d.drawLine(colors::Black, {0, 0}, {40, 0}, 2, StrokeCap::Butt, dash);
            d.drawLine(colors::Black, {0, 10}, {40, 10}, 2, StrokeCap::Round, PathEffect::dashPathEffect({10, 5}, 5));
            Path square;
            square.addRect({0, 0, 20, 20});
            d.drawPath(square, colors::Black, 1, Stroke(1, 4, StrokeCap::Butt, StrokeJoin::Miter, PathEffect::cornerPathEffect(4)));
            d.drawCircle(colors::Black, 10, Offset{50, 50}, 1, Stroke(2, 4, StrokeCap::Butt, StrokeJoin::Miter, dash));
            d.drawRect(colors::Black, {}, Size{30, 30}, 1, Stroke(2));  // no effect: a stroked rect as before
            d.drawRoundRect(colors::Black, {}, Size{30, 30}, CornerRadius(0), Stroke(1, 4, StrokeCap::Butt, StrokeJoin::Miter,
                                   PathEffect::chainPathEffect(PathEffect::dashPathEffect({4, 4}), PathEffect::cornerPathEffect(6))));
            d.drawArc(colors::Black, 0, 90, false, {}, Size{20, 20}, 1, Stroke(1, 4, StrokeCap::Butt, StrokeJoin::Miter, PathEffect::dashPathEffect({3, 3})));
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.pathShapes.size() == 6 && canvas.strokes.size() == 1);
    if (canvas.pathShapes.size() != 6) return;
    // A line with butt ends: each dash its rectangle, filled (Skia's way with a line).
    CHECK(pathText(canvas.pathShapes[0]) == "M0,-1 L10,-1 L10,1 L0,1 M15,-1 L25,-1 L25,1 L15,1 M30,-1 L40,-1 L40,1 L30,1" &&
          canvas.pathStrokes[0] == 0);
    CHECK(pathText(canvas.pathShapes[1]) == "M0,10 L5,10 M10,10 L20,10 M25,10 L35,10");  // 5 into the pattern
    // Each corner cut back 4 and rounded through it, from the first side cut back (counterclockwise,
    // as Compose's addRect goes: down the left side first).
    CHECK(pathText(canvas.pathShapes[2]) == "M0,4 L0,16 Q4,20 L16,20 Q20,16 L20,4 Q16,0 L4,0 Q0,4 Z");
    // As Android's canvas makes them, clockwise: the circle from its right, dashed from there
    // downwards, its first dash left for the end, where the last one goes on into it (a closed
    // contour's dashes join round its start); the rect from its top left (rounded, then dashed from
    // its first side cut back: the first dash, 0 to 4, joined to the end too).
    const auto& dashes = canvas.pathShapes[3].commands();
    CHECK(dashes.size() > 2 && dashes[0].verb == PathCommand::Verb::Move && near(dashes[0].x, 50.58f, 0.01f) && near(dashes[0].y, 59.98f, 0.01f));
    CHECK(dashes.size() > 2 && dashes[1].verb == PathCommand::Verb::Conic && near(dashes.back().x, 55.33f, 0.01f) && near(dashes.back().y, 58.46f, 0.01f));
    CHECK(pathText(canvas.pathShapes[4]).starts_with("M14,0 L18,0") && pathText(canvas.pathShapes[4]).ends_with("M6,0 L10,0"));
    PathMeasure circle(canvas.pathShapes[3]);  // the dashes around the circle: two thirds of it drawn
    float drawn = circle.length();
    while (circle.nextContour()) drawn += circle.length();
    CHECK(near(drawn, 2 * 3.14159f * 10 * 2 / 3, 1.5f));
    std::string chained = pathText(canvas.pathShapes[4]);
    CHECK(chained.find('Q') != std::string::npos && chained.find('M') != chained.rfind('M'));  // rounded, then dashed: its curves pieces of them
    PathMeasure arc(canvas.pathShapes[5]);
    float arcDrawn = arc.length();
    while (arc.nextContour()) arcDrawn += arc.length();
    CHECK(near(arcDrawn, 9, 0.3f));  // a quarter circle (15.7) in 3 on, 3 off: three dashes
}

TEST(draw_scopes_take_composes_parameters) {
    Color red{1, 0, 0, 1}, blue{0, 0, 1, 1};
    Brush ramp = Brush::horizontalGradient({red, blue});
    ColorFilter tint = ColorFilter::tint(blue);
    Density seen;
    LayoutDirection direction = LayoutDirection::Ltr;
    KompozTestRule rule([&] {
        Canvas(Modifier().size(100), [&](DrawScope& d) {
            seen = d.density(), direction = d.layoutDirection();
            d.drawRect(red, {}, Size{10, 10}, 0.5f);                                                   // r0: faded
            d.drawRect(ramp, {10, 0}, Size{10, 10}, 0.5f, Fill, std::nullopt, BlendMode::Multiply);    // r1: a gradient, faded, blended
            d.drawCircle(red, 5, Offset{30, 5}, 1, Fill, tint);                                        // r2: filtered
            d.drawRoundRect(red, {40, 0}, Size{10, 10}, CornerRadius(3));                              // r3: circles
            d.drawRoundRect(red, {50, 0}, Size{10, 10}, CornerRadius(2, 4), Fill, 0.25f);              // p0: ellipses, as a path
            d.drawRect(red, {60, 0}, Size{10, 10}, 1, Stroke());                                       // p1: a hairline
            d.drawRect(red, {70, 0}, Size{10, 10}, 1, Stroke(2, 10, StrokeCap::Square, StrokeJoin::Bevel));  // p2: bevelled
            d.drawLine(ramp, {0, 20}, {40, 20}, 3, StrokeCap::Butt, std::nullopt, 0.5f);              // p3: a brush, as a path
            d.drawLine(red, {0, 30}, {40, 30});                                                        // p4: a hairline
            d.drawLine(red, {0, 40}, {40, 40}, 2, StrokeCap::Square, std::nullopt, 0.5f, std::nullopt, BlendMode::Plus);  // a line (square ends: the backend's)
            d.drawOval(blue, {0, 50}, Size{20, 10}, 0.5f, Stroke(1));                                  // p5
            d.drawPoints({{80, 80}, {90, 90}}, PointMode::Points, red);                                // p6: hairline dots
            d.drawLine(red, {0, 60}, {40, 60}, 2);                                                     // p7: butt ends: its path
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(seen.density == 1 && direction == LayoutDirection::Ltr);
    CHECK(canvas.rects.size() == 4 && canvas.paths.size() == 8);
    if (canvas.rects.size() != 4 || canvas.paths.size() != 8) return;
    CHECK(pathText(canvas.pathShapes[7]) == "M0,60 L40,60" && canvas.pathStrokeStyles[7].cap == StrokeCap::Butt && canvas.pathStrokes[7] == 2);
    CHECK(near(canvas.rectColors[0].alpha(), 0.5f) && canvas.rectBlends[1] == BlendMode::Multiply && canvas.gradients == 1);
    CHECK(canvas.rectColors[2] == blue && near(canvas.rectRadii[3], 3));  // tinted; a circle's corners
    CHECK(near(canvas.pathColors[0].alpha(), 0.25f) && pathText(canvas.pathShapes[0]).find('K') != std::string::npos);
    CHECK(canvas.pathStrokeStyles[1].hairline && canvas.pathStrokes[1] == 0);
    const PathStroke& bevel = canvas.pathStrokeStyles[2];
    CHECK(bevel.width == 2 && bevel.miter == 10 && bevel.cap == StrokeCap::Square && bevel.join == StrokeJoin::Bevel && !bevel.hairline);
    CHECK(canvas.pathStrokes[3] == 3 && near(canvas.pathColors[3].alpha(), 0.5f));  // the brush's colors faded
    CHECK(canvas.pathStrokeStyles[4].hairline);
    CHECK(canvas.lines.size() == 1 && near(canvas.lineColors[0].alpha(), 0.5f));
    CHECK(near(canvas.pathColors[5].alpha(), 0.5f) && canvas.pathStrokes[5] == 1);
    CHECK(near(canvas.paths[6].width, 11, 1e-4f) && canvas.pathStrokes[6] == 0);  // two 1 dp dots, 10 apart
    // Arcs: a pie slice, filled across its ends, its outline through the center, an arc; a turn
    // and more: a whole oval filled, outlined round and on.
    KompozTestRule arcs([&] {
        Canvas(Modifier().size(100), [&](DrawScope& d) {
            d.drawArc(red, 0, 90, true, {}, Size{20, 20});
            d.drawArc(red, 0, 90, false, {}, Size{20, 20});
            d.drawArc(red, 0, 90, true, {}, Size{20, 20}, 1, Stroke(1));
            d.drawArc(red, 0, 90, false, {}, Size{20, 20}, 1, Stroke(2, 4, StrokeCap::Round));  // the backend's own
            d.drawArc(red, 0, 90, false, {}, Size{20, 10}, 1, Stroke(2));                         // an ellipse's: a path
            d.drawArc(red, 0, 400, false, {}, Size{20, 20});
            d.drawArc(red, 0, 400, false, {}, Size{20, 20}, 1, Stroke(1, 4, StrokeCap::Square));
        });
    });
    testing::RecordingCanvas a;
    arcs.host().draw(a);
    CHECK(a.pathShapes.size() == 6 && a.arcs.size() == 1);
    if (a.pathShapes.size() != 6) return;
    CHECK(pathText(a.pathShapes[0]) == "M10,10 L20,10 K10,20 Z");  // a quarter circle: one conic
    CHECK(pathText(a.pathShapes[1]) == "M20,10 K10,20");
    CHECK(pathText(a.pathShapes[2]) == "M10,10 L20,10 K10,20 Z" && a.pathStrokes[2] == 1);
    CHECK(a.arcs[0].sweep == 90 && near(a.arcs[0].strokeWidth, 2));
    CHECK(pathText(a.pathShapes[3]) == "M20,5 K10,10");
    Path oval;  // (as Android's canvas makes it: clockwise, from its right)
    oval.addOval({0, 0, 20, 20}, Path::Direction::Clockwise);
    CHECK(a.pathShapes[4] == oval);
    PathMeasure around(a.pathShapes[5]);  // a turn and 40 degrees, in one contour
    CHECK(near(around.length(), 2 * 3.14159f * 10 * 400 / 360, 0.5f) && !around.nextContour());
    // Images: at their size; part of one into a rect, sampled as asked.
    ImageBitmap photo = ImageBitmap::fromPixels(8, 6, std::vector<uint8_t>(8 * 6 * 4, 200));
    KompozTestRule images([&] {
        Canvas(Modifier().size(100), [&](DrawScope& d) {
            d.drawImage(photo, {5, 5}, 0.5f);
            d.drawImage(photo, IntOffset{2, 1}, IntSize{4, 3}, {20, 20}, Size{40, 30}, 1, Fill, tint, BlendMode::Src, FilterQuality::None);
            d.drawImage(photo, IntOffset{2, 1});  // to its far corner, as big as that
        });
    });
    testing::RecordingCanvas im;
    images.host().draw(im);
    CHECK(im.images.size() == 3);
    if (im.images.size() != 3) return;
    CHECK(sameRect(im.imageSources[0], {0, 0, 8, 6}) && sameRect(im.imageDestinations[0], {5, 5, 8, 6}) && im.imageQualities[0] == FilterQuality::Low);
    CHECK(sameRect(im.imageSources[1], {2, 1, 4, 3}) && sameRect(im.imageDestinations[1], {20, 20, 40, 30}) &&
          im.imageQualities[1] == FilterQuality::None && im.imageFilters[1].size() == 1);
    CHECK(sameRect(im.imageSources[2], {2, 1, 6, 5}) && sameRect(im.imageDestinations[2], {0, 0, 6, 5}));
    // Through a display list: sampled as asked still, a hairline still one.
    DisplayList list(images.host().textMeasurer());
    list.begin({400, 800}, 1);
    images.host().draw(list);
    list.end();
    testing::RecordingCanvas replayed;
    list.replay(replayed);
    CHECK(replayed.imageQualities.size() == 3 && replayed.imageQualities[0] == FilterQuality::Low && replayed.imageQualities[1] == FilterQuality::None);
    DisplayList lines(rule.host().textMeasurer());
    lines.begin({400, 800}, 1);
    rule.host().draw(lines);
    lines.end();
    testing::RecordingCanvas again;
    lines.replay(again);
    CHECK(again.pathStrokeStyles.size() == 8 && again.pathStrokeStyles[1].hairline && again.pathStrokeStyles[2].miter == 10);
}

TEST(draw_text_paints_what_the_texts_own_style_did) {
    Color red{1, 0, 0, 1}, green{0, 1, 0, 1}, blue{0, 0, 1, 1};
    KompozTestRule rule([&] {
        auto m = rememberTextMeasurer();
        AnnotatedString text = buildAnnotatedString([&](AnnotatedString::Builder& b) {
            b.append("düz ");
            b.withStyle({.color = green, .shadow = Shadow{red, {1, 1}, 0}}, [&] { b.append("yeşil"); });
        });
        TextLayoutResult layout = m.measure(text, {.fontSize = 10, .color = blue});
        Canvas(Modifier().size(200, 100), [layout, m, text, red](DrawScope& d) {
            d.drawText(layout, red, {0, 0}, 0.5f, Shadow{Color{0, 0, 0, 1}, {2, 2}, 0}, TextDecoration::Underline, Stroke());
            d.drawText(layout, Brush::horizontalGradient({Color{1, 1, 0, 1}, Color{0, 1, 1, 1}}), {0, 20});
            d.drawText(m, text, {0, 40}, TextStyle{.fontSize = 10}, TextOverflow::Ellipsis, std::nullopt, 1, Size{30, 20});
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    // First: the plain run red, faded, underlined, outlined (a hairline), the shadow given; the span its own green and shadow,
    // outlined too (it doesn't set a draw style).
    std::optional<size_t> plain, span;
    for (size_t i = 0; i < canvas.texts.size(); ++i) {
        if (canvas.baselines[i].y > 15) continue;
        if (canvas.texts[i].starts_with("düz")) plain = i;
        if (canvas.texts[i] == "yeşil") span = i;
    }
    CHECK(plain && span);
    if (!plain || !span) return;
    CHECK(canvas.colors[*plain] == red.copy(0.5f) && canvas.fonts[*plain].stroked && canvas.fonts[*plain].strokeWidth == 0);
    CHECK(canvas.colors[*span] == green && canvas.fonts[*span].stroked);
    int blackShadows = 0, redShadows = 0;
    for (size_t i = 0; i < canvas.shadowColors.size(); ++i)
        if (canvas.shadowBaselines[i].y < 15) (canvas.shadowColors[i] == red ? redShadows : blackShadows) += 1;
    CHECK(blackShadows == 1 && redShadows == 1);
    CHECK(!canvas.lines.empty() && canvas.lines[0].first.y < 15);  // the plain run underlined
    // Second: the brush where the text's style painted, the span still green.
    int brushed = 0;
    for (size_t i = 0; i < canvas.texts.size(); ++i)
        if (canvas.baselines[i].y > 15 && canvas.baselines[i].y < 35) brushed += canvas.colors[i] != green;
    CHECK(brushed == 1 && canvas.brushAreas.size() == 1);
    // Third: in 30 dp, wrapped but one line at most, cut with an ellipsis.
    bool ellipsized = false;
    std::set<float> lines;
    for (size_t i = 0; i < canvas.texts.size(); ++i)
        if (canvas.baselines[i].y > 35) ellipsized = ellipsized || canvas.texts[i].ends_with("…"), lines.insert(canvas.baselines[i].y);
    CHECK(ellipsized && lines.size() == 1);
}

TEST(stamped_path_effects_lay_a_shape_along_the_path) {
    Path box;  // 4 x 2 dp, around the x axis
    box.addRect({0, -1, 4, 2});
    auto starts = [](const Path& p) {  // where each contour starts
        std::vector<Offset> out;
        PathMeasure m(p);
        do out.push_back(m.getPosition(0));
        while (m.nextContour());
        return out;
    };
    auto near2 = [](Offset a, Offset b) { return near(a.x, b.x, 0.01f) && near(a.y, b.y, 0.01f); };
    // Moved: every 20 dp along a 100 dp line.
    Path line;
    line.moveTo(0, 0);
    line.lineTo(100, 0);
    std::vector<Offset> at = starts(effected(PathEffect::stampedPathEffect(box, 20, 0, StampedPathEffectStyle::Translate), line));
    CHECK(at.size() == 5);
    for (size_t i = 0; i < at.size() && i < 5; ++i) CHECK(near2(at[i], {20.f * float(i), -1}));
    // A phase of 5 puts the first one at 15 (Skia's way).
    at = starts(effected(PathEffect::stampedPathEffect(box, 20, 5, StampedPathEffectStyle::Translate), line));
    CHECK(at.size() == 5 && near2(at[0], {15, -1}) && near2(at[4], {95, -1}));
    // Turned with a line going down: the box lies along it.
    Path down;
    down.moveTo(0, 0);
    down.lineTo(0, 100);
    Rect turned = effected(PathEffect::stampedPathEffect(box, 50, 0, StampedPathEffectStyle::Rotate), down).bounds();
    CHECK(near(turned.x, -1, 0.01f) && near(turned.width, 2, 0.01f) && near(turned.y, 0, 0.01f) && near(turned.bottom(), 54, 0.01f));
    // Bent along a circle (radius 50) as Skia bends it: each side a quadratic through its middle
    // moved onto the path. A 30 dp long box keeps to the circle instead of running off along its
    // tangent (sqrt(50² + 30²) ≈ 58 at its end); its inner side, 49 out, dips between its ends to
    // the quadratic's middle, 49 (1 + cos 0.3) / 2 ≈ 47.9.
    Path circle, longBox;
    circle.addOval({0, 0, 100, 100});
    longBox.addRect({0, -1, 30, 2});
    Path bent = effected(PathEffect::stampedPathEffect(longBox, 80, 0, StampedPathEffectStyle::Morph), circle);
    PathMeasure m(bent);
    float farthest = 0, closest = 100, reach = 100;
    do {
        Offset first = m.getPosition(0);
        float span = 0;  // how far it reaches from its start: along the circle, nearly its 30 dp
        for (float d = 0; d <= m.length(); d += 1) {
            Offset p = m.getPosition(d);
            float r = std::hypot(p.x - 50, p.y - 50);
            farthest = std::max(farthest, r), closest = std::min(closest, r);
            span = std::max(span, std::hypot(p.x - first.x, p.y - first.y));
        }
        reach = std::min(reach, span);
    } while (m.nextContour());
    CHECK(farthest < 51.01f && closest > 47.8f && closest < 48 && reach > 28);
    // Round a closed contour, its closing side too: 6 stamps on a 160 dp square, every 30 dp.
    Path square;
    square.moveTo(0, 0);
    square.lineTo(40, 0);
    square.lineTo(40, 40);
    square.lineTo(0, 40);
    square.close();
    at = starts(effected(PathEffect::stampedPathEffect(box, 30, 0, StampedPathEffectStyle::Translate), square));
    CHECK(at.size() == 6 && at.size() > 5 && near2(at[5], {0, 10 - 1}));
    // Rounded corners first, then stamped; drawn filled, not stroked.
    PathEffect chained = PathEffect::chainPathEffect(PathEffect::stampedPathEffect(box, 20, 0, StampedPathEffectStyle::Translate),
                                                     PathEffect::cornerPathEffect(4));
    PathStroke stroke{.width = 3};
    Path made;
    CHECK(chained.filterPath(made, line, stroke) && !stroke.strokes() && !made.isEmpty());
    KompozTestRule rule([&] {
        Canvas(Modifier().size(120, 20), [&](DrawScope& d) {
            d.drawPath(line, colors::Black, 1, Stroke(3, 4, StrokeCap::Butt, StrokeJoin::Miter, PathEffect::stampedPathEffect(box, 20, 0, StampedPathEffectStyle::Translate)));
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.pathStrokes.size() == 1 && canvas.pathStrokes[0] == 0);
}

TEST(path_op_combines_shapes) {
    auto rect = [](float x, float y, float w, float h) {
        Path p;
        p.addRect({x, y, w, h});
        return p;
    };
    auto contours = [](const Path& p) {
        int n = 0;
        for (const PathCommand& c : p.commands()) n += c.verb == PathCommand::Verb::Move;
        return n;
    };
    Path a = rect(0, 0, 100, 100), b = rect(50, 50, 100, 100);
    // Union: one outline round both; inside either, not in the corners outside them.
    Path u = Path::combine(PathOperation::Union, a, b);
    CHECK(contours(u) == 1 && u.contains({25, 25}) && u.contains({125, 125}) && u.contains({75, 75}) && !u.contains({125, 25}));
    CHECK(near(u.bounds().width, 150) && near(u.bounds().height, 150));
    // Intersect: just the overlap.
    Path i = a & b;
    CHECK(contours(i) == 1 && i.contains({75, 75}) && !i.contains({25, 25}) && near(i.bounds().x, 50) && near(i.bounds().width, 50));
    // Difference and the reverse.
    Path d = a - b, r = Path::combine(PathOperation::ReverseDifference, a, b);
    CHECK(d.contains({25, 25}) && !d.contains({75, 75}) && !d.contains({125, 125}));
    CHECK(r.contains({125, 125}) && !r.contains({75, 75}) && !r.contains({25, 25}));
    // Xor: two pieces (touching at two corners, each its own contour), the overlap left out.
    Path x = a ^ b;
    CHECK(contours(x) == 2 && x.contains({25, 25}) && x.contains({125, 125}) && !x.contains({75, 75}));
    // A hole: a smaller square taken out of the middle.
    Path holed = a - rect(25, 25, 50, 50);
    CHECK(contours(holed) == 2 && holed.contains({10, 10}) && !holed.contains({50, 50}));
    // Side by side, sharing a side: one rectangle, the shared side gone.
    Path joined = rect(0, 0, 50, 50) | rect(50, 0, 50, 50);
    CHECK(contours(joined) == 1 && joined.contains({50, 25}) && near(joined.bounds().width, 100));
    // Overlapping along their top and bottom sides: those split where the other's end, one outline.
    Path along = rect(0, 0, 100, 50) | rect(50, 0, 100, 50);
    CHECK(contours(along) == 1 && along.contains({125, 25}) && along.contains({25, 25}) && near(along.bounds().width, 150));
    CHECK(near(PathMeasure(along).length(), 400, 0.1f));  // its outline only: nothing drawn twice when stroked
    // The same shape twice: itself.
    Path twice = Path::combine(PathOperation::Intersect, a, a);
    CHECK(contours(twice) == 1 && twice.contains({50, 50}) && near(twice.bounds().width, 100));
    CHECK(!Path().op(a, a, PathOperation::Difference));  // nothing left
    // Curves: a circle with a bite out of it.
    Path circle;
    circle.addOval({0, 0, 100, 100});
    Path bitten = circle - rect(50, 50, 100, 100);
    CHECK(bitten.contains({25, 50}) && !bitten.contains({75, 75}) && bitten.contains({75, 25}) && !bitten.contains({2, 2}));
    // Even-odd input: an inner square counts as a hole of the outer one.
    Path evenOdd;
    evenOdd.fillType = Path::FillType::EvenOdd;
    evenOdd.addRect({0, 0, 100, 100});
    evenOdd.addRect({25, 25, 50, 50});
    CHECK(!evenOdd.contains({50, 50}) && evenOdd.contains({10, 10}));
    Path filled = evenOdd | rect(40, 40, 20, 20);  // a smaller square back in the hole
    CHECK(filled.contains({50, 50}) && !filled.contains({30, 30}) && filled.contains({10, 10}));
}

TEST(path_measure_lengths_positions_and_segments) {
    Path square;  // (clockwise: along the top first)
    square.addRect({0, 0, 10, 10}, Path::Direction::Clockwise);
    square.addRect({20, 0, 5, 5}, Path::Direction::Clockwise);
    PathMeasure m(square);
    CHECK(m.length() == 40);
    Offset p = m.getPosition(15), t = m.getTangent(15);
    CHECK(p.x == 10 && p.y == 5 && t.x == 0 && t.y == 1);
    Offset end = m.getPosition(100);  // past the end: at the end (back at the start)
    CHECK(end.x == 0 && end.y == 0);
    Offset before = m.getPosition(-5), beforeTangent = m.getTangent(-5);  // before the start: at the start
    CHECK(before.x == 0 && before.y == 0 && beforeTangent.x == 1 && beforeTangent.y == 0);
    Path piece;
    CHECK(m.getSegment(5, 25, piece));
    CHECK(pathText(piece) == "M5,0 L10,0 L10,10 L5,10");
    // Not from a moveTo: going on from where it was, no line to its start (a zero-length one where
    // it starts on a corner, as Skia's).
    CHECK(!m.getSegment(20, 20, piece) && m.getSegment(30, 35, piece, false) && pathText(piece).ends_with("L5,10 L5,10 L0,5"));
    CHECK(m.nextContour() && m.length() == 20 && !m.nextContour());
    Path round;
    round.addOval({0, 0, 20, 20});
    // Its curves cut until each piece is within half a unit of a line: a circle of 10 a little short;
    // at 4 pixels a unit, within an eighth of one.
    CHECK(near(PathMeasure(round).length(), 62.427f, 0.001f) && near(PathMeasure(round, false, 4).length(), 62.730f, 0.001f));
    Path corner;
    corner.moveTo(0, 0);
    corner.lineTo(10, 0);
    corner.lineTo(10, 10);
    CHECK(PathMeasure(corner).length() == 20 && near(PathMeasure(corner, true).length(), 20 + 14.142f, 0.01f));
    CHECK(PathMeasure().length() == 0 && std::isnan(PathMeasure(Path()).getPosition(3).x) && std::isnan(PathMeasure().getTangent(0).y));
}

// Skia's PathMeasureTest, ported: lengths, positions and tangents, degenerate pieces, contours of
// no length skipped, a close not followed by a move; and its contour_measure_verbs' distances.
TEST(path_measure_is_skias) {
    auto nearly = [](float a, float b, float tolerance = 1.f / 4096) { return std::abs(a - b) <= tolerance; };  // (SkScalarNearlyEqual)
    Path square;
    square.moveTo(0, 0);
    square.lineTo(1, 0);
    square.lineTo(1, 1);
    square.lineTo(0, 1);
    CHECK(PathMeasure(square, true).length() == 4 && PathMeasure(square).length() == 3 && PathMeasure(square, true).isClosed());
    Path line;
    line.moveTo(0, 0);
    line.lineTo(3, 4);
    CHECK(PathMeasure(line).length() == 5 && !PathMeasure(line).isClosed());
    // A close not followed by a move: drawing on starts from the contour's start.
    Path closed;
    closed.lineTo(1, 0);
    closed.lineTo(1, 1);
    closed.lineTo(0, 1);
    closed.close();
    closed.lineTo(-1, 0);
    PathMeasure m(closed);
    CHECK(m.length() == 4 && m.isClosed() && m.nextContour() && m.length() == 1 && !m.isClosed());
    Offset p = m.getPosition(0.5f), t = m.getTangent(0.5f);
    CHECK(nearly(p.x, -0.5f, 0.0001f) && p.y == 0 && t.x == -1 && t.y == 0);
    // Degenerate pieces (a zero-length line, quadratic and cubic) measure nothing.
    Path degenerate;
    degenerate.moveTo(0, 0);
    degenerate.lineTo(0, 0);
    degenerate.lineTo(1, 0);
    degenerate.quadraticTo(1, 0, 1, 0);
    degenerate.quadraticTo(1, 1, 1, 2);
    degenerate.cubicTo(1, 2, 1, 2, 1, 2);
    degenerate.cubicTo(2, 2, 3, 2, 4, 2);
    m.setPath(degenerate);
    CHECK(m.length() == 6);
    p = m.getPosition(0.5f), t = m.getTangent(0.5f);
    CHECK(nearly(p.x, 0.5f, 0.0001f) && p.y == 0 && t.x == 1 && t.y == 0);
    p = m.getPosition(2.5f), t = m.getTangent(2.5f);
    CHECK(nearly(p.x, 1, 0.0001f) && nearly(p.y, 1.5f) && t.x == 0 && t.y == 1);
    p = m.getPosition(4.5f), t = m.getTangent(4.5f);
    CHECK(nearly(p.x, 2.5f, 0.0001f) && nearly(p.y, 2, 0.0001f) && t.x == 1 && t.y == 0);
    // Moves in between: the last one starts the next contour.
    Path moves;
    moves.moveTo(0, 0);
    moves.lineTo(1, 0);
    moves.moveTo(1, 1);
    moves.moveTo(2, 2);
    moves.lineTo(1, 2);
    m.setPath(moves);
    p = m.getPosition(0.5f), t = m.getTangent(0.5f);
    CHECK(m.length() == 1 && nearly(p.x, 0.5f, 0.0001f) && p.y == 0 && t.x == 1 && t.y == 0);
    CHECK(m.nextContour() && m.length() == 1);
    p = m.getPosition(0.5f), t = m.getTangent(0.5f);
    CHECK(nearly(p.x, 1.5f, 0.0001f) && nearly(p.y, 2, 0.0001f) && t.x == -1 && t.y == 0 && !m.nextContour());
    // Huge and tiny segments neither hang nor go wrong (test_small_segment, 2 and 3).
    Path small;
    small.moveTo(100000, 100000);
    small.lineTo(1.0005f, 0.9999f);
    small.lineTo(1, 1);
    Path quads;
    quads.quadraticTo(100000000000.f, 100000000000.f, 0, 0);
    quads.quadraticTo(10, 10, 0, 0);
    Path cubics;
    cubics.cubicTo(100000000000.f, 100000000000.f, 0, 0, 10, 10);
    cubics.cubicTo(10, 10, 0, 0, 10, 10);
    CHECK(PathMeasure(small).length() > 0 && std::isfinite(PathMeasure(quads).length()) && std::isfinite(PathMeasure(cubics, false, 1000).length()));
    // A conic of weight 1 and of 10 along a line: a point 20 along is at 20.
    Path conic;
    conic.conicTo(100, 0, 100, 0, 1);
    Path heavy;
    heavy.conicTo(100, 0, 100, 0, 10);
    CHECK(std::abs(PathMeasure(conic).getPosition(20).x - 20) < 0.5f && std::abs(PathMeasure(heavy).getPosition(20).x - 20) < 0.5f);
    CHECK(!PathMeasure(line).nextContour());  // (PathMeasure_nextctr)
    // Two circles, each a closed contour: a quarter round, at the bottom going left.
    Path circles;
    circles.addOval({-100, -100, 200, 200}, Path::Direction::Clockwise);
    circles.addOval({-10, -10, 20, 20}, Path::Direction::Clockwise);
    m.setPath(circles);
    for (float r : {100.f, 10.f}) {
        p = m.getPosition(m.length() / 4), t = m.getTangent(m.length() / 4);
        CHECK(m.isClosed() && nearly(m.length(), 2 * r * std::numbers::pi_v<float>, r == 100 ? 1.5f : 0.5f) && nearly(p.x, 0) && nearly(p.y, r) &&
              nearly(t.x, -1) && nearly(t.y, 0));
        m.nextContour();
    }
    CHECK(m.length() == 0);
    // Contours of no length are skipped (test_empty_contours, test_MLM_contours).
    Path empty;
    empty.moveTo(0, 0), empty.lineTo(100, 100), empty.lineTo(200, 100);
    empty.moveTo(2, 2), empty.moveTo(3, 3);
    empty.moveTo(4, 4), empty.close(), empty.close(), empty.close();
    empty.moveTo(5, 5), empty.lineTo(5, 5);
    empty.moveTo(5, 5), empty.lineTo(5, 5), empty.close();
    empty.moveTo(5, 5), empty.lineTo(5, 5), empty.close(), empty.close();
    empty.moveTo(6, 6), empty.lineTo(7, 7);
    empty.moveTo(10, 10);
    m.setPath(empty);
    CHECK(m.length() > 0 && m.nextContour() && nearly(m.length(), std::sqrt(2.f)) && !m.nextContour());
    Path trailing;
    trailing.moveTo(10, 10), trailing.lineTo(20, 20), trailing.moveTo(30, 30);
    for (bool forceClosed : {false, true}) {
        m.setPath(trailing, forceClosed);
        CHECK(m.length() > 0 && !m.nextContour());
    }
    // contour_measure_verbs: the distance at the end of each piece, as Skia measures it.
    Path verbs;
    verbs.moveTo(10, 10);
    verbs.lineTo(10, 30);
    verbs.lineTo(30, 30);
    verbs.quadraticTo(40, 30, 40, 40);
    CHECK(nearly(PathMeasure(verbs).length(), 56.127525f));
    verbs.cubicTo(50, 40, 50, 50, 40, 50);
    CHECK(nearly(PathMeasure(verbs).length(), 76.004692f));
    verbs.conicTo(50, 50, 50, 60, 1.2f);
    CHECK(nearly(PathMeasure(verbs).length(), 92.428185f));
}

// Pieces of curves are the curves cut there (Skia's segTo): a quadratic's piece a quadratic, a
// cubic's a cubic, a conic's a conic (its weight what that piece needs), their ends where the
// measure puts those distances.
TEST(path_measure_segments_cut_curves) {
    auto close = [](Offset a, Offset b) { return std::abs(a.x - b.x) < 1e-3f && std::abs(a.y - b.y) < 1e-3f; };
    Path quad;
    quad.moveTo(0, 0);
    quad.quadraticTo(50, 100, 100, 0);
    PathMeasure m(quad);
    float len = m.length();
    Path piece;
    CHECK(m.getSegment(len / 4, len / 2, piece));
    const auto& q = piece.commands();
    CHECK(q.size() >= 2 && q[0].verb == PathCommand::Verb::Move && close({q[0].x, q[0].y}, m.getPosition(len / 4)));
    CHECK(q.size() >= 2 && q.back().verb == PathCommand::Verb::Quad && close({q.back().x, q.back().y}, m.getPosition(len / 2)));
    // A middle piece of a quadratic: its control point where the curve's tangents at its ends meet.
    if (q.size() == 2) {
        Offset a{q[0].x, q[0].y}, c{q[1].x1, q[1].y1}, b{q[1].x, q[1].y}, ta = m.getTangent(len / 4), tb = m.getTangent(len / 2);
        float cross1 = (c.x - a.x) * ta.y - (c.y - a.y) * ta.x, cross2 = (c.x - b.x) * tb.y - (c.y - b.y) * tb.x;
        CHECK(std::abs(cross1) < 0.01f && std::abs(cross2) < 0.01f);
    }
    Path cubic;
    cubic.moveTo(0, 0);
    cubic.cubicTo(0, 100, 100, 100, 100, 0);
    m.setPath(cubic);
    len = m.length();
    piece.reset();
    CHECK(m.getSegment(0, len / 3, piece) && piece.commands().back().verb == PathCommand::Verb::Cubic &&
          close({piece.commands().back().x, piece.commands().back().y}, m.getPosition(len / 3)));
    piece.reset();
    CHECK(m.getSegment(len / 3, len, piece) && piece.commands().back().verb == PathCommand::Verb::Cubic && piece.commands().back().x == 100 &&
          piece.commands().back().y == 0);
    // A cubic's tangent at an end whose control point is on it: towards the next control point
    // (Skia's), at the other end from the one before; with both on it, end to end.
    auto tangentAt = [](Offset c1, Offset c2, Offset end, bool atEnd) {
        Path p;
        p.moveTo(0, 0);
        p.cubicTo(c1.x, c1.y, c2.x, c2.y, end.x, end.y);
        PathMeasure pm(p);
        return pm.getTangent(atEnd ? pm.length() : 0);
    };
    Offset t0 = tangentAt({0, 0}, {100, 100}, {100, 0}, false), t1 = tangentAt({0, 100}, {100, 0}, {100, 0}, true);
    Offset both = tangentAt({0, 0}, {0, 0}, {0, 100}, false);
    CHECK(close(t0, {0.70711f, 0.70711f}) && close(t1, {0.70711f, -0.70711f}) && close(both, {0, 1}));
    // A circle's quarter (a conic of weight cos 45°): its piece from 15° to 75°, a conic of cos 30°.
    Path round;
    round.addOval({-10, -10, 20, 20}, Path::Direction::Clockwise);
    m.setPath(round);
    len = m.length();
    piece.reset();
    CHECK(m.getSegment(len / 24, len * 5 / 24, piece));
    const auto& k = piece.commands();
    CHECK(k.size() == 2 && k[1].verb == PathCommand::Verb::Conic && std::abs(k[1].w - std::cos(std::numbers::pi_v<float> / 6)) < 0.01f);
    // From a quarter's start, and to its end (a conic cut in two): 30° pieces, conics of cos 15°.
    for (auto [from, to] : {std::pair{0.f, len / 12}, std::pair{len / 6, len / 4}}) {
        piece.reset();
        CHECK(m.getSegment(from, to, piece) && piece.commands().size() == 2 && piece.commands()[1].verb == PathCommand::Verb::Conic &&
              std::abs(piece.commands()[1].w - std::cos(std::numbers::pi_v<float> / 12)) < 0.002f);
    }
    // Across pieces: each cut where it starts or stops, the ones between whole.
    piece.reset();
    CHECK(m.getSegment(len / 8, len * 7 / 8, piece) && piece.commands().size() == 5 && piece.commands()[2].x == -10 && piece.commands()[2].y == 0);
}

// Dashes, corners and stamps as Skia makes them; what Skia refuses is no effect; a dash on a curve
// is measured at the pixels it is drawn at.
TEST(path_effects_are_skias) {
    Path line;
    line.moveTo(0, 0);
    line.lineTo(40, 0);
    // A zero-length dash: a zero-length line, for caps to show (round ones: dots).
    CHECK(pathText(effected(PathEffect::dashPathEffect({0, 10}), line, {.width = 2, .cap = StrokeCap::Round})) ==
          "M0,0 L0,0 M10,0 L10,0 M20,0 L20,0 M30,0 L30,0");
    // A negative phase from the pattern's end: -5 of 15 is 10 into it.
    CHECK(PathEffect::dashPathEffect({10, 5}, -5) == PathEffect::dashPathEffect({10, 5}, 10) &&
          PathEffect::dashPathEffect({10, 5}, 25) == PathEffect::dashPathEffect({10, 5}, 10));
    CHECK(!(PathEffect::dashPathEffect({10, 5}, 3) == PathEffect::dashPathEffect({10, 5})) &&
          !(PathEffect::dashPathEffect({10, 5}) == PathEffect::dashPathEffect({10, 6})) && !(PathEffect::cornerPathEffect(2) == PathEffect::cornerPathEffect(3)));
    CHECK(pathText(effected(PathEffect::dashPathEffect({10, 5}, -5), line, {.width = 1, .cap = StrokeCap::Round})) ==
          "M5,0 L15,0 M20,0 L30,0 M35,0 L40,0");
    // What Skia refuses (crbug.com/348821 among them) is none: the path drawn as it is.
    for (const PathEffect& none : {PathEffect::dashPathEffect({}), PathEffect::dashPathEffect({1}), PathEffect::dashPathEffect({-1, 2}),
                                   PathEffect::dashPathEffect({0, 0}), PathEffect::dashPathEffect({1.76934361e+36f, 2.80259693e-45f}, INFINITY),
                                   PathEffect::cornerPathEffect(0), PathEffect::cornerPathEffect(-1), PathEffect::cornerPathEffect(NAN),
                                   PathEffect::stampedPathEffect(line, 0, 0, StampedPathEffectStyle::Translate),
                                   PathEffect::stampedPathEffect(Path(), 10, 0, StampedPathEffectStyle::Rotate)}) {
        Path out;
        PathStroke stroke{.width = 1};
        CHECK(none.isNone() && !none.filterPath(out, line, stroke) && none == PathEffect());
    }
    // Chained with none: the other one.
    PathEffect corner = PathEffect::cornerPathEffect(3);
    CHECK(PathEffect::chainPathEffect(PathEffect(), corner) == corner && PathEffect::chainPathEffect(corner, PathEffect()) == corner);
    // A fill isn't dashed; its corners are rounded.
    Path square;
    square.addRect({0, 0, 20, 20}, Path::Direction::Clockwise);
    Path out;
    PathStroke fill;
    CHECK(!PathEffect::dashPathEffect({2, 2}).filterPath(out, square, fill) && corner.filterPath(out, square, fill));
    // Curves go through a corner effect as they are, corners between lines rounded; an open
    // contour's first line begins with a quadratic at its start, and a curve goes on from where the
    // line before it stopped (Skia's: "just replicate the curve for now").
    Path mixed;
    mixed.moveTo(0, 0);
    mixed.lineTo(20, 0);
    mixed.quadraticTo(30, 0, 30, 10);
    mixed.lineTo(30, 30);
    mixed.lineTo(0, 30);
    CHECK(pathText(effected(PathEffect::cornerPathEffect(4), mixed)) == "M0,0 Q4,0 L16,0 Q30,10 Q30,14 L30,26 Q26,30 L4,30 L0,30");
    // Measured at the pixels: a dashed circle's (radius 50) dash 300 along it starts nearer its
    // true place (6 radians round) at 3 pixels a unit than at 1.
    Path circle;
    circle.addOval({0, 0, 100, 100}, Path::Direction::Clockwise);
    auto off = [&](float resScale) {
        Path dashes;
        PathStroke stroke{.width = 1};
        PathEffect::dashPathEffect({10, 10}).filterPath(dashes, circle, stroke, resScale);
        PathMeasure m(dashes);
        for (int k = 0; k < 14; ++k) m.nextContour();  // (the first dash, 0 to 10, waits for the end)
        Offset p = m.getPosition(0);
        float a = std::atan2(p.y - 50, p.x - 50);
        return std::abs(a + 2 * std::numbers::pi_v<float> - 6);
    };
    CHECK(off(3) < off(1) && off(3) < 0.005f && off(1) > 0.005f);
    // Far too many dashes: Skia gives up (nothing dashed); odd cases neither hang nor fail
    // (DashPath_bug4871, DashCrazy_crbug_875494).
    Path longLine;
    longLine.moveTo(1, 1);
    longLine.lineTo(1, 5.0e10f);
    PathStroke wide{.width = 2, .cap = StrokeCap::Round};
    CHECK(!PathEffect::dashPathEffect({1, 1}).filterPath(out, longLine, wide) && out.isEmpty());
    Path tiny;
    tiny.moveTo(30, 24);
    tiny.cubicTo(30.002f, 24, 30, 24, 30, 24);
    tiny.close();
    PathStroke stroke{.width = 1};
    out.reset();
    PathEffect::dashPathEffect({1, 1}).filterPath(out, tiny, stroke);
    Path rect;
    rect.addRect({43, 236, 57, 149}, Path::Direction::Clockwise);
    out.reset();
    CHECK(PathEffect::dashPathEffect({98, 94, 2888458849.f, 227, 0, 197}, 222).filterPath(out, rect, stroke));
    // The scale strokes and effects are worked out at (Skia's ComputeResScaleForStroking).
    CHECK(detail::resScaleOf(2, 0, 0, 3) == 3 && detail::resScaleOf(0, 1, -1, 0) == 1 && detail::resScaleOf(0, 0, 0, 0) == 1 &&
          detail::resScaleOf(INFINITY, 0, 0, 1) == 1 && detail::resScaleOf(1e6f, 0, 0, 1) == 1e5f);
    CHECK(std::abs(detail::resScaleOf(3, 4, 0, 1) - 5) < 1e-6f);
}

TEST(paths_are_skias) {
    auto pt = [](const PathCommand& c) { return Offset{c.x, c.y}; };
    auto is = [](Offset p, float x, float y) { return near(p.x, x, 1e-4f) && near(p.y, y, 1e-4f); };
    const float w45 = 0.707106781f;
    // Shapes start where Skia's do and go round as asked (counterclockwise by default, as
    // Compose's): a rect from its top left, an oval from its right as four conics.
    Path ccw, cw;
    ccw.addRect({0, 0, 20, 10});
    cw.addRect({0, 0, 20, 10}, Path::Direction::Clockwise);
    CHECK(pathText(ccw) == "M0,0 L0,10 L20,10 L20,0 Z" && pathText(cw) == "M0,0 L20,0 L20,10 L0,10 Z");
    Path oval, ovalCw;
    oval.addOval({0, 0, 20, 10});
    ovalCw.addOval({0, 0, 20, 10}, Path::Direction::Clockwise);
    CHECK(pathText(oval) == "M20,5 K10,0 K0,5 K10,10 K20,5 Z" && pathText(ovalCw) == "M20,5 K10,10 K0,5 K10,0 K20,5 Z");
    CHECK(oval.commands()[1].w == w45 && is({oval.commands()[1].x1, oval.commands()[1].y1}, 20, 0));
    // Round rects: from where the top left corner meets the left side counterclockwise (the bottom
    // left clockwise), lines and quarter ellipses; all corners round: an oval from its left; none: a
    // rect; a corner with a radius of 0 either way: square.
    CornerRadius c46{4, 6};
    Path rounded, roundedCw, circle, square, oneSquare;
    rounded.addRoundRect(RoundRect{{0, 0, 40, 20}, c46, c46, c46, c46});
    roundedCw.addRoundRect(RoundRect{{0, 0, 40, 20}, c46, c46, c46, c46}, Path::Direction::Clockwise);
    CHECK(pathText(rounded) == "M0,6 L0,14 K4,20 L36,20 K40,14 L40,6 K36,0 L4,0 K0,6 Z");
    CHECK(pathText(roundedCw) == "M0,14 L0,6 K4,0 L36,0 K40,6 L40,14 K36,20 L4,20 K0,14 Z");
    circle.addRoundRect(RoundRect{{0, 0, 20, 20}, 10, 10, 10, 10});
    square.addRoundRect(RoundRect{{0, 0, 20, 20}, {}, {}, {}, {}});
    oneSquare.addRoundRect(RoundRect{{0, 0, 20, 20}, CornerRadius(4, 0), 4, 4, 4});
    CHECK(pathText(circle) == "M0,10 K10,20 K20,10 K10,0 K0,10 Z" && pathText(square) == "M0,0 L0,20 L20,20 L20,0 Z");
    CHECK(pathText(oneSquare) == "M0,0 L0,16 K4,20 L16,20 K20,16 L20,4 K16,0 L0,0 K0,0 Z");  // (its corner a conic of no size, as Skia's)
    // Arcs as conics: a quarter one, 200 degrees in three (the last its 20 degrees: w = cos 10°).
    Path quarter, wide;
    quarter.arcTo({0, 0, 20, 20}, 0, 90, true);
    wide.arcTo({0, 0, 20, 20}, 30, 200, true);
    CHECK(quarter.commands().size() == 2 && quarter.commands()[1].verb == PathCommand::Verb::Conic && is(pt(quarter.commands()[1]), 10, 20));
    CHECK(wide.commands().size() == 4 && near(wide.commands()[3].w, std::cos(10 * 3.14159265f / 180), 1e-4f));
    CHECK(is(pt(wide.commands()[3]), 10 + 10 * std::cos(230 * 3.14159265f / 180), 10 + 10 * std::sin(230 * 3.14159265f / 180)));
    // A sweep of none from 0 is a lone point (moving into an oval); nearly a turn, nearly a circle;
    // a turn exactly, a point (arcTo goes round once at most: drawArc halves it).
    Path lone, there, almost, closest, turn;
    lone.moveTo(0, 0);
    lone.arcTo({0, 0, 20, 20}, 0, 0, false);
    there.moveTo(20, 10);  // (a lone point's line even where the pen is)
    there.arcTo({0, 0, 20, 20}, 0, 0, false);
    almost.arcTo({0, 0, 20, 20}, 0, 359.5f, true);
    closest.arcTo({0, 0, 20, 20}, 0, 359.99f, true);  // its end the start's in floats: nudged back, nearly round
    turn.arcTo({0, 0, 20, 20}, 0, 360, true);
    CHECK(pathText(lone) == "M0,0 L20,10" && pathText(there) == "M20,10 L20,10" && almost.commands().size() == 5 && turn.commands().size() == 1);
    CHECK(closest.commands().size() == 5 && closest.commands()[4].y < 10);
    // Joined by a line where the arc doesn't start at the pen; not when it does.
    Path joined, onward;
    joined.moveTo(0, 0);
    joined.arcTo({0, 0, 20, 20}, 180, 90, false);
    onward.moveTo(0, 10);
    onward.arcTo({0, 0, 20, 20}, 180, 90, false);
    CHECK(pathText(joined) == "M0,0 L0,10 K10,0" && pathText(onward) == "M0,10 K10,0");
    // conicTo: a weight of 1 is a quadratic, none a line, an infinite one two lines.
    Path conics;
    conics.moveTo(0, 0);
    conics.conicTo(5, 5, 10, 0, 1);
    conics.conicTo(15, 5, 20, 0, 0);
    conics.conicTo(25, 5, 30, 0, kInfinity);
    CHECK(pathText(conics) == "M0,0 Q10,0 L20,0 L25,5 L30,0");
    // A move right after a move takes its place; drawing after close() starts from the contour's
    // start with a move of its own; a relative move after close() is from that start.
    Path moves;
    moves.moveTo(1, 1);
    moves.moveTo(2, 2);
    moves.lineTo(10, 2);
    moves.close();
    moves.lineTo(5, 9);
    moves.close();
    moves.relativeMoveTo(1, 1);
    moves.lineTo(0, 0);
    CHECK(pathText(moves) == "M2,2 L10,2 Z M2,2 L5,9 Z M3,3 L0,0");
    CHECK(Path::fromCommands(moves.commands()) == moves);
    // Through a matrix: affinely every point; in perspective quadratics become conics (their
    // weight through the map, exactly), cubics four, what is behind the eye cut off.
    Matrix turned;
    turned.rotateZ(90);
    Path t = ccw;
    t.transform(turned);
    CHECK(is(pt(t.commands()[1]), -10, 0) && is(pt(t.commands()[2]), -10, 20));
    Matrix seen;
    seen(0, 3) = 0.01f;  // w = 1 + x / 100
    Path q;
    q.moveTo(0, 0);
    q.quadraticTo(50, 50, 100, 0);
    q.transform(seen);
    float w0 = 1, w1 = 1.5f, w2 = 2;  // the weight w1 / sqrt(w0 w2)
    CHECK(q.commands()[1].verb == PathCommand::Verb::Conic && near(q.commands()[1].w, w1 / std::sqrt(w0 * w2), 1e-5f) &&
          is(pt(q.commands()[1]), 50, 0) && is({q.commands()[1].x1, q.commands()[1].y1}, 50 / 1.5f, 50 / 1.5f));
    Path cubic;
    cubic.moveTo(0, 0);
    cubic.cubicTo(10, 20, 30, 20, 40, 0);
    cubic.transform(seen);
    CHECK(cubic.commands().size() == 5 && is(pt(cubic.commands()[4]), 40 / 1.4f, 0));
    Matrix behind;
    behind(0, 3) = 0.02f;  // w below 0 left of x = -50
    Path cut;
    cut.addRect({-100, 0, 140, 10}, Path::Direction::Clockwise);
    cut.transform(behind);
    float right = -kInfinity, left = kInfinity;  // (its far left: where w is the plane's 1/16384, Skia's)
    for (const PathCommand& c : cut.commands())
        if (c.verb != PathCommand::Verb::Close) right = std::max(right, c.x), left = std::min(left, c.x);
    CHECK(cut.commands().size() == 5 && near(right, 40 / 1.8f, 1e-3f) && near(left, -50.f * 16384 + 50, 100));
    for (const PathCommand& c : cut.commands())
        if (c.verb != PathCommand::Verb::Close) CHECK(std::isfinite(c.x) && std::isfinite(c.y));
    // Convex: one contour turning one way (a line too); not two contours, nor a dent, nor back and forth thrice.
    Path triangle, dent, line, zigzag, two = ccw, lines;
    lines.moveTo(0, 0), lines.lineTo(10, 0), lines.moveTo(20, 0), lines.lineTo(30, 0);  // (two contours, one way all along)
    triangle.moveTo(0, 0), triangle.lineTo(10, 0), triangle.lineTo(0, 10), triangle.close();
    dent.moveTo(0, 0), dent.lineTo(10, 0), dent.lineTo(5, 5), dent.lineTo(10, 10), dent.lineTo(0, 10), dent.close();
    line.moveTo(0, 0), line.lineTo(10, 10);
    zigzag.moveTo(0, 0), zigzag.lineTo(10, 0), zigzag.lineTo(0, 0), zigzag.lineTo(10, 0);
    two.addRect({30, 0, 5, 5});
    CHECK(triangle.isConvex() && oval.isConvex() && rounded.isConvex() && line.isConvex() && Path().isConvex());
    CHECK(!dent.isConvex() && !two.isConvex() && !zigzag.isConvex() && !lines.isConvex());
    // Inside, the curves exact: within a hundredth of a dp of a circle's edge, either way; on it, inside.
    Path round;
    round.addOval({0, 0, 200, 200});
    float r = 100, d45 = 0.70710678f;
    CHECK(round.contains({100 + (r - 0.01f) * d45, 100 + (r - 0.01f) * d45}) && !round.contains({100 + (r + 0.01f) * d45, 100 + (r + 0.01f) * d45}));
    CHECK(round.contains({200, 100}) && round.contains({100, 0}));
}

TEST(path_iterators_give_compose_segments) {
    Path oval;
    oval.addOval({0, 0, 20, 10});
    oval.moveTo(30, 0);
    oval.lineTo(40, 0);
    oval.cubicTo(40, 5, 35, 10, 30, 10);
    // As conics: the move, four conics from where each starts, the close; then the line and the cubic.
    PathIterator conics = oval.iterator(ConicEvaluation::AsConic);
    CHECK(conics.calculateSize() == 9 && conics.conicEvaluation() == ConicEvaluation::AsConic);
    std::vector<PathSegment> got;
    while (conics.hasNext()) got.push_back(conics.next());
    CHECK(got.size() == 9 && conics.next().type == PathSegment::Type::Done);
    if (got.size() != 9) return;
    CHECK((got[0] == PathSegment{PathSegment::Type::Move, {{20, 5}}, 0}));
    CHECK((got[1].type == PathSegment::Type::Conic && got[1].points == std::vector<Offset>{{20, 5}, {20, 0}, {10, 0}} && got[1].weight == 0.707106781f));
    CHECK(got[5].type == PathSegment::Type::Close && got[5].points.empty() && got[6].type == PathSegment::Type::Move);
    CHECK((got[7] == PathSegment{PathSegment::Type::Line, {{30, 0}, {40, 0}}, 0}) && got[8].type == PathSegment::Type::Cubic && got[8].points.size() == 4);
    // As quadratics (the default): each conic as Skia approximates it within the tolerance, more of them finer.
    PathIterator quads = oval.iterator();
    int coarse = quads.calculateSize(), fine = oval.iterator(ConicEvaluation::AsQuadratics, 0.001f).calculateSize();
    CHECK(quads.conicEvaluation() == ConicEvaluation::AsQuadratics && quads.tolerance() == 0.25f && coarse > 9 && fine > coarse);
    CHECK(quads.calculateSize(false) == 9);
    int n = 0;
    float worst = 0;
    Offset last;
    while (quads.hasNext()) {
        PathSegment s = quads.next();
        ++n;
        CHECK(s.type != PathSegment::Type::Conic);
        if (s.type == PathSegment::Type::Quadratic) {  // each one starts where the last ended, ends on the ellipse
            CHECK(near(s.points[0].x, last.x, 1e-4f) && near(s.points[0].y, last.y, 1e-4f));
            Offset e = s.points[2];
            worst = std::max(worst, std::abs(std::hypot((e.x - 10) / 10, (e.y - 5) / 5) - 1));
        }
        if (!s.points.empty()) last = s.points.back();
    }
    CHECK(n == coarse && worst < 1e-4f);
}

TEST(path_hit_testers_are_composes) {
    // An open contour isn't closed, a point on an edge isn't inside (Compose's), where contains()
    // closes it and counts the edge (Skia's); the fill type counts.
    Path open;
    open.moveTo(0, 0);
    open.lineTo(20, 0);
    open.lineTo(20, 20);
    open.lineTo(0, 20);
    PathHitTester tester(open);
    CHECK(open.contains({10, 10}) && !tester.contains({10, 10}));
    Path box;
    box.addRect({0, 0, 20, 20});
    box.addRect({5, 5, 10, 10});
    tester.updatePath(box);
    CHECK(tester.contains({2, 2}) && tester.contains({10, 10}) && !tester.contains({25, 10}) && !tester.contains({20, 10}));
    box.fillType = Path::FillType::EvenOdd;
    tester.updatePath(box);
    CHECK(tester.contains({2, 2}) && !tester.contains({10, 10}));
    CHECK(box.contains({0, 10}) && !PathHitTester(box).contains({0, 10}));
    // Its conics as quadratics within the tolerance: a circle's edge a hair inside, inside.
    Path round;
    round.addOval({0, 0, 200, 200});
    PathHitTester fine(round, 0.001f);
    CHECK(fine.contains({100 + 99.9f * 0.7071068f, 100 + 99.9f * 0.7071068f}) && !fine.contains({100 + 100.1f * 0.7071068f, 100 + 100.1f * 0.7071068f}));
    CHECK(!PathHitTester().contains({0, 0}));
}

TEST(path_ops_keep_curves) {
    auto onCircle = [](Offset p, Offset c, float r) { return std::abs(std::hypot(p.x - c.x, p.y - c.y) - r) < 0.02f; };
    Path a, b;
    a.addOval({0, 0, 100, 100});
    b.addOval({50, 0, 100, 100});
    // Union: conics only (no lines), every point on one circle or the other; inside as either is.
    Path u = Path::combine(PathOperation::Union, a, b);
    bool curvesOnly = true, onOne = true;
    for (const PathCommand& c : u.commands()) {
        if (c.verb == PathCommand::Verb::Line) curvesOnly = false;
        if (c.verb == PathCommand::Verb::Move || c.verb == PathCommand::Verb::Conic)
            onOne = onOne && (onCircle({c.x, c.y}, {50, 50}, 50) || onCircle({c.x, c.y}, {100, 50}, 50));
    }
    // Each conic's middle on its circle too (its weight right, not just its ends).
    for (PathIterator it = u.iterator(ConicEvaluation::AsConic); it.hasNext();) {
        PathSegment g = it.next();
        if (g.type != PathSegment::Type::Conic) continue;
        float w = g.weight;
        Offset mid{(g.points[0].x + 2 * w * g.points[1].x + g.points[2].x) / (2 + 2 * w), (g.points[0].y + 2 * w * g.points[1].y + g.points[2].y) / (2 + 2 * w)};
        onOne = onOne && (onCircle(mid, {50, 50}, 50) || onCircle(mid, {100, 50}, 50));
    }
    CHECK(curvesOnly && onOne && !u.isEmpty());
    for (float x = -5; x <= 155; x += 7.3f)
        for (float y = -5; y <= 105; y += 6.1f) {
            Offset p{x, y};
            if (onCircle(p, {50, 50}, 50) || onCircle(p, {100, 50}, 50)) continue;
            CHECK(u.contains(p) == (a.contains(p) || b.contains(p)));
        }
    // Intersect and xor, against the operands; the lens is two arcs.
    Path lens = Path::combine(PathOperation::Intersect, a, b), xored = Path::combine(PathOperation::Xor, a, b);
    int arcs = 0;
    for (const PathCommand& c : lens.commands()) arcs += c.verb == PathCommand::Verb::Conic;
    CHECK(arcs >= 2 && arcs <= 4);
    for (float x = 1; x < 150; x += 9.7f)
        for (float y = 1; y < 100; y += 8.3f) {
            Offset p{x, y};
            if (onCircle(p, {50, 50}, 50) || onCircle(p, {100, 50}, 50)) continue;
            CHECK(lens.contains(p) == (a.contains(p) && b.contains(p)) && xored.contains(p) == (a.contains(p) != b.contains(p)));
        }
    // The middle of an arc kept (a piece between two places inside one conic): still on its circle.
    Path corner;
    corner.addRect({80, 2, 40, 36});
    Path bite = Path::combine(PathOperation::Intersect, a, corner);
    bool middleOn = false;
    for (PathIterator it = bite.iterator(ConicEvaluation::AsConic); it.hasNext();) {
        PathSegment g = it.next();
        if (g.type != PathSegment::Type::Conic) continue;
        float w = g.weight;
        Offset mid{(g.points[0].x + 2 * w * g.points[1].x + g.points[2].x) / (2 + 2 * w), (g.points[0].y + 2 * w * g.points[1].y + g.points[2].y) / (2 + 2 * w)};
        middleOn = onCircle(g.points[0], {50, 50}, 50) && onCircle(g.points[2], {50, 50}, 50) && onCircle(mid, {50, 50}, 50);
    }
    CHECK(middleOn);
    // Where the shapes only touch: a square less the oval inside it, touching its sides, is three
    // pieces, each bounded by lines and a quarter of the ellipse turned round.
    Path square, inner;
    square.addRect({0, 0, 20, 20});
    inner.addOval({0, 0, 20, 10});
    Path d = Path::combine(PathOperation::Difference, square, inner);
    int contours = 0, quarterArcs = 0;
    for (const PathCommand& c : d.commands()) {
        contours += c.verb == PathCommand::Verb::Move;
        quarterArcs += c.verb == PathCommand::Verb::Conic && near(c.w, 0.707106781f, 1e-4f);
    }
    CHECK(contours == 3 && quarterArcs == 4);
    // Cubics keep theirs: a piece of each, still a cubic.
    Path wave;
    wave.moveTo(0, 50);
    wave.cubicTo(30, -20, 70, 120, 100, 50);
    wave.lineTo(100, 100);
    wave.lineTo(0, 100);
    wave.close();
    Path band;
    band.addRect({0, 0, 100, 60});
    Path both = Path::combine(PathOperation::Intersect, wave, band);
    bool hasCubic = false;
    for (const PathCommand& c : both.commands()) hasCubic = hasCubic || c.verb == PathCommand::Verb::Cubic;
    CHECK(hasCubic);
    for (float x = 2; x < 100; x += 6.7f)
        for (float y = 2; y < 100; y += 5.9f) CHECK(both.contains({x, y}) == (wave.contains({x, y}) && band.contains({x, y})) || std::abs(y - 60) < 0.05f);
}

TEST(draw_points_as_dots_lines_or_one_line) {
    std::vector<Offset> points{{0, 0}, {10, 0}, {10, 10}, {0, 10}, {5, 5}};
    KompozTestRule rule([&] {
        Canvas(Modifier().size(100), [&](DrawScope& d) {
            d.drawPoints(points, PointMode::Points, colors::Black, 4, StrokeCap::Round);
            d.drawPoints(points, PointMode::Points, colors::Black, 4);
            d.drawPoints(points, PointMode::Lines, colors::Black, 2);
            d.drawPoints(points, PointMode::Polygon, colors::Black, 2);
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.pathShapes.size() == 4);
    if (canvas.pathShapes.size() != 4) return;
    std::string dots = pathText(canvas.pathShapes[0]);
    CHECK(std::count(dots.begin(), dots.end(), 'M') == 5 && dots.find('K') != std::string::npos && canvas.pathStrokes[0] == 0);  // ovals: conics
    CHECK(pathText(canvas.pathShapes[1]).starts_with("M-2,-2 L-2,2 L2,2 L2,-2 Z") && canvas.pathStrokes[1] == 0);  // squares (counterclockwise)
    CHECK(pathText(canvas.pathShapes[2]) == "M0,0 L10,0 M10,10 L0,10" && canvas.pathStrokes[2] == 2);   // the fifth has no partner
    CHECK(pathText(canvas.pathShapes[3]) == "M0,0 L10,0 L10,10 L0,10 L5,5");
}

TEST(path_effects_edge_cases) {
    Path square;
    square.addRect({0, 0, 20, 20}, Path::Direction::Clockwise);
    // Dashes come in on/off pairs: an odd last interval is dropped (as Android drops it).
    PathEffect odd = PathEffect::dashPathEffect({10, 5, 3});
    CHECK(odd == PathEffect::dashPathEffect({10, 5}));
    Path line;
    line.moveTo(0, 0);
    line.lineTo(40, 0);
    CHECK(pathText(effected(odd, line, {.width = 1, .cap = StrokeCap::Round})) == "M0,0 L10,0 M15,0 L25,0 M30,0 L40,0");
    // A closed contour's dashes go round its closing side too.
    CHECK(pathText(effected(PathEffect::dashPathEffect({100, 1}), square)) == "M0,0 L20,0 L20,20 L0,20 L0,0");
    // A corner gives at most half of either side to its curve.
    CHECK(pathText(effected(PathEffect::cornerPathEffect(15), square)) == "M10,0 Q20,10 Q10,20 Q0,10 Q10,0 Z");
    // Going back to the start before close() is the same square.
    Path back;
    back.moveTo(0, 0);
    back.lineTo(20, 0);
    back.lineTo(20, 20);
    back.lineTo(0, 20);
    back.lineTo(0, 0);
    back.close();
    CHECK(pathText(effected(PathEffect::cornerPathEffect(4), back)) == pathText(effected(PathEffect::cornerPathEffect(4), square)));
    // Chained: rounded corners, then dashed (4 on, 4 off): half of the shorter way round.
    PathEffect chain = PathEffect::chainPathEffect(PathEffect::dashPathEffect({4, 4}), PathEffect::cornerPathEffect(6));
    CHECK(chain == PathEffect::chainPathEffect(PathEffect::dashPathEffect({4, 4}), PathEffect::cornerPathEffect(6)) &&
          !(chain == PathEffect::chainPathEffect(PathEffect::cornerPathEffect(6), PathEffect::dashPathEffect({4, 4}))));
    PathMeasure rounded(effected(PathEffect::cornerPathEffect(6), square)), dashed(effected(chain, square));
    float drawn = dashed.length();
    while (dashed.nextContour()) drawn += dashed.length();
    CHECK(rounded.length() < 78 && near(drawn, rounded.length() / 2, 2));
    // A lone point measures nothing: the first contour with a length is the first one.
    Path dot;
    dot.moveTo(5, 5);
    dot.addRect({0, 0, 10, 10});
    CHECK(PathMeasure(dot).length() == 40);
}

TEST(round_capped_lines_are_drawn_as_paths) {
    KompozTestRule rule([&] {
        Canvas(Modifier().size(50), [](DrawScope& d) {
            d.drawLine(colors::Black, {0, 0}, {40, 0}, 4, StrokeCap::Square);  // square: the backend's line
            d.drawLine(colors::Black, {0, 10}, {40, 10}, 4, StrokeCap::Round);  // round and butt ends: a stroked path
            d.drawLine(colors::Black, {0, 20}, {40, 20}, 4);
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.lines.size() == 1 && canvas.pathShapes.size() == 2 && canvas.pathStrokes.size() == 2 && canvas.pathStrokes[0] == 4);
    CHECK(canvas.pathStrokeStyles.size() == 2 && canvas.pathStrokeStyles[0].cap == StrokeCap::Round && canvas.pathStrokeStyles[1].cap == StrokeCap::Butt);
}

TEST(pointer_events_enter_move_exit_press_release_and_scroll) {
    auto log = std::make_shared<std::vector<std::string>>();
    ScrollState scroll;
    auto takeWheel = mutableStateOf(false);
    KompozTestRule rule([&] {
        Column([=, &scroll] {
            auto record = [log](const char* name) {
                return [log, name](PointerEvent& e) {
                    std::string entry = std::format("{} {:g},{:g}", name, e.change.position.x, e.change.position.y);
                    if (e.button) entry += std::format(" b{}", int(*e.button));
                    if (e.keyboardModifiers.ctrl) entry += " ctrl";
                    if (e.type == PointerEventType::Scroll) entry += std::format(" d{:g}", e.change.scrollDelta.y);
                    log->push_back(entry);
                };
            };
            Box(Modifier()
                    .padding(10)
                    .size(100, 50)
                    .onPointerEvent(PointerEventType::Enter, record("enter"))
                    .onPointerEvent(PointerEventType::Exit, record("exit"))
                    .onPointerEvent(PointerEventType::Move, record("move"))
                    .onPointerEvent(PointerEventType::Press, record("press"))
                    .onPointerEvent(PointerEventType::Release, record("release")));
            Column(Modifier().height(100).verticalScroll(scroll), [=, &scroll] {
                Box(Modifier().size(100, 400).onPointerEvent(PointerEventType::Scroll, [log, &takeWheel](PointerEvent& e) {
                    log->push_back(std::format("scroll d{:g}", e.change.scrollDelta.y));
                    if (takeWheel.peek()) e.change.consume();
                }));
            });
        });
    });
    rule.host().pointerMove({20, 20});  // over it: in, then the move (local to the box)
    rule.host().pointerMove({30, 25});
    rule.host().setKeyboardModifiers({.ctrl = true});
    rule.host().pointerDown({30, 25}, -1, 0, KompozHost::PointerType::Mouse);
    rule.host().pointerUp({30, 25});
    rule.host().setKeyboardModifiers({});
    rule.host().mouseButton({40, 30}, PointerButton::Tertiary, true);
    rule.host().mouseButton({40, 30}, PointerButton::Tertiary, false);
    rule.host().pointerMove({300, 20});  // away: out
    rule.host().pointerMove({300, 30});
    CHECK((*log == std::vector<std::string>{"enter 10,10", "move 10,10", "move 20,15", "press 20,15 b0 ctrl", "release 20,15 b0 ctrl",
                                            "press 30,20 b2", "release 30,20 b2", "exit 290,10"}));
    log->clear();
    rule.host().pointerMove({20, 20});
    rule.host().pointerExit();  // the mouse left the window
    CHECK((*log == std::vector<std::string>{"enter 10,10", "move 10,10", "exit 10,10"}));
    // The wheel: the handler hears it (down: positive) and the list scrolls, unless it consumes it.
    log->clear();
    rule.host().scroll({50, 120}, -1);
    rule.waitForIdle();
    float scrolled = scroll.value();
    CHECK((*log == std::vector<std::string>{"scroll d1"}) && scrolled > 0);
    takeWheel.set(true);
    rule.host().scroll({50, 120}, -1);
    rule.waitForIdle();
    CHECK(scroll.value() == scrolled && log->size() == 2);
}

TEST(on_click_matches_buttons_pointers_and_keys) {
    int primary = 0, secondary = 0, withCtrl = 0, mouseOnly = 0, doubles = 0, longs = 0;
    KompozTestRule rule([&] {
        Column([=, &doubles, &longs, &mouseOnly, &primary, &secondary, &withCtrl] {
            Box(Modifier().size(100, 40).onClick([&] { ++primary; }));
            Box(Modifier().size(100, 40).onClick([&] { ++secondary; }, {.matcher = PointerMatcher::mouse(PointerButton::Secondary)}));
            Box(Modifier().size(100, 40).onClick([&] { ++withCtrl; }, {.keyboardModifiers = [](const KeyModifiers& m) { return m.ctrl; }}));
            Box(Modifier().size(100, 40).onClick([&] { ++mouseOnly; }, {.matcher = PointerMatcher::mouse(PointerButton::Primary)}));
            Box(Modifier().size(100, 40).onClick([&] {}, {.onDoubleClick = [&] { ++doubles; }, .onLongClick = [&] { ++longs; }}));
        });
    });
    auto click = [&](Offset p) {
        rule.host().pointerDown(p, -1, 0, KompozHost::PointerType::Mouse);
        rule.advanceFrame();
        rule.host().pointerUp(p);
        rule.advanceTimeBy(400);
    };
    click({50, 20});
    tap(rule, {50, 20});  // a finger too
    rule.advanceTimeBy(400);
    CHECK(primary == 2);
    click({50, 60});  // the primary button: not this one's
    rule.host().mouseButton({50, 60}, PointerButton::Secondary, true);
    rule.host().mouseButton({50, 60}, PointerButton::Secondary, false);
    rule.host().mouseButton({50, 60}, PointerButton::Secondary, true);
    rule.host().mouseButton({50, 150}, PointerButton::Secondary, false);  // let go elsewhere: no click
    rule.host().mouseButton({50, 60}, PointerButton::Tertiary, false);
    CHECK(secondary == 1);
    rule.host().mouseButton({50, 150}, PointerButton::Secondary, true);  // pressed elsewhere (after one let go elsewhere), let go over it
    rule.host().mouseButton({50, 60}, PointerButton::Secondary, false);
    rule.host().mouseButton({50, 60}, PointerButton::Tertiary, true);  // another button pressed, this one let go
    rule.host().mouseButton({50, 60}, PointerButton::Secondary, false);
    CHECK(secondary == 1);  // no clicks
    tap(rule, {50, 60});  // after a finger's tap: only a mouse has that button anyway
    rule.host().mouseButton({50, 60}, PointerButton::Secondary, true);
    rule.host().mouseButton({50, 60}, PointerButton::Secondary, false);
    CHECK(secondary == 2);
    click({50, 100});
    rule.host().setKeyboardModifiers({.ctrl = true});
    click({50, 100});
    rule.host().setKeyboardModifiers({});
    CHECK(withCtrl == 1);
    tap(rule, {50, 140});
    rule.advanceTimeBy(400);
    click({50, 140});
    CHECK(mouseOnly == 1);
    for (int i = 0; i < 2; ++i) {  // a double click
        rule.host().pointerDown({50, 180}, -1, 0, KompozHost::PointerType::Mouse);
        rule.advanceFrame();
        rule.host().pointerUp({50, 180});
        rule.advanceTimeBy(48);
    }
    rule.advanceTimeBy(400);
    rule.host().pointerDown({50, 180}, -1, 0, KompozHost::PointerType::Mouse);  // a long press
    rule.advanceTimeBy(800);
    rule.host().pointerUp({50, 180});
    rule.advanceTimeBy(400);
    CHECK(doubles == 1 && longs == 1);
}

TEST(tooltip_area_shows_by_the_mouse_after_a_moment) {
    KompozTestRule rule([&] {
        Box(Modifier().fillMaxSize(), [=] {
            Box(Modifier().padding(40), [=] {
                TooltipArea([] { Text("ipucu", Modifier().testTag("ipucu")); }, Modifier().testTag("alan"),
                            [] { Box(Modifier().size(120, 60)); });
            });
            Box(Modifier().padding(200, 400, 0, 0), [=] {
                TooltipArea([] { Box(Modifier().size(30, 10).testTag("altında")); }, Modifier(),
                            {.delayMillis = 100, .tooltipPlacement = TooltipPlacement::ComponentRect()}, [] { Box(Modifier().size(80, 40)); });
            });
        });
    });
    rule.host().pointerMove({60, 50});
    rule.advanceTimeBy(300);
    CHECK(!rule.onNodeWithTag("ipucu").exists());  // not yet
    rule.host().pointerMove({70, 55});
    rule.advanceTimeBy(300);
    auto tip = rule.onNodeWithTag("ipucu");
    CHECK(tip.exists());
    if (tip.exists()) CHECK(tip.bounds().x == 70 && tip.bounds().y == 55 + 16);  // at the pointer, 16 dp below
    rule.host().pointerMove({90, 60});  // it follows the mouse
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("ipucu").bounds().x == 90);
    rule.host().pointerDown({90, 60}, -1, 0, KompozHost::PointerType::Mouse);  // a press hides it
    rule.host().pointerUp({90, 60});
    rule.waitForIdle();
    CHECK(!rule.onNodeWithTag("ipucu").exists());
    rule.host().pointerMove({91, 60});
    rule.advanceTimeBy(600);
    CHECK(rule.onNodeWithTag("ipucu").exists());
    rule.host().pointerMove({300, 300});  // leaving hides it
    rule.waitForIdle();
    CHECK(!rule.onNodeWithTag("ipucu").exists());
    // By the area: below it, centered.
    rule.host().pointerMove({220, 420});
    rule.advanceTimeBy(200);
    auto below = rule.onNodeWithTag("altında");
    CHECK(below.exists());
    if (below.exists()) CHECK(below.bounds().x == 200 + 40 - 15 && below.bounds().y == 440);
}

// Color spaces (colorspace.hpp): Compose's ColorSpaceTest's numbers, and more.

namespace {
// Compose's assertArrayEquals: each within `eps` (or the same float).
template <size_t N>
bool nearAll(const std::array<float, N>& a, const std::array<float, N>& b, float eps) {
    for (size_t i = 0; i < N; ++i)
        if (!kompoz::detail::sameFloat(a[i], b[i]) && std::abs(a[i] - b[i]) > eps) return false;
    return true;
}
template <typename F>
bool throwsInvalidArgument(F f) {
    try {
        f();
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}
// Compose's ColorSpaceTest's: sRGB's matrices (column-major), primaries and white point.
constexpr std::array<float, 9> kSrgbToXyz{0.412391f, 0.212639f, 0.019331f, 0.357584f, 0.715169f, 0.119195f, 0.180481f, 0.072192f, 0.950532f};
constexpr std::array<float, 9> kXyzToSrgb{3.240970f, -0.969244f, 0.055630f, -1.537383f, 1.875968f, -0.203977f, -0.498611f, 0.041555f, 1.056971f};
constexpr std::array<float, 9> kSrgbToXyzD50{0.4360747f, 0.2225045f, 0.0139322f, 0.3850649f, 0.7168786f,
                                             0.0971045f, 0.1430804f, 0.0606169f, 0.7141733f};
constexpr std::array<float, 6> kSrgbPrimariesxyY{0.640f, 0.330f, 0.300f, 0.600f, 0.150f, 0.060f};
constexpr std::array<float, 9> kSrgbPrimariesXyz{1.939394f, 1.000000f, 0.090909f, 0.500000f, 1.000000f,
                                                 0.166667f, 2.500000f, 1.000000f, 13.166667f};
constexpr WhitePoint kSrgbWhitePointxyY{0.3127f, 0.3290f};
constexpr WhitePoint kSrgbWhitePointXyz{0.950456f, 1.000f, 1.089058f};
const Rgb::DoubleFunction kIdentity = [](double x) { return x; };
} // namespace

TEST(color_spaces_have_composes_ids_names_and_models) {
    const ColorSpace* named[] = {&ColorSpaces::Srgb,     &ColorSpaces::LinearSrgb, &ColorSpaces::ExtendedSrgb, &ColorSpaces::LinearExtendedSrgb,
                                 &ColorSpaces::Bt709,    &ColorSpaces::Bt2020,     &ColorSpaces::DciP3,        &ColorSpaces::DisplayP3,
                                 &ColorSpaces::Ntsc1953, &ColorSpaces::SmpteC,     &ColorSpaces::AdobeRgb,     &ColorSpaces::ProPhotoRgb,
                                 &ColorSpaces::Aces,     &ColorSpaces::Acescg,     &ColorSpaces::CieXyz,       &ColorSpaces::CieLab,
                                 &ColorSpaces::Unspecified, &ColorSpaces::Bt2020Hlg, &ColorSpaces::Bt2020Pq, &ColorSpaces::Oklab};
    for (int id = 0; id < 20; ++id) {
        CHECK(&ColorSpaces::getColorSpace(id) == named[id] && named[id]->id() == id);  // the ids colors keep: these cannot change
        CHECK(named[id]->componentCount() == 3 && !named[id]->name().empty());
        CHECK(named[id]->model() == (id == 14 ? ColorModel::Xyz : id == 15 || id == 19 ? ColorModel::Lab : ColorModel::Rgb));
    }
    CHECK(ColorSpace::MinId == -1 && ColorSpace::MaxId == 63);
    CHECK(ColorSpaces::Srgb.name() == "sRGB IEC61966-2.1" && ColorSpaces::Unspecified.name() == "None");
    CHECK(ColorSpaces::CieLab.name() == "Generic L*a*b*");
    CHECK(ColorSpaces::Srgb.toString() == "sRGB IEC61966-2.1 (id=0, model=Rgb)" && ColorSpaces::Oklab.toString() == "Oklab (id=19, model=Lab)");
    bool outOfRange = false;
    try {
        ColorSpaces::getColorSpace(20);
    } catch (const std::out_of_range&) {
        outOfRange = true;
    }
    CHECK(outOfRange);
    CHECK(componentCount(ColorModel::Cmyk) == 4 && componentCount(ColorModel::Lab) == 3);
    CHECK(toString(ColorModel::Xyz) == "Xyz" && toString(RenderIntent::Absolute) == "Absolute" && Adaptation::Ciecat02.toString() == "Ciecat02");
}

TEST(color_spaces_ranges_wide_gamuts_and_srgb_as_composes) {
    CHECK(ColorSpaces::Srgb.getMinValue(0) == 0 && ColorSpaces::Srgb.getMaxValue(2) == 1);
    CHECK(ColorSpaces::CieLab.getMinValue(0) == 0 && ColorSpaces::CieLab.getMinValue(1) == -128 && ColorSpaces::CieLab.getMaxValue(0) == 100 &&
          ColorSpaces::CieLab.getMaxValue(2) == 128);
    CHECK(ColorSpaces::CieXyz.getMinValue(1) == -2 && ColorSpaces::CieXyz.getMaxValue(1) == 2);
    CHECK(ColorSpaces::Oklab.getMinValue(0) == 0 && ColorSpaces::Oklab.getMinValue(1) == -0.5f && ColorSpaces::Oklab.getMaxValue(0) == 1 &&
          ColorSpaces::Oklab.getMaxValue(2) == 0.5f);
    CHECK(ColorSpaces::ExtendedSrgb.getMinValue(0) == -0.799f && ColorSpaces::ExtendedSrgb.getMaxValue(0) == 2.399f);
    CHECK(ColorSpaces::LinearExtendedSrgb.getMinValue(0) == -0.5f && ColorSpaces::Aces.getMaxValue(0) == 65504.0f);
    // Wide: over 90% of NTSC 1953's area holding sRGB's, or a range past 0..1 both ways (Lab, XYZ, Oklab: always). As Compose
    // tells holding, NTSC 1953 and ProPhoto RGB do not (sRGB's blue past their blue's corner): not wide.
    bool wide[] = {false, false, true,  true,  false, true, true, true,  false, false,
                   true,  false, true,  true,  true,  true, false, true, true,  true};
    for (int id = 0; id < 20; ++id) CHECK(ColorSpaces::getColorSpace(id).isWideGamut() == wide[id]);
    for (int id = 0; id < 20; ++id) CHECK(ColorSpaces::getColorSpace(id).isSrgb() == (id == 0));
    // Compose decides by the primaries, white point, range and transfer functions, not the id.
    Rgb almost("Almost sRGB", kSrgbToXyz, [](double x) { return std::pow(x, 1.0 / 2.2); }, [](double x) { return std::pow(x, 2.2); });
    CHECK(!almost.isSrgb());
    Rgb same("Mine", kSrgbPrimariesxyY, Illuminant::D65, TransferParameters(2.4, 1 / 1.055, 0.055 / 1.055, 1 / 12.92, 0.04045));
    CHECK(same.isSrgb() && same.id() == ColorSpace::MinId && !same.isWideGamut());
    Rgb wider("Wider", kSrgbPrimariesxyY, Illuminant::D65, kIdentity, kIdentity, -1.0f, 2.0f);
    CHECK(wider.isWideGamut() && !wider.isSrgb());
}

TEST(rgb_color_spaces_make_composes_matrices_primaries_and_white_points) {
    Rgb fromMatrix("Test", kSrgbToXyz, kIdentity, kIdentity);
    CHECK(nearAll(fromMatrix.getTransform(), kSrgbToXyz, 1e-5f) && nearAll(fromMatrix.getInverseTransform(), kXyzToSrgb, 1e-5f));
    CHECK(nearAll(fromMatrix.getPrimaries(), kSrgbPrimariesxyY, 1e-5f));
    CHECK(near(fromMatrix.whitePoint().x, kSrgbWhitePointxyY.x, 1e-5f) && near(fromMatrix.whitePoint().y, kSrgbWhitePointxyY.y, 1e-5f));
    Rgb fromxyY("Test", kSrgbPrimariesxyY, kSrgbWhitePointxyY, kIdentity, kIdentity, 0.0f, 1.0f);
    CHECK(nearAll(fromxyY.getTransform(), kSrgbToXyz, 1e-5f) && nearAll(fromxyY.getInverseTransform(), kXyzToSrgb, 1e-5f));
    Rgb fromXyz("Test", kSrgbPrimariesXyz, kSrgbWhitePointXyz, kIdentity, kIdentity, 0.0f, 1.0f);
    CHECK(nearAll(fromXyz.getPrimaries(), kSrgbPrimariesxyY, 1e-3f) && near(fromXyz.whitePoint().x, 0.3127f, 1e-3f) &&
          near(fromXyz.whitePoint().y, 0.3290f, 1e-3f));
    CHECK(nearAll(fromXyz.getTransform(), kSrgbToXyz, 1e-5f) && nearAll(fromXyz.getInverseTransform(), kXyzToSrgb, 1e-5f));
    CHECK(ColorSpaces::Srgb.whitePoint() == Illuminant::D65 && nearAll(ColorSpaces::Srgb.primaries(), kSrgbPrimariesxyY, 1e-9f));
    CHECK(ColorSpaces::DciP3.whitePoint() == WhitePoint(0.314f, 0.351f) && ColorSpaces::ProPhotoRgb.whitePoint() == Illuminant::D50);
    // What Compose rejects.
    std::array<float, 6> zeros{};
    std::array<float, 7> seven{};
    CHECK(throwsInvalidArgument([&] { Rgb("", zeros, WhitePoint(0, 0), kIdentity, kIdentity, 0.0f, 1.0f); }));
    CHECK(throwsInvalidArgument([&] { Rgb("Test", seven, WhitePoint(0, 0), kIdentity, kIdentity, 0.0f, 1.0f); }));
    CHECK(throwsInvalidArgument([&] { Rgb("Test", zeros, WhitePoint(0, 0), kIdentity, kIdentity, 2.0f, 1.0f); }));
    CHECK(throwsInvalidArgument([&] { Rgb("Test", zeros, WhitePoint(0, 0), 0.0); }));  // a gamma of 0: a constant curve
    CHECK(throwsInvalidArgument([] { TransferParameters(2.4, 1, 0, 1, 1.5); }));         // d past 1
    CHECK(throwsInvalidArgument([] { TransferParameters(2.4, 1, 0, -1, 0.5); }));        // decreasing
    CHECK(throwsInvalidArgument([] { TransferParameters(std::nan(""), 1, 0, 1, 0.5); }));
    CHECK(!throwsInvalidArgument([] { TransferParameters(detail::TypePQish, -1.5, 1.8, 0.01, 18.8, -18.7, 6.2); }));  // PQ: d past 1 is fine
    // Degenerate primaries and white point are no error (the matrices are NaN).
    Rgb test("Test", zeros, WhitePoint(0, 0), kIdentity, kIdentity, 0.0f, 1.0f);
    CHECK(test.name() == "Test" && !test.isSrgb() && !test.isWideGamut());
    // The OETF and EOTF kept within the range.
    Rgb sqrtOetf("Test", zeros, WhitePoint(0, 0), [](double x) { return std::sqrt(x); }, kIdentity, 0.0f, 1.0f);
    Rgb squareEotf("Test", zeros, WhitePoint(0, 0), kIdentity, [](double x) { return x * x; }, 0.0f, 1.0f);
    CHECK(near(float(sqrtOetf.oetf()(0.25)), 0.5f, 1e-5f) && sqrtOetf.oetf()(4.0) == 1.0);
    CHECK(near(float(squareEotf.eotf()(0.25)), 0.0625f, 1e-5f));
    CHECK(squareEotf.eotf()(3.0) == 1.0 && squareEotf.eotf()(-1.0) == 0.0);
}

TEST(rgb_color_spaces_turn_colors_into_xyz_and_linear_as_composes) {
    const Rgb& srgb = ColorSpaces::Srgb;
    std::array<float, 3> xyz = srgb.toXyz(0.75f, 0.5f, 0.25f);
    CHECK(nearAll(xyz, {0.3012f, 0.2679f, 0.0840f}, 1e-3f));
    std::array<float, 3> v{0.75f, 0.5f, 0.25f};
    CHECK(&srgb.toXyz(v) == &v && nearAll(v, xyz, 1e-5f));  // in place
    CHECK(nearAll(srgb.fromXyz(0.3012f, 0.2679f, 0.0840f), {0.75f, 0.5f, 0.25f}, 1e-3f));
    CHECK(nearAll(srgb.fromLinear(0.0f, 0.5f, 1.0f), {0.0f, 0.7354f, 1.0f}, 1e-3f));
    CHECK(nearAll(srgb.toLinear(0.0f, 0.5f, 1.0f), {0.0f, 0.2140f, 1.0f}, 1e-3f));
    CHECK(nearAll(srgb.connect(ColorSpaces::LinearSrgb).transform(0.5f, 0.5f, 0.5f), {0.2140f, 0.2140f, 0.2140f}, 1e-4f));
    CHECK(nearAll(ColorSpaces::LinearSrgb.connect().transform(0.2140f, 0.5f, 1.0f), {0.5f, 0.7354f, 1.0f}, 1e-3f));
    // CIE XYZ as it is, within -2..2.
    CHECK(nearAll(ColorSpaces::CieXyz.toXyz(0.32f, 0.43f, 0.54f), {0.32f, 0.43f, 0.54f}, 1e-7f) &&
          nearAll(ColorSpaces::CieXyz.fromXyz(3.0f, -0.5f, -3.0f), {2.0f, -0.5f, -2.0f}, 1e-7f));
    for (int id = 0; id < 20; ++id) {
        const ColorSpace& space = ColorSpaces::getColorSpace(id);
        if (space.model() != ColorModel::Rgb) continue;
        const auto& rgb = static_cast<const Rgb&>(space);
        std::array<float, 3> l = rgb.toLinear(0.0f, 0.5f, 1.0f), c{0.25f, 0.5f, 0.75f};
        CHECK(nearAll(rgb.fromLinear(l), {0.0f, 0.5f, 1.0f}, 1e-3f));  // (Compose's idempotent transfer functions)
        CHECK(nearAll(rgb.fromXyz(rgb.toXyz(c)), {0.25f, 0.5f, 0.75f}, 1e-4f));
    }
    CHECK(ColorSpaces::Srgb.transferParameters() == TransferParameters(2.4, 1 / 1.055, 0.055 / 1.055, 1 / 12.92, 0.04045));
    CHECK(ColorSpaces::ExtendedSrgb.transferParameters() == ColorSpaces::Srgb.transferParameters());
    CHECK(ColorSpaces::AdobeRgb.transferParameters() == TransferParameters(2.2, 1.0, 0.0, 0.0, 0.0));  // a gamma's
    CHECK(ColorSpaces::Bt2020Pq.transferParameters()->gamma == detail::TypePQish);
    CHECK(ColorSpaces::Bt2020Hlg.transferParameters()->gamma == detail::TypeHLGish);
    // ExtendedSrgb keeps a negative value's sign through its transfer functions.
    CHECK(nearAll(ColorSpaces::ExtendedSrgb.toLinear(-0.5f, 0.5f, 2.0f), {-0.2140f, 0.2140f, 4.9538f}, 1e-3f));
}

TEST(connectors_turn_colors_between_spaces_as_composes) {
    Connector connector = ColorSpaces::Srgb.connect(ColorSpaces::DciP3);
    CHECK(&connector.source() == &ColorSpaces::Srgb && &connector.destination() == &ColorSpaces::DciP3 &&
          connector.renderIntent() == RenderIntent::Perceptual);
    connector = ColorSpaces::Srgb.connect(ColorSpaces::Srgb);
    CHECK(&connector.source() == &connector.destination() && connector.renderIntent() == RenderIntent::Relative);
    CHECK(&ColorSpaces::DciP3.connect().destination() == &ColorSpaces::Srgb);
    // The same white point: one matrix.
    CHECK(nearAll(ColorSpaces::Srgb.connect(ColorSpaces::AdobeRgb).transform(1.0f, 0.5f, 0.0f), {0.8912f, 0.4962f, 0.1164f}, 1e-3f));
    CHECK(nearAll(ColorSpaces::AdobeRgb.connect(ColorSpaces::Srgb).transform(0.8912f, 0.4962f, 0.1164f), {1.0f, 0.5f, 0.0f}, 1e-3f));
    std::array<float, 3> v{1.0f, 0.5f, 0.0f};
    CHECK(&ColorSpaces::Srgb.connect(ColorSpaces::AdobeRgb).transform(v) == &v && nearAll(v, {0.8912f, 0.4962f, 0.1164f}, 1e-3f));
    CHECK(nearAll(ColorSpaces::Srgb.connect(ColorSpaces::DisplayP3).transform(1.0f, 0.0f, 0.0f), {0.9175f, 0.2003f, 0.1386f}, 1e-3f));
    // Other white points: through D50 (Bradford), the absolute intent keeping the white point's color.
    CHECK(nearAll(ColorSpaces::Srgb.connect(ColorSpaces::ProPhotoRgb).transform(1.0f, 0.0f, 0.0f), {0.70226f, 0.2757f, 0.1036f}, 1e-4f));
    std::array<float, 3> relative = ColorSpaces::DciP3.connect(ColorSpaces::Srgb, RenderIntent::Relative).transform(0.9f, 0.9f, 0.9f);
    std::array<float, 3> absolute = ColorSpaces::DciP3.connect(ColorSpaces::Srgb, RenderIntent::Absolute).transform(0.9f, 0.9f, 0.9f);
    CHECK(nearAll(relative, {0.8862f, 0.8862f, 0.8862f}, 1e-4f) && nearAll(absolute, {0.8475f, 0.9217f, 0.8203f}, 1e-4f));
    CHECK(nearAll(ColorSpaces::Srgb.connect().transform(0.11112f, 0.22227f, 0.444448f), {0.11112f, 0.22227f, 0.444448f}, 1e-5f));
    CHECK(nearAll(ColorSpaces::DciP3.connect(ColorSpaces::DciP3).transform(1.0f, 0.0f, 0.0f), {1.0f, 0.0f, 0.0f}, 1e-3f));
    CHECK(nearAll(ColorSpaces::DciP3.connect().transform(0.6f, 0.9f, 0.7f),
                  ColorSpaces::DciP3.connect(ColorSpaces::Srgb).transform(0.6f, 0.9f, 0.7f), 1e-7f));
    // CIE L*a*b*, CIE XYZ and Oklab.
    Connector lab = ColorSpaces::CieLab.connect();
    CHECK(nearAll(lab.transform(100.0f, 0.0f, 0.0f), {1.0f, 1.0f, 1.0f}, 1e-3f));
    CHECK(nearAll(lab.transform(100.0f, 0.0f, 54.0f), {1.0f, 0.9925f, 0.5762f}, 1e-3f));
    lab = ColorSpaces::CieLab.connect(ColorSpaces::Srgb, RenderIntent::Absolute);
    CHECK(nearAll(lab.transform(100.0f, 0.0f, 0.0f), {1.0f, 0.9910f, 0.8651f}, 1e-3f));
    CHECK(nearAll(lab.transform(100.0f, 0.0f, 54.0f), {1.0f, 0.9853f, 0.4652f}, 1e-3f));
    CHECK(nearAll(ColorSpaces::Srgb.connect(ColorSpaces::CieLab).transform(1.0f, 1.0f, 1.0f), {100.0f, 0.0f, 0.0f}, 1e-2f));
    CHECK(nearAll(ColorSpaces::CieXyz.connect().transform(0.32f, 0.43f, 0.54f), {0.2280f, 0.7541f, 0.8453f}, 1e-3f));
    Connector oklab = ColorSpaces::Oklab.connect();
    CHECK(nearAll(oklab.transform(1.000f, -0.065f, 0.241f), {1.0f, 1.0f, 0.0f}, 1e-3f));
    CHECK(nearAll(oklab.transform(1.000f, -0.125f, -0.217f), {0.0f, 1.0f, 1.0f}, 1e-3f));
    CHECK(nearAll(oklab.transform(0.500f, 0.250f, 0.000f), {0.768f, 0.0f, 0.366f}, 1e-3f));
    CHECK(nearAll(oklab.transform(1.0f, 0.0f, 0.0f), {1.0f, 1.0f, 1.0f}, 1e-3f));
    CHECK(nearAll(oklab.transform(0.0f, 0.0f, 0.0f), {0.0f, 0.0f, 0.0f}, 1e-3f));
    CHECK(nearAll(ColorSpaces::Srgb.connect(ColorSpaces::Oklab).transform(1.0f, 0.0f, 0.0f), {0.6280f, 0.2249f, 0.1258f}, 1e-3f));
    std::array<float, 3> back = ColorSpaces::Srgb.connect(ColorSpaces::Oklab).transform(0.2f, 0.4f, 0.6f);
    CHECK(nearAll(oklab.transform(back), {0.2f, 0.4f, 0.6f}, 1e-4f));
}

TEST(connectors_of_built_in_spaces_are_kept_as_composes) {
    CHECK(ColorSpaces::Srgb.connect() == ColorSpaces::Srgb.connect() && &ColorSpaces::Srgb.connect().source() == &ColorSpaces::Srgb);
    Connector toOklab = ColorSpaces::Srgb.connect(ColorSpaces::Oklab);
    CHECK(toOklab == ColorSpaces::Srgb.connect(ColorSpaces::Oklab) && &toOklab.destination() == &ColorSpaces::Oklab &&
          toOklab.renderIntent() == RenderIntent::Perceptual);
    CHECK(ColorSpaces::Oklab.connect() == ColorSpaces::Oklab.connect() && &ColorSpaces::Oklab.connect().destination() == &ColorSpaces::Srgb);
    // By the two ids and the intent.
    Connector p3 = ColorSpaces::DisplayP3.connect(ColorSpaces::Srgb, RenderIntent::Absolute);
    CHECK(p3 == ColorSpaces::DisplayP3.connect(ColorSpaces::Srgb, RenderIntent::Absolute) && !(p3 == ColorSpaces::DisplayP3.connect()));
    // A user's space's: made anew each time, the same colors.
    Rgb mine("Mine", kSrgbPrimariesxyY, Illuminant::D50, 2.2);
    Connector a = mine.connect(), b = mine.connect();
    CHECK(!(a == b) && &a.source() == &mine && a.transform(0.3f, 0.6f, 0.9f) == b.transform(0.3f, 0.6f, 0.9f));
    std::array<float, 3> inMine = a.transform(0.3f, 0.6f, 0.9f);
    CHECK(nearAll(ColorSpaces::Srgb.connect(mine).transform(inMine), {0.3f, 0.6f, 0.9f}, 1e-4f));
}

TEST(color_spaces_adapt_to_white_points_as_composes) {
    std::shared_ptr<const ColorSpace> adapted = ColorSpaces::Srgb.adapt(Illuminant::D50);
    const auto& d50 = dynamic_cast<const Rgb&>(*adapted);
    std::array<float, 9> srgbD50{0.43602175f, 0.22247513f, 0.01392813f, 0.38510883f, 0.71690667f,
                                 0.09710153f, 0.14308129f, 0.06061824f, 0.71415880f};
    CHECK(nearAll(d50.getTransform(), srgbD50, 1e-7f));
    CHECK(nearAll(dynamic_cast<const Rgb&>(*ColorSpaces::Srgb.adapt(Illuminant::D50, Adaptation::Bradford)).getTransform(), srgbD50, 1e-7f));
    CHECK(d50.id() == ColorSpace::MinId && d50.name() == ColorSpaces::Srgb.name() && d50.whitePoint() == Illuminant::D50 && !d50.isSrgb());
    CHECK(d50.primaries() == ColorSpaces::Srgb.primaries() && d50.transferParameters() == ColorSpaces::Srgb.transferParameters());
    // Bradford's D65 to D50: the adapted matrix over sRGB's.
    std::array<float, 9> bradford{1.0478112f, 0.0295424f, -0.0092345f, 0.0228866f, 0.9904844f, 0.0150436f, -0.0501270f, -0.0170491f, 0.7521316f};
    std::array<float, 9> m{};
    const std::array<float, 9>&t = d50.transform(), &inv = ColorSpaces::Srgb.inverseTransform();
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r) m[c * 3 + r] = t[r] * inv[c * 3] + t[3 + r] * inv[c * 3 + 1] + t[6 + r] * inv[c * 3 + 2];
    CHECK(nearAll(m, bradford, 1e-4f));
    // The same white point, or not RGB: the space itself.
    CHECK(ColorSpaces::Srgb.adapt(Illuminant::D65).get() == &ColorSpaces::Srgb);
    CHECK(ColorSpaces::CieLab.adapt(Illuminant::D65).get() == &ColorSpaces::CieLab);
    // Von Kries and CIECAT02 adapt otherwise.
    std::shared_ptr<const ColorSpace> vonKriesD50 = ColorSpaces::Srgb.adapt(Illuminant::D50, Adaptation::VonKries);
    std::shared_ptr<const ColorSpace> ciecat02D50 = ColorSpaces::Srgb.adapt(Illuminant::D50, Adaptation::Ciecat02);
    const auto &vonKries = dynamic_cast<const Rgb&>(*vonKriesD50), &ciecat02 = dynamic_cast<const Rgb&>(*ciecat02D50);
    CHECK(!nearAll(vonKries.getTransform(), srgbD50, 1e-4f) && !nearAll(ciecat02.getTransform(), srgbD50, 1e-4f));
    CHECK(near(vonKries.transform()[1] + vonKries.transform()[4] + vonKries.transform()[7], 1.0f, 1e-5f));  // white's Y still 1
}

TEST(color_spaces_match_and_equal_as_composes) {
    for (int id = 0; id < 20; ++id) {
        const ColorSpace& space = ColorSpaces::getColorSpace(id);
        if (space.model() != ColorModel::Rgb || id == 2 || id == 3) continue;  // match() cannot tell the extended sRGBs
        std::shared_ptr<const ColorSpace> d50 = space.adapt(Illuminant::D50);
        const auto& rgb = dynamic_cast<const Rgb&>(*d50);
        CHECK(ColorSpaces::match(rgb.getTransform(), *rgb.transferParameters()) == &space);
    }
    CHECK(ColorSpaces::match(kSrgbToXyzD50, TransferParameters(2.4, 1 / 1.055, 0.055 / 1.055, 1 / 12.92, 0.04045)) == &ColorSpaces::Srgb);
    CHECK(ColorSpaces::match(kSrgbToXyzD50, TransferParameters(3.0, 1.0, 0.0, 0.0, 0.0)) == nullptr);
    // Equal: the same class, id, name and model, and an Rgb's white point, primaries, range and transfer parameters.
    CHECK(ColorSpaces::Srgb == ColorSpaces::Srgb && !(ColorSpaces::Srgb == ColorSpaces::LinearSrgb));
    CHECK(!(ColorSpaces::Srgb == ColorSpaces::CieLab));
    TransferParameters gamma22(2.2, 1.0, 0.0, 0.0, 0.0);
    Rgb a("A", kSrgbPrimariesxyY, Illuminant::D65, gamma22), b("A", kSrgbPrimariesxyY, Illuminant::D65, gamma22);
    Rgb c("C", kSrgbPrimariesxyY, Illuminant::D65, gamma22), d("A", kSrgbPrimariesxyY, Illuminant::D50, gamma22);
    CHECK(a == b && !(a == c) && !(a == d) && a == Rgb("A", kSrgbPrimariesxyY, Illuminant::D65, 2.2));
    // Without transfer parameters on either side, equal whatever the functions; on one side only, by the functions (Compose's).
    Rgb f("F", kSrgbPrimariesxyY, Illuminant::D65, kIdentity, kIdentity, 0.0f, 1.0f);
    Rgb g("F", kSrgbPrimariesxyY, Illuminant::D65, [](double x) { return x * x; }, kIdentity, 0.0f, 1.0f);
    Rgb withParameters("F", kSrgbPrimariesxyY, Illuminant::D65, 1.0);
    CHECK(f == g && !(f == withParameters) && !(withParameters == f));
    CHECK(near(kSrgbWhitePointXyz.x, 0.3127f, 1e-4f) && near(kSrgbWhitePointXyz.y, 0.3290f, 1e-4f));
    CHECK(WhitePoint(0.3f, 0.3f) == WhitePoint(0.3f, 0.3f) && !(WhitePoint(0.0f, 0.3f) == WhitePoint(-0.0f, 0.3f)));
}

// Color: Compose's 64 bits (ColorTest's numbers), its functions, and how it animates.
TEST(colors_pack_as_composes_64_bits) {
    // sRGB: 8 bits a channel in the upper 32, a half up; its components kept within 0..1.
    CHECK(Color(1, 0.5f, 0, 1).value() == uint64_t(0xFFFF8000u) << 32 && Color::argb(0xFFFF8000) == Color(1, 0.5f, 0, 1));
    CHECK(Color::hex(0xFF8000, 0.5f).value() == uint64_t(0x80FF8000u) << 32 && Color(0, 0, 0, 0.5f) == Color::argb(0x80000000));
    CHECK(Color(0, 0.5019608f, 0).green() == 0.5019608f && Color().value() == uint64_t(0xFF000000u) << 32);
    CHECK(Color(2, 0, 0).red() == 1 && Color(-1, 0, 0).red() == 0 && Color(0, 2, 0).green() == 1 && Color(0, -1, 0).green() == 0);
    CHECK(Color(0, 0, 2).blue() == 1 && Color(0, 0, -1).blue() == 0 && Color(0, 0, 0, 2).alpha() == 1 && Color(0, 0, 0, -1).alpha() == 0);
    CHECK(Color(NAN, 0, 0).red() == 0 && Color(1, 0, 0).isSrgb() && &Color(1, 0, 0).colorSpace() == &ColorSpaces::Srgb);
    // Another space: half floats at 48, 32 and 16, a 10-bit alpha at 6, the space's id.
    Color p3(0.15f, 0.2f, 0.3f, 0.5f, ColorSpaces::DisplayP3);
    CHECK(p3.value() == (uint64_t(detail::floatToHalf(0.15f)) << 48 | uint64_t(detail::floatToHalf(0.2f)) << 32 |
                         uint64_t(detail::floatToHalf(0.3f)) << 16 | uint64_t(512) << 6 | 7));
    CHECK(near(p3.red(), 0.15f, 0.0005f) && near(p3.green(), 0.2f, 0.0005f) && near(p3.blue(), 0.3f, 0.0005f) && p3.alpha() == 512.f / 1023);
    CHECK(!p3.isSrgb() && p3.colorSpace() == ColorSpaces::DisplayP3 && &p3.colorSpace() == &ColorSpaces::DisplayP3);
    Color aces(0.2f, 0.3f, 0.4f, 0.6f, ColorSpaces::Aces);
    CHECK(near(aces.red(), 0.2f, 0.0005f) && near(aces.green(), 0.3f, 0.0005f) && near(aces.blue(), 0.4f, 0.0005f));
    // Kept within the space's range: Display P3's 0..1, CIE Lab's L 0..100 and a, b -128..128.
    Color out(2, -1, 0.5f, 3, ColorSpaces::DisplayP3), lab(150, -200, 64, 1, ColorSpaces::CieLab);
    CHECK(out.red() == 1 && out.green() == 0 && out.blue() == 0.5f && out.alpha() == 1);
    CHECK(lab.red() == 100 && lab.green() == -128 && lab.blue() == 64 && lab.colorSpace() == ColorSpaces::CieLab);
    // A space of a built-in's numbers is sRGB if it is sRGB; another needs an id.
    Rgb mine("Mine", std::array<float, 6>{0.640f, 0.330f, 0.300f, 0.600f, 0.150f, 0.060f}, Illuminant::D65,
             TransferParameters(2.4, 1 / 1.055, 0.055 / 1.055, 1 / 12.92, 0.04045));
    CHECK(Color(1, 0.5f, 0, 1, mine) == Color(1, 0.5f, 0, 1));
    Rgb unknown("Unknown", std::array<float, 6>{0.680f, 0.320f, 0.265f, 0.690f, 0.150f, 0.060f}, Illuminant::D65, 2.2);
    bool threw = false;
    try {
        Color(1, 0, 0, 1, unknown);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);
    // copy: another alpha, the components as they are; or other components, in its space.
    CHECK(p3.copy(1).red() == p3.red() && p3.copy(1).alpha() == 1 && p3.copy(1).colorSpace() == ColorSpaces::DisplayP3);
    CHECK(Color(1, 0.5f, 0, 1).copy(0.5f) == Color::argb(0x80FF8000) && Color(1, 0.5f, 0, 1).copy(NAN).alpha() == 0);
    Color other = p3.copy(0.25f, 0.5f, 0.75f, 1);
    CHECK(other.colorSpace() == ColorSpaces::DisplayP3 && other.red() == 0.5f && other.green() == 0.75f && other.blue() == 1 &&
          other.alpha() == 256.f / 1023);
    // Unspecified: 0x10, no color in ColorSpaces::Unspecified, none of Transparent's.
    CHECK(colors::Unspecified.value() == 0x10 && colors::Unspecified.isUnspecified() && !colors::Unspecified.isSpecified());
    CHECK(colors::Red.isSpecified() && !colors::Red.isUnspecified() && colors::Unspecified != colors::Transparent);
    CHECK(Color(0, 0, 0, 0, ColorSpaces::Unspecified) == colors::Unspecified && colors::Transparent.toArgb() == colors::Unspecified.toArgb());
}

// What takes a color as sRGB takes another space's in sRGB: blending, color filters, HCT; and a
// bitmap says the space it was made in.
TEST(colors_of_other_spaces_are_taken_in_srgb) {
    Color p3(0.5f, 0.2f, 0.8f, 1, ColorSpaces::DisplayP3), srgb = p3.convert(ColorSpaces::Srgb), gray = Color::argb(0xFF808080);
    Color raw{p3.red(), p3.green(), p3.blue(), 1};  // (its numbers taken as sRGB's: another color)
    CHECK(srgb != raw);
    CHECK(blend(p3, gray, BlendMode::Multiply) == blend(srgb, gray, BlendMode::Multiply) &&
          blend(p3, gray, BlendMode::Multiply) != blend(raw, gray, BlendMode::Multiply));
    CHECK(blend(gray, p3, BlendMode::Screen) == blend(gray, srgb, BlendMode::Screen));
    CHECK(ColorMatrix().apply(p3) == srgb && ColorFilter::colorMatrix(ColorMatrix()).apply(p3) == srgb);
    CHECK(ColorFilter::lighting(p3, colors::Transparent).apply(colors::White) == ColorFilter::lighting(srgb, colors::Transparent).apply(colors::White));
    CHECK(ColorFilter::tint(p3, BlendMode::SrcIn).apply(colors::White) == srgb);
    CHECK(Hct::fromColor(p3) == Hct::fromColor(srgb) && !(Hct::fromColor(p3) == Hct::fromColor(raw)));
    CHECK(TonalPalette::fromSeed(p3) == TonalPalette::fromSeed(srgb));
    // ImageBitmap: the space it was made in (sRGB unless given).
    CHECK(ImageBitmap(4, 4, ImageBitmapConfig::Argb8888, true, ColorSpaces::DisplayP3).colorSpace() == ColorSpaces::DisplayP3);
    CHECK(&ImageBitmap(4, 4, ImageBitmapConfig::F16, true, ColorSpaces::LinearExtendedSrgb).colorSpace() == &ColorSpaces::LinearExtendedSrgb);
    CHECK(&ImageBitmap(4, 4).colorSpace() == &ColorSpaces::Srgb && &ImageBitmap().colorSpace() == &ColorSpaces::Srgb);
}

TEST(colors_keep_their_components_as_composes_half_floats) {
    CHECK(detail::floatToHalf(1) == 0x3c00 && detail::floatToHalf(0.5f) == 0x3800 && detail::floatToHalf(-2) == 0xc000);
    CHECK(detail::floatToHalf(0.1f) == 0x2e66 && detail::floatToHalf(1.f / 3) == 0x3555 && detail::floatToHalf(65504) == 0x7bff);
    CHECK(detail::floatToHalf(0) == 0 && detail::floatToHalf(-0.f) == 0x8000 && detail::floatToHalf(INFINITY) == 0x7c00 &&
          detail::floatToHalf(NAN) == 0x7e00);
    CHECK(detail::floatToHalf(1e-7f) == 0x0002 && detail::floatToHalf(1e-9f) == 0);  // subnormal; under the smallest
    CHECK(detail::floatToHalf(1e6f) == 0xc400);  // (Compose's overflow, bit for bit: an exponent of 0x31)
    CHECK(detail::halfToFloat(0x3c00) == 1 && detail::halfToFloat(0x3555) == 0.333251953125f && detail::halfToFloat(0xc000) == -2);
    CHECK(detail::halfToFloat(0x0001) == 5.9604645e-8f && detail::halfToFloat(0x8001) == -5.9604645e-8f && detail::halfToFloat(0x7bff) == 65504);
    CHECK(detail::halfToFloat(0x7c00) == INFINITY && std::isnan(detail::halfToFloat(0x7e00)) && std::signbit(detail::halfToFloat(0x8000)));
    for (uint32_t h = 0; h < 0x10000; ++h)  // every finite half back to itself
        if ((h & 0x7c00) != 0x7c00 && detail::floatToHalf(detail::halfToFloat(uint16_t(h))) != h) {
            CHECK(false);
            break;
        }
}

TEST(colors_convert_composite_and_measure_as_composes) {
    Color srgb = Color::argb(0xFFFF8000), adobe(0.8916f, 0.4980f, 0.1168f, 1, ColorSpaces::AdobeRgb);
    Color converted = srgb.convert(ColorSpaces::AdobeRgb);
    CHECK(converted.colorSpace() == ColorSpaces::AdobeRgb && near(converted.red(), adobe.red(), 0.0005f) &&
          near(converted.green(), adobe.green(), 0.0005f) && near(converted.blue(), adobe.blue(), 0.0005f) && converted.alpha() == 1);
    CHECK(srgb.toArgb() == 0xFFFF8000 && adobe.toArgb() == 0xFFFF8000 && srgb.convert(ColorSpaces::Srgb) == srgb);
    Color green = Color::argb(0xFF64B432), back = green.convert(ColorSpaces::CieLab).convert(ColorSpaces::Srgb);
    CHECK(near(back.red(), 100.f / 255, 0.01f) && near(back.green(), 180.f / 255, 0.01f) && near(back.blue(), 50.f / 255, 0.01f));
    CHECK(Color::argb(0x1F2B3D4E).convert(ColorSpaces::Oklab).convert(ColorSpaces::Srgb).toArgb() == 0x1F2B3D4E);
    // compositeOver: in the background's space.
    Color same = Color::argb(0x7f007f00).compositeOver(Color::argb(0x7f7f0000));
    CHECK(near(same.red(), 0.16f, 0.01f) && near(same.green(), 0.33f, 0.01f) && near(same.blue(), 0, 0.01f) && near(same.alpha(), 0.75f, 0.01f));
    Color p3 = Color::argb(0x7f007f00).compositeOver(Color(0.5f, 0, 0, 0.5f, ColorSpaces::DisplayP3));
    CHECK(p3.colorSpace() == ColorSpaces::DisplayP3 && near(p3.red(), 0.31f, 0.01f) && near(p3.green(), 0.33f, 0.01f) &&
          near(p3.blue(), 0.09f, 0.01f) && near(p3.alpha(), 0.75f, 0.01f));
    Color low = Color(0, 1, 0, 0.01f).compositeOver(Color(1, 0, 0, 0.01f));
    CHECK(near(low.red(), 0.5f, 0.01f) && near(low.green(), 0.5f, 0.01f) && near(low.blue(), 0, 0.01f) && near(low.alpha(), 0.01f, 0.02f));
    CHECK(Color::argb(0x00007f00).compositeOver(Color::argb(0x007f0000)) == Color(0, 0, 0, 0));
    // Of other alphas, each a half up in 8 bits: a quarter green over red; a half over a quarter.
    CHECK(Color(0, 1, 0, 0.25f).compositeOver(colors::Red) == Color::argb(0xFFBF4000));
    CHECK(Color(0, 1, 0, 0.5f).compositeOver(Color(1, 0, 0, 0.25f)) == Color::argb(0xA033CC00));
    // luminance: an RGB space's, its EOTF's.
    CHECK(colors::Black.luminance() == 0 && near(colors::Blue.luminance(), 0.0722f, 0.0005f) && near(colors::Red.luminance(), 0.2126f, 0.0005f));
    CHECK(near(colors::Green.luminance(), 0.7152f, 0.0005f) && colors::White.luminance() == 1);
    CHECK(near(Color::argb(0xFF808080).luminance(), 0.2159f, 0.0005f));  // (through sRGB's EOTF: 0x80 is a fifth of the light)
    CHECK(near(Color(1, 1, 1, 1, ColorSpaces::LinearSrgb).luminance(), 1, 1e-3f) && near(Color(0.5f, 0.5f, 0.5f, 1, ColorSpaces::LinearSrgb).luminance(), 0.5f, 1e-3f));
    bool threw = false;
    try {
        Color(50, 0, 0, 1, ColorSpaces::CieLab).luminance();
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);
}

TEST(colors_from_hsv_and_hsl_as_composes) {
    CHECK(Color::hsv(0, 0, 0, 0) == colors::Transparent && Color::hsv(0, 0, 0) == colors::Black && Color::hsv(120, 1, 0) == colors::Black);
    CHECK(Color::hsv(0, 0, 1) == colors::White && Color::hsv(240, 0, 1) == colors::White && Color::hsv(120, 0, 0.5f) == Color::argb(0xFF808080));
    CHECK(Color::hsv(0, 1, 1) == colors::Red && Color::hsv(60, 1, 1) == colors::Yellow && Color::hsv(120, 1, 1) == colors::Green);
    CHECK(Color::hsv(180, 1, 1) == colors::Cyan && Color::hsv(240, 1, 1) == colors::Blue && Color::hsv(300, 1, 1) == colors::Magenta &&
          Color::hsv(360, 1, 1) == colors::Red);
    CHECK(Color::hsl(0, 0, 0, 0) == colors::Transparent && Color::hsl(120, 1, 0) == colors::Black && Color::hsl(120, 1, 1) == colors::White);
    CHECK(Color::hsl(240, 0.5f, 1) == colors::White && Color::hsl(240, 0, 0.5f) == Color::argb(0xFF808080));
    CHECK(Color::hsl(0, 1, 0.5f) == colors::Red && Color::hsl(60, 1, 0.5f) == colors::Yellow && Color::hsl(120, 1, 0.5f) == colors::Green);
    CHECK(Color::hsl(180, 1, 0.5f) == colors::Cyan && Color::hsl(240, 1, 0.5f) == colors::Blue && Color::hsl(300, 1, 0.5f) == colors::Magenta &&
          Color::hsl(360, 1, 0.5f) == colors::Red);
    const Rgb& linear = ColorSpaces::LinearSrgb;
    CHECK(Color::hsv(120, 0, 1, 1, linear).convert(ColorSpaces::Srgb) == colors::White && Color::hsv(240, 0, 0.5f, 1, linear) == Color(0.5f, 0.5f, 0.5f, 1, linear));
    CHECK(Color::hsv(60, 1, 1, 1, linear) == Color(1, 1, 0, 1, linear) && Color::hsv(300, 1, 1, 1, linear) == Color(1, 0, 1, 1, linear));
    CHECK(Color::hsl(180, 1, 0.5f, 1, linear) == Color(0, 1, 1, 1, linear) && Color::hsl(0, 0, 0.5f, 1, linear) == Color(0.5f, 0.5f, 0.5f, 1, linear));
    int threw = 0;
    for (auto f : {+[] { Color::hsv(361, 0, 0); }, +[] { Color::hsv(0, 1.5f, 0); }, +[] { Color::hsv(0, 0, -1); }, +[] { Color::hsl(-1, 0, 0); },
                   +[] { Color::hsl(0, 0, 2); }, +[] { Color::hsv(NAN, 0, 0); }}) {
        try {
            f();
        } catch (const std::invalid_argument&) {
            ++threw;
        }
    }
    CHECK(threw == 6);
}

TEST(colors_lerp_in_oklab_as_composes) {
    // ColorTest's: red to blue at a thousandth at a time, as Compose makes them.
    static constexpr uint32_t expected[1001] = {
    0xff0000, 0xff0102, 0xfe0203, 0xfe0305, 0xfe0507, 0xfe0609, 0xfe070a, 0xfd080c, 0xfd090d, 0xfd0b0f, 0xfd0b10,
    0xfc0d11, 0xfc0e13, 0xfc0e13, 0xfc1015, 0xfc1116, 0xfb1117, 0xfb1218, 0xfb1319, 0xfb1319, 0xfa141a, 0xfa151b,
    0xfa151c, 0xfa161d, 0xf9171d, 0xf9181e, 0xf9181f, 0xf91920, 0xf91920, 0xf81a21, 0xf81a22, 0xf81b22, 0xf81b23,
    0xf71c24, 0xf71d24, 0xf71d25, 0xf71d26, 0xf71e26, 0xf61e27, 0xf61f27, 0xf61f28, 0xf62028, 0xf52029, 0xf5212a,
    0xf5212a, 0xf5222b, 0xf4222b, 0xf4222c, 0xf4232c, 0xf4232d, 0xf4232d, 0xf3242e, 0xf3242e, 0xf3252f, 0xf3252f,
    0xf22530, 0xf22630, 0xf22631, 0xf22631, 0xf22732, 0xf12732, 0xf12833, 0xf12833, 0xf12833, 0xf02934, 0xf02935,
    0xf02935, 0xf02935, 0xef2a36, 0xef2a36, 0xef2b37, 0xef2b37, 0xef2b37, 0xee2b38, 0xee2c38, 0xee2c39, 0xee2c39,
    0xed2c3a, 0xed2d3a, 0xed2d3a, 0xed2d3b, 0xed2e3b, 0xec2e3b, 0xec2e3c, 0xec2f3c, 0xec2f3d, 0xeb2f3d, 0xeb2f3e,
    0xeb2f3e, 0xeb303e, 0xea303f, 0xea303f, 0xea313f, 0xea3140, 0xea3140, 0xe93141, 0xe93141, 0xe93241, 0xe93242,
    0xe83242, 0xe83342, 0xe83343, 0xe83343, 0xe73343, 0xe73344, 0xe73444, 0xe73444, 0xe63445, 0xe63445, 0xe63546,
    0xe63546, 0xe63546, 0xe53547, 0xe53547, 0xe53647, 0xe53648, 0xe43648, 0xe43648, 0xe43648, 0xe43749, 0xe43749,
    0xe33749, 0xe3374a, 0xe3384a, 0xe3384a, 0xe2384b, 0xe2384b, 0xe2384b, 0xe2384c, 0xe1394c, 0xe1394c, 0xe1394d,
    0xe1394d, 0xe1394d, 0xe03a4e, 0xe03a4e, 0xe03a4e, 0xe03a4f, 0xdf3a4f, 0xdf3b4f, 0xdf3b50, 0xdf3b50, 0xdf3b50,
    0xde3b50, 0xde3b51, 0xde3c51, 0xde3c51, 0xdd3c52, 0xdd3c52, 0xdd3c52, 0xdd3c53, 0xdd3d53, 0xdc3d53, 0xdc3d53,
    0xdc3d54, 0xdc3d54, 0xdb3d54, 0xdb3d55, 0xdb3e55, 0xdb3e55, 0xda3e55, 0xda3e56, 0xda3e56, 0xda3e56, 0xda3f57,
    0xd93f57, 0xd93f57, 0xd93f57, 0xd93f58, 0xd83f58, 0xd84058, 0xd84059, 0xd84059, 0xd84059, 0xd74059, 0xd7405a,
    0xd7405a, 0xd7415a, 0xd6415b, 0xd6415b, 0xd6415b, 0xd6415b, 0xd5415c, 0xd5415c, 0xd5425c, 0xd5425c, 0xd5425d,
    0xd4425d, 0xd4425d, 0xd4425e, 0xd4425e, 0xd3425e, 0xd3435e, 0xd3435f, 0xd3435f, 0xd2435f, 0xd2435f, 0xd24360,
    0xd24360, 0xd24360, 0xd14460, 0xd14461, 0xd14461, 0xd14461, 0xd04461, 0xd04462, 0xd04462, 0xd04462, 0xcf4562,
    0xcf4563, 0xcf4563, 0xcf4563, 0xcf4564, 0xce4564, 0xce4564, 0xce4564, 0xce4565, 0xcd4665, 0xcd4665, 0xcd4665,
    0xcd4666, 0xcc4666, 0xcc4666, 0xcc4666, 0xcc4667, 0xcc4767, 0xcb4767, 0xcb4767, 0xcb4768, 0xcb4768, 0xca4768,
    0xca4768, 0xca4769, 0xca4769, 0xca4769, 0xc94769, 0xc9486a, 0xc9486a, 0xc9486a, 0xc8486a, 0xc8486a, 0xc8486b,
    0xc8486b, 0xc7486b, 0xc7486c, 0xc7496c, 0xc7496c, 0xc7496c, 0xc6496d, 0xc6496d, 0xc6496d, 0xc6496d, 0xc5496d,
    0xc5496e, 0xc5496e, 0xc5496e, 0xc54a6e, 0xc44a6f, 0xc44a6f, 0xc44a6f, 0xc44a6f, 0xc34a70, 0xc34a70, 0xc34a70,
    0xc34a70, 0xc24a70, 0xc24a71, 0xc24b71, 0xc24b71, 0xc24b71, 0xc14b72, 0xc14b72, 0xc14b72, 0xc14b72, 0xc04b73,
    0xc04b73, 0xc04b73, 0xc04b73, 0xc04b74, 0xbf4b74, 0xbf4c74, 0xbf4c74, 0xbf4c74, 0xbe4c75, 0xbe4c75, 0xbe4c75,
    0xbe4c75, 0xbd4c76, 0xbd4c76, 0xbd4c76, 0xbd4c76, 0xbc4c77, 0xbc4c77, 0xbc4c77, 0xbc4d77, 0xbc4d78, 0xbb4d78,
    0xbb4d78, 0xbb4d78, 0xbb4d78, 0xba4d79, 0xba4d79, 0xba4d79, 0xba4d79, 0xb94d79, 0xb94d7a, 0xb94d7a, 0xb94d7a,
    0xb94e7a, 0xb84e7b, 0xb84e7b, 0xb84e7b, 0xb84e7b, 0xb74e7b, 0xb74e7c, 0xb74e7c, 0xb74e7c, 0xb74e7c, 0xb64e7d,
    0xb64e7d, 0xb64e7d, 0xb64e7d, 0xb54e7e, 0xb54f7e, 0xb54e7e, 0xb54f7e, 0xb44f7e, 0xb44f7f, 0xb44f7f, 0xb44f7f,
    0xb44f7f, 0xb34f80, 0xb34f80, 0xb34f80, 0xb34f80, 0xb24f80, 0xb24f81, 0xb24f81, 0xb24f81, 0xb24f81, 0xb14f81,
    0xb14f82, 0xb15082, 0xb15082, 0xb05082, 0xb05083, 0xb05083, 0xb05083, 0xb05083, 0xaf5083, 0xaf5084, 0xaf5084,
    0xae5084, 0xae5084, 0xae5084, 0xae5085, 0xae5085, 0xad5085, 0xad5085, 0xad5086, 0xad5086, 0xac5086, 0xac5086,
    0xac5086, 0xac5187, 0xab5087, 0xab5187, 0xab5187, 0xab5187, 0xab5188, 0xaa5188, 0xaa5188, 0xaa5188, 0xaa5189,
    0xa95189, 0xa95189, 0xa95189, 0xa95189, 0xa9518a, 0xa8518a, 0xa8518a, 0xa8518a, 0xa8518a, 0xa7518b, 0xa7518b,
    0xa7518b, 0xa7518b, 0xa6518b, 0xa6518c, 0xa6518c, 0xa6518c, 0xa6528c, 0xa5528d, 0xa5528d, 0xa5528d, 0xa5528d,
    0xa4528d, 0xa4528e, 0xa4528e, 0xa4528e, 0xa4528e, 0xa3528e, 0xa3528f, 0xa3528f, 0xa2528f, 0xa2528f, 0xa2528f,
    0xa25290, 0xa25290, 0xa15290, 0xa15290, 0xa15290, 0xa15291, 0xa05291, 0xa05291, 0xa05291, 0xa05291, 0xa05292,
    0x9f5292, 0x9f5292, 0x9f5292, 0x9f5292, 0x9e5293, 0x9e5293, 0x9e5293, 0x9e5293, 0x9d5293, 0x9d5294, 0x9d5394,
    0x9d5294, 0x9d5394, 0x9c5395, 0x9c5395, 0x9c5395, 0x9c5395, 0x9b5395, 0x9b5396, 0x9b5396, 0x9b5396, 0x9b5396,
    0x9a5396, 0x9a5397, 0x9a5397, 0x9a5397, 0x995397, 0x995397, 0x995398, 0x995398, 0x985398, 0x985398, 0x985398,
    0x985398, 0x975399, 0x975399, 0x975399, 0x975399, 0x97539a, 0x96539a, 0x96539a, 0x96539a, 0x96539a, 0x95539b,
    0x95539b, 0x95539b, 0x95539b, 0x94539b, 0x94539c, 0x94539c, 0x94539c, 0x94539c, 0x93539c, 0x93539d, 0x93539d,
    0x93539d, 0x92539d, 0x92539d, 0x92539d, 0x92539e, 0x92539e, 0x91539e, 0x91539e, 0x91539f, 0x90539f, 0x90539f,
    0x90539f, 0x90539f, 0x9053a0, 0x8f53a0, 0x8f53a0, 0x8f53a0, 0x8f53a0, 0x8e53a1, 0x8e53a1, 0x8e53a1, 0x8e53a1,
    0x8e53a1, 0x8d53a1, 0x8d53a2, 0x8d53a2, 0x8d53a2, 0x8c53a2, 0x8c53a2, 0x8c53a3, 0x8c53a3, 0x8b53a3, 0x8b53a3,
    0x8b53a4, 0x8b53a4, 0x8b53a4, 0x8a53a4, 0x8a53a4, 0x8a53a4, 0x8a53a5, 0x8953a5, 0x8953a5, 0x8953a5, 0x8953a5,
    0x8853a6, 0x8853a6, 0x8853a6, 0x8853a6, 0x8753a6, 0x8753a7, 0x8753a7, 0x8753a7, 0x8753a7, 0x8653a7, 0x8653a8,
    0x8653a8, 0x8653a8, 0x8553a8, 0x8553a8, 0x8553a8, 0x8553a9, 0x8453a9, 0x8453a9, 0x8453a9, 0x8453a9, 0x8353aa,
    0x8353aa, 0x8353aa, 0x8353aa, 0x8353ab, 0x8252ab, 0x8253ab, 0x8253ab, 0x8252ab, 0x8152ab, 0x8152ac, 0x8152ac,
    0x8152ac, 0x8052ac, 0x8052ac, 0x8052ad, 0x8052ad, 0x8052ad, 0x7f52ad, 0x7f52ad, 0x7f52ae, 0x7f52ae, 0x7e52ae,
    0x7e52ae, 0x7e52ae, 0x7e52ae, 0x7d52af, 0x7d52af, 0x7d52af, 0x7d52af, 0x7c52af, 0x7c52b0, 0x7c52b0, 0x7c52b0,
    0x7c52b0, 0x7b52b0, 0x7b52b1, 0x7b52b1, 0x7b52b1, 0x7a52b1, 0x7a52b1, 0x7a52b2, 0x7a52b2, 0x7952b2, 0x7952b2,
    0x7952b2, 0x7951b2, 0x7851b3, 0x7851b3, 0x7851b3, 0x7851b3, 0x7851b4, 0x7751b4, 0x7751b4, 0x7751b4, 0x7751b4,
    0x7651b4, 0x7651b5, 0x7651b5, 0x7651b5, 0x7551b5, 0x7551b5, 0x7551b6, 0x7551b6, 0x7451b6, 0x7451b6, 0x7451b6,
    0x7451b7, 0x7451b7, 0x7351b7, 0x7351b7, 0x7351b7, 0x7351b7, 0x7251b8, 0x7250b8, 0x7250b8, 0x7250b8, 0x7150b8,
    0x7150b9, 0x7150b9, 0x7150b9, 0x7050b9, 0x7050b9, 0x7050b9, 0x7050ba, 0x6f50ba, 0x6f50ba, 0x6f50ba, 0x6f50ba,
    0x6f50bb, 0x6e50bb, 0x6e50bb, 0x6e50bb, 0x6e50bb, 0x6d50bc, 0x6d50bc, 0x6d4fbc, 0x6d4fbc, 0x6c4fbc, 0x6c4fbc,
    0x6c4fbd, 0x6c4fbd, 0x6b4fbd, 0x6b4fbd, 0x6b4fbe, 0x6b4fbe, 0x6a4fbe, 0x6a4fbe, 0x6a4fbe, 0x6a4fbe, 0x694fbf,
    0x694fbf, 0x694fbf, 0x694fbf, 0x694fbf, 0x684fc0, 0x684ec0, 0x684ec0, 0x684ec0, 0x674ec0, 0x674ec1, 0x674ec1,
    0x674ec1, 0x664ec1, 0x664ec1, 0x664ec1, 0x664ec2, 0x654ec2, 0x654ec2, 0x654ec2, 0x654ec2, 0x654ec3, 0x644dc3,
    0x644dc3, 0x644dc3, 0x634dc3, 0x634dc3, 0x634dc4, 0x634dc4, 0x634dc4, 0x624dc4, 0x624dc4, 0x624dc5, 0x624dc5,
    0x614dc5, 0x614dc5, 0x614cc5, 0x614cc6, 0x604cc6, 0x604cc6, 0x604cc6, 0x604cc6, 0x5f4cc6, 0x5f4cc7, 0x5f4cc7,
    0x5f4cc7, 0x5e4cc7, 0x5e4cc7, 0x5e4cc8, 0x5e4cc8, 0x5d4cc8, 0x5d4bc8, 0x5d4bc8, 0x5d4bc8, 0x5c4bc9, 0x5c4bc9,
    0x5c4bc9, 0x5c4bc9, 0x5b4bc9, 0x5b4bca, 0x5b4bca, 0x5b4bca, 0x5b4bca, 0x5a4bca, 0x5a4aca, 0x5a4acb, 0x5a4acb,
    0x594acb, 0x594acb, 0x594acb, 0x594acc, 0x584acc, 0x584acc, 0x584acc, 0x584acc, 0x574acc, 0x5749cd, 0x5749cd,
    0x5749cd, 0x5649cd, 0x5649cd, 0x5649ce, 0x5649ce, 0x5549ce, 0x5549ce, 0x5549ce, 0x5549cf, 0x5449cf, 0x5448cf,
    0x5448cf, 0x5448cf, 0x5348cf, 0x5348d0, 0x5348d0, 0x5348d0, 0x5248d0, 0x5248d0, 0x5248d1, 0x5247d1, 0x5147d1,
    0x5147d1, 0x5147d1, 0x5147d1, 0x5047d2, 0x5047d2, 0x5047d2, 0x5047d2, 0x4f47d2, 0x4f46d3, 0x4f46d3, 0x4f46d3,
    0x4e46d3, 0x4e46d3, 0x4e46d4, 0x4e46d4, 0x4d46d4, 0x4d46d4, 0x4d46d4, 0x4d45d4, 0x4c45d5, 0x4c45d5, 0x4c45d5,
    0x4c45d5, 0x4b45d5, 0x4b45d5, 0x4b45d6, 0x4b45d6, 0x4a44d6, 0x4a44d6, 0x4a44d6, 0x4a44d7, 0x4944d7, 0x4944d7,
    0x4944d7, 0x4944d7, 0x4843d8, 0x4843d8, 0x4843d8, 0x4843d8, 0x4743d8, 0x4743d9, 0x4743d9, 0x4743d9, 0x4643d9,
    0x4642d9, 0x4642d9, 0x4642da, 0x4542da, 0x4542da, 0x4542da, 0x4542da, 0x4442da, 0x4441db, 0x4441db, 0x4341db,
    0x4341db, 0x4341db, 0x4341dc, 0x4241dc, 0x4241dc, 0x4240dc, 0x4240dc, 0x4140dc, 0x4140dd, 0x4140dd, 0x4140dd,
    0x4040dd, 0x403fdd, 0x403fde, 0x403fde, 0x3f3fde, 0x3f3fde, 0x3f3fde, 0x3f3fdf, 0x3e3edf, 0x3e3edf, 0x3e3edf,
    0x3d3edf, 0x3d3edf, 0x3d3ee0, 0x3d3ee0, 0x3c3de0, 0x3c3de0, 0x3c3de0, 0x3c3de0, 0x3b3de1, 0x3b3de1, 0x3b3de1,
    0x3b3ce1, 0x3a3ce1, 0x3a3ce2, 0x3a3ce2, 0x393ce2, 0x393ce2, 0x393be2, 0x393be3, 0x383be3, 0x383be3, 0x383be3,
    0x383be3, 0x373ae3, 0x373ae4, 0x373ae4, 0x363ae4, 0x363ae4, 0x363ae4, 0x3639e4, 0x3539e5, 0x3539e5, 0x3539e5,
    0x3539e5, 0x3439e5, 0x3438e6, 0x3438e6, 0x3338e6, 0x3338e6, 0x3338e6, 0x3337e6, 0x3237e7, 0x3237e7, 0x3237e7,
    0x3137e7, 0x3137e7, 0x3136e8, 0x3136e8, 0x3036e8, 0x3036e8, 0x3036e8, 0x3035e8, 0x2f35e9, 0x2f35e9, 0x2f35e9,
    0x2e35e9, 0x2e34e9, 0x2e34ea, 0x2e34ea, 0x2d34ea, 0x2d34ea, 0x2d33ea, 0x2c33eb, 0x2c33eb, 0x2c33eb, 0x2b32eb,
    0x2b32eb, 0x2b32eb, 0x2b32ec, 0x2a32ec, 0x2a31ec, 0x2a31ec, 0x2931ec, 0x2931ec, 0x2931ed, 0x2930ed, 0x2830ed,
    0x2830ed, 0x2830ed, 0x272fee, 0x272fee, 0x272fee, 0x262fee, 0x262eee, 0x262eef, 0x252eef, 0x252def, 0x252def,
    0x252def, 0x242def, 0x242cf0, 0x242cf0, 0x232cf0, 0x232cf0, 0x232bf0, 0x222bf1, 0x222bf1, 0x222bf1, 0x212af1,
    0x212af1, 0x212af1, 0x202af1, 0x2029f2, 0x2029f2, 0x1f29f2, 0x1f28f2, 0x1f28f2, 0x1e28f3, 0x1e27f3, 0x1e27f3,
    0x1d27f3, 0x1d27f3, 0x1d26f3, 0x1c26f4, 0x1c25f4, 0x1c25f4, 0x1b25f4, 0x1b25f4, 0x1b24f5, 0x1a24f5, 0x1a24f5,
    0x1923f5, 0x1923f5, 0x1922f6, 0x1822f6, 0x1822f6, 0x1821f6, 0x1721f6, 0x1720f6, 0x1620f7, 0x1620f7, 0x161ff7,
    0x151ff7, 0x151ef7, 0x141ef8, 0x141ef8, 0x141df8, 0x131df8, 0x131cf8, 0x121cf8, 0x121bf9, 0x111bf9, 0x111af9,
    0x111af9, 0x1019f9, 0x1019fa, 0x0f18fa, 0x0f18fa, 0x0e17fa, 0x0e17fa, 0x0d16fa, 0x0d15fb, 0x0c15fb, 0x0c14fb,
    0x0b14fb, 0x0b13fb, 0x0a12fc, 0x0a11fc, 0x0911fc, 0x0810fc, 0x080ffc, 0x070efc, 0x070dfd, 0x060dfd, 0x060cfd,
    0x050bfd, 0x0509fd, 0x0409fe, 0x0308fe, 0x0307fe, 0x0206fe, 0x0204fe, 0x0103fe, 0x0102fe, 0x0001ff, 0x0000ff
    };
    int off = 0, worst = 0;
    for (int i = 0; i <= 1000; ++i) {
        uint32_t got = lerp(colors::Red, colors::Blue, float(i) / 1000).toArgb();
        int d = 0;
        for (int shift : {0, 8, 16}) d = std::max(d, std::abs(int(got >> shift & 0xff) - int(expected[i] >> shift & 0xff)));
        off += d != 0, worst = std::max(worst, d);
        CHECK(got >> 24 == 0xff);
    }
    CHECK(worst < 2 && off <= 1);  // (as ColorTest allows, within a unit; here one of them is)
    // As ColorTest works it out: each Oklab component along, back in sRGB; alpha along too.
    Color redOklab = colors::Red.convert(ColorSpaces::Oklab), greenOklab = colors::Green.convert(ColorSpaces::Oklab);
    bool same = true;
    for (int i = 0; i <= 255; ++i) {
        float t = float(i) / 255;
        Color want = Color(lerp(redOklab.red(), greenOklab.red(), t), lerp(redOklab.green(), greenOklab.green(), t),
                           lerp(redOklab.blue(), greenOklab.blue(), t), 1, ColorSpaces::Oklab)
                         .convert(ColorSpaces::Srgb);
        same = same && lerp(colors::Red, colors::Green, t).toArgb() == want.toArgb() &&
               lerp(colors::Red, colors::Red.copy(0), t).toArgb() == colors::Red.copy(lerp(1.f, 0.f, t)).toArgb();
    }
    CHECK(same);
    // Within 0..1 (an easing's overshoot), in the stop's space.
    CHECK(lerp(colors::Red, colors::Blue, 1.5f) == lerp(colors::Red, colors::Blue, 1) && lerp(colors::Red, colors::Blue, -1) == lerp(colors::Red, colors::Blue, 0));
    Color p3 = lerp(colors::Red, Color(0, 0, 1, 1, ColorSpaces::DisplayP3), 0.5f);
    CHECK(p3.colorSpace() == ColorSpaces::DisplayP3 && lerp(colors::Black, colors::White, 0.5f).toArgb() == 0xFF636363);
}

TEST(colors_animate_in_oklab_as_composes_vector_converter) {
    // Black to white: Oklab's L along (0.5: a linear 0.125, 0x63 in sRGB), not sRGB's numbers (0x80).
    CHECK(detail::animatedColor(colors::Black, colors::White, 0.5f).toArgb() == 0xFF636363);
    // Past the target, as a spring overshoots: L kept within 0..1, a and b within -0.5..0.5, alpha within 0..1.
    Color over = detail::animatedColor(colors::Black, colors::White, 1.5f), under = detail::animatedColor(colors::White, colors::Black, 1.5f);
    CHECK(over.toArgb() == 0xFFFFFFFF && under.toArgb() == 0xFF000000);
    Color redOklab = colors::Red.convert(ColorSpaces::Oklab), blueOklab = colors::Blue.convert(ColorSpaces::Oklab);
    Color past(lerp(blueOklab.red(), redOklab.red(), 3.f), 0.5f, 0.5f, 1, ColorSpaces::Oklab);  // (a and b past 0.5 three times as far)
    CHECK(lerp(blueOklab.green(), redOklab.green(), 3.f) > 0.5f && lerp(blueOklab.blue(), redOklab.blue(), 3.f) > 0.5f);
    CHECK(detail::animatedColor(colors::Blue, colors::Red, 3) == past.convert(ColorSpaces::Srgb));
    CHECK(detail::animatedColor(colors::Red.copy(0), colors::Red, 2).alpha() == 1 && detail::animatedColor(colors::Red, colors::Red.copy(0), 2).alpha() == 0);
    CHECK(detail::animatedColor(colors::Red, Color(0, 0, 1, 1, ColorSpaces::DisplayP3), 0.25f).colorSpace() == ColorSpaces::DisplayP3);
    // animateColorAsState goes so: halfway along a linear tween, L halfway.
    auto target = std::make_shared<MutableState<Color>>(mutableStateOf(colors::Black));
    auto seen = std::make_shared<Color>();
    KompozTestRule rule([target, seen] { *seen = animateColorAsState(target->get(), tween(32, 0, LinearEasing)); });
    target->set(colors::White);
    rule.advanceFrame();  // the frame that sees the new target
    rule.advanceFrame();  // 16 of 32 ms
    CHECK(seen->toArgb() == 0xFF636363);
    rule.waitForIdle();
    CHECK(*seen == colors::White);
    // A spring past its target, each frame as its progress has it (not held at the target, as a
    // lerp's fraction is): white to gray goes darker than gray as it bounces.
    AnimationSpec bouncy = spring(Spring::DampingRatioHighBouncy, Spring::StiffnessMedium);
    const Color gray = Color::argb(0xFF808080);
    auto to = std::make_shared<MutableState<Color>>(mutableStateOf(colors::White));
    auto got = std::make_shared<Color>();
    KompozTestRule springy([to, got, bouncy] { *got = animateColorAsState(to->get(), bouncy); });
    to->set(gray);
    springy.advanceFrame();  // the frame that sees the new target
    bool asProgress = true, darker = false;
    for (int frame = 1; frame < 60; ++frame) {
        springy.advanceFrame();
        bool finished = false;
        float p = bouncy.progress(16.f * float(frame), finished);
        if (finished) break;
        asProgress = asProgress && *got == detail::animatedColor(colors::White, gray, p);
        darker = darker || got->red() < gray.red();
    }
    CHECK(asProgress && darker);
    // An infinite transition's too, along an easing past its end: a state read and a value.
    Easing beyond{0.3f, 0.f, 0.4f, 1.8f};
    auto stateDarker = std::make_shared<bool>(false), valueDarker = std::make_shared<bool>(false);
    KompozTestRule endless([&, stateDarker, valueDarker] {
        auto t = rememberInfiniteTransition();
        auto shade = t.animateColor(colors::White, gray, infiniteRepeatable(tween(400, 0, beyond)));
        Color value = t.animateColor(colors::White, gray, infiniteRepeatable(tween(400, 0, beyond)));
        *valueDarker = *valueDarker || value.red() < gray.red();
        Box(Modifier().size(10).drawBehind([shade, stateDarker, gray](DrawScope&) { *stateDarker = *stateDarker || shade.get().red() < gray.red(); }));
    });
    for (int frame = 0; frame < 30; ++frame) {
        endless.advanceFrame();
        testing::RecordingCanvas canvas;
        endless.host().draw(canvas);
    }
    CHECK(*stateDarker && *valueDarker);
}

bool nearColor(Color a, Color b, float tolerance = 2.f / 255) {  // (within two of 8 bits: in and out of 8 bits a channel)
    return near(a.red(), b.red(), tolerance) && near(a.green(), b.green(), tolerance) && near(a.blue(), b.blue(), tolerance) && near(a.alpha(), b.alpha(), tolerance);
}

TEST(color_filters_tint_matrices_and_lighting) {
    Color red{1, 0, 0, 0.5f}, blue{0, 0, 1, 1}, halfBlue{0, 0, 1, 0.5f};
    CHECK(nearColor(ColorFilter::tint(blue).apply(red), Color{0, 0, 1, 0.5f}));             // SrcIn: its shape in the color
    CHECK(nearColor(ColorFilter::tint(halfBlue, BlendMode::SrcAtop).apply(Color{1, 0, 0, 1}), Color{0.5f, 0, 0.5f, 1}));
    CHECK(nearColor(ColorFilter::tint(halfBlue, BlendMode::Src).apply(red), halfBlue));
    CHECK(nearColor(ColorFilter::tint(halfBlue, BlendMode::DstIn).apply(Color{1, 0, 0, 1}), Color{1, 0, 0, 0.5f}));
    CHECK(nearColor(ColorFilter::tint(Color{0.5f, 1, 1, 1}, BlendMode::Modulate).apply(Color{1, 0.5f, 0, 1}), Color{0.5f, 0.5f, 0, 1}));
    CHECK(nearColor(ColorFilter::tint(Color{0.5f, 0.5f, 0.5f, 1}, BlendMode::Multiply).apply(Color{1, 1, 0, 1}), Color{0.5f, 0.5f, 0, 1}));
    CHECK(nearColor(ColorFilter::tint(Color{0.5f, 0.5f, 0.5f, 1}, BlendMode::Screen).apply(Color{1, 0, 0, 1}), Color{1, 0.5f, 0.5f, 1}));
    CHECK(nearColor(ColorFilter::tint(Color{0.5f, 0.5f, 0.5f, 1}, BlendMode::Darken).apply(Color{1, 0, 0, 1}), Color{0.5f, 0, 0, 1}));
    CHECK(nearColor(ColorFilter::tint(Color{0.5f, 0.5f, 0.5f, 1}, BlendMode::Lighten).apply(Color{1, 0, 0, 1}), Color{1, 0.5f, 0.5f, 1}));
    CHECK(nearColor(ColorFilter::tint(Color{0.5f, 0.5f, 0.5f, 1}, BlendMode::Plus).apply(Color{0.75f, 0, 0, 1}), Color{1, 0.5f, 0.5f, 1}));
    CHECK(nearColor(ColorFilter::tint(halfBlue, BlendMode::SrcOver).apply(Color{1, 0, 0, 1}), Color{0.5f, 0, 0.5f, 1}));
    CHECK(nearColor(ColorFilter::tint(blue).apply(Color{1, 0, 0, 0}), Color{0, 0, 0, 0}));  // nothing there: nothing
    ColorMatrix gray;
    gray.setToSaturation(0);
    CHECK(nearColor(ColorFilter::colorMatrix(gray).apply(Color{1, 0, 0, 1}), Color{0.213f, 0.213f, 0.213f, 1}));
    ColorMatrix scale;
    scale.setToScale(0.5f, 1, 1, 1);
    scale.timesAssign(gray);  // gray first, then halve the red
    CHECK(nearColor(scale.apply(Color{0, 1, 0, 1}), Color{0.3575f, 0.715f, 0.715f, 1}));
    scale.reset();
    CHECK(scale == ColorMatrix{});
    CHECK(nearColor(ColorFilter::lighting(Color{0.5f, 1, 1, 1}, Color{0.1f, 0.25f, 0, 0}).apply(Color{1, 0.5f, 0, 0.8f}), Color{0.6f, 0.75f, 0, 0.8f}));
    // Where it matters that the colors are premultiplied, and what each mode does with alpha.
    CHECK(nearColor(ColorFilter::tint(Color{0, 0, 0.4f, 1}).apply(Color{1, 0, 0, 0.5f}), Color{0, 0, 0.4f, 0.5f}));
    CHECK(nearColor(ColorFilter::tint(Color{0.5f, 0.5f, 0.5f, 0.5f}, BlendMode::Multiply).apply(Color{1, 1, 0, 1}), Color{0.75f, 0.75f, 0, 1}));
    CHECK(nearColor(ColorFilter::tint(Color{0.5f, 0.5f, 0.5f, 1}, BlendMode::Screen).apply(Color{0.5f, 0, 0, 1}), Color{0.75f, 0.5f, 0.5f, 1}));
    CHECK(nearColor(ColorFilter::tint(halfBlue, BlendMode::SrcAtop).apply(Color{1, 0, 0, 0.5f}), Color{0.5f, 0, 0.5f, 0.5f}));
    // A matrix's fifth column is added, and kept when another goes before it.
    ColorMatrix lift;
    lift.values[4] = 0.1f;
    CHECK(nearColor(lift.apply(Color{0.5f, 0, 0, 1}), Color{0.6f, 0, 0, 1}));
    ColorMatrix half;
    half.setToScale(0.5f, 1, 1, 1);
    half.values[9] = 0.2f;  // and lifts green
    lift.timesAssign(half);
    CHECK(nearColor(lift.apply(Color{1, 0, 0, 1}), Color{0.6f, 0.2f, 0, 1}));
}

TEST(images_draw_through_a_color_filter) {
    ImageBitmap photo = ImageBitmap::fromPixels(2, 1, {255, 0, 0, 255, 0, 255, 0, 128});
    auto filter = mutableStateOf(std::optional<ColorFilter>(ColorFilter::tint(Color{0, 0, 1, 1})));
    auto tick = mutableStateOf(0);
    KompozTestRule rule([&] {
        Column([=, &photo] {
            (void)tick.get();
            Image(photo, "resim", Modifier().size(20, 10), ContentScale::FillBounds, 1, filter.get());
            Canvas(Modifier().size(20, 10), [&](DrawScope& d) { d.drawImage(photo, IntOffset{}, std::nullopt, {}, Size{20, 10}, 1, Fill, ColorFilter::lighting(Color{0, 0, 0, 1}, Color{})); });
        });
    });
    // The image itself is drawn, the filter in effect around it (the backend applies it per pixel).
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.images.size() == 2 && canvas.images[0] == photo.id() && canvas.images[1] == photo.id());
    CHECK(canvas.imageFilters.size() == 2 && canvas.imageFilters[0] == std::vector{ColorFilter::tint(Color{0, 0, 1, 1})});
    CHECK(canvas.imageFilters.size() == 2 && canvas.imageFilters[1] == std::vector{ColorFilter::lighting(Color{0, 0, 0, 1}, Color{})});
    CHECK(canvas.filterStack.empty());  // (only around the image)
    // A filtered copy, for a backend that filters images on the CPU: made once, then kept.
    ImageBitmap tinted = ColorFilter::tint(Color{0, 0, 1, 1}).apply(photo);
    CHECK(tinted.id() == ColorFilter::tint(Color{0, 0, 1, 1}).apply(photo).id());
    const uint8_t* px = tinted.pixels();
    CHECK(px[0] == 0 && px[2] == 255 && px[3] == 255 && px[4] == 0 && px[6] == 255 && px[7] == 128);
    ImageBitmap green = ColorFilter::tint(Color{0, 1, 0, 1}).apply(photo);  // another filter: its own copy
    CHECK(green.id() != tinted.id() && green.pixels()[1] == 255 && green.pixels()[2] == 0);
    tick.set(1);  // recomposed: the same
    rule.waitForIdle();
    testing::RecordingCanvas again;
    rule.host().draw(again);
    CHECK(again.images == canvas.images && again.imageFilters == canvas.imageFilters);
    filter.set(std::nullopt);  // no filter: none around the image
    rule.waitForIdle();
    testing::RecordingCanvas plain;
    rule.host().draw(plain);
    CHECK(!plain.images.empty() && plain.images[0] == photo.id() && plain.imageFilters[0].empty());
}

TEST(drop_and_inner_shadows_of_shapes) {
    Shadow soft{Color{0, 0, 0, 0.4f}, {0, 6}, 10, 2};
    KompozTestRule rule([&] {
        Column(Modifier().padding(20), [=, &soft] {
            Box(Modifier().size(80, 40).dropShadow(RoundedCornerShape(12), soft).background(Color{1, 0, 0, 1}, 12));
            Box(Modifier().size(80, 40).background(Color{0, 1, 0, 1}).innerShadow(CircleShape, Shadow{Color{0, 0, 0, 1}, {1, 2}, 4}),
                [] { Box(Modifier().size(10).background(Color{0, 0, 1, 1})); });
            Box(Modifier().size(30).dropShadow(OutlineShape(MaterialShapes::Heart()), soft));
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.shadows.size() == 2 && canvas.pathShadows.size() == 1);
    if (canvas.shadows.size() != 2 || canvas.pathShadows.size() != 1) return;
    const auto& drop = canvas.shadows[0];
    CHECK(drop.rect.x == 20 && drop.rect.y == 20 && drop.rect.width == 80 && drop.rect.height == 40 && !drop.inner);
    CHECK(drop.radii == CornerRadii(12) && drop.shadow == soft);
    const auto& inner = canvas.shadows[1];
    CHECK(inner.inner && inner.rect.y == 60 && inner.radii == CornerRadii(20) && inner.shadow.blurRadius == 4);  // a circle: half the shorter side
    // An outline shape: its own outline (inside its 30 dp bounds), not a rounded rect.
    const auto& heart = canvas.pathShadows[0];
    CHECK(!heart.inner && heart.shadow == soft && heart.bounds.x >= 20 && heart.bounds.right() <= 50 + 0.5f &&
          heart.bounds.y >= 100 && heart.bounds.bottom() <= 130 + 0.5f && heart.bounds.width > 20);
    // Before what comes after: the drop shadow under its background, the inner one over the
    // background before it and under the content inside.
    CHECK(canvas.order.rfind("sr", 0) == 0 && canvas.order.find("rsr") != std::string::npos);
    // Recorded and replayed.
    DisplayList list(rule.host().textMeasurer());
    list.begin({400, 800}, 0.5f);
    rule.host().draw(list);
    list.end();
    testing::RecordingCanvas replayed;
    list.replay(replayed);
    CHECK(replayed.shadows.size() == 2 && replayed.shadows[0].shadow == soft && replayed.shadows[1].inner);
    CHECK(replayed.pathShadows.size() == 1 && replayed.pathShadows[0].shadow == soft && sameRect(replayed.pathShadows[0].bounds, heart.bounds));
}

TEST(a_changed_shadow_is_a_changed_modifier) {
    auto blur = mutableStateOf(2.f);
    auto spread = mutableStateOf(0.f);
    KompozTestRule rule([&] {
        // Text skips when it gets an equal modifier: a new shadow must not look equal.
        Text("gölgeli", Modifier().dropShadow(RectangleShape, Shadow{Color{0, 0, 0, 1}, {}, blur.get(), spread.get()}));
    });
    auto drawn = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        return canvas.shadows.empty() ? Shadow{} : canvas.shadows[0].shadow;
    };
    CHECK(drawn().blurRadius == 2);
    blur.set(8);
    rule.waitForIdle();
    CHECK(drawn().blurRadius == 8);
    spread.set(3);
    rule.waitForIdle();
    CHECK(drawn().spread == 3);
}

TEST(shadow_default_draws_fading_rings_and_display_list_damage_reaches_the_blur) {
    struct Rings final : GraphicsContext {  // only the defaults
        std::vector<Rect> rects;
        std::vector<Color> colors;
        void fillRoundRect(const Rect& r, const CornerRadii&, Color c) override { rects.push_back(r), colors.push_back(c); }
        void strokeRoundRect(const Rect&, const CornerRadii&, float, Color) override {}
        void drawLine(Offset, Offset, float, Color) override {}
        void drawText(std::string_view, Offset, const Font&, Color, bool) override {}
        void drawArc(const Rect&, float, float, float, Color, bool) override {}
        void drawImage(const ImageBitmap&, const Rect&, const Rect&, float, FilterQuality) override {}
        void pushLayer(const Rect&, const CornerRadii&, float, const LayerTransform&) override {}
        void popLayer() override {}
        void pushColorFilter(const ColorFilter&) override {}
        void popColorFilter() override {}
        void pushClip(const Rect&) override {}
        void pushClipRoundRect(const Rect&, const CornerRadii&, ClipOp) override {}
        void pushClipPath(const Path&, Offset, ClipOp) override {}
        void popClip() override {}
        void pushTranslation(Offset) override {}
        void popTranslation() override {}
        void pushTransform(const Matrix&) override {}
        void popTransform() override {}
        void drawPath(const Path&, Offset, const Brush&, const Rect&, const PathStroke&) override {}
        void drawVertices(const Vertices&, Offset, BlendMode, const Brush&, const Rect&, float) override {}
    } rings;
    rings.drawShadow({10, 10, 20, 20}, 4, Shadow{Color{0, 0, 0, 1}, {0, 3}, 6, 1}, false);
    CHECK(rings.rects.size() == 6);
    if (rings.rects.size() == 6) {
        CHECK(near(rings.rects[0].x, 10 - 7, 0.01f) && near(rings.rects[0].y, 10 - 7 + 3, 0.01f));  // the widest: spread and blur out
        CHECK(near(rings.rects[5].x, 10 - 2, 0.01f) && rings.colors[5].alpha() > rings.colors[0].alpha());    // the innermost, darkest
    }
    rings.drawShadow({10, 10, 20, 20}, 4, Shadow{Color{0, 0, 0, 1}, {}, 6, 0}, true);
    CHECK(rings.rects.size() == 6);  // no inner shadow by default
    testing::FakeTextMeasurer measurer;
    DisplayList list(measurer);
    list.begin({400, 400}, 1);
    list.drawShadow({100, 100, 40, 40}, 0, Shadow{Color{0, 0, 0, 1}, {0, 10}, 5, 2}, false);
    list.end();
    list.begin({400, 400}, 1);
    auto d = list.end();  // gone: its area is the damage
    CHECK(d && d->x <= 100 - 2 - 15 && d->bottom() >= 140 + 2 + 10 + 15 && d->right() >= 140 + 2 + 15);
    list.begin({400, 400}, 1);
    list.drawShadow({100, 100, 40, 40}, 0, Shadow{Color{0, 0, 0, 1}, {0, 10}, 5, 2}, true);
    list.end();
    list.begin({400, 400}, 1);
    d = list.end();  // an inner one stays inside its rect
    CHECK(d && d->x >= 100 - 3 && d->right() <= 140 + 3 && d->bottom() <= 140 + 3);
}

TEST(link_annotations_open_urls_call_listeners_and_restyle_on_hover_and_press) {
    std::vector<std::string> opened, tags;
    Color red{1, 0, 0, 1}, green{0, 1, 0, 1}, blue{0, 0, 1, 1};
    KompozTestRule rule([&] {
        Text(buildAnnotatedString([&](AnnotatedString::Builder& b) {
                 b.append("aa ");
                 b.withLink(LinkAnnotation::Url("https://kompoz.dev", TextLinkStyles{.style = SpanStyle{.color = red},
                                                                                     .hoveredStyle = SpanStyle{.color = green},
                                                                                     .pressedStyle = SpanStyle{.color = blue}}),
                            [&] { b.append("site"); });
                 b.append(" bb ");
                 b.withLink(LinkAnnotation::Clickable("etiket", {}, [&](const LinkAnnotation& l) { tags.push_back(l.tag); }),
                            [&] { b.append("tık"); });
             }),
             Modifier(), fontSize = 10);
    });
    rule.host().setCallbacks({.openUri = [&](const std::string& uri) { opened.push_back(uri); }});
    auto colorOf = [&](const std::string& text) {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        for (size_t i = 0; i < canvas.texts.size(); ++i)
            if (canvas.texts[i] == text) return canvas.colors[i];
        return Color{};
    };
    CHECK(colorOf("site") == red);  // its style; a link without styles: the primary color
    {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        bool underlined = std::ranges::any_of(canvas.lines, [](const auto& l) { return l.first.x == 15 && l.second.x == 35; });
        CHECK(underlined);  // under "site" (15 to 35 dp)
    }
    CHECK(colorOf("tık") == lightColorScheme().primary);
    // "aa " is 15 dp, "site" 20: the mouse over it, then pressed on it.
    rule.host().pointerMove({25, 5});
    rule.waitForIdle();
    CHECK(colorOf("site") == green);
    rule.host().pointerDown({25, 5}, -1, 0, KompozHost::PointerType::Mouse);
    rule.advanceFrame();
    rule.waitForIdle(0);
    CHECK(colorOf("site") == blue);
    rule.host().pointerUp({25, 5});
    rule.advanceTimeBy(400);
    CHECK((opened == std::vector<std::string>{"https://kompoz.dev"}) && colorOf("site") == green);
    rule.host().pointerMove({5, 5});  // off the link
    rule.waitForIdle();
    CHECK(colorOf("site") == red);
    rule.host().pointerMove({25, 5});
    rule.host().pointerMove({300, 300});  // over the link, then out of the text altogether
    rule.waitForIdle();
    CHECK(colorOf("site") == red);
    tap(rule, {60, 5});  // "aa site bb " is 55 dp: "tık" after it
    rule.advanceTimeBy(400);
    CHECK((tags == std::vector<std::string>{"etiket"}) && opened.size() == 1);
}

TEST(links_take_the_keyboard_focus_and_accessibility_clicks) {
    std::vector<std::string> opened, tags;
    Color red{1, 0, 0, 1}, yellow{1, 1, 0, 1};
    KompozTestRule rule([&] {
        Column([=, &red, &tags, &yellow] {
            Text(buildAnnotatedString([&](AnnotatedString::Builder& b) {
                     b.append("aa ");
                     b.withLink(LinkAnnotation::Url("https://kompoz.dev", TextLinkStyles{.style = SpanStyle{.color = red},
                                                                                         .focusedStyle = SpanStyle{.color = yellow}}),
                                [&] { b.append("site"); });
                     b.append(" bb ");
                     b.withLink(LinkAnnotation::Clickable("etiket", TextLinkStyles{.focusedStyle = SpanStyle{.color = yellow}},
                                                          [&](const LinkAnnotation& l) { tags.push_back(l.tag); }),
                                [&] { b.append("tık"); });
                 }),
                 Modifier(), fontSize = 10);
            // A link over two lines (30 dp wide): its node over the first.
            Text(buildAnnotatedString([&](AnnotatedString::Builder& b) {
                     b.withLink(LinkAnnotation::Clickable("uzun", {}, [&](const LinkAnnotation& l) { tags.push_back(l.tag); }),
                                [&] { b.append("abc def"); });
                 }),
                 Modifier().width(30).testTag("uzun"), fontSize = 10);
        });
    });
    rule.host().setCallbacks({.openUri = [&](const std::string& uri) { opened.push_back(uri); }});
    auto colorOf = [&](const std::string& text) {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        for (size_t i = 0; i < canvas.texts.size(); ++i)
            if (canvas.texts[i] == text) return canvas.colors[i];
        return Color{};
    };
    // Each link a node of its own over it, said with its text and clickable.
    auto linkNode = [&](const std::string& label) -> std::optional<SemanticsNode> {
        for (const auto& n : rule.host().semanticsTree())
            if (n.label == label && n.clickable) return n;
        return std::nullopt;
    };
    auto site = linkNode("site");
    CHECK(site && near(site->bounds.x, 15) && near(site->bounds.width, 20));
    CHECK(linkNode("tık") && linkNode("abc def"));
    // Tab: the first link, its focused style; Enter opens it.
    rule.host().keyDown(Key::Tab);
    rule.waitForIdle();
    CHECK(colorOf("site") == yellow && colorOf("tık") == lightColorScheme().primary);
    rule.host().keyDown(Key::Enter);
    rule.waitForIdle();
    CHECK((opened == std::vector<std::string>{"https://kompoz.dev"}));
    // Tab on: the next one; Shift+Tab back.
    rule.host().keyDown(Key::Tab);
    rule.waitForIdle();
    CHECK(colorOf("site") == red && colorOf("tık") == yellow);
    rule.host().keyDown(Key::Enter);
    rule.waitForIdle();
    CHECK((tags == std::vector<std::string>{"etiket"}));
    rule.host().keyDown(Key::Tab, {.shift = true});
    rule.waitForIdle();
    CHECK(colorOf("site") == yellow);
    // An accessibility service's click opens it too.
    if (auto n = linkNode("tık")) CHECK(rule.host().performSemanticsAction(n->id, SemanticsAction::Click));
    CHECK((tags == std::vector<std::string>{"etiket", "etiket"}));
    // The long link: a tap on either line, once each.
    Rect longLink = rule.onNodeWithTag("uzun").bounds();
    tap(rule, {longLink.x + 5, longLink.y + 5});
    tap(rule, {longLink.x + 5, longLink.y + 17});
    rule.advanceTimeBy(400);
    CHECK((tags == std::vector<std::string>{"etiket", "etiket", "uzun", "uzun"}) && opened.size() == 1);
}

TEST(min_lines_start_and_middle_ellipsis_and_baseline_shift) {
    KompozTestRule rule([&] {
        Column([=] {
            Text("a", Modifier().testTag("üç"), fontSize = 10, minLines = 3);
            Text("a\nb\nc\nd", Modifier().testTag("dört"), fontSize = 10, minLines = 3);
            Text("abcdefghij", Modifier().width(30), fontSize = 10, maxLines = 1, overflow = TextOverflow::StartEllipsis);
            Text("klmnopqrst", Modifier().width(30), fontSize = 10, overflow = TextOverflow::MiddleEllipsis, softWrap = false);
            Text("uvw xyz uvw", Modifier().width(30).testTag("çok"), fontSize = 10, overflow = TextOverflow::MiddleEllipsis);  // wraps: clipped
            Text(buildAnnotatedString([](AnnotatedString::Builder& b) {
                     b.append("x");
                     b.withStyle({.baselineShift = BaselineShift::Superscript}, [&] { b.append("2"); });
                     b.append("H");
                     b.withStyle({.baselineShift = BaselineShift::Subscript}, [&] { b.append("o"); });
                 }),
                 Modifier().testTag("simge"), fontSize = 10);
        });
    });
    CHECK(rule.onNodeWithTag("üç").bounds().height == 38);   // three lines of 12.5
    CHECK(rule.onNodeWithTag("dört").bounds().height == 50);  // more than that: as many as it has
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    auto has = [&](const std::string& t) { return std::find(canvas.texts.begin(), canvas.texts.end(), t) != canvas.texts.end(); };
    CHECK(has("…") && has("fghij"));         // the start cut: its end kept (5 letters and the ellipsis fill 30)
    CHECK(has("klm") && has("st"));          // the middle cut: the start gets the odd one
    CHECK(rule.onNodeWithTag("çok").bounds().height == 38 && !has("uvw…"));  // more lines: no cut inside
    // Superscript: half its ascent (4) up, the line taller above; subscript: 4 down, taller below.
    float top = rule.onNodeWithTag("simge").bounds().y;
    std::map<std::string, float> base;
    for (size_t i = 0; i < canvas.texts.size(); ++i) base[canvas.texts[i]] = canvas.baselines[i].y - top;
    CHECK(near(base["x"], 12, 0.01f) && near(base["2"], 8, 0.01f) && near(base["H"], 12, 0.01f) && near(base["o"], 16, 0.01f));
}

TEST(slider_thumbs_and_tracks_are_slots_given_its_state) {
    auto value = mutableStateOf(25.f);
    std::optional<SliderState> seen;
    KompozTestRule rule([&] {
        Column([=, &seen] {
            Slider(value.get(), [value](float v) { value.set(v); }, Modifier().width(200).testTag("kaydırıcı"),
                   valueFrom = 0, valueTo = 100, thumb = [&](const SliderState& s) {
                        seen = s;
                        Box(Modifier().size(s.isPressed() ? 20 : 10).testTag("başparmak"));
                    }, track = [](const SliderState&) { Box(Modifier().fillMaxWidth().height(6).testTag("iz")); });
            Slider(50, [](float) {}, Modifier().width(200), valueTo = 100, thumb = [](const SliderState& s) { SliderDefaults::ValueThumb(s); });
        });
    });
    // The track: as long as the slider less the thumb, from half a thumb in; the thumb's middle at the value along it.
    Rect slider = rule.onNodeWithTag("kaydırıcı").bounds(), thumb = rule.onNodeWithTag("başparmak").bounds(), track = rule.onNodeWithTag("iz").bounds();
    CHECK(slider.height == 48 && track.width == 190 && track.x == slider.x + 5 && near(track.y + 3, slider.y + 24, 0.01f));  // 48 dp to touch
    CHECK(thumb.x - slider.x == std::floor(190 * 0.25f + 0.5f) && thumb.width == 10);  // (at whole px)
    CHECK(seen && seen->value() == 25 && seen->valueFrom() == 0 && seen->valueTo() == 100 && near(seen->valueAsFraction(), 0.25f, 1e-4f));
    CHECK(rule.onNodeWithText("50").exists());  // the value thumb shows it
    rule.host().pointerDown({slider.x + 5 + 190 * 0.75f, slider.y + 22});  // held: the thumb knows it
    rule.advanceFrame();
    rule.waitForIdle(0);
    CHECK(value.get() == 75 && seen->isPressed() && !seen->isDragging() && rule.onNodeWithTag("başparmak").bounds().width == 20);
    rule.host().pointerUp({slider.x + 5 + 190 * 0.75f, slider.y + 22});
    rule.waitForIdle();
    CHECK(!seen->isPressed() && rule.onNodeWithTag("başparmak").bounds().width == 10);
}

TEST(remembered_slider_state_keeps_its_value_and_steps) {
    int finished = 0;
    std::optional<SliderState> kept;
    KompozTestRule rule([&] {
        auto state = rememberSliderState(2, 3, 1, 5, [&] { ++finished; });  // 1..5 in four parts
        kept = state;
        Slider(state, Modifier().width(220).testTag("puan"));  // (its range is the state's: Slider(state) takes none)
    });
    CHECK(kept && kept->value() == 2 && kept->steps() == 3 && (kept->tickFractions() == std::vector<float>{0, 0.25f, 0.5f, 0.75f, 1}));
    Rect b = rule.onNodeWithTag("puan").bounds();
    tap(rule, {b.x + 10 + 200 * 0.7f, b.y + 22});  // nearest the step at 0.75
    rule.waitForIdle();
    CHECK(kept->value() == 4 && finished == 1);
    kept->setValue(9);  // set from code: kept in range
    rule.waitForIdle();
    CHECK(kept->value() == 5);
}

TEST(material3_slider_track_keeps_apart_from_its_bar_thumb) {
    KompozTestRule rule([&] {
        Column([=] {
            Slider(0.5f, [](float) {}, Modifier().width(204).testTag("m3"),
                   thumb = [](const SliderState& s) { SliderDefaults::Thumb(s); }, track = [](const SliderState& s) { SliderDefaults::Track(s); });
            Slider(1, [](float) {}, Modifier().width(204).testTag("adımlı"),
                   valueFrom = 0, valueTo = 4, steps = 3, sliderColors = SliderColors{.thumbColor = Color{1, 0, 0, 1}}, thumb = [](const SliderState& s) { SliderDefaults::ShapeThumb(s, RectangleShape, {8, 8}); }, track = [](const SliderState& s) { SliderDefaults::Track(s); });
            VerticalSlider(0.5f, [](float) {}, Modifier().height(204).testTag("dikey"), thumb = [](const SliderState& s) { SliderDefaults::Thumb(s); });
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    // The first: a 4 dp bar thumb, a 200 dp track from 2 dp in; the value at 100: the active
    // stretch ends 2 + 6 short of it, the inactive one starts 8 past it, a stop dot at its end.
    Rect m3 = rule.onNodeWithTag("m3").bounds();
    std::vector<Rect> bars;
    std::vector<CornerRadii> corners;
    for (size_t i = 0; i < canvas.rects.size(); ++i)
        if (canvas.rects[i].height == 16 && near(canvas.rects[i].y, m3.y + 16, 0.01f)) bars.push_back(canvas.rects[i]), corners.push_back(canvas.rectCorners[i]);
    CHECK(bars.size() == 2);
    if (bars.size() == 2) {
        CHECK(near(bars[0].x, m3.x + 2 + 108, 0.01f) && near(bars[0].right(), m3.x + 202, 0.01f));  // inactive
        CHECK(near(bars[1].x, m3.x + 2, 0.01f) && near(bars[1].right(), m3.x + 2 + 92, 0.01f));     // active
        CHECK(corners[0] == CornerRadii(2, 8, 8, 2) && corners[1] == CornerRadii(8, 2, 2, 8));
    }
    bool stop = std::ranges::any_of(canvas.rects, [&](const Rect& r) { return r.width == 4 && near(r.x + 2, m3.x + 202 - 8, 0.01f); });
    CHECK(stop);
    // The second: on its first step the thumb stands on its tick, held 8 dp in from the track's ends.
    Rect stepped = rule.onNodeWithTag("adımlı").bounds();
    bool redThumb = false;
    for (size_t i = 0; i < canvas.rects.size(); ++i)
        if (canvas.rectColors[i] == Color{1, 0, 0, 1}) redThumb = near(canvas.rects[i].x + 4, stepped.x + 4 + 8 + (196 - 16) * 0.25f, 0.01f);
    CHECK(redThumb);
    // Standing up, the bar lies down.
    Rect upright = rule.onNodeWithTag("dikey").bounds();
    bool lying = std::ranges::any_of(canvas.rects, [&](const Rect& r) { return r.width == 44 && r.height == 4 && r.x >= upright.x - 0.5f; });
    CHECK(lying && upright.width == 48);
    // Held, the bar is half as thick.
    rule.host().pointerDown({m3.x + 150, m3.y + 22});
    rule.advanceFrame();
    rule.waitForIdle(0);
    testing::RecordingCanvas held;
    rule.host().draw(held);
    bool thin = std::ranges::any_of(held.rects, [&](const Rect& r) { return r.width == 2 && r.height == 44 && near(r.y, m3.y + 2, 0.01f); });
    CHECK(thin);
    rule.host().pointerUp({m3.x + 150, m3.y + 22});
}

TEST(range_slider_thumbs_and_track_are_slots) {
    auto range = mutableStateOf(std::pair{20.f, 60.f});
    std::optional<RangeSliderState> seen;
    std::vector<std::pair<float, bool>> thumbs;  // what each thumb was given: its value, held
    KompozTestRule rule([&] {
        Column([=, &seen, &thumbs] {
            thumbs.clear();
            RangeSlider(range.get(), [range](std::pair<float, float> v) { range.set(v); }, Modifier().width(210).testTag("aralık"),
                        valueFrom = 0, valueTo = 100, startThumb = [&](const SliderState& s) {
                             thumbs.push_back({s.value(), s.isPressed()});
                             Box(Modifier().size(10).testTag("baş"));
                         }, endThumb = [&](const SliderState& s) {
                             thumbs.push_back({s.value(), s.isPressed()});
                             Box(Modifier().size(10).testTag("son"));
                         }, rangeTrack = [&](const RangeSliderState& s) {
                             seen = s;
                             Box(Modifier().fillMaxWidth().height(6).testTag("iz"));
                         });
            RangeSlider(std::pair{1.f, 3.f}, [](std::pair<float, float>) {}, Modifier().width(210),
                        valueFrom = 0, valueTo = 4, thumb = [](const SliderState& s) { Box(Modifier().size(12).testTag(std::format("t{:.0f}", s.value()))); });
        });
    });
    Rect slider = rule.onNodeWithTag("aralık").bounds(), track = rule.onNodeWithTag("iz").bounds();
    CHECK(track.x == slider.x + 5 && track.width == 200);  // half of each thumb off
    CHECK(near(rule.onNodeWithTag("baş").bounds().x, slider.x + 5 + 40 - 5, 0.01f) && near(rule.onNodeWithTag("son").bounds().x, slider.x + 5 + 120 - 5, 0.01f));
    CHECK(seen && seen->activeRangeStart() == 20 && seen->activeRangeEnd() == 60 && near(seen->startFraction(), 0.2f, 1e-4f) && seen->held() == -1);
    CHECK((thumbs == std::vector<std::pair<float, bool>>{{20, false}, {60, false}}));
    CHECK(rule.onNodeWithTag("t1").exists() && rule.onNodeWithTag("t3").exists());  // `thumb` for both when they have none of their own
    rule.host().pointerDown({slider.x + 5 + 150, slider.y + 22});  // nearer the end thumb: it moves, and is held
    rule.advanceFrame();
    rule.waitForIdle(0);
    CHECK(range.get().second == 75 && seen->held() == 1 && (thumbs == std::vector<std::pair<float, bool>>{{20, false}, {75, true}}));
    rule.host().pointerUp({slider.x + 5 + 150, slider.y + 22});
    rule.waitForIdle();
    CHECK(seen->held() == -1);
}

TEST(remembered_range_slider_state_and_its_material3_track) {
    int finished = 0;
    std::optional<RangeSliderState> kept;
    KompozTestRule rule([&] {
        auto state = rememberRangeSliderState(1, 3, 3, 0, 4, [&] { ++finished; });
        kept = state;
        RangeSlider(state, Modifier().width(208).testTag("m3"),
                    thumb = [](const SliderState& s) { SliderDefaults::Thumb(s); }, rangeTrack = [](const RangeSliderState& s) { SliderDefaults::Track(s); });
    });
    // 4 dp bar thumbs: a 204 dp track from 2 dp in. On steps the values sit 8 dp in from its ends:
    // 1 at 8 + 188/4 = 55, 3 at 149; each stretch keeps 2 + 6 from a thumb.
    Rect b = rule.onNodeWithTag("m3").bounds();
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::vector<Rect> bars;
    std::vector<CornerRadii> corners;
    for (size_t i = 0; i < canvas.rects.size(); ++i)
        if (canvas.rects[i].height == 16) bars.push_back(canvas.rects[i]), corners.push_back(canvas.rectCorners[i]);
    CHECK(bars.size() == 3);
    if (bars.size() == 3) {
        CHECK(near(bars[0].x, b.x + 2, 0.01f) && near(bars[0].right(), b.x + 2 + 55 - 8, 0.01f) && corners[0] == CornerRadii(8, 2, 2, 8));
        CHECK(near(bars[1].x, b.x + 2 + 149 + 8, 0.01f) && near(bars[1].right(), b.x + 206, 0.01f) && corners[1] == CornerRadii(2, 8, 8, 2));
        CHECK(near(bars[2].x, b.x + 2 + 55 + 8, 0.01f) && near(bars[2].right(), b.x + 2 + 149 - 8, 0.01f) && corners[2] == CornerRadii(2));
    }
    auto dotAt = [&](float x) { return std::ranges::any_of(canvas.rects, [&](const Rect& r) { return r.width == 4 && near(r.x + 2, x, 0.01f); }); };
    CHECK(dotAt(b.x + 2 + 8) && dotAt(b.x + 206 - 8) && dotAt(b.x + 2 + 102));  // a stop dot at each end, the middle step's tick
    auto barAt = [&](float x) { return std::ranges::any_of(canvas.rects, [&](const Rect& r) { return r.width == 4 && r.height == 44 && near(r.x + 2, x, 0.01f); }); };
    CHECK(barAt(b.x + 2 + 55) && barAt(b.x + 2 + 149));  // the thumbs on their steps' ticks
    tap(rule, {b.x + 2 + 5, b.y + 22});  // by the start: the start thumb goes to the first step
    rule.waitForIdle();
    CHECK(kept->activeRangeStart() == 0 && kept->activeRangeEnd() == 3 && finished == 1);
    kept->setActiveRange(3.6f, 2);  // from code: on steps, in order
    rule.waitForIdle();
    CHECK(kept->activeRangeStart() == 4 && kept->activeRangeEnd() == 4);
}

TEST(animate_bounds_glides_to_a_new_place_and_size) {
    auto right = mutableStateOf(false);
    auto wide = mutableStateOf(false);
    ScrollState scroll;
    std::vector<float> widths;  // what the content inside was told it is
    KompozTestRule rule([&] {
        Column(Modifier().verticalScroll(scroll), [=, &widths] {
            LookaheadScope(Modifier().size(300, 200), [&] {
                Box(Modifier().fillMaxSize(), right.get() ? Alignment::BottomEnd : Alignment::TopStart, [=, &widths] {
                    Box(Modifier().animateBounds(tween(400, 0, LinearEasing)).size(wide.get() ? 100 : 40, 40).background(Color{1, 0, 0, 1}).testTag("kutu"),
                        [=, &widths] { Box(Modifier().fillMaxSize().onSizeChanged([&](Size s) { widths.push_back(s.width); })); });
                });
            });
            Box(Modifier().size(10, 1000));
        });
    });
    Rect red;
    auto frames = [&](int n) {  // drawn every frame, as an app is
        for (int k = 0; k < n; ++k) {
            rule.advanceFrame();
            testing::RecordingCanvas canvas;
            rule.host().draw(canvas);
            for (size_t i = 0; i < canvas.rects.size(); ++i)
                if (canvas.rectColors[i] == Color{1, 0, 0, 1}) red = canvas.rects[i];
        }
    };
    frames(1);
    CHECK(red.x == 0 && red.y == 0);
    right.set(true);  // to the bottom right corner: laid out there at once, drawn on the way
    frames(1);
    Rect laid = rule.onNodeWithTag("kutu").bounds();
    CHECK(laid.x == 260 && laid.y == 160 && red.x == 0 && red.y == 0 && rule.host().hasPendingWork());  // it asks for the frames
    frames(13);  // about half way (208 of 400 ms)
    CHECK(red.x > 100 && red.x < 160 && red.y > 60 && red.y < 100);
    frames(20);
    CHECK(red.x == 260 && red.y == 160 && !rule.host().hasPendingWork());
    wide.set(true);  // wider: the size grows along the way, the content laid out at it
    widths.clear();
    frames(13);
    CHECK(!widths.empty() && std::ranges::none_of(widths, [](float w) { return w >= 100; }));  // never told the size it goes to before it gets there
    CHECK(red.width > 55 && red.width < 85 && rule.onNodeWithTag("kutu").bounds().width == red.width);
    frames(20);
    CHECK(red.width == 100 && red.x == 200 && !rule.host().hasPendingWork());
    scroll.scrollTo(100);  // the scope scrolls with it: no animation
    frames(2);
    CHECK(red.y == 160 - 100 && !rule.host().hasPendingWork());
    // At 2.625 px a dp: along the way at whole px, as Compose places it (its offset rounded).
    const float d = 2.625f;
    rule.host().setDensity({d, 1});
    rule.waitForIdle();
    right.set(false);
    frames(7);
    auto whole = [d](float v) { return std::abs(v * d - std::round(v * d)) < 1e-3f; };
    CHECK(red.x > 1 && red.x < 199 && whole(red.x) && whole(red.y));
}

TEST(minimum_interactive_component_size_keeps_room_to_touch) {
    KompozTestRule rule([&] {
        Column([=] {
            Box(Modifier().minimumInteractiveComponentSize().testTag("dış"), [] { Box(Modifier().size(20).testTag("iç")); });
            Box(Modifier().minimumInteractiveComponentSize().testTag("büyük"), [] { Box(Modifier().size(60, 30)); });
            KompozitionLocalProvider({LocalMinimumInteractiveComponentSize.provides(0.f)}, [] {
                Box(Modifier().minimumInteractiveComponentSize().testTag("kapalı"), [] { Box(Modifier().size(20)); });
            });
        });
    });
    Rect outer = rule.onNodeWithTag("dış").bounds(), inner = rule.onNodeWithTag("iç").bounds();
    CHECK(outer.width == 48 && outer.height == 48 && inner.x == outer.x + 14 && inner.y == outer.y + 14);  // centered in it
    Rect big = rule.onNodeWithTag("büyük").bounds();
    CHECK(big.width == 60 && big.height == 48);  // only what is smaller grows
    CHECK(rule.onNodeWithTag("kapalı").bounds().width == 20);
}

TEST(controls_keep_48_dp_of_room_and_take_taps_anywhere_in_it) {
    auto clicks = std::make_shared<int>(0);
    auto checked = mutableStateOf(false), selected = mutableStateOf(false), on = mutableStateOf(false);
    auto room = mutableStateOf(48.f);
    MutableInteractionSource buttonSource;
    std::vector<Interaction::Type> log;
    KompozTestRule rule([&] {
        LogInteractions(buttonSource, log);
        KompozitionLocalProvider({LocalMinimumInteractiveComponentSize.provides(room.get())}, [&] {
            Column([=, &buttonSource] {
                IconButton([clicks] { ++*clicks; }, Modifier().testTag("düğme"), interactionSource = buttonSource,
                           [] { Icon(Icons::Filled::Add, "Ekle"); });
                Checkbox(checked.get(), [checked](bool v) { checked.set(v); }, Modifier().testTag("kutu"));
                RadioButton(selected.get(), [selected] { selected.set(!selected.peek()); }, Modifier().testTag("radyo"));
                Switch(on.get(), [on](bool v) { on.set(v); }, Modifier().testTag("anahtar"));
                // Not taking taps themselves (a row around them would): just their own size.
                Checkbox(false, nullptr, Modifier().testTag("sade kutu"));
                RadioButton(false, nullptr, Modifier().testTag("sade radyo"));
                Switch(false, nullptr, Modifier().testTag("sade anahtar"));
            });
        });
    });
    auto bounds = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    CHECK(near(bounds("düğme").width, 48) && near(bounds("düğme").height, 48));
    CHECK(near(bounds("kutu").width, 48) && near(bounds("radyo").width, 48));
    CHECK(near(bounds("anahtar").width, 52) && near(bounds("anahtar").height, 48));
    CHECK(near(bounds("sade kutu").width, 24) && near(bounds("sade kutu").height, 24) && near(bounds("sade radyo").width, 24));
    CHECK(near(bounds("sade anahtar").height, 32));
    // A tap 2 dp from the edge, well off the 40 dp circle (or the 24 dp box), still lands.
    auto nearCorner = [&](const char* tag) { Rect b = bounds(tag); return Offset{b.x + 2, b.y + 2}; };
    tap(rule, nearCorner("düğme"));
    tap(rule, nearCorner("kutu"));
    tap(rule, nearCorner("radyo"));
    tap(rule, nearCorner("anahtar"));
    rule.waitForIdle();
    CHECK(*clicks == 1 && checked.peek() && selected.peek() && on.peek());
    rule.waitForIdle();
    // So does a press in the middle let go near the edge (a release); one let go past the room
    // doesn't click (a cancel).
    using T = Interaction::Type;
    Rect b = bounds("düğme");
    log.clear();
    rule.host().pointerDown(b.center());
    rule.advanceFrame();
    rule.host().pointerUp({b.right() - 2, b.center().y});
    rule.waitForIdle();
    CHECK(*clicks == 2 && (log == std::vector{T::Press, T::Release}));
    rule.host().pointerDown(b.center());
    rule.advanceFrame();
    rule.host().pointerUp({b.right() + 6, b.center().y});
    rule.waitForIdle();
    CHECK(*clicks == 2 && (log == std::vector{T::Press, T::Release, T::Press, T::Cancel}));
    // With no room asked for (0), they are as big as they look.
    room.set(0);
    rule.waitForIdle();
    CHECK(near(bounds("düğme").width, 40) && near(bounds("kutu").width, 24) && near(bounds("anahtar").height, 32));
    tap(rule, nearCorner("kutu"));  // the 24 dp box's own corner
    rule.waitForIdle();
    CHECK(!checked.peek());
}

TEST(buttons_and_chips_keep_48_dp_of_room_to_touch_them) {
    auto taps = std::make_shared<std::vector<std::string>>();
    auto room = mutableStateOf(48.f);
    auto on = mutableStateOf(false);
    ColorScheme cs = lightColorScheme();
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalMinimumInteractiveComponentSize.provides(room.get())}, [&] {
            Column([=] {
                Button([taps] { taps->push_back("düğme"); }, Modifier().testTag("düğme"), [] { Text("Kaydet"); });
                TextButton([taps] { taps->push_back("metin"); }, Modifier().testTag("metin"), [] { Text("İptal"); });
                ToggleButton(on.get(), [on](bool v) { on.set(v); }, Modifier().testTag("aç"), {}, [] { Text("Aç"); });
                AssistChip([taps] { taps->push_back("çip"); }, [] { Text("Yol"); }, ChipOptions{}, Modifier().testTag("çip"));
                SmallFloatingActionButton([taps] { taps->push_back("fab"); },
                                          Modifier().testTag("fab"), [] { Icon(Icons::Filled::Add, "Ekle"); });
            });
        });
    });
    auto bounds = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    CHECK(near(bounds("düğme").height, 48) && near(bounds("metin").height, 48) && near(bounds("aç").height, 48));
    CHECK(near(bounds("çip").height, 48) && near(bounds("fab").width, 48) && near(bounds("fab").height, 48));
    // The button's container is 40 dp in the middle; a tap 2 dp from the top lands all the same.
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    Rect b = bounds("düğme");
    bool container = false;
    for (size_t i = 0; i < canvas.rects.size(); ++i)
        container |= canvas.rectColors[i] == cs.primary && sameRect(canvas.rects[i], {b.x, b.y + 4, b.width, 40});
    CHECK(container);
    for (const char* tag : {"düğme", "metin", "aç", "çip", "fab"}) {
        Rect r = bounds(tag);
        tap(rule, {r.center().x, r.y + 2});
    }
    rule.waitForIdle();
    CHECK((*taps == std::vector<std::string>{"düğme", "metin", "çip", "fab"}) && on.peek());
    // No room asked for: as big as they look.
    room.set(0);
    rule.waitForIdle();
    CHECK(near(bounds("düğme").height, 40) && near(bounds("çip").height, 32) && near(bounds("fab").width, 40));
}

TEST(segmented_buttons_keep_48_dp_of_room_and_draw_40) {
    auto picked = mutableStateOf(0);
    auto room = mutableStateOf(48.f);
    ColorScheme cs = lightColorScheme();
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalMinimumInteractiveComponentSize.provides(room.get())}, [&] {
            SingleChoiceSegmentedButtonRow(Modifier().width(300).testTag("satır"), [&] {
                for (int i = 0; i < 3; ++i)
                    SegmentedButton(picked.get() == i, [picked, i] { picked.set(i); }, [i] { Text("S" + std::to_string(i)); },
                                    Modifier().testTag("seg" + std::to_string(i)));
            });
        });
    });
    Rect row = rule.onNodeWithTag("satır").bounds(), seg = rule.onNodeWithTag("seg1").bounds();
    CHECK(near(row.height, 48) && near(seg.height, 48) && near(seg.width, 100));
    // Drawn on the 40 dp band in the middle: the outline, the rounded ends and the picked one's fill.
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    Rect band{row.x, row.y + 4, 300, 40};
    bool outline = false, ends = false, fill = false;
    for (size_t i = 0; i < canvas.strokes.size(); ++i)
        outline |= sameRect(canvas.strokes[i], band) && near(canvas.strokeCorners[i].topLeft, 20) && canvas.strokeColors[i] == cs.outline;
    for (const auto& k : canvas.clipShapes) ends |= sameRect(k.bounds, band) && near(k.radii.topLeft, 20);
    bool separator = false;  // between the first two
    for (size_t i = 0; i < canvas.rects.size(); ++i) {
        fill |= canvas.rectColors[i] == cs.secondaryContainer && sameRect(canvas.rects[i], {row.x, row.y + 4, 100, 40});
        separator |= canvas.rectColors[i] == cs.outline && sameRect(canvas.rects[i], {row.x + 99, row.y + 4, 1, 40});
    }
    CHECK(outline && ends && fill && separator);
    // A tap 2 dp from the top, above the band, picks the segment.
    tap(rule, {seg.center().x, seg.y + 2});
    rule.waitForIdle();
    CHECK(picked.peek() == 1);
    room.set(0);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("satır").bounds().height, 40));
}

TEST(top_app_bar_colors_heights_and_insets_can_be_set) {
    ColorScheme cs = lightColorScheme();
    const Color red = Color::hex(0xFF0000), green = Color::hex(0x00FF00), blue = Color::hex(0x0000FF), magenta = Color::hex(0xFF00FF);
    auto custom = mutableStateOf(false), centered = mutableStateOf(false);
    std::optional<TopAppBarState> state;
    KompozTestRule rule([&, red, green, blue, magenta] {
        auto behavior = TopAppBarDefaults::exitUntilCollapsedScrollBehavior();
        state = behavior.state;
        Column([=, &blue, &green, &magenta, &red] {
            bool own = custom.get();
            auto navigationColor = own ? std::optional(red) : std::nullopt, titleColor = own ? std::optional(green) : std::nullopt;
            auto actionColor = own ? std::optional(blue) : std::nullopt, subtitleColor = own ? std::optional(magenta) : std::nullopt;
            auto height = own ? std::optional(80.f) : std::nullopt;
            auto insets = own ? std::optional(WindowInsets{0, 10, 0, 0}) : std::nullopt;
            if (centered.get())
                CenterAlignedTopAppBar(title = [] { Text("Başlık"); }, modifier = Modifier().testTag("tek"), subtitle = [] { Text("Alt"); },
                    navigationIcon = [] { Icon(Icons::Filled::Menu, "Menü"); }, actions = [] { Icon(Icons::Filled::Search, "Ara"); },
                    navigationIconContentColor = navigationColor, titleContentColor = titleColor, actionIconContentColor = actionColor,
                    subtitleContentColor = subtitleColor, expandedHeight = height, kompoz::windowInsets = insets);
            else
                TopAppBar(title = [] { Text("Başlık"); }, modifier = Modifier().testTag("tek"), subtitle = [] { Text("Alt"); },
                    navigationIcon = [] { Icon(Icons::Filled::Menu, "Menü"); }, actions = [] { Icon(Icons::Filled::Search, "Ara"); },
                    navigationIconContentColor = navigationColor, titleContentColor = titleColor, actionIconContentColor = actionColor,
                    subtitleContentColor = subtitleColor, expandedHeight = height, kompoz::windowInsets = insets);
            MediumTopAppBar(title = [] { Text("Orta"); },
                            expandedHeight = custom.get() ? std::optional(150.f) : std::nullopt,
                            collapsedHeight = custom.get() ? std::optional(56.f) : std::nullopt,
                            scrollBehavior = behavior,
                            modifier = Modifier().testTag("orta"));
        });
    }, {400, 800});
    auto colorsOf = [&] {
        testing::RecordingCanvas c;
        rule.host().draw(c);
        std::map<std::string, Color> out;
        for (size_t i = 0; i < c.texts.size(); ++i) out[c.texts[i]] = c.colors[i];
        out["menü"] = c.vectorColors.size() > 0 ? c.vectorColors[0] : Color{};
        out["ara"] = c.vectorColors.size() > 1 ? c.vectorColors[1] : Color{};
        return out;
    };
    // The theme's: the navigation icon and title in onSurface, actions and subtitle in onSurfaceVariant.
    auto plain = colorsOf();
    CHECK(plain["menü"] == cs.onSurface && plain["Başlık"] == cs.onSurface && plain["ara"] == cs.onSurfaceVariant && plain["Alt"] == cs.onSurfaceVariant);
    CHECK(near(rule.onNodeWithTag("tek").bounds().height, 64) && near(rule.onNodeWithTag("orta").bounds().height, 112));
    CHECK(near(state->heightOffsetLimit(), 64 - 112));
    // Each part in its own color; 80 dp tall under 10 dp of insets; the medium one from 150 down to 56.
    custom.set(true);
    rule.waitForIdle();
    auto set = colorsOf();
    CHECK(set["menü"] == red && set["Başlık"] == green && set["ara"] == blue && set["Alt"] == magenta);
    CHECK(near(rule.onNodeWithTag("tek").bounds().height, 90) && near(rule.onNodeWithText("Başlık").bounds().center().y, 10 + 40, 12));
    CHECK(near(rule.onNodeWithTag("orta").bounds().height, 150) && near(state->heightOffsetLimit(), 56 - 150));
    state->setHeightOffset(-94);  // collapsed
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("orta").bounds().height, 56));
    // The centered bar takes them all the same.
    centered.set(true);
    rule.waitForIdle();
    auto middle = colorsOf();
    CHECK(middle["menü"] == red && middle["Başlık"] == green && middle["ara"] == blue && middle["Alt"] == magenta);
    CHECK(near(rule.onNodeWithTag("tek").bounds().height, 90));
}

TEST(rows_and_columns_with_weights_that_dont_fill_are_as_big_as_their_children) {
    KompozTestRule rule([&] {
        Box(Modifier().size(300, 500), [=] {
            Row([=] {
                // Not filling: each takes what it needs out of its share.
                Column(Modifier().testTag("sütun"), [=] {
                    Box(Modifier().size(40, 60));
                    Box(Modifier().weight(1, false).size(40, 50).testTag("ağır"));
                });
                // Filling: all of the room.
                Column(Modifier().testTag("dolu"), [=] {
                    Box(Modifier().size(40, 60));
                    Box(Modifier().weight(1).width(40).testTag("dolan"));
                });
                Row(Modifier().testTag("satır"), [=] { Box(Modifier().weight(1, false).size(30, 20)); });
            });
        });
    });
    CHECK(near(rule.onNodeWithTag("sütun").bounds().height, 110) && near(rule.onNodeWithTag("ağır").bounds().height, 50));
    CHECK(near(rule.onNodeWithTag("dolu").bounds().height, 500) && near(rule.onNodeWithTag("dolan").bounds().height, 440));
    CHECK(near(rule.onNodeWithTag("satır").bounds().width, 30));
}

TEST(center_aligned_top_app_bar_mirrors_right_to_left) {
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(LayoutDirection::Rtl)}, [&] {
            CenterAlignedTopAppBar(title = [] { Text("Başlık"); },
                                   navigationIcon = [] { Icon(Icons::Filled::Menu, "Menü"); },
                                   actions = [] { Icon(Icons::Filled::Search, "Ara"); },
                                   windowInsets = WindowInsets{});
        });
    }, {400, 800});
    // The navigation icon at the start (the right), the actions at the end (the left), 4 dp in.
    Rect menu = rule.onNodeWithContentDescription("Menü").bounds(), search = rule.onNodeWithContentDescription("Ara").bounds();
    CHECK(near(menu.right(), 400 - 4) && near(search.x, 4));
    CHECK(near(rule.onNodeWithText("Başlık").bounds().center().x, 200, 1));
}

TEST(basic_alert_dialog_is_280_to_560_wide_and_can_skip_the_platform_margins) {
    auto wide = mutableStateOf(false), platform = mutableStateOf(true), fill = mutableStateOf(false);
    KompozTestRule rule([&] {
        BasicAlertDialog([] {}, Modifier().testTag("diyalog"), properties = DialogProperties{.usePlatformDefaultWidth = platform.get()}, [=] {
            Box(Modifier().then(fill.get() ? Modifier().fillMaxWidth() : Modifier().width(wide.get() ? 700.f : 100.f))
                    .height(60).testTag("içerik"));
        });
    }, {1000, 800});
    // Small content gets the least width (280), centered; large is held to 560.
    Rect content = rule.onNodeWithTag("içerik").bounds();
    CHECK(near(content.width, 280) && near(content.center().x, 500));
    wide.set(true);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("içerik").bounds().width, 560));
    // In a 400 dp window: the platform's 48 dp margins leave 304; without them, all 400.
    rule.host().setViewportSize({400, 800});
    fill.set(true);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("içerik").bounds().width, 304));
    platform.set(false);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("içerik").bounds().width, 400));
}

TEST(alert_dialog_buttons_wrap_with_the_confirming_one_above) {
    auto longer = mutableStateOf(false);
    ColorScheme cs = lightColorScheme();
    KompozTestRule rule([&] {
        AlertDialog([] {},
                    confirmButton = [&] { TextButton([] {}, Modifier().testTag("onay"), [=] { Text(longer.get() ? "Şimdi güncelle ve yeniden başlat" : "Tamam"); }); },
                    dismissButton = [&] {
                        TextButton([] {}, Modifier().testTag("ret"), [] { Text("Sonra"); });
                        if (longer.get()) TextButton([] {}, Modifier().testTag("asla"), [] { Text("Bir daha hiç sorma bana lütfen"); });
                    },
                    icon = [] { Icon(Icons::Filled::Info, "Bilgi"); },
                    title = [] { Text("Güncelleme"); },
                    text = [] { Text("Yeni bir sürüm var."); },
                    shape = RoundedCornerShape(8),
                    containerColor = cs.primaryContainer,
                    iconContentColor = cs.tertiary,
                    titleContentColor = cs.onPrimaryContainer,
                    textContentColor = cs.primary,
                    modifier = Modifier().testTag("diyalog"));
    }, {400, 800});
    // Side by side at the end, 8 dp apart.
    Rect dialog = rule.onNodeWithTag("diyalog").bounds(), ok = rule.onNodeWithTag("onay").bounds(), later = rule.onNodeWithTag("ret").bounds();
    CHECK(near(ok.right(), dialog.right() - 24) && near(ok.x - later.right(), 8) && near(ok.y, later.y));
    // Its own colors.
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    bool container = false;  // with its own shape
    for (size_t i = 0; i < canvas.rects.size(); ++i)
        container |= canvas.rectColors[i] == cs.primaryContainer && sameRect(canvas.rects[i], dialog) && near(canvas.rectRadii[i], 8);
    Color title{}, text{};
    for (size_t i = 0; i < canvas.texts.size(); ++i) {
        if (canvas.texts[i] == "Güncelleme") title = canvas.colors[i];
        if (canvas.texts[i] == "Yeni bir sürüm var.") text = canvas.colors[i];
    }
    CHECK(container && title == cs.onPrimaryContainer && text == cs.primary);
    CHECK(canvas.vectorColors.size() == 1 && canvas.vectorColors[0] == cs.tertiary);
    // Too long to share a row: each later one goes above the rows before, all at the end, 12 dp
    // apart (the confirming one on top).
    longer.set(true);
    rule.waitForIdle();
    dialog = rule.onNodeWithTag("diyalog").bounds(), ok = rule.onNodeWithTag("onay").bounds(), later = rule.onNodeWithTag("ret").bounds();
    Rect never = rule.onNodeWithTag("asla").bounds();
    CHECK(near(never.y - ok.bottom(), 12) && near(later.y - never.bottom(), 12));
    CHECK(near(ok.right(), dialog.right() - 24) && near(later.right(), dialog.right() - 24) && near(never.right(), dialog.right() - 24));
}

TEST(alert_dialog_text_gives_way_to_its_buttons_in_a_short_window) {
    KompozTestRule rule([&] {
        AlertDialog([] {},
                    confirmButton = [] { TextButton([] {}, Modifier().testTag("onay"), [] { Text("Tamam"); }); },
                    title = [] { Text("Başlık"); },
                    text = [] { Column([] { for (int i = 0; i < 40; ++i) Text("Satır " + std::to_string(i)); }); },
                    modifier = Modifier().testTag("diyalog"));
    }, {400, 500});
    // The dialog keeps within the window's 24 dp margins, its button still in it.
    Rect dialog = rule.onNodeWithTag("diyalog").bounds(), ok = rule.onNodeWithTag("onay").bounds();
    CHECK(dialog.y >= 24 - 0.5f && dialog.bottom() <= 500 - 24 + 0.5f && near(ok.bottom(), dialog.bottom() - 24) && near(ok.height, 48));
}

TEST(pointer_event_passes_reach_parents_before_and_after_their_children) {
    using T = PointerEventType;
    std::vector<std::string> log;
    auto block = mutableStateOf(false), childTakes = mutableStateOf(true), parentTakes = mutableStateOf(false);
    int taps = 0, clicks = 0;
    auto name = [](T t) { return t == T::Press ? "basış" : t == T::Release ? "bırakış" : t == T::Move ? "hareket" : "diğer"; };
    KompozTestRule rule([&] {
        Box(Modifier().size(200).pointerInput(0, [&](PointerInputScope& s) -> Task {
            while (true) {  // every event in each of the three passes
                PointerEvent e = co_await s.awaitPointerEvent(PointerEventPass::Initial);
                log.push_back(std::string("ebeveyn önce ") + name(e.type));
                if (block.peek() && e.type == T::Press) e.change.consume();  // before what is inside sees it
                e = co_await s.awaitPointerEvent(PointerEventPass::Main);
                log.push_back(std::string("ebeveyn ") + name(e.type));
                if (parentTakes.peek() && e.type == T::Release) e.change.consume();
                e = co_await s.awaitPointerEvent(PointerEventPass::Final);
                log.push_back(std::string("ebeveyn sonra ") + name(e.type) + (e.change.isConsumed() ? " (tüketilmiş)" : ""));
            }
        }), [=, &clicks, &log, &taps] {
            // The handler inside the clickable: it sees each event before the click does.
            Box(Modifier().size(100).testTag("iç").clickable([&] { ++clicks; }).pointerInput(0, [&](PointerInputScope& s) -> Task {
                while (true) {
                    PointerEvent e = co_await s.awaitPointerEvent();
                    log.push_back(std::string("çocuk ") + name(e.type) + (e.change.isConsumed() ? " (tüketilmiş)" : ""));
                    if (childTakes.peek() && e.type == T::Release && !e.change.isConsumed()) {
                        ++taps;
                        e.change.consume();
                    }
                    e = co_await s.awaitPointerEvent(PointerEventPass::Final);  // after its parent's
                    log.push_back(std::string("çocuk sonra ") + name(e.type));
                }
            }));
        });
    });
    rule.host().pointerDown({50, 50});
    rule.advanceFrame();
    rule.host().pointerMove({52, 50});  // under the touch slop: still a tap
    rule.advanceFrame();
    rule.host().pointerUp({52, 50});
    rule.advanceFrame();
    // Initial from the parent in, Main from the child out, Final from the parent in again.
    CHECK((log == std::vector<std::string>{
               "ebeveyn önce basış", "çocuk basış", "ebeveyn basış", "ebeveyn sonra basış (tüketilmiş)", "çocuk sonra basış",
               "ebeveyn önce hareket", "çocuk hareket", "ebeveyn hareket", "ebeveyn sonra hareket", "çocuk sonra hareket",
               "ebeveyn önce bırakış", "çocuk bırakış", "ebeveyn bırakış", "ebeveyn sonra bırakış (tüketilmiş)", "çocuk sonra bırakış"}));
    CHECK(taps == 1 && clicks == 0);  // the child's handler took the release before its clickable
    // The parent consumes the press in the Initial pass: the child sees it taken, its clickable doesn't fire.
    log.clear();
    block.set(true);
    rule.waitForIdle();
    tap(rule, {50, 50});
    CHECK(log.size() >= 2 && log[0] == "ebeveyn önce basış" && log[1] == "çocuk basış (tüketilmiş)");
    CHECK(clicks == 0);
    // Nobody inside takes the release: the click comes before the parent's handler does.
    block.set(false);
    childTakes.set(false);
    parentTakes.set(true);
    rule.waitForIdle();
    tap(rule, {50, 50});
    CHECK(clicks == 1);
}

TEST(movable_content_with_parameters_keeps_its_state_where_it_goes) {
    auto wide = mutableStateOf(false);
    auto title = mutableStateOf(std::string("bir"));
    struct Card {
        std::string where;
    };
    std::vector<std::string> seen;
    MovableContentOf<std::string, int> card = movableContentOf<std::string, int>([&](const std::string& name, const int& n) {
        auto clicks = remember([] { return mutableStateOf(0); });  // goes with it
        Text(std::format("{} {} {}", name, n, clicks.get()), Modifier().testTag("kart").clickable([clicks] { clicks.set(clicks.peek() + 1); }));
    });
    auto framed = movableContentWithReceiverOf<Card, int>([&](Card& c, const int& n) {
        auto made = remember([] { static int count = 0; return ++count; });
        seen.push_back(std::format("{} {} {}", c.where, n, made));
    });
    KompozTestRule rule([&] {
        Card inRow{"satır"}, inColumn{"sütun"};
        if (wide.get())
            Row([=, &card]() mutable {
                card(title.get(), 2);
                framed(inRow, 2);
            });
        else
            Column([=, &card]() mutable {
                card(title.get(), 1);
                framed(inColumn, 1);
            });
    });
    rule.onNodeWithTag("kart").performClick();
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("kart").text() == "bir 1 1");
    // Moved into a Row with new parameters: its clicks came along; the receiver is the new one.
    wide.set(true);
    title.set("iki");
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("kart").text() == "iki 2 1");
    CHECK(!seen.empty() && seen.front() == "sütun 1 1" && seen.back() == "satır 2 1");  // remembered once: moved, not made again
}

TEST(movable_content_leaves_a_container_from_two_groups_down) {
    // The container goes while the content moves out of a group inside it (to elsewhere): the place
    // it leaves in that group is no group to forget. (It crashed going from one screen to another.)
    auto inside = mutableStateOf(true);
    std::optional<MovableContent> tile;
    KompozTestRule rule([&] {
        if (!tile) tile = remember([] { return movableContentOf([] {
            auto clicks = remember([] { return mutableStateOf(0); });
            Text(std::format("kutu {}", clicks.get()), Modifier().testTag("kutu").clickable([clicks] { clicks.set(clicks.peek() + 1); }));
        }); });
        // The container is left first (its group ends before the content is called again further on).
        Column(Modifier(), [=, &tile] {
            if (inside.get())
                Box(Modifier().testTag("dış"), [=, &tile] {
                    Box(Modifier(), [=, &tile] {
                        Text("önce");  // siblings: the empty place is sorted among them
                        (*tile)();
                        Text("sonra");
                    });
                });
        });
        Row(Modifier(), [=, &tile] { if (!inside.get()) (*tile)(); });
    });
    rule.onNodeWithTag("kutu").performClick();
    rule.waitForIdle();
    inside.set(false);
    rule.waitForIdle();
    CHECK(!rule.onNodeWithTag("dış").exists());
    CHECK(rule.onNodeWithTag("kutu").text() == "kutu 1");  // moved, its state with it
}

TEST(movable_content_keeps_its_state_wherever_it_goes) {
    auto wide = mutableStateOf(true), inFirst = mutableStateOf(true), shown = mutableStateOf(true), twice = mutableStateOf(false);
    auto counts = std::make_shared<std::map<std::string, int>>();  // effects started and disposed, per content
    std::optional<MovableContent> card, chip;
    auto counter = [counts](std::string name) {
        return [counts, name] {
            auto n = remember([] { return mutableStateOf(0); });
            LaunchedEffect(0, [counts, name]() -> Task {
                ++(*counts)[name + " başladı"];
                co_return;
            });
            DisposableEffect(0, [counts, name]() -> std::function<void()> { return [counts, name] { ++(*counts)[name + " bitti"]; }; });
            Text(std::format("{} {}", name, n.get()), Modifier().clickable([n] { n.set(n.peek() + 1); }).testTag(name));
        };
    };
    KompozTestRule rule([&] {
        if (!card) card = remember([&] { return movableContentOf(counter("kart")); });
        if (!chip) chip = remember([&] { return movableContentOf(counter("çip")); });
        Column([=, &card, &chip] {
            // A Row or a Column: the content goes from one to the other.
            if (wide.get())
                Row(Modifier().testTag("satır"), [=, &card] { if (shown.get()) (*card)(); });
            else
                Column(Modifier().testTag("sütun"), [=, &card] {
                    if (shown.get()) (*card)();
                    if (twice.get()) (*card)();  // a second instance
                });
            // From the first box (composed first) to the second.
            Box(Modifier().testTag("bir"), [=, &chip] { if (inFirst.get()) (*chip)(); });
            Box(Modifier().testTag("iki"), [=, &chip] { if (!inFirst.get()) (*chip)(); });
        });
    });
    auto click = [&](const char* tag) { rule.onNodeWithTag(tag).performClick(); rule.waitForIdle(); };
    click("kart");
    click("kart");
    click("çip");
    CHECK(rule.onNodeWithText("kart 2").exists() && rule.onNodeWithText("çip 1").exists());
    // The Row becomes a Column: the card's count, its node and its running effects go along.
    wide.set(false);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("kart 2").exists() && (*counts)["kart başladı"] == 1 && (*counts)["kart bitti"] == 0);
    LayoutNode* cardNode = rule.onNodeWithTag("kart").node();
    CHECK(cardNode && cardNode->parent == rule.onNodeWithTag("sütun").node());
    // The first box lets go of the chip and the second, composed after it, takes it.
    inFirst.set(false);
    rule.waitForIdle();
    LayoutNode* chipNode = rule.onNodeWithTag("çip").node();
    CHECK(rule.onNodeWithText("çip 1").exists() && (*counts)["çip başladı"] == 1 && (*counts)["çip bitti"] == 0);
    CHECK(chipNode && chipNode->parent == rule.onNodeWithTag("iki").node());
    // Called twice: the second is a new instance, starting over.
    twice.set(true);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("kart 2").exists() && rule.onNodeWithText("kart 0").exists() && (*counts)["kart başladı"] == 2);
    twice.set(false);
    rule.waitForIdle();
    CHECK((*counts)["kart bitti"] == 1 && rule.onNodeWithText("kart 2").exists());
    // No longer called: it leaves the composition once.
    shown.set(false);
    rule.waitForIdle();
    CHECK((*counts)["kart bitti"] == 2 && !rule.onNodeWithText("kart 2").exists());
    shown.set(true);  // back: from scratch
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("kart 0").exists() && (*counts)["kart başladı"] == 3);
}

TEST(blend_modes_fade_an_offscreen_layer) {
    ColorScheme cs = lightColorScheme();
    auto offscreen = mutableStateOf(true);
    KompozTestRule rule([&] {
        // A list's bottom edge faded out: the content, then a gradient that keeps only what is
        // under its alpha (DstIn), in a layer of its own.
        Box(Modifier().size(100, 200)
                .graphicsLayer([&](GraphicsLayerScope& l) {
                    l.compositingStrategy = offscreen.get() ? CompositingStrategy::Offscreen : CompositingStrategy::Auto;
                })
                .drawWithContent([](ContentDrawScope& d) {
                    d.drawContent();
                    d.drawRect(Brush::verticalGradient({colors::Black, colors::Transparent}), {}, std::nullopt, 1, Fill, {}, BlendMode::DstIn);
                    Path corner;
                    corner.addRect({0, 0, 10, 10});
                    d.drawPath(corner, colors::Black, 1, Fill, {}, BlendMode::Clear);
                    d.drawCircle(colors::Black, 5, Offset{50, 50}, 1, Fill, {}, BlendMode::DstOut);
                }),
            [=, &cs] { Box(Modifier().fillMaxSize().background(cs.primary)); });
    });
    auto draw = [&] {
        testing::RecordingCanvas c;
        rule.host().draw(c);
        return c;
    };
    testing::RecordingCanvas c = draw();
    // Its own layer even at full alpha with no transform; the content plain, the mask DstIn.
    CHECK(c.layers == 1 && c.layerBounds.size() == 1 && sameRect(c.layerBounds[0], {0, 0, 100, 200}));
    CHECK((c.rectBlends == std::vector<BlendMode>{BlendMode::SrcOver, BlendMode::DstIn, BlendMode::DstOut}));
    CHECK((c.pathBlends == std::vector<BlendMode>{BlendMode::Clear}) && c.blendStack.empty());
    // Auto: no layer of its own (the blend modes would act on what is behind).
    offscreen.set(false);
    rule.waitForIdle();
    c = draw();
    CHECK(c.layers == 0);
    // Recorded and replayed the same way.
    offscreen.set(true);
    rule.waitForIdle();
    DisplayList list(rule.host().textMeasurer());
    list.begin({400, 800}, 0.5f);
    rule.host().draw(list);
    list.end();
    testing::RecordingCanvas replayed;
    list.replay(replayed);
    CHECK((replayed.rectBlends == std::vector<BlendMode>{BlendMode::SrcOver, BlendMode::DstIn, BlendMode::DstOut}));
    CHECK((replayed.pathBlends == std::vector<BlendMode>{BlendMode::Clear}) && replayed.blendStack.empty());
    // The Porter-Duff modes added for images' tints too: half red over half white.
    Color red{1, 0, 0, 0.5f}, white{1, 1, 1, 0.5f};
    auto tint = [&](BlendMode m) { return ColorFilter::tint(red, m).apply(white); };
    auto close = [](Color a, Color b) { return near(a.red(), b.red(), 0.01f) && near(a.green(), b.green(), 0.01f) && near(a.blue(), b.blue(), 0.01f) && near(a.alpha(), b.alpha(), 0.01f); };
    CHECK(close(tint(BlendMode::Clear), {0, 0, 0, 0}) && close(tint(BlendMode::Dst), white));
    CHECK(close(tint(BlendMode::DstOut), {1, 1, 1, 0.25f}) && close(tint(BlendMode::SrcOut), {1, 0, 0, 0.25f}));
    CHECK(close(tint(BlendMode::Xor), {1, 0.5f, 0.5f, 0.5f}) && close(tint(BlendMode::DstAtop), {1, 0.5f, 0.5f, 0.5f}));
    CHECK(close(tint(BlendMode::DstOver), {1, 2.f / 3, 2.f / 3, 0.75f}));
}

TEST(blur_is_a_graphics_layer_with_a_blur_effect) {
    auto radius = mutableStateOf(8.f), radiusY = mutableStateOf(8.f);
    auto edges = mutableStateOf(BlurredEdgeTreatment::Rectangle);
    KompozTestRule rule([&] {
        Box(Modifier().padding(50).size(100).blur(radius.get(), radiusY.get(), edges.get()).background(colors::Black));
    });
    auto draw = [&] {
        testing::RecordingCanvas c;
        rule.host().draw(c);
        return c;
    };
    // Rectangle: clipped to the bounds, blurred within them, the edges' pixels taken past them.
    testing::RecordingCanvas c = draw();
    CHECK(c.layers == 1 && c.layerEffects.size() == 1 && c.layerEffects[0] == BlurEffect(8, 8, TileMode::Clamp));
    CHECK(sameRect(c.layerBounds[0], {50, 50, 100, 100}) && c.clips.size() == 1 && sameRect(c.clips[0], {50, 50, 100, 100}));
    // Unbounded: spreading out, fading past the bounds, nothing clipped; each way its own radius.
    edges.set(BlurredEdgeTreatment::Unbounded);
    radiusY.set(4);
    rule.waitForIdle();
    c = draw();
    CHECK(c.layerEffects.size() == 1 && c.layerEffects[0] == BlurEffect(8, 4, TileMode::Decal) && c.clips.empty() && c.clipShapes.empty());
    CHECK(sameRect(c.layerBounds[0], {50, 50, 100, 100}));
    // Recorded and replayed the same way.
    DisplayList list(rule.host().textMeasurer());
    list.begin({400, 800}, 0.5f);
    rule.host().draw(list);
    list.end();
    testing::RecordingCanvas replayed;
    list.replay(replayed);
    CHECK(replayed.layerEffects.size() == 1 && replayed.layerEffects[0] == BlurEffect(8, 4, TileMode::Decal));
    // A shape of its own: cut to it.
    edges.set(BlurredEdgeTreatment{CircleShape});
    rule.waitForIdle();
    c = draw();
    CHECK(c.layerEffects.size() == 1 && c.layerEffects[0] == BlurEffect(8, 4, TileMode::Clamp));
    CHECK(c.clipShapes.size() == 1 && near(c.clipShapes[0].radii.topLeft, 50) && sameRect(c.clipShapes[0].bounds, {50, 50, 100, 100}));
    // As in Compose, blurred only if both radii are: one of 0 leaves the clip alone.
    radiusY.set(0);
    edges.set(BlurredEdgeTreatment::Rectangle);
    rule.waitForIdle();
    c = draw();
    CHECK(c.layers == 0 && c.clips.size() == 1 && c.rects.size() == 1);
    // Unbounded, nothing to blur: as it is.
    edges.set(BlurredEdgeTreatment::Unbounded);
    rule.waitForIdle();
    c = draw();
    CHECK(c.layers == 0 && c.clips.empty() && c.rects.size() == 1);
}

TEST(render_effects_chain_and_reach_past_the_bounds) {
    RenderEffect e = OffsetEffect(BlurEffect(2, 3, TileMode::Mirror), {5, -1});
    CHECK(e.steps().size() == 2 && e.steps()[0].kind == RenderEffect::Step::Kind::Blur && e.steps()[1].kind == RenderEffect::Step::Kind::Offset);
    CHECK(near(e.steps()[0].radiusX, 2, 1e-6f) && near(e.steps()[0].radiusY, 3, 1e-6f) && e.steps()[0].edgeTreatment == TileMode::Mirror);
    CHECK(near(e.steps()[1].offset.x, 5, 1e-6f) && near(e.steps()[1].offset.y, -1, 1e-6f));
    CHECK(BlurEffect(std::nullopt, 4) == BlurEffect(4, 4) && !(BlurEffect(4, 4) == BlurEffect(4, 4, TileMode::Decal)));
    CHECK(OffsetEffect(1, 2) == OffsetEffect(std::nullopt, {1, 2}) && !(OffsetEffect(1, 2) == OffsetEffect(2, 1)));
    CHECK(BlurEffect(-3, 2).steps()[0].radiusX == 0);  // (none that way)
    // Where it may reach: three sigmas (0.57735 r + 0.5 px, the half pixel up to 2.5 dp) each way, then moved.
    Rect out = e.outputBounds({10, 10, 20, 20});
    float x = 3 * 0.57735f * 2 + 2.5f, y = 3 * 0.57735f * 3 + 2.5f;
    CHECK(near(out.x, 10 - x + 5, 1e-4f) && near(out.y, 10 - y - 1, 1e-4f) && near(out.width, 20 + 2 * x, 1e-4f) &&
          near(out.height, 20 + 2 * y, 1e-4f));
    CHECK(sameRect(BlurEffect(0, 0).outputBounds({1, 2, 3, 4}), {1, 2, 3, 4}));
    // Modifiers with them compare by them (a composable called with an equal one is skipped).
    CHECK(Modifier().blur(4) == Modifier().blur(4) && !(Modifier().blur(4) == Modifier().blur(5)));
    CHECK(!(Modifier().blur(4) == Modifier().blur(4, BlurredEdgeTreatment::Unbounded)));
    CHECK(!(Modifier().graphicsLayer({.renderEffect = OffsetEffect(1, 0)}) == Modifier().graphicsLayer({.renderEffect = OffsetEffect(2, 0)})));
}

TEST(blur_radius_specs_make_compose_effects) {
    using Kind = RenderEffect::Step::Kind;
    auto progressive = [](const RenderEffect& e) { return e.steps().size() == 1 && e.steps()[0].kind == Kind::ProgressiveBlur ? &*e.steps()[0].progressive : nullptr; };
    auto stops = [](std::vector<std::pair<float, float>> want, const RenderEffect::Progressive* p) { return p && p->stops == want; };
    // Uniform: the platform's blur, clamped unless decal (repeated and mirrored edges taken as clamped, as Compose's).
    CHECK(BlurRadiusSpec::uniform(6).createRenderEffect({100, 50}) == BlurEffect(6, 6, TileMode::Clamp));
    CHECK(BlurRadiusSpec::uniform(6).createRenderEffect({100, 50}, TileMode::Mirror) == BlurEffect(6, 6, TileMode::Clamp));
    CHECK(BlurRadiusSpec::uniform(6).createRenderEffect({100, 50}, TileMode::Decal) == BlurEffect(6, 6, TileMode::Decal));
    // Down, across, along a line: from the top, the left, the start; its size's far side.
    RenderEffect down = BlurRadiusSpec::verticalGradient(0, 12).createRenderEffect({100, 50}, TileMode::Decal);
    const RenderEffect::Progressive* p = progressive(down);
    CHECK(p && !p->radial && p->start == (Offset{0, 0}) && p->end == (Offset{0, 50}) && stops({{0, 0}, {1, 12}}, p));
    CHECK(down.steps()[0].edgeTreatment == TileMode::Decal);
    RenderEffect across = BlurRadiusSpec::horizontalGradient(4, 2).createRenderEffect({100, 50});
    p = progressive(across);
    CHECK(p && p->end == (Offset{100, 0}) && stops({{0, 4}, {1, 2}}, p));
    RenderEffect along = BlurRadiusSpec::linearGradient({10, 5}, {60, 40}, 3, 9).createRenderEffect({100, 50});
    p = progressive(along);
    CHECK(p && p->start == (Offset{10, 5}) && p->end == (Offset{60, 40}));
    // Out from a center: its middle and half its shorter side unless set (a fall-off that isn't positive as unset).
    RenderEffect out = BlurRadiusSpec::radialGradient(8, 0).createRenderEffect({100, 50});
    p = progressive(out);
    CHECK(p && p->radial && p->start == (Offset{50, 25}) && near(p->radius, 25, 1e-6f));
    RenderEffect around = BlurRadiusSpec::radialGradient({{0, 2}, {1, 6}}, Offset{10, 10}, 30.f).createRenderEffect({100, 50});
    p = progressive(around);
    CHECK(p && p->start == (Offset{10, 10}) && near(p->radius, 30, 1e-6f));
    CHECK(BlurRadiusSpec::radialGradient(8, 0, std::nullopt, -4.f) == BlurRadiusSpec::radialGradient(8, 0));
    // Stops sorted by their fractions (stably), the fractions kept to 0..1, radii below 0 taken as 0.
    RenderEffect sorted = BlurRadiusSpec::verticalGradient({{0.8f, 4}, {0.2f, 8}, {0.2f, 2}, {1.5f, -3}}).createRenderEffect({10, 10});
    p = progressive(sorted);
    CHECK(stops({{0.2f, 8}, {0.2f, 2}, {0.8f, 4}, {1, 0}}, p));
    // Nothing to blur: an effect that changes nothing.
    CHECK(BlurRadiusSpec::verticalGradient(0, 0).createRenderEffect({10, 10}) == OffsetEffect(0, 0));
    CHECK(BlurRadiusSpec::verticalGradient(0, 12) == BlurRadiusSpec::verticalGradient({{0, 0}, {1, 12}}));
    CHECK(!(BlurRadiusSpec::verticalGradient(0, 12) == BlurRadiusSpec::horizontalGradient(0, 12)));
    // It reaches as far as its widest radius.
    CHECK(sameRect(down.outputBounds({0, 0, 100, 50}), {-13, -13, 126, 76}));
    // A shader's: each pixel by the widest times its alpha, the shader made for the layer's size and density.
    Size madeFor;
    Density madeAt;
    BlurRadiusSpec masked = BlurRadiusSpec::shader(10, [&](Density density, Size size) {
        madeFor = size, madeAt = density;
        return LinearGradientShader({0, 0}, {size.width, 0}, {colors::Transparent, colors::Black});
    });
    RenderEffect byShader = masked.createRenderEffect({80, 40}, TileMode::Decal, {2.5f, 1.25f});
    p = progressive(byShader);
    CHECK(p && p->shader && *p->shader == LinearGradientShader({0, 0}, {80, 0}, {colors::Transparent, colors::Black}) && stops({{0, 10}, {1, 10}}, p));
    CHECK(near(madeFor.width, 80, 1e-6f) && near(madeFor.height, 40, 1e-6f) && madeAt == (Density{2.5f, 1.25f}));
    CHECK(byShader.steps()[0].edgeTreatment == TileMode::Decal && sameRect(byShader.outputBounds({0, 0, 80, 40}), {-11, -11, 102, 62}));
    CHECK(!progressive(down)->shader);
    CHECK(BlurRadiusSpec::shader(0, [](Density, Size) { return Shader(); }).createRenderEffect({10, 10}) == OffsetEffect(0, 0));
    BlurRadiusSpec same = masked;
    CHECK(same == masked && !(masked == BlurRadiusSpec::shader(10, [](Density, Size) { return Shader(); })) && !(masked == BlurRadiusSpec::uniform(10)));
}

TEST(blur_with_a_radius_spec_is_a_layer_as_composes) {
    auto edges = mutableStateOf(BlurredEdgeTreatment::Rectangle);
    auto alpha = mutableStateOf(1.f);
    auto spec = mutableStateOf(BlurRadiusSpec::verticalGradient(0, 12));
    KompozTestRule rule([&] {
        Box(Modifier().padding(50).size(100, 60).blur(spec.get(), edges.get(), alpha.get()).background(colors::Black));
    });
    auto draw = [&] {
        testing::RecordingCanvas c;
        rule.host().draw(c);
        return c;
    };
    testing::RecordingCanvas c = draw();
    CHECK(c.layers == 1 && c.layerEffects[0] == BlurRadiusSpec::verticalGradient(0, 12).createRenderEffect({100, 60}, TileMode::Clamp));
    CHECK(c.clips.size() == 1 && sameRect(c.clips[0], {50, 50, 100, 60}) && sameRect(c.layerBounds[0], {50, 50, 100, 60}));
    edges.set(BlurredEdgeTreatment::Unbounded);
    alpha.set(0.5f);
    rule.waitForIdle();
    c = draw();
    CHECK(c.layers == 1 && c.layerEffects[0] == BlurRadiusSpec::verticalGradient(0, 12).createRenderEffect({100, 60}, TileMode::Decal));
    CHECK(c.clips.empty() && near(c.layerAlphas[0], 0.5f));
    // A uniform 0: no effect; faded, a layer all the same.
    spec.set(BlurRadiusSpec::uniform(0));
    rule.waitForIdle();
    c = draw();
    CHECK(c.layers == 1 && !c.layerEffects[0] && near(c.layerAlphas[0], 0.5f));
    // Compared by value; a block isn't, and is read while drawing, with the size.
    CHECK(Modifier().blur(BlurRadiusSpec::uniform(3)) == Modifier().blur(BlurRadiusSpec::uniform(3)));
    CHECK(!(Modifier().blur(BlurRadiusSpec::uniform(3)) == Modifier().blur(BlurRadiusSpec::uniform(3), BlurredEdgeTreatment::Rectangle, 0.5f)));
    auto radius = mutableStateOf(4.f);
    Size seen;
    int compositions = 0;
    KompozTestRule blocks([&] {
        ++compositions;
        Box(Modifier().size(80, 40).blur([&](BlurScope& b) {
            seen = b.size;
            b.blurRadiusSpec = BlurRadiusSpec::radialGradient(radius.get(), 0);
            b.edgeTreatment = BlurredEdgeTreatment{CircleShape};
        }));
    });
    testing::RecordingCanvas d;
    blocks.host().draw(d);
    CHECK(d.layers == 1 && d.layerEffects[0] == BlurRadiusSpec::radialGradient(4, 0).createRenderEffect({80, 40}, TileMode::Clamp));
    CHECK(near(seen.width, 80) && near(seen.height, 40) && d.clipShapes.size() == 1 && near(d.clipShapes[0].radii.topLeft, 20));
    radius.set(9);
    blocks.waitForIdle();
    testing::RecordingCanvas e;
    blocks.host().draw(e);
    CHECK(compositions == 1 && e.layerEffects.size() == 1 && e.layerEffects[0] == BlurRadiusSpec::radialGradient(9, 0).createRenderEffect({80, 40}, TileMode::Clamp));
    // A shader's is made with the node's density.
    Density madeAt;
    BlurRadiusSpec masked = BlurRadiusSpec::shader(6, [&](Density density, Size size) {
        madeAt = density;
        return LinearGradientShader({0, 0}, {0, size.height}, {colors::Transparent, colors::Black});
    });
    KompozTestRule shaded([&] { Box(Modifier().size(80, 40).blur(masked)); });
    shaded.host().setDensity({2, 1.5f});
    shaded.waitForIdle();
    testing::RecordingCanvas f;
    shaded.host().draw(f);
    CHECK(madeAt == (Density{2, 1.5f}) && f.layers == 1 && f.layerEffects[0] == masked.createRenderEffect({80, 40}, TileMode::Clamp, {2, 1.5f}));
}

TEST(blur_types_blur_the_node_what_it_draws_or_what_is_behind) {
    Color red{1, 0, 0, 1}, blue{0, 0, 1, 1}, green{0, 1, 0, 1};
    auto type = mutableStateOf(BlurType::Self);
    auto edges = mutableStateOf(BlurredEdgeTreatment::Rectangle);
    KompozTestRule rule([&] {
        Box(Modifier().offset(20, 20).size(100), [=, &blue, &green, &red] {
            Box(Modifier().background(green).size(100));  // behind
            Box(Modifier().size(80).blur(6, edges.get(), type.get()).padding(10).clip(RoundedCornerShape(8))
                    .graphicsLayer({.alpha = 0.5f}).background(red),
                [=, &blue] { Box(Modifier().size(20).background(blue)); });
        });
    });
    auto draw = [&] {
        testing::RecordingCanvas c;
        rule.host().draw(c);
        return c;
    };
    // Self: what the node draws itself (its background, in its clip and faded) through the blur's
    // layer; its child after it, out of it, sharp, but in the clip and faded as the elements in
    // between have it.
    testing::RecordingCanvas c = draw();
    CHECK(c.rects.size() == 3 && c.rectColors[1].red() == 1 && c.rectColors[2].blue() == 1);
    CHECK(c.layerEffects.size() == 3 && c.layerEffects[0] == BlurEffect(6, 6, TileMode::Clamp) && !c.layerEffects[1] && !c.layerEffects[2]);
    CHECK(c.rectDepths.size() == 3 && c.rectDepths[0] == 0 && c.rectDepths[1] == 2 && c.rectDepths[2] == 1);  // the child in the faded layer alone
    CHECK(near(c.layerAlphas[1], 0.5f) && near(c.layerAlphas[2], 0.5f));
    CHECK(c.clipShapes.size() == 2 && sameRect(c.clipShapes[0].bounds, {30, 30, 60, 60}) && sameRect(c.clipShapes[1].bounds, {30, 30, 60, 60}));
    CHECK(sameRect(c.rects[2], {30, 30, 20, 20}) && c.backdrops.empty());
    // Morph: what is behind blurred within the node's shape, then the node over it, sharp.
    type.set(BlurType::Morph);
    rule.waitForIdle();
    c = draw();
    CHECK(c.backdrops.size() == 1 && sameRect(c.backdrops[0].bounds, {20, 20, 80, 80}) && c.backdrops[0].effect == BlurEffect(6, 6, TileMode::Clamp));
    CHECK(near(c.backdrops[0].alpha, 1) && c.order == "rbrr" && c.clips.size() == 1 && sameRect(c.clips[0], {20, 20, 80, 80}));
    CHECK(c.layerEffects.size() == 1 && !c.layerEffects[0]);  // (the graphicsLayer's, faded)
    // Unbounded: not cut, spreading out.
    edges.set(BlurredEdgeTreatment::Unbounded);
    rule.waitForIdle();
    c = draw();
    CHECK(c.backdrops.size() == 1 && c.backdrops[0].effect == BlurEffect(6, 6, TileMode::Decal) && c.clips.empty());
    // Family: as Compose's.
    type.set(BlurType::Family);
    rule.waitForIdle();
    c = draw();
    CHECK(c.backdrops.empty() && c.layerEffects.size() == 2 && c.layerEffects[0] == BlurEffect(6, 6, TileMode::Decal) && c.rectDepths[2] == 2);
    // With a spec (and a block): its alpha on what is behind; types compared.
    KompozTestRule glass([&] {
        Box(Modifier().size(100).blur([](BlurScope& b) {
            b.blurRadiusSpec = BlurRadiusSpec::verticalGradient(0, 10);
            b.alpha = 0.4f;
            b.type = BlurType::Morph;
        }));
    });
    testing::RecordingCanvas d;
    glass.host().draw(d);
    CHECK(d.backdrops.size() == 1 && near(d.backdrops[0].alpha, 0.4f) && d.layers == 0 &&
          d.backdrops[0].effect == BlurRadiusSpec::verticalGradient(0, 10).createRenderEffect({100, 100}, TileMode::Clamp));
    CHECK(!(Modifier().blur(4, BlurredEdgeTreatment::Rectangle, BlurType::Morph) == Modifier().blur(4, BlurredEdgeTreatment::Rectangle, BlurType::Self)));
    CHECK(Modifier().blur(4, BlurredEdgeTreatment::Rectangle, BlurType::Morph) == Modifier().blur(4, BlurredEdgeTreatment::Rectangle, BlurType::Morph));
}

TEST(display_list_backdrops_are_drawn_anew_with_what_is_behind) {
    auto behind = mutableStateOf(0.f), over = mutableStateOf(0.f), far = mutableStateOf(0.f);
    KompozTestRule rule([&] {
        Box(Modifier().fillMaxSize(), [=] {
            Box(Modifier().offset(100, 100).size(10).background(Color{behind.get(), 0, 1, 1}));  // near the glass: what it reads
            Box(Modifier().offset(300, 300).size(10).background(Color{far.get(), 0, 1, 1}));   // far from it
            Box(Modifier().offset(120, 120).size(100).blur(10, BlurredEdgeTreatment::Rectangle, BlurType::Morph), [=] {
                Box(Modifier().size(10).background(Color{over.get(), 1, 0, 1}));  // on the glass
            });
        });
    }, {400, 400});
    DisplayList list(rule.host().textMeasurer());
    auto frame = [&] {
        list.begin({400, 400}, 1);
        rule.host().draw(list);
        return list.end();
    };
    frame();
    // What it reads: from three sigmas past it (the half pixel taken as up to 2.5 dp); it shows
    // within it (clipped).
    float reach = 3 * 0.57735f * 10 + 2.5f;
    auto whole = [&](const std::optional<Rect>& d) {
        return d && d->x <= 120 - reach && d->y <= 120 - reach && d->right() >= 220 + reach && d->bottom() >= 220 + reach;
    };
    behind.set(1);  // changed behind it, outside it: it changes, and all it reads is drawn anew
    rule.waitForIdle();
    CHECK(whole(frame()));
    over.set(1);  // on it: the same
    rule.waitForIdle();
    CHECK(whole(frame()));
    far.set(1);  // nowhere near: only that
    rule.waitForIdle();
    std::optional<Rect> d = frame();
    CHECK(d && d->x >= 290 && d->y >= 290);
    // Replayed where something behind it changed: it too.
    behind.set(0.5f);
    rule.waitForIdle();
    d = frame();
    testing::RecordingCanvas c;
    if (d) list.replay(c, *d);
    CHECK(c.backdrops.size() == 1 && sameRect(c.backdrops[0].bounds, {120, 120, 100, 100}));
}

TEST(elevation_shadows_go_with_graphics_layers) {
    Color red{1, 0, 0, 1};
    auto look = [](const std::function<void()>& content, std::optional<Rect> visible = {}) {
        KompozTestRule rule(content, {400, 400});
        auto canvas = std::make_shared<testing::RecordingCanvas>();
        canvas->visible = visible;
        rule.host().draw(*canvas);
        return canvas;
    };
    // Flat: its shape's outline, as high as its elevation, before its content, not clipped.
    auto flat = look([&] {
        Box(Modifier().offset(20, 30).size(60, 40).graphicsLayer({.shadowElevation = 6, .ambientShadowColor = red, .shape = RoundedCornerShape(8)})
                .background(red));
    });
    CHECK(flat->elevationShadows.size() == 1 && flat->order.substr(0, 2) == "er" && flat->clipShapes.empty() && flat->layers == 0);
    if (flat->elevationShadows.size() == 1) {
        const auto& e = flat->elevationShadows[0];
        CHECK(e.shadow.plane == (std::array<float, 3>{0, 0, 6}) && e.shadow.ambientColor == red && e.shadow.spotColor == DefaultShadowColor);
        CHECK(sameRect(e.bounds, {20, 30, 60, 40}) && e.outline.kind == Outline::Kind::Rounded && near(e.outline.roundRect.topLeft.x, 8) && e.shadow.alpha == 1);
    }
    // Faded: its alpha (seen through), the shadow outside its layer.
    auto faded = look([&] { Box(Modifier().size(40).graphicsLayer({.alpha = 0.5f, .shadowElevation = 3})); });
    CHECK(faded->elevationShadows.size() == 1 && near(faded->elevationShadows[0].shadow.alpha, 0.5f, 1e-6f) && faded->layers == 1);
    // Turned in 3D: each point as high as Android's true 3D transform puts it (turned about x, then
    // y, about the pivot), raised by the elevation.
    auto tilted = look([&] { Box(Modifier().offset(100, 100).size(80, 60).graphicsLayer({.shadowElevation = 6, .rotationX = 30, .rotationY = 20})); });
    CHECK(tilted->elevationShadows.size() == 1);
    if (tilted->elevationShadows.size() == 1) {
        const auto& p = tilted->elevationShadows[0].shadow.plane;
        float a = -std::cos(30 * std::numbers::pi_v<float> / 180) * std::sin(20 * std::numbers::pi_v<float> / 180), b = std::sin(30 * std::numbers::pi_v<float> / 180);
        CHECK(near(p[0], a, 1e-4f) && near(p[1], b, 1e-4f) && near(p[2], 6 - a * 140 - b * 130, 1e-3f));  // (the pivot: its middle, 140, 130)
        CHECK(tilted->transforms.size() == 1);
    }
    // Off the screen, its shadow on it: drawn (its reach counted); further off: not.
    auto edge = [&](float x) {
        return look([&] { Box(Modifier().offset(x, 100).size(40).graphicsLayer({.shadowElevation = 24})); }, Rect{0, 0, 400, 400})->elevationShadows.size();
    };
    CHECK(edge(405) == 1 && edge(560) == 0);
    // A GraphicsLayer's.
    auto recorded = look([&] {
        auto layer = rememberGraphicsLayer();
        Box(Modifier().size(100).drawWithContent([layer](ContentDrawScope& d) {
            d.record(layer, [&](DrawScope& in) { in.drawRect(Color{0, 0, 1, 1}); }, Size{60, 40});
            layer.properties().shadowElevation = 5;
            layer.setRoundRectOutline({0, 0}, {60, 40}, 6);
            d.drawLayer(layer);
            layer.properties() = {};
        }));
    });
    CHECK(recorded->elevationShadows.size() == 1 && near(recorded->elevationShadows[0].elevation(), 5, 1e-6f) &&
          near(recorded->elevationShadows[0].outline.roundRect.topLeft.x, 6));
    // Modifier::shadow is a graphicsLayer, clipped by default when it is above 0.
    CHECK(Modifier().shadow(4, CircleShape) == Modifier().graphicsLayer({.shadowElevation = 4, .shape = CircleShape, .clip = true}));
    CHECK(Modifier().shadow(4, RectangleShape, false, red, Color{0, 0, 1, 1}) ==
          Modifier().graphicsLayer({.shadowElevation = 4, .ambientShadowColor = red, .spotShadowColor = Color{0, 0, 1, 1}}));
    CHECK(Modifier().shadow(4, 12) == Modifier().shadow(4, RoundedCornerShape(12)));
}

TEST(elevation_shadows_blur_as_skia_where_nothing_does_better) {
    // The default: through drawShadow, in px as Android works them out.
    testing::RecordingCanvas c;
    c.light.center = {100, 0};
    c.light.density = 2;
    Outline o = Outline::Rounded({{0, 0, 40, 20}, 4, 4, 4, 4});
    c.GraphicsContext::drawElevationShadow(o, {30, 50}, ElevationShadow{{0, 0, 10}, Color{1, 0, 0, 1}, Color{0, 0, 1, 1}, 1});
    CHECK(c.shadows.size() == 2);
    if (c.shadows.size() == 2) {
        // Ambient: spread by half the stroke (0.5 (r - b), r = z / 2, b = 0.5 r (1 + z / 128)), blurred by b.
        float z = 20, r = z / 2, b = 0.5f * r * (1 + z / 128), stroke = 0.5f * (r - b);
        const auto& a = c.shadows[0];
        CHECK(sameRect(a.rect, {30, 50, 40, 20}) && near(a.shadow.blurRadius, b / 2, 1e-4f) && near(a.shadow.spread, stroke / 2 / 2, 1e-4f));
        CHECK(a.shadow.color.red() == 1 && near8(a.shadow.color.alpha(), 0.039f));
        // Spot: cast from the light (scaled by Lz / (Lz - z) about its foot), blurred by its radius times z / (Lz - z).
        float lz = 1000, ratio = z / (lz - z), scale = lz / (lz - z);
        const auto& s = c.shadows[1];
        CHECK(near(s.rect.x, 30 * scale - ratio * 100, 1e-3f) && near(s.rect.y, 50 * scale, 1e-3f) && near(s.rect.width, 40 * scale, 1e-3f));
        CHECK(near(s.radii.topLeft, 4 * scale, 1e-4f) && near(s.shadow.blurRadius, 800 * ratio, 1e-3f) && s.shadow.color.blue() == 1 &&
              near8(s.shadow.color.alpha(), 0.19f));
    }
    // A display list: the light's center where its transform takes it; the shadow's reach its area.
    auto up = mutableStateOf(8.f);
    KompozTestRule rule([&] { Box(Modifier().offset(50, 60).size(40).graphicsLayer({.shadowElevation = up.get()})); }, {400, 400});
    DisplayList list(rule.host().textMeasurer());
    list.light.center = {200, 0};
    list.light.density = 2;
    list.begin({400, 400}, 0.5f);
    list.pushTranslation({10, 20});
    CHECK(near(list.lightCenter().x, 190, 1e-4f) && near(list.lightCenter().y, -20, 1e-4f));
    list.popTranslation();
    rule.host().draw(list);
    std::optional<Rect> d = list.end();
    testing::RecordingCanvas replayed;
    list.replay(replayed);
    CHECK(replayed.elevationShadows.size() == 1 && near(replayed.elevationShadows[0].elevation(), 8, 1e-6f));
    ElevationShadow e{{0, 0, 8}};
    Rect reach = e.reach({50, 60, 40, 40}, list.light, list.light.center);
    CHECK(reach.x < 50 && reach.right() > 90 && reach.bottom() > 100);
    // Raised: all it reaches changes.
    up.set(12);
    rule.waitForIdle();
    list.begin({400, 400}, 0.5f);
    rule.host().draw(list);
    d = list.end();
    Rect higher = ElevationShadow{{0, 0, 12}}.reach({50, 60, 40, 40}, list.light, list.light.center);
    CHECK(d && d->x <= higher.x && d->y <= higher.y && d->right() >= higher.right() && d->bottom() >= higher.bottom());
}

// What changed is drawn again as far as drawing it reaches: a path's stamps (a path effect) past
// the path, and a drop shadow's spread out to its miter at a star's points.
TEST(display_list_damage_reaches_what_effects_and_spreads_draw) {
    auto covers = [](const std::optional<Rect>& d, const Rect& r) { return d && d->x <= r.x && d->y <= r.y && d->right() >= r.right() && d->bottom() >= r.bottom(); };
    testing::FakeTextMeasurer measurer;
    DisplayList list(measurer);
    Path line;
    line.moveTo(20, 100);
    line.lineTo(380, 100);
    Path box;  // across the line, 30 up and down
    box.addRect({-2, -30, 4, 60});
    auto stamped = [&](float phase) {
        PathStroke s{1};
        s.pathEffect = PathEffect::stampedPathEffect(box, 40, phase, StampedPathEffectStyle::Rotate);
        return s;
    };
    auto drawn = [&](float phase) {  // where the stamps are at `phase`
        PathStroke s = stamped(phase);
        Path effected;
        return detail::pathEffected(line, s, 1, effected).bounds();
    };
    list.begin({400, 400}, 1);
    list.drawPath(line, {}, Brush::solid(Color{0, 0, 0, 1}), {}, stamped(0));
    list.end();
    CHECK(PathEffect::stampedPathEffect(box, 40, 0, StampedPathEffectStyle::Rotate).reach() >= 30 && PathEffect::dashPathEffect({4, 4}).reach() == 0);
    list.begin({400, 400}, 1);
    list.drawPath(line, {}, Brush::solid(Color{0, 0, 0, 1}), {}, stamped(15));
    std::optional<Rect> d = list.end();
    CHECK(covers(d, drawn(0)) && covers(d, drawn(15)) && drawn(15).y < 75);
    // A drop shadow spread round a star: its points' miters reach past the spread.
    Path star;
    for (int i = 0; i < 10; ++i) {
        float a = float(i) * std::numbers::pi_v<float> / 5, r = i % 2 ? 12.f : 40.f;
        i ? star.lineTo(200 + r * std::sin(a), 250 - r * std::cos(a)) : star.moveTo(200 + r * std::sin(a), 250 - r * std::cos(a));
    }
    star.close();
    Shadow spread{Color{0, 0, 0, 0.5f}, {0, 0}, 0, 6};
    list.begin({400, 400}, 1);
    list.end();
    list.begin({400, 400}, 1);
    list.drawShadowPath(star, {}, spread, false);
    d = list.end();
    CHECK(covers(d, detail::shadowPathReach(star.bounds(), spread, false)) && covers(d, {200 - 40 * 0.96f - 6, 210 - 6, 80, 10}));
}

TEST(drop_shadows_take_brushes_alphas_and_blend_modes) {
    Color red{1, 0, 0, 1}, blue{0, 0, 1, 1};
    Brush brush = Brush::linearGradient({red, blue});
    auto look = [](const std::function<void()>& content) {
        KompozTestRule rule(content, {400, 400});
        auto canvas = std::make_shared<testing::RecordingCanvas>();
        rule.host().draw(*canvas);
        return canvas;
    };
    // A color: faded by its alpha, its blend mode around it; cut where Compose's bitmap ends (its radius and spread out, moved).
    auto plain = look([&] {
        Box(Modifier().offset(20, 20).size(40).dropShadow(RectangleShape, Shadow{.color = red, .offset = {3, 4}, .blurRadius = 6, .spread = 2,
                                                                                  .alpha = 0.5f, .blendMode = BlendMode::Multiply}));
    });
    CHECK(plain->shadows.size() == 1 && near8(plain->shadows[0].shadow.color.alpha(), 0.5f) && plain->layers == 0 &&
          plain->shadows[0].blend == BlendMode::Multiply);
    CHECK(plain->clips.size() == 1 && sameRect(plain->clips[0], {20 - 8 + 3, 20 - 8 + 4, 56, 56}));
    // A brush: in a layer at its alpha, the shadow (white), then the brush SrcIn over it, over what it covers.
    auto painted = look([&] {
        Box(Modifier().offset(20, 20).size(40).dropShadow(RectangleShape, Shadow{.color = red, .blurRadius = 6, .brush = brush, .alpha = 0.5f}));
    });
    CHECK(painted->layers == 1 && near(painted->layerAlphas[0], 0.5f, 1e-6f) && sameRect(painted->layerBounds[0], {14, 14, 52, 52}));
    CHECK(painted->shadows.size() == 1 && painted->shadows[0].shadow.color == colors::White && painted->shadows[0].blend == BlendMode::SrcOver);
    CHECK(painted->gradients == 1 && painted->rectBlends.size() == 1 && painted->rectBlends[0] == BlendMode::SrcIn && sameRect(painted->rects[0], {14, 14, 52, 52}));
    CHECK(painted->order == "sr");
    // Inside: the brush over the shape, not cut.
    auto inner = look([&] { Box(Modifier().offset(20, 20).size(40).innerShadow(RectangleShape, Shadow{.blurRadius = 6, .brush = brush})); });
    CHECK(inner->layers == 1 && sameRect(inner->layerBounds[0], {20, 20, 40, 40}) && inner->clips.empty());
    // A solid brush is its color.
    auto solid = look([&] { Box(Modifier().size(40).dropShadow(RectangleShape, Shadow{.blurRadius = 6, .brush = Brush::solid(blue)})); });
    CHECK(solid->layers == 0 && solid->shadows.size() == 1 && solid->shadows[0].shadow.color == blue);
    // A display list keeps a brushed one whole, for a canvas to draw its own way, replayed
    // onto one without as above; a new brush damages as far as its bitmap.
    CHECK(painted->brushedShadows.size() == 1 && solid->brushedShadows.empty());
    auto tint = mutableStateOf(red);
    KompozTestRule rule([&] {
        Box(Modifier().offset(20, 20).size(40).dropShadow(RectangleShape, Shadow{.offset = {3, 4}, .blurRadius = 6, .brush = Brush::linearGradient({tint.get(), blue})}));
    }, {400, 400});
    DisplayList list(rule.host().textMeasurer());
    list.begin({400, 400}, 0.5f);
    rule.host().draw(list);
    list.end();
    testing::RecordingCanvas own;
    list.replay(own);
    CHECK(own.brushedShadows.size() == 1 && sameRect(own.brushedShadows[0], {20, 20, 40, 40}));
    CHECK(own.layers == 1 && own.order == "sr" && own.rectBlends.size() == 1 && own.rectBlends[0] == BlendMode::SrcIn);
    tint.set(Color{0, 1, 0, 1});
    rule.waitForIdle();
    list.begin({400, 400}, 0.5f);
    rule.host().draw(list);
    std::optional<Rect> d = list.end();
    Rect bitmap{20 - 6 + 3, 20 - 6 + 4, 52, 52};
    CHECK(d && d->x <= bitmap.x && d->y <= bitmap.y && d->right() >= bitmap.right() && d->bottom() >= bitmap.bottom() && d->width <= 54 && d->height <= 54);
}

TEST(graphics_layer_render_effect_draws_through_an_effect_layer) {
    Color red{1, 0, 0, 1};
    auto look = [](const std::function<void()>& content) {
        KompozTestRule rule(content, {400, 400});
        auto canvas = std::make_shared<testing::RecordingCanvas>();
        rule.host().draw(*canvas);
        return canvas;
    };
    // Faded and clipped to a rounded shape: the effect's layer at that alpha, cut by a clip around it.
    auto rounded = look([&] {
        Box(Modifier().size(40).graphicsLayer({.alpha = 0.5f, .shape = RoundedCornerShape(8), .clip = true,
                                               .renderEffect = BlurEffect(3, 3)}).background(red));
    });
    CHECK(rounded->layers == 1 && rounded->layerEffects[0] == BlurEffect(3, 3) && near(rounded->layerAlphas[0], 0.5f));
    CHECK(rounded->clipShapes.size() == 1 && near(rounded->clipShapes[0].radii.topLeft, 8) && rounded->layerCorners[0].max() == 0);
    // Not clipped: no clip; its outsets give it room.
    auto spread = look([&] {
        Box(Modifier().size(40).graphicsLayer({.renderEffect = OffsetEffect(4, 0), .outsets = {2, 2, 2, 2}}).background(red));
    });
    CHECK(spread->layers == 1 && spread->layerEffects[0] == OffsetEffect(4, 0) && spread->clips.empty() && spread->clipShapes.empty());
    CHECK(sameRect(spread->layerBounds[0], {-2, -2, 44, 44}));
    // Off the screen, but blurred into it: drawn.
    KompozTestRule offScreen([&] {
        Box(Modifier().offset(-60, 0).size(40).graphicsLayer({.renderEffect = BlurEffect(20, 20, TileMode::Decal)}).background(red));
    }, {400, 400});
    testing::RecordingCanvas edge;
    edge.visible = Rect{0, 0, 400, 400};
    offScreen.host().draw(edge);
    CHECK(edge.layers == 1);
    // A GraphicsLayer's.
    auto recorded = look([&] {
        auto layer = rememberGraphicsLayer();
        Box(Modifier().size(100).drawWithContent([layer](ContentDrawScope& d) {
            d.record(layer, [&](DrawScope& in) { in.drawRect(Color{0, 0, 1, 1}); }, Size{60, 40});
            layer.properties().renderEffect = BlurEffect(5, 5, TileMode::Decal);
            d.drawLayer(layer);
            layer.properties() = {};
        }));
    });
    CHECK(recorded->layers == 1 && recorded->layerEffects[0] == BlurEffect(5, 5, TileMode::Decal) && sameRect(recorded->layerBounds[0], {0, 0, 60, 40}));
}

TEST(display_list_effect_layers_change_as_a_whole) {
    auto tint = mutableStateOf(0.f);
    KompozTestRule rule([&] {
        Box(Modifier().offset(-50, 100).size(100).blur(10, BlurredEdgeTreatment::Unbounded), [=] {
            Box(Modifier().size(10).background(Color{tint.get(), 0, 1, 1}));  // off the screen: still blurred into it
            Box(Modifier().offset(60, 60).size(10).background(Color{0, 1, 0, 1}));
        });
    }, {400, 400});
    DisplayList list(rule.host().textMeasurer());
    auto frame = [&] {
        list.begin({400, 400}, 1);
        rule.host().draw(list);
        return list.end();
    };
    frame();
    tint.set(1);
    rule.waitForIdle();
    std::optional<Rect> d = frame();
    // A change off the screen: all of what the blur spreads it over on the screen changes (three
    // sigmas past the bounds, and two pixels).
    float reach = 3 * 0.57735f * 10 + 2.5f + 2;
    CHECK(d && d->x == 0 && near(d->y, 100 - reach, 1.01f) && near(d->right(), 50 + reach, 1.01f) && near(d->bottom(), 200 + reach, 1.01f));
    // Replaying a part of it replays all that is in it, what is off the screen too.
    testing::RecordingCanvas part;
    list.replay(part, Rect{40, 120, 4, 4});
    CHECK(part.layers == 1 && part.rects.size() == 2);
}

TEST(bidi_isolates_keep_their_direction_inside_and_stay_out_of_the_way) {
    // Each run's text, left to right on screen, "<" marking the right-to-left ones.
    auto runs = [](const std::string& text, bool rtl) {
        std::vector<std::string> out;
        for (const bidi::Run& r : bidi::visualRuns(text, rtl))
            out.push_back((r.rtl ? "<" : "") + text.substr(size_t(r.start), size_t(r.end - r.start)));
        return out;
    };
    using V = std::vector<std::string>;
    const std::string ahmet = "\u0623\u062D\u0645\u062F";  // أحمد
    const std::string RLI = "\u2067", LRI = "\u2066", FSI = "\u2068", PDI = "\u2069";
    // Without an isolate the number after the Arabic name goes with it (an Arabic number, shown
    // to its left).
    CHECK((runs("Yorum " + ahmet + " 3 kez", false) == V{"Yorum ", "3", "<" + ahmet + " ", " kez"}));
    // Isolated, the name is right to left on its own and the number stays in the sentence.
    CHECK((runs("Yorum " + RLI + ahmet + PDI + " 3 kez", false) == V{"Yorum " + RLI, "<" + ahmet, PDI + " 3 kez"}));
    // FSI takes the direction of what it holds: Arabic inside, right to left; Latin inside a
    // right-to-left paragraph, left to right (its marks and the spaces round it go with the
    // Arabic on either side).
    CHECK((runs("a " + FSI + ahmet + PDI + " b", false) == V{"a " + FSI, "<" + ahmet, PDI + " b"}));
    CHECK((runs(ahmet + " " + FSI + "abc 12" + PDI + " " + ahmet, true) == V{"<" + PDI + " " + ahmet, "abc 12", "<" + ahmet + " " + FSI}));
    // LRI keeps what it holds left to right even when it opens with a neutral.
    CHECK((runs(ahmet + " " + LRI + "-1 (x)" + PDI, true) == V{"<" + PDI, "-1 (x)", "<" + ahmet + " " + LRI}));
    // An initiator without a PDI isolates to the end; isolates nest.
    CHECK((runs("a " + RLI + ahmet + " 5", false) == V{"a " + RLI, "5", "<" + ahmet + " "}));
    CHECK((runs("x " + RLI + ahmet + " " + LRI + "ok" + PDI + PDI + " y", false) ==
           V{"x " + RLI, "<" + PDI, "ok", "<" + ahmet + " " + LRI, PDI + " y"}));
    const std::string ali = "\u0639\u0644\u064A";  // علي
    // FSI round two Arabic words and a number: right to left as a whole (أحمد, 12, علي).
    CHECK((runs("a " + FSI + ahmet + " 12 " + ali + PDI + " b", false) == V{"a " + FSI, "< " + ali, "12", "<" + ahmet + " ", PDI + " b"}));
    // ...and one opening with Arabic and going on in Latin: the Latin shown first (to the left).
    CHECK((runs("a " + FSI + ahmet + " abc" + PDI + " b", false) == V{"a " + FSI, "abc", "<" + ahmet + " ", PDI + " b"}));
    // LRI in a left-to-right paragraph: left to right inside, the Arabic word on its own.
    CHECK((runs("a " + LRI + "b " + ahmet + " c" + PDI + " d", false) == V{"a " + LRI, "b ", "<" + ahmet, " c", PDI + " d"}));
    // A space and an isolate's mark ending the line go back to the paragraph's level.
    CHECK((runs("a " + RLI + ahmet + " " + LRI, false) == V{"a " + RLI, "<" + ahmet, " " + LRI}));
    // What an isolate holds doesn't decide the paragraph's direction.
    CHECK(!bidi::firstStrongIsRtl(RLI + ahmet + PDI + " says hi") && bidi::firstStrongIsRtl(ahmet + " says hi"));
    CHECK(bidi::firstStrongIsRtl(LRI + "abc" + PDI + ahmet));
}

TEST(checkboxes_and_radio_buttons_ripple_and_hover_in_a_40_dp_circle) {
    MutableInteractionSource source, radioSource;
    KompozTestRule rule([&] {
        Column([=, &radioSource, &source] {
            Checkbox(false, [](bool) {}, Modifier().testTag("kutu"), true, source);
            RadioButton(false, [] {}, Modifier().testTag("radyo"), true, radioSource);
        });
    });
    Rect b = rule.onNodeWithTag("radyo").bounds();
    auto circles = [&] {  // the round fills 40 dp wide centred on the box
        testing::RecordingCanvas c;
        rule.host().draw(c);
        int n = 0;
        for (size_t i = 0; i < c.rects.size(); ++i)
            n += near(c.rects[i].width, 40) && near(c.rectRadii[i], 20) && near(c.rects[i].center().x, b.center().x) &&
                 near(c.rects[i].center().y, b.center().y);
        return n;
    };
    CHECK(circles() == 0);
    rule.host().pointerMove(b.center());  // the mouse over the radio button
    rule.waitForIdle();
    CHECK(radioSource.collectIsHoveredAsState() && circles() == 1);
    b = rule.onNodeWithTag("kutu").bounds();
    rule.host().pointerMove(b.center());  // and over the checkbox
    rule.waitForIdle();
    CHECK(source.collectIsHoveredAsState() && circles() == 1);
    // The mouse pressed near the corner: the ripple still spreads from the middle, up to 40 dp
    // (over the hover's circle).
    rule.host().pointerDown({b.x + 2, b.y + 2}, -1, 0, KompozHost::PointerType::Mouse);
    rule.advanceTimeBy(1000);
    CHECK(circles() == 2);
    rule.host().pointerUp({b.x + 2, b.y + 2});
    rule.waitForIdle();
    // Focused from the keyboard: that circle at 10%, and no ring (Compose's Material 3 shows focus
    // by its state layer only).
    rule.host().pointerMove({300, 300});
    rule.host().keyDown(Key::Tab);
    rule.waitForIdle();
    testing::RecordingCanvas focused;
    rule.host().draw(focused);
    bool layer = false, ring = false;  // (besides the box's own outline)
    for (size_t i = 0; i < focused.rects.size(); ++i)
        layer |= near(focused.rects[i].width, 40) && near(focused.rectRadii[i], 20) && near(focused.rectColors[i].alpha(), 0.1f, 0.01f) &&
                 near(focused.rects[i].center().x, b.center().x);
    for (size_t i = 0; i < focused.strokes.size(); ++i) ring |= near(focused.strokes[i].width, 40);
    CHECK(layer && !ring);
}

TEST(unbounded_indications_hover_in_a_circle_of_their_radius) {
    MutableInteractionSource source;
    KompozTestRule rule([&] {
        Column([=, &source] {
            // Shown by indication() on another node, as wide as its radius.
            Box(Modifier().size(24).hoverable(source).indication(source, ripple(false, 20)).testTag("simge"));
            // Unbounded with no radius: over its own bounds.
            Box(Modifier().size(30).clickable([] {}, {.indication = ripple(false)}).testTag("geniş"));
        });
    });
    auto hovers = [&] {  // the faint fills (0.08)
        testing::RecordingCanvas c;
        rule.host().draw(c);
        std::vector<std::pair<Rect, float>> out;
        for (size_t i = 0; i < c.rects.size(); ++i)
            if (near8(c.rectColors[i].alpha(), 0.08f)) out.push_back({c.rects[i], c.rectRadii[i]});
        return out;
    };
    Rect icon = rule.onNodeWithTag("simge").bounds(), wide = rule.onNodeWithTag("geniş").bounds();
    rule.host().pointerMove(icon.center());
    rule.waitForIdle();
    auto over = hovers();
    CHECK(over.size() == 1 && near(over[0].first.width, 40) && near(over[0].second, 20) &&
          near(over[0].first.center().x, icon.center().x) && near(over[0].first.center().y, icon.center().y));
    rule.host().pointerMove(wide.center());
    rule.waitForIdle();
    over = hovers();
    CHECK(over.size() == 1 && near(over[0].first.width, 30) && near(over[0].first.x, wide.x) && near(over[0].first.y, wide.y));
}

TEST(labels_show_over_their_content_while_held_or_always) {
    MutableInteractionSource source;
    KompozTestRule rule([&] {
        Column(Modifier().padding(0, 100), [=, &source] {
            Label([] { Box(Modifier().size(40, 20).testTag("etiket")); }, Modifier().testTag("içerik"), source, false,
                  [] { Box(Modifier().size(100, 30)); });
            Label([] { Box(Modifier().size(10, 10).testTag("hep")); }, Modifier(), std::nullopt, true, [] { Box(Modifier().size(30)); });
            Slider(0.5f, [](float) {}, Modifier().width(200).testTag("kaydırıcı"),
                   thumb = [](const SliderState& s) {
                       SliderDefaults::Label(s, [] { Box(Modifier().size(30, 16).testTag("değer")); }, [&] { SliderDefaults::Thumb(s); });
                   });
        });
    });
    CHECK(!rule.onNodeWithTag("etiket").exists() && rule.onNodeWithTag("hep").exists() && !rule.onNodeWithTag("değer").exists());
    auto press = Interaction::press({5, 5});
    source.tryEmit(press);  // pressed: above it, centered, 4 dp apart
    rule.waitForIdle();
    Rect content = rule.onNodeWithTag("içerik").bounds(), label = rule.onNodeWithTag("etiket").bounds();
    CHECK(rule.onNodeWithTag("etiket").exists() && label.x == content.x + 30 && label.bottom() == content.y - 4);
    source.tryEmit(press.release());
    rule.waitForIdle();
    CHECK(!rule.onNodeWithTag("etiket").exists());
    // A slider's thumb: while it is held.
    Rect slider = rule.onNodeWithTag("kaydırıcı").bounds();
    rule.host().pointerDown({slider.x + 100, slider.y + 24});
    rule.advanceFrame();
    rule.waitForIdle(0);
    Rect value = rule.onNodeWithTag("değer").bounds();
    CHECK(rule.onNodeWithTag("değer").exists() && near(value.x + 15, slider.x + 100, 0.5f) && value.bottom() < slider.y + 4);
    rule.host().pointerUp({slider.x + 100, slider.y + 24});
    rule.waitForIdle();
    CHECK(!rule.onNodeWithTag("değer").exists());
}


TEST(hct_matches_material_color_utilities) {
    // Material Color Utilities' values for the primaries.
    struct Known {
        uint32_t rgb;
        float hue, chroma, tone;
    };
    for (const Known& k : {Known{0xFF0000, 27.408f, 113.358f, 53.233f}, Known{0x00FF00, 142.139f, 108.410f, 87.737f},
                           Known{0x0000FF, 282.788f, 87.230f, 32.302f}}) {
        Hct h = Hct::fromColor(Color::hex(k.rgb));
        CHECK(near(h.hue, k.hue, 0.01f) && near(h.chroma, k.chroma, 0.01f) && near(h.tone, k.tone, 0.01f));
        Color back = h.toColor(), was = Color::hex(k.rgb);  // back to itself
        CHECK(near(back.red(), was.red(), 1.5f / 255) && near(back.green(), was.green(), 1.5f / 255) && near(back.blue(), was.blue(), 1.5f / 255));
    }
    CHECK(near(Hct::fromColor(Color::hex(0x000000)).tone, 0) && near(Hct::fromColor(Color::hex(0xFFFFFF)).tone, 100, 0.01f));
    // Asked for more chroma than sRGB has at a tone: that hue and tone, as much chroma as there is.
    for (float tone : {10.f, 40.f, 50.f, 90.f}) {
        Hct got = Hct::fromColor(Hct{282.8f, 200, tone}.toColor());
        CHECK(near(got.tone, tone, 0.5f) && near(got.hue, 282.8f, 3) && got.chroma < 200);
    }
    // In gamut: what was asked for.
    Hct mid = Hct::fromColor(Hct{120, 30, 60}.toColor());
    CHECK(near(mid.hue, 120, 1.5f) && near(mid.chroma, 30, 1.5f) && near(mid.tone, 60, 0.5f));
    // Under 1 of chroma: grey of that tone.
    for (float chroma : {0.f, 0.9f}) {
        Color grey = Hct{0, chroma, 50}.toColor();
        CHECK(grey.red() == grey.green() && grey.green() == grey.blue() && near(Hct::fromColor(grey).tone, 50, 0.5f));
    }
}

TEST(tonal_palette_from_a_seed_is_material_yous_tonal_spot) {
    Color seed = Color::hex(0xB7CBC5);  // a desktop's pale teal accent
    float hue = Hct::fromColor(seed).hue;
    TonalPalette p = TonalPalette::fromSeed(seed);
    auto check = [&](const std::array<Color, 13>& tones, float h, float chroma) {
        for (size_t i = 0; i < tones.size(); ++i) {
            Hct got = Hct::fromColor(tones[i]);
            int tone = TonalPalette::kTones[i];
            CHECK(near(got.tone, float(tone), 0.6f));
            // As much of that chroma as sRGB has at that tone (a dark teal can't have 36).
            float most = Hct::fromColor(Hct{h, 200, float(tone)}.toColor()).chroma;
            if (tone >= 20 && tone <= 90) CHECK(near(got.hue, h, 3) && near(got.chroma, std::min(chroma, most), 2));
        }
    };
    check(p.accent1, hue, 36);
    check(p.accent2, hue, 16);
    check(p.accent3, std::fmod(hue + 60, 360.f), 24);
    check(p.neutral1, hue, 6);
    check(p.neutral2, hue, 8);
    CHECK(p.accent1[0] == Color::hex(0xFFFFFF) && p.accent1[12] == Color::hex(0x000000));
    // dynamicLightColorScheme takes it as Android's: primary at tone 40, its container at 90.
    ColorScheme light = dynamicLightColorScheme(p);
    CHECK(light.primary == p.accent1[8] && light.primaryContainer == p.accent1[3] && light.surface == dynamicLightColorScheme(p).surface);
}

namespace {
// An image of `colors` in rows: each (0xRRGGBB, how many pixels), alpha 255 unless given as 0xAARRGGBB >> 24 != 0.
ImageBitmap pixelsOf(std::initializer_list<std::pair<uint32_t, int>> colors, bool transparentLast = false) {
    std::vector<uint8_t> rgba;
    size_t n = 0, k = 0;
    for (const auto& [c, count] : colors) n += size_t(count);
    for (const auto& [c, count] : colors) {
        ++k;
        for (int i = 0; i < count; ++i)
            rgba.insert(rgba.end(), {uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c), uint8_t(transparentLast && k == colors.size() ? 0 : 255)});
    }
    return ImageBitmap::fromPixels(int(n), 1, std::move(rgba));
}
uint32_t hexOf(Color c) {
    auto ch = [](float v) { return uint32_t(std::lround(v * 255)); };
    return ch(c.red()) << 16 | ch(c.green()) << 8 | ch(c.blue());
}
}  // namespace

TEST(quantizer_finds_a_pictures_colors_and_how_much_of_each) {
    auto colorsOf = [](const std::vector<std::pair<Color, uint32_t>>& q) {
        std::vector<std::pair<uint32_t, uint32_t>> out;
        for (const auto& [c, n] : q) out.push_back({hexOf(c), n});
        return out;
    };
    using V = std::vector<std::pair<uint32_t, uint32_t>>;
    CHECK((colorsOf(quantizeColors(pixelsOf({{0xFF0000, 1}}))) == V{{0xFF0000, 1}}));
    CHECK((colorsOf(quantizeColors(pixelsOf({{0x141216, 1}}))) == V{{0x141216, 1}}));
    CHECK((colorsOf(quantizeColors(pixelsOf({{0x0000FF, 5}}))) == V{{0x0000FF, 5}}));
    // Three colors, the most first.
    CHECK((colorsOf(quantizeColors(pixelsOf({{0x00FF00, 30}, {0x0000FF, 10}, {0xFF0000, 60}}))) ==
           V{{0xFF0000, 60}, {0x00FF00, 30}, {0x0000FF, 10}}));
    // Pixels that aren't opaque don't count; nothing at all gives nothing.
    CHECK((colorsOf(quantizeColors(pixelsOf({{0xFF0000, 2}, {0x00FF00, 7}}, true))) == V{{0xFF0000, 2}}));
    CHECK(quantizeColors(ImageBitmap()).empty() && quantizeColors(pixelsOf({{0xFF0000, 1}}), 0).empty());
    CHECK(quantizeColors(pixelsOf({{0xFF0000, 3}}, true)).empty());
    // One color asked for: the mean of them all, every pixel in it.
    auto one = quantizeColors(pixelsOf({{0xFF0000, 1}, {0xFF0010, 1}}), 1);
    CHECK(one.size() == 1 && one[0].second == 2 && hexOf(one[0].first) == 0xFF0008);
    // Close shades of one color and a far one: two colors, the shades together.
    auto two = quantizeColors(pixelsOf({{0x2060C0, 10}, {0x2262C2, 10}, {0x1E5EBE, 10}, {0xE0A020, 5}}), 2);
    CHECK(two.size() == 2 && two[0].second == 30 && two[1].second == 5 && hexOf(two[1].first) == 0xE0A020);
    CHECK(std::abs(int(hexOf(two[0].first) >> 16) - 0x20) <= 2 && std::abs(int(hexOf(two[0].first) & 0xFF) - 0xC0) <= 2);
    // Colors that differ only in blue are told apart (each channel is an axis of Wu's cube).
    auto blues = quantizeColors(pixelsOf({{0x000000, 10}, {0x0000FF, 10}}), 2);
    CHECK(blues.size() == 2 && blues[0].second == 10 && blues[1].second == 10);
}

TEST(seed_colors_are_picked_as_androids_system_ui_picks_them) {
    auto seeds = [](std::initializer_list<uint32_t> colors, int desired = 4) {
        std::vector<std::pair<Color, uint32_t>> in;
        for (uint32_t c : colors) in.push_back({Color::hex(c), 1});
        std::vector<uint32_t> out;
        for (Color c : seedColors(in, desired)) out.push_back(hexOf(c));
        return out;
    };
    using V = std::vector<uint32_t>;
    CHECK((seeds({0x000000, 0xFFFFFF, 0x0000FF}) == V{0x0000FF}));               // chroma first: greys left out
    CHECK((seeds({0xFF0000, 0x00FF00, 0x0000FF}) == V{0xFF0000, 0x00FF00, 0x0000FF}));  // as much of each: by chroma
    CHECK((seeds({0x000000}) == V{0x1B6EF3}));                                    // none fit: Google blue
    CHECK(seeds({}) == V{0x1B6EF3});
    CHECK((seeds({0x008772, 0x318477}) == V{0x008772}));                         // hues this close: one of them
    CHECK((seeds({0x008772, 0x008587, 0x007EBC}, 2) == V{0x007EBC, 0x008772}));   // as far apart as two can be
    // A color that covers 1% of the picture or less, around its hue, isn't a seed.
    std::vector<std::pair<Color, uint32_t>> mostlyGrey = {{Color::hex(0x808080), 999}, {Color::hex(0xFF0000), 1}};
    CHECK((seedColors(mostlyGrey).size() == 1 && hexOf(seedColors(mostlyGrey)[0]) == 0x1B6EF3));
    mostlyGrey[0].second = 98;
    CHECK(hexOf(seedColors(mostlyGrey)[0]) == 0xFF0000);
    auto ofHct = [](float hue, float chroma, float tone, uint32_t n) { return std::pair(Hct{hue, chroma, tone}.toColor(), n); };
    auto hueOf = [](Color c) { return Hct::fromColor(c).hue; };
    // Chroma under 48 counts against a color less than chroma over it counts for one (0.1 vs 0.3 a unit):
    // 56% of chroma 40 beats 44% of chroma 70.
    auto picked = seedColors({ofHct(120, 40, 60, 56), ofHct(300, 70, 50, 44)}, 1);
    CHECK(picked.size() == 1 && std::abs(hueOf(picked[0]) - 120) < 3);
    // Picked as far apart as they can be: of hues 20, 40 and 140, two are 20 and 140.
    auto spread = seedColors({ofHct(20, 60, 50, 1), ofHct(40, 58, 50, 1), ofHct(140, 56, 50, 1)}, 2);
    CHECK(spread.size() == 2 && std::abs(hueOf(spread[0]) - 20) < 3 && std::abs(hueOf(spread[1]) - 140) < 3);
    // Greys don't count for their hue: a colorful 1 in 201 of the picture is too little, though
    // the near grey of the same hue is the rest.
    CHECK(hexOf(seedColors({ofHct(30, 40, 50, 1), ofHct(30, 3, 50, 200)})[0]) == 0x1B6EF3);
    CHECK(std::abs(hueOf(seedColors({ofHct(30, 40, 50, 3), ofHct(30, 3, 50, 200)})[0]) - 30) < 3);
    // A color's share counts what is within 15° of its hue, both ends in: alone, 1 in 101 is too
    // little, but with a neighbor exactly 15° off it is enough to be the second seed.
    auto rare = ofHct(100, 60, 50, 1);
    long rareHue = std::lround(hueOf(rare.first));
    for (long off : {-15L, 15L}) {
        std::pair<Color, uint32_t> near{};
        bool found = false;
        for (float h = float(rareHue + off) - 1.5f; h < float(rareHue + off) + 1.5f && !found; h += 0.05f)  // its 8-bit color's hue rounds right
            if (auto c = ofHct(h, 40, 50, 100); std::lround(hueOf(c.first)) == rareHue + off && std::abs(hueOf(c.first) - hueOf(rare.first)) >= 15)
                near = c, found = true;
        CHECK(found && seedColors({rare, near}, 2).size() == 2);
    }
    // Hue distance goes round the circle: 355° and 5° are 10° apart, too close for two seeds.
    CHECK(seedColors({ofHct(355, 60, 50, 1), ofHct(5, 58, 50, 1)}, 2).size() == 1);
}

TEST(tonal_palette_from_a_picture_takes_its_best_seed) {
    // 1000 × 600: mostly a blue, a stripe of white; scaled down to about 112 × 112 first.
    int w = 1000, h = 600;
    std::vector<uint8_t> rgba(size_t(w) * size_t(h) * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t* p = &rgba[(size_t(y) * size_t(w) + size_t(x)) * 4];
            bool white = y < h / 5;
            p[0] = white ? 255 : 0x1E, p[1] = white ? 255 : 0x88, p[2] = white ? 255 : 0xE5, p[3] = 255;
        }
    TonalPalette p = TonalPalette::fromImage(ImageBitmap::fromPixels(w, h, std::move(rgba)));
    TonalPalette blue = TonalPalette::fromSeed(Color::hex(0x1E88E5));
    CHECK(std::abs(Hct::fromColor(p.accent1[8]).hue - Hct::fromColor(blue.accent1[8]).hue) < 1);
    CHECK(TonalPalette::fromImage(ImageBitmap()) == TonalPalette::fromSeed(Color::hex(0x1B6EF3)));
    // Scaled down without filtering, as Android does: each pixel the one under its center, so
    // stripes of red (even columns) and blue (odd ones) halved are all blue; unscaled, red wins.
    std::vector<uint8_t> stripes(224 * 224 * 4);
    for (int y = 0; y < 224; ++y)
        for (int x = 0; x < 224; ++x) {
            uint8_t* q = &stripes[(size_t(y) * 224 + size_t(x)) * 4];
            bool r = x % 2 == 0;
            q[0] = r ? 255 : 0, q[1] = 0, q[2] = r ? 0 : 255, q[3] = 255;
        }
    TonalPalette striped = TonalPalette::fromImage(ImageBitmap::fromPixels(224, 224, std::move(stripes)));
    CHECK(std::abs(Hct::fromColor(striped.accent1[8]).hue - Hct::fromColor(TonalPalette::fromSeed(Color::hex(0x0000FF)).accent1[8]).hue) < 2);
    // A picture of greys only: Google blue's.
    CHECK(TonalPalette::fromImage(pixelsOf({{0x777777, 50}, {0x222222, 50}})) == TonalPalette::fromSeed(Color::hex(0x1B6EF3)));
}

TEST(wallpaper_colors_are_a_source_of_their_own) {
    // Where the host has a wallpaper palette, the wallpaper schemes come from it, apart from the
    // system's (accent) palette and the app's own scheme; without one they are the baseline.
    TonalPalette wall = TonalPalette::fromSeed(Color::hex(0x2E7D32)), accent = TonalPalette::fromSeed(Color::hex(0xC2185B));
    ColorScheme light, dark, system;
    bool available = true;
    KompozTestRule rule([&] {
        available = isWallpaperColorAvailable();
        light = wallpaperLightColorScheme();
        dark = wallpaperDarkColorScheme();
        system = dynamicLightColorScheme();
    });
    CHECK(!available && light == lightColorScheme() && dark == darkColorScheme());
    rule.host().setWallpaperTonalPalette(wall);
    rule.host().setDynamicTonalPalette(accent);
    rule.waitForIdle();
    CHECK(available && light == dynamicLightColorScheme(wall) && dark == dynamicDarkColorScheme(wall));
    CHECK(system == dynamicLightColorScheme(accent) && !(light == system));
    rule.host().setWallpaperTonalPalette(std::nullopt);
    rule.waitForIdle();
    CHECK(!available && light == lightColorScheme() && system == dynamicLightColorScheme(accent));
}

TEST(offsets_compare_by_value_so_a_state_of_them_can_be_set) {
    static_assert(Offset{1, 2} == Offset{1, 2} && Offset{1, 2} != Offset{1, 3});
    // A state of Offsets (a drawing's points) takes set(), and an equal value recomposes nothing.
    auto points = mutableStateOf(std::vector<Offset>{{1, 2}});
    int runs = 0;
    KompozTestRule rule([&] {
        ++runs;
        Text(std::to_string(points.get().size()));
    });
    points.set({{1, 2}});
    rule.waitForIdle();
    CHECK(runs == 1);
    points.set({{1, 2}, {3, 4}});
    rule.waitForIdle();
    CHECK(runs == 2 && rule.onNodeWithText("2").exists());
}

KOMPOZ_PREVIEW(TestGreetingPreview, .width = 200, .height = 100, .darkTheme = true, .background = Color::hex(0x102030)) {
    Text(isSystemInDarkTheme() ? "karanlık" : "aydınlık");
}
KOMPOZ_PREVIEW(TestPlainPreview) { Text("sade"); }

TEST(previews_register_and_show_alone_or_all_together) {
    auto find = [](std::string_view name) -> const detail::Preview* {
        for (const detail::Preview& p : detail::previews())
            if (name == p.name) return &p;
        return nullptr;
    };
    const detail::Preview *greeting = find("TestGreetingPreview"), *plain = find("TestPlainPreview");
    CHECK(greeting && near(greeting->spec.width, 200) && near(greeting->spec.height, 100) && greeting->spec.darkTheme == true);
    CHECK(plain && near(plain->spec.width, 360) && near(plain->spec.height, 640) && !plain->spec.darkTheme && !plain->spec.background);
    // Alone: the window its size, only it in it (dark, on its background).
    Application app{.title = "Uygulama", .content = [] { Text("uygulama"); }};
    detail::showPreview(app, "TestGreetingPreview");
    CHECK(app.width == 200 && app.height == 100 && app.title == "Uygulama · TestGreetingPreview");
    {
        KompozTestRule rule(app.content, {400, 800});
        CHECK(rule.onNodeWithText("karanlık").exists() && !rule.onNodeWithText("uygulama").exists());
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        bool background = false;
        for (size_t i = 0; i < canvas.rects.size(); ++i)
            background |= canvas.rectColors[i] == Color::hex(0x102030) && near(canvas.rects[i].width, 200) && near(canvas.rects[i].height, 100);
        CHECK(background);
    }
    // All of them (or a name none has): each one's name and size over it.
    for (const char* wanted : {"*", "olmayan"}) {
        Application all{.title = "Uygulama", .width = 300, .content = [] { Text("uygulama"); }};
        detail::showPreview(all, wanted);
        CHECK(all.title == "Uygulama · previews" && all.width == 392);  // the widest (360) and room around it
        KompozTestRule rule(all.content, {400, 2000});
        CHECK(rule.onNodeWithText("TestGreetingPreview  200 × 100").exists() && rule.onNodeWithText("TestPlainPreview  360 × 640").exists());
        CHECK(rule.onNodeWithText("karanlık").exists() && rule.onNodeWithText("sade").exists() && !rule.onNodeWithText("uygulama").exists());
    }
}

// ---- Reorderable lists (reorderable.hpp) ----

namespace {
// A list of 50 dp items whose handles are the items themselves.
void reorderableList(SnapshotStateList<int> items, int* moves, Modifier listModifier = Modifier().fillMaxSize(), bool longPress = false) {
    LazyListState list = rememberLazyListState();
    ReorderableLazyListState reorder = rememberReorderableLazyListState(list, [items, moves](const LazyListItemInfo& from, const LazyListItemInfo& to) {
        ++*moves;
        int v = items.items()[size_t(from.index)];
        items.removeAt(size_t(from.index));
        items.add(size_t(to.index), v);
    });
    LazyColumn(listModifier, kompoz::state = list, [=] {
        kompoz::items(items.items(), [](int v) { return v; }, [=](int v) {
            ReorderableItem(reorder, kompoz::arg::key = v, [=](bool isDragging) {
                Modifier handle = longPress ? Modifier().longPressDraggableHandle() : Modifier().draggableHandle();
                Box(handle.fillMaxWidth().height(50).testTag("item" + std::to_string(v)), [=] { Text(isDragging ? "sürükleniyor" : "duruyor"); });
            });
        });
    });
}
} // namespace

TEST(reorderable_lazy_column_moves_the_dragged_item_past_the_middles) {
    auto items = mutableStateListOf<int>({1, 2, 3, 4, 5});
    int moves = 0;
    KompozTestRule rule([&] { reorderableList(items, &moves); }, {400, 800});
    KompozHost& host = rule.host();
    host.pointerDown({200, 25});
    for (int y = 25; y <= 145; y += 10) {  // its bottom (50 + 120) past item 3's middle (125), not item 4's (175)
        rule.advanceFrame();
        host.pointerMove({200, float(y)});
    }
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK((items.items() == std::vector<int>{2, 3, 1, 4, 5}));
    CHECK(rule.onNodeWithText("sürükleniyor").exists());
    rule.advanceTimeBy(600);  // the others glide up into its old place...
    CHECK(near(rule.onNodeWithTag("item2").bounds().y, 0) && near(rule.onNodeWithTag("item3").bounds().y, 50));
    // Back up (the touch slop, 8 dp, not followed): its top, 82, still under item 3's middle, 75: it stays.
    for (int y = 145; y >= 115; y -= 10) {
        rule.advanceFrame();
        host.pointerMove({200, float(y)});
    }
    rule.advanceFrame();
    CHECK((items.items() == std::vector<int>{2, 3, 1, 4, 5}));
    for (int y = 115; y >= 35; y -= 10) {  // its top (2) above item 2's middle (25): first
        rule.advanceFrame();
        host.pointerMove({200, float(y)});
    }
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK((items.items() == std::vector<int>{1, 2, 3, 4, 5}));
    host.pointerUp({200, 35});
    rule.waitForIdle();
    CHECK(!rule.onNodeWithText("sürükleniyor").exists());
    CHECK(near(rule.onNodeWithTag("item1").bounds().y, 0) && near(rule.onNodeWithTag("item2").bounds().y, 50));
    testing::RecordingCanvas after;
    host.draw(after);
    CHECK(after.layers == 0);  // settled: drawn as the others
}

TEST(reorderable_item_drawn_over_the_others_while_dragged) {
    auto items = mutableStateListOf<int>({1, 2, 3});
    int moves = 0;
    KompozTestRule rule([&] { reorderableList(items, &moves); }, {400, 800});
    KompozHost& host = rule.host();
    host.pointerDown({200, 25});
    for (int y = 25; y <= 60; y += 5) {
        rule.advanceFrame();
        host.pointerMove({200, float(y)});
    }
    rule.advanceFrame();
    // The item's node in the list (its container) is ordered last: drawn and hit over the others.
    const LayoutNode* item = rule.onNodeWithTag("item1").node()->parent->parent;  // (in the ReorderableItem, in its container)
    CHECK(item && item->parent && item->parent->childrenInDrawOrder().size() == 3 && item->parent->childrenInDrawOrder().back() == item);
    host.pointerUp({200, 60});
    rule.waitForIdle();
}

TEST(reorderable_lazy_column_scrolls_near_its_end) {
    auto items = mutableStateListOf<int>({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12});
    int moves = 0;
    KompozTestRule rule([&] { reorderableList(items, &moves, Modifier().fillMaxWidth().height(200)); }, {400, 800});
    KompozHost& host = rule.host();
    host.pointerDown({200, 25});
    for (int y = 25; y <= 175; y += 10) {  // into the last 48 dp of the list, and held there
        rule.advanceFrame();
        host.pointerMove({200, float(y)});
    }
    rule.advanceTimeBy(1500);
    // The list scrolled on to its end, the item going along with it (moved down each time).
    CHECK(items.items().back() == 1 || items.items()[items.items().size() - 2] == 1);
    CHECK(moves >= 8);
    CHECK(rule.onNodeWithTag("item12").exists());
    host.pointerUp({200, 175});
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("item1").exists());
}

TEST(reorderable_long_press_handle_lets_a_finger_scroll) {
    auto items = mutableStateListOf<int>({1, 2, 3, 4, 5, 6, 7, 8, 9, 10});
    int moves = 0;
    KompozTestRule rule([&] { reorderableList(items, &moves, Modifier().fillMaxWidth().height(200), true); }, {400, 800});
    float before = rule.onNodeWithTag("item4").bounds().y;
    rule.swipe({200, 150}, {200, 50});  // at once: the list scrolls
    rule.waitForIdle();
    CHECK(moves == 0 && rule.onNodeWithTag("item4").bounds().y < before - 90);
    KompozHost& host = rule.host();
    float top = -1;  // the first item all in view, picked up after a long press
    for (int v = 1; v <= 10 && top < 0; ++v)
        if (auto n = rule.onNodeWithTag("item" + std::to_string(v)); n.exists() && n.bounds().y >= 0 && n.bounds().y < 100) top = n.bounds().y;
    host.pointerDown({200, top + 25});
    rule.advanceTimeBy(600);  // held: picked up
    CHECK(rule.onNodeWithText("sürükleniyor").exists());
    for (float y = top + 25; y <= top + 95; y += 10) {
        rule.advanceFrame();
        host.pointerMove({200, y});
    }
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(moves >= 1);
    host.pointerUp({200, top + 95});
    rule.waitForIdle();
}

TEST(reorderable_column_settles_the_move_when_let_go) {
    auto cities = mutableStateOf(std::vector<std::string>{"Ankara", "Bursa", "Çorum", "Denizli"});
    std::vector<std::pair<int, int>> settled;
    int steps = 0;
    KompozTestRule rule([&] {
        ReorderableColumn(cities.get(), kompoz::onSettle = std::function<void(int, int)>([&](int from, int to) {
                              settled.push_back({from, to});
                              auto v = cities.get();
                              std::string c = v[size_t(from)];
                              v.erase(v.begin() + from);
                              v.insert(v.begin() + to, c);
                              cities.set(v);
                          }),
                          kompoz::onMove = std::function<void()>([&] { ++steps; }), kompoz::verticalArrangement = Arrangement::spacedBy(10),
                          [](int, const std::string& city, bool) {
                              key(city, [&] {
                                  ReorderableItem([=](bool isDragging) {
                                      Box(Modifier().draggableHandle().size(200, 40).testTag(city), [=] { Text(isDragging ? city + " sürükleniyor" : city); });
                                  });
                              });
                          });
    }, {400, 800});
    CHECK(near(rule.onNodeWithTag("Çorum").bounds().y, 100));
    KompozHost& host = rule.host();
    host.pointerDown({100, 20});
    for (int y = 20; y <= 130; y += 10) {  // Ankara (40 high) past Bursa's middle (70) and Çorum's (120)
        rule.advanceFrame();
        host.pointerMove({100, float(y)});
    }
    rule.advanceTimeBy(500);
    CHECK(rule.onNodeWithText("Ankara sürükleniyor").exists());
    CHECK(steps == 2 && settled.empty());  // shown moved; the list itself not yet
    CHECK(near(rule.onNodeWithTag("Bursa").bounds().y, 0) && near(rule.onNodeWithTag("Çorum").bounds().y, 50));
    host.pointerUp({100, 130});
    rule.waitForIdle();
    CHECK((settled == std::vector<std::pair<int, int>>{{0, 2}}));
    CHECK((cities.get() == std::vector<std::string>{"Bursa", "Çorum", "Ankara", "Denizli"}));
    CHECK(near(rule.onNodeWithTag("Ankara").bounds().y, 100) && near(rule.onNodeWithTag("Denizli").bounds().y, 150));
    CHECK(rule.onNodeWithText("Ankara").exists());
}

TEST(reorderable_lists_reversed_and_right_to_left) {
    // A reversed list (a chat's): item 1 at the bottom, dragged up it goes on to item 2's place.
    auto items = mutableStateListOf<int>({1, 2, 3, 4, 5});
    auto row = mutableStateListOf<int>({1, 2, 3, 4});
    auto move = [](SnapshotStateList<int> list) {
        return [list](const LazyListItemInfo& from, const LazyListItemInfo& to) {
            int v = list.items()[size_t(from.index)];
            list.removeAt(size_t(from.index));
            list.add(size_t(to.index), v);
        };
    };
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize(), [=] {
            LazyListState list = rememberLazyListState();
            ReorderableLazyListState reorder = rememberReorderableLazyListState(list, move(items));
            LazyColumn(Modifier().fillMaxWidth().height(250), kompoz::state = list, kompoz::reverseLayout = true, [=] {
                kompoz::items(items.items(), [](int v) { return v; }, [=](int v) {
                    ReorderableItem(reorder, kompoz::arg::key = v, [=] {
                        Box(Modifier().draggableHandle().fillMaxWidth().height(50).testTag("satır" + std::to_string(v)));
                    });
                });
            });
            // Right to left: item 1 at the right; dragged left (its way on) it goes past item 2.
            KompozitionLocalProvider({LocalLayoutDirection.provides(LayoutDirection::Rtl)}, [=] {
                LazyListState rowState = rememberLazyListState();
                ReorderableLazyListState reorderRow = rememberReorderableLazyListState(rowState, move(row));
                LazyRow(Modifier().fillMaxWidth().height(50), kompoz::state = rowState, [=] {
                    kompoz::items(row.items(), [](int v) { return v; }, [=](int v) {
                        ReorderableItem(reorderRow, kompoz::arg::key = v, [=] {
                            Box(Modifier().draggableHandle().width(100).fillMaxHeight().testTag("sütun" + std::to_string(v)));
                        });
                    });
                });
            });
        });
    }, {400, 800});
    KompozHost& host = rule.host();
    CHECK(near(rule.onNodeWithTag("satır1").bounds().y, 200) && near(rule.onNodeWithTag("sütun1").bounds().x, 300));
    auto drag = [&](Offset from, Offset by) {
        host.pointerDown(from);
        for (int k = 1; k <= 10; ++k) {
            rule.advanceFrame();
            host.pointerMove({from.x + by.x * float(k) / 10, from.y + by.y * float(k) / 10});
        }
        rule.advanceFrame();
        rule.advanceFrame();
        host.pointerUp({from.x + by.x, from.y + by.y});
        rule.waitForIdle();
    };
    drag({200, 225}, {0, -70});
    CHECK((items.items() == std::vector<int>{2, 1, 3, 4, 5}));
    CHECK(near(rule.onNodeWithTag("satır1").bounds().y, 150));
    drag({350, 275}, {-90, 0});
    CHECK((row.items() == std::vector<int>{2, 1, 3, 4}));
    CHECK(near(rule.onNodeWithTag("sütun1").bounds().x, 200));
}

// ---- Lazy grids: their cells as the list's children (moving lines with their state), animateItem ----

TEST(grid_cell_keeps_its_state_moving_to_another_line) {
    auto items = mutableStateListOf<int>({1, 2, 3, 4, 5, 6});
    KompozTestRule rule([&] {
        LazyVerticalGrid(GridCells::Fixed(3), Modifier().fillMaxSize(), [=] {
            kompoz::items(items.items(), [](int v) { return v; }, [](int v) {
                auto taps = remember([] { return mutableStateOf(0); });
                Box(Modifier().height(50).clickable([taps] { taps.set(taps.get() + 1); }).testTag("hücre" + std::to_string(v)),
                    [=] { Text(std::to_string(v) + ":" + std::to_string(taps.get())); });
            });
        });
    }, {300, 800});
    rule.onNodeWithTag("hücre5").performClick();
    CHECK(rule.onNodeWithText("5:1").exists());
    items.removeAt(4);
    items.add(0, 5);  // from the second line to the first: the same cell, its taps with it
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("5:1").exists());
    CHECK(near(rule.onNodeWithTag("hücre5").bounds().x, 0) && near(rule.onNodeWithTag("hücre5").bounds().y, 0));
    CHECK(near(rule.onNodeWithTag("hücre3").bounds().x, 0) && near(rule.onNodeWithTag("hücre3").bounds().y, 50));
}

TEST(grid_animate_item_glides_across_lines_and_fades) {
    auto items = mutableStateListOf<int>({1, 2, 3, 4, 5, 6});
    KompozTestRule rule([&] {
        LazyVerticalGrid(GridCells::Fixed(3), Modifier().fillMaxSize(), [=] {
            kompoz::items(items.items(), [](int v) { return v; }, [](int v) {
                Box(Modifier().animateItem(tween(200, 0, LinearEasing)).height(50).testTag("hücre" + std::to_string(v)));
            });
        });
    }, {300, 800});
    CHECK(near(rule.onNodeWithTag("hücre4").bounds().x, 0) && near(rule.onNodeWithTag("hücre4").bounds().y, 50));
    items.removeAt(0);  // 4 goes from the start of line 2 to the end of line 1
    rule.advanceTimeBy(112);
    Rect mid = rule.onNodeWithTag("hücre4").bounds();
    CHECK(mid.x > 40 && mid.x < 160 && mid.y > 5 && mid.y < 45);
    testing::RecordingCanvas fading;
    rule.host().draw(fading);
    CHECK(fading.layers >= 1);  // item 1 fading out where it was
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("hücre4").bounds().x, 200) && near(rule.onNodeWithTag("hücre4").bounds().y, 0));
    CHECK(!rule.onNodeWithTag("hücre1").exists());
    items.add(0, 9);  // new: fades in, the others glide on
    rule.advanceTimeBy(48);
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.layers >= 1);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("hücre4").bounds().x, 0) && near(rule.onNodeWithTag("hücre4").bounds().y, 50));
}

TEST(staggered_grid_animate_item_glides_and_fades) {
    auto items = mutableStateListOf<int>({1, 2, 3, 4});
    KompozTestRule rule([&] {
        LazyVerticalStaggeredGrid(StaggeredGridCells::Fixed(2), Modifier().fillMaxSize(), [=] {
            kompoz::items(items.items(), [](int v) { return v; }, [](int v) {
                Box(Modifier().animateItem(tween(200, 0, LinearEasing)).height(float(40 + 20 * v)).testTag("kart" + std::to_string(v)));
            });
        });
    }, {300, 800});
    // 1 (60) left, 2 (80) right, 3 (100) under 1, 4 (120) under 2.
    CHECK(near(rule.onNodeWithTag("kart3").bounds().y, 60) && near(rule.onNodeWithTag("kart3").bounds().x, 0));
    items.removeAt(0);  // 2 left, 3 right, 4 under 2
    rule.advanceTimeBy(112);
    Rect mid = rule.onNodeWithTag("kart3").bounds();
    CHECK(mid.x > 30 && mid.x < 120 && mid.y > 5 && mid.y < 55);
    testing::RecordingCanvas fading;
    rule.host().draw(fading);
    CHECK(fading.layers >= 1);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("kart3").bounds().x, 150) && near(rule.onNodeWithTag("kart3").bounds().y, 0));
    CHECK(!rule.onNodeWithTag("kart1").exists());
    items.add(0, 9);
    rule.advanceTimeBy(48);
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.layers >= 1);
    rule.waitForIdle();
}

TEST(grid_reverse_layout) {
    KompozTestRule rule([] {
        LazyVerticalGrid(GridCells::Fixed(2), Modifier().fillMaxWidth().height(200), kompoz::reverseLayout = true, [] {
            kompoz::items(4, [](int i) { Box(Modifier().height(50).testTag("ters" + std::to_string(i))); });
        });
    }, {300, 800});
    CHECK(near(rule.onNodeWithTag("ters0").bounds().y, 150) && near(rule.onNodeWithTag("ters0").bounds().x, 0));
    CHECK(near(rule.onNodeWithTag("ters2").bounds().y, 100) && near(rule.onNodeWithTag("ters3").bounds().x, 150));
}

TEST(reorderable_grids_move_cells_across_lines_and_lanes) {
    auto cells = mutableStateListOf<int>({1, 2, 3, 4, 5, 6});
    auto cards = mutableStateListOf<int>({1, 2, 3, 4});
    auto move = [](SnapshotStateList<int> list) {
        return [list](const auto& from, const auto& to) {
            int v = list.items()[size_t(from.index)];
            list.removeAt(size_t(from.index));
            list.add(size_t(to.index), v);
        };
    };
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize(), [=] {
            LazyGridState gridState = rememberLazyGridState();
            ReorderableLazyGridState reorder = rememberReorderableLazyGridState(gridState, move(cells));
            LazyVerticalGrid(GridCells::Fixed(3), Modifier().fillMaxWidth().height(200), kompoz::state = gridState, [=] {
                kompoz::items(cells.items(), [](int v) { return v; }, [=](int v) {
                    ReorderableItem(reorder, kompoz::arg::key = v, [=](bool isDragging) {
                        Box(Modifier().draggableHandle().fillMaxWidth().height(50).testTag("h" + std::to_string(v)),
                            [=] { Text(isDragging ? "taşınıyor" : std::to_string(v)); });
                    });
                });
            });
            LazyStaggeredGridState staggered = rememberLazyStaggeredGridState();
            ReorderableLazyStaggeredGridState reorderCards = rememberReorderableLazyStaggeredGridState(staggered, move(cards));
            LazyVerticalStaggeredGrid(StaggeredGridCells::Fixed(2), Modifier().fillMaxWidth().height(300), kompoz::state = staggered, [=] {
                kompoz::items(cards.items(), [](int v) { return v; }, [=](int v) {
                    ReorderableItem(reorderCards, kompoz::arg::key = v, [=] {
                        Box(Modifier().draggableHandle().fillMaxWidth().height(float(40 + 20 * v)).testTag("k" + std::to_string(v)));
                    });
                });
            });
        });
    }, {300, 800});
    KompozHost& host = rule.host();
    auto path = [&](std::vector<Offset> points) {
        host.pointerDown(points[0]);
        for (size_t i = 1; i < points.size(); ++i)
            for (int k = 1; k <= 6; ++k) {
                rule.advanceFrame();
                Offset a = points[i - 1], b = points[i];
                host.pointerMove({a.x + (b.x - a.x) * float(k) / 6, a.y + (b.y - a.y) * float(k) / 6});
                rule.advanceFrame();
            }
    };
    // Cell 1 right over cell 2, then down over cell 5 (on the next line): the same drag all the way.
    path({{50, 25}, {160, 25}, {160, 80}});
    CHECK((cells.items() == std::vector<int>{2, 3, 4, 5, 1, 6}));
    CHECK(rule.onNodeWithText("taşınıyor").exists());
    host.pointerUp({160, 80});
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("h1").bounds().x, 100) && near(rule.onNodeWithTag("h1").bounds().y, 50));
    CHECK(near(rule.onNodeWithTag("h2").bounds().x, 0) && near(rule.onNodeWithTag("h2").bounds().y, 0));
    // Card 1 (left lane) over card 2 (right lane).
    path({{75, 230}, {225, 230}});
    host.pointerUp({225, 230});
    rule.waitForIdle();
    CHECK((cards.items() == std::vector<int>{2, 1, 3, 4}));
    CHECK(near(rule.onNodeWithTag("k1").bounds().x, 150));
}

// ---- Split panes (splitpane.hpp) ----

TEST(split_pane_shares_the_room_and_the_handle_moves_it) {
    SplitPaneState state(0.25f);
    KompozTestRule rule([&] {
        HorizontalSplitPane(Modifier().size(400, 300), kompoz::splitPaneState = state, [] {
            first(kompoz::minSize = 50.f, [] { Box(Modifier().fillMaxSize().testTag("sol")); });
            second(kompoz::minSize = 100.f, [] { Box(Modifier().fillMaxSize().testTag("sağ")); });
        });
    }, {400, 300});
    // Room for the splitter (a 1 dp line): from 50 to 400 - 100 - 1 = 299; a quarter of the way.
    float at = 50 + 249 * 0.25f;
    CHECK(near(rule.onNodeWithTag("sol").bounds().width, at) && near(rule.onNodeWithTag("sağ").bounds().x, at + 1));
    CHECK(near(rule.onNodeWithTag("sağ").bounds().width, 400 - at - 1));
    // The handle over the line (24 dp: no fine pointer), dragged 100 dp right (less the touch slop).
    rule.swipe({at + 0.5f, 150}, {at + 100.5f, 150});
    rule.waitForIdle();
    float moved = rule.onNodeWithTag("sol").bounds().width;
    CHECK(moved > at + 85 && moved <= at + 100.5f);
    CHECK(near(state.positionPercentage(), (moved - 50) / 249, 0.01f));
    rule.swipe({moved + 0.5f, 150}, {399, 150});  // as far as the second pane's least
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("sol").bounds().width, 299) && near(rule.onNodeWithTag("sağ").bounds().width, 100));
    CHECK(near(state.positionPercentage(), 1));
    state.setPositionPercentage(0);  // from code
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("sol").bounds().width, 50));
    state.setMoveEnabled(false);
    rule.waitForIdle();
    rule.swipe({50.5f, 150}, {200, 150});
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("sol").bounds().width, 50));  // not moved by the user
}

TEST(split_pane_keys_accessibility_vertical_and_right_to_left) {
    SplitPaneState down(0.5f), across(0.f);
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize(), [&] {
            VerticalSplitPane(Modifier().size(200, 300), kompoz::splitPaneState = down, [] {
                first([] { Box(Modifier().fillMaxSize().testTag("üst")); });
                second([] { Box(Modifier().fillMaxSize().testTag("alt")); });
                splitter([] {
                    visiblePart([] { Box(Modifier().height(4).fillMaxWidth()); });
                    handle(kompoz::alignment = SplitterHandleAlignment::AFTER,
                           [] { Box(Modifier().markAsHandle().height(10).fillMaxWidth().testTag("tutamak")); });
                });
            });
            KompozitionLocalProvider({LocalLayoutDirection.provides(LayoutDirection::Rtl)}, [&] {
                HorizontalSplitPane(Modifier().size(400, 100), kompoz::splitPaneState = across, [] {
                    first(kompoz::minSize = 100.f, [] { Box(Modifier().fillMaxSize().testTag("baş")); });
                    second([] { Box(Modifier().fillMaxSize().testTag("son")); });
                });
            });
        });
    }, {400, 800});
    // Vertical: the first above, room 0..296, half way; the handle after the 4 dp line.
    CHECK(near(rule.onNodeWithTag("üst").bounds().height, 148) && near(rule.onNodeWithTag("alt").bounds().y, 152));
    CHECK(near(rule.onNodeWithTag("tutamak").bounds().y, 152));
    // Right to left: the first pane at the right, at its least (100).
    CHECK(near(rule.onNodeWithTag("baş").bounds().x, 300) && near(rule.onNodeWithTag("son").bounds().width, 299));
    // The keyboard: Tab to the first handle, then Down moves it 16 dp, Shift+Down 64, Home to the top.
    KompozHost& host = rule.host();
    host.keyDown(Key::Tab);
    host.keyDown(Key::Down);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("üst").bounds().height, 164));
    host.keyDown(Key::Down, {.shift = true});
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("üst").bounds().height, 228));
    host.keyDown(Key::Home);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("üst").bounds().height, 0));
    // Accessibility services: a slider of the place, set from them.
    auto semantics = detail::semanticsOf(rule.onNodeWithTag("tutamak").node()->modifier);
    CHECK(semantics && semantics->role == SemanticsRole::Slider && semantics->progressBarRangeInfo && semantics->setProgress);
    if (semantics && semantics->setProgress) semantics->setProgress(0.75f);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("üst").bounds().height, 222));
    // Right to left, dragged left (towards the second pane, at the left): the first one grows.
    rule.swipe({299.5f, 350}, {199.5f, 350});
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("baş").bounds().width > 180);
}

TEST(split_pane_state_is_saved) {
    SplitPaneState state(0.4f, false);
    SavedValue saved = Saver<SplitPaneState>::save(state);
    auto back = Saver<SplitPaneState>::restore(saved);
    CHECK(back && near(back->positionPercentage(), 0.4f) && !back->moveEnabled());
}

// ---- Trees (tree.hpp) ----

TEST(lazy_tree_opens_selects_and_takes_keys) {
    int made = 0;  // how many times a node's block ran
    Tree<> tree = buildTree([&made] {
        addNode("src", [&made] {
            ++made;
            addLeaf("main.cpp");
            addNode("ui", [] { addLeaf("list.cpp"); });
        });
        addLeaf("README.md");
    });
    TreeState state;
    std::vector<std::string> doubles;
    size_t chosen = 0;
    KompozTestRule rule([&] {
        LazyTree(tree, Modifier().fillMaxSize(), kompoz::treeState = state,
                 kompoz::onElementDoubleClick = [&](const Tree<>::Element& e) { doubles.push_back(e.data()); },
                 kompoz::onSelectionChange = [&](const std::vector<std::shared_ptr<const Tree<>::Element>>& s) { chosen = s.size(); },
                 [](const Tree<>::Element& e) { Text(e.data()); });
    }, {300, 600});
    CHECK(rule.onNodeWithText("src").exists() && rule.onNodeWithText("README.md").exists() && !rule.onNodeWithText("main.cpp").exists());
    CHECK(made == 0);  // not opened yet: its children not made
    KompozHost& host = rule.host();
    auto doubleClick = [&](const char* text) {  // two clicks 50 ms apart
        Rect r = rule.onNodeWithText(text).bounds();
        Offset at{r.x + r.width / 2, r.y + r.height / 2};
        for (int i = 0; i < 2; ++i) {
            host.pointerDown(at, -1, 0, KompozHost::PointerType::Mouse);
            rule.advanceFrame();
            host.pointerUp(at);
            rule.advanceFrame();
            rule.advanceFrame();
        }
    };
    doubleClick("src");  // opens it
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("main.cpp").exists() && made == 1 && doubles == std::vector<std::string>{"src"});
    CHECK(state.isNodeOpen("src") && state.isSelected("src") && chosen == 1);
    CHECK(near(rule.onNodeWithText("main.cpp").bounds().x - rule.onNodeWithText("src").bounds().x, LazyTreeDefaults::IndentSize));
    // To accessibility services: open, with an action that closes it.
    auto semantics = detail::semanticsOf(rule.onNodeWithText("src").node()->parent->modifier);
    CHECK(semantics && semantics->stateDescription == "Expanded" && semantics->customActions.size() == 1 &&
          semantics->customActions[0].label == "Collapse" && semantics->checked == true);
    // The keys: down the rows, into ui (Right opens it, Right again goes in), back out (Left, Left closes it).
    auto key = [&](Key k, KeyModifiers m = {}) {
        host.keyDown(k, m);
        rule.waitForIdle();
    };
    key(Key::Down);
    CHECK(state.isSelected("main.cpp") && !state.isSelected("src"));
    key(Key::Down);
    key(Key::Right);
    CHECK(rule.onNodeWithText("list.cpp").exists());
    key(Key::Right);
    CHECK(state.isSelected("list.cpp"));
    key(Key::Left);
    CHECK(state.isSelected("ui"));
    key(Key::Left);
    CHECK(!rule.onNodeWithText("list.cpp").exists() && !state.isNodeOpen("ui"));
    key(Key::End);
    CHECK(state.isSelected("README.md"));
    key(Key::Enter);
    CHECK((doubles == std::vector<std::string>{"src", "README.md"}));
    // Several: Shift+Up extends from README.md, Ctrl+click adds one, Ctrl+A all.
    key(Key::Up, {.shift = true});
    CHECK(state.isSelected("README.md") && state.isSelected("ui") && chosen == 2);
    host.setKeyboardModifiers({.ctrl = true});
    rule.advanceTimeBy(400);  // (not a double click)
    rule.onNodeWithText("src").performClick();
    host.setKeyboardModifiers({});
    CHECK(state.isSelected("src") && chosen == 3);
    key(Key::A, {.ctrl = true});
    CHECK(chosen == 4 && state.selectedKeys().size() == 4);
    // From code: open and close by id.
    state.toggleNode("src");
    rule.waitForIdle();
    CHECK(!rule.onNodeWithText("main.cpp").exists());
    state.openNodes(std::vector<std::string>{"src", "ui"});
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("list.cpp").exists() && made == 1);
    auto saved = Saver<TreeState>::restore(Saver<TreeState>::save(state));
    CHECK(saved && saved->isNodeOpen("ui") && saved->isSelected("README.md"));
}

TEST(lazy_tree_arrow_opens_and_the_name_beside_it_selects) {
    Tree<> tree = buildTree([] {
        addNode("src", [] { addLeaf("main.cpp"); });
        addLeaf("README.md");
    });
    TreeState state;
    KompozTestRule rule([&] {
        LazyTree(tree, Modifier().fillMaxSize(), kompoz::treeState = state, [](const Tree<>::Element& e) { Text(e.data()); });
    }, {400, 600});
    auto touch = [&](Offset at) {
        rule.host().pointerDown(at, -1, 0, KompozHost::PointerType::Touch);
        rule.advanceFrame();
        rule.host().pointerUp(at);
        rule.waitForIdle();
        rule.advanceTimeBy(400);  // (not a double tap)
    };
    Rect name = rule.onNodeWithText("src").bounds();
    touch({name.x - 12, name.y + name.height / 2});  // the arrow: opens it, selects nothing
    CHECK(state.isNodeOpen("src") && state.selectedKeys().empty());
    touch({name.x + 2, name.y + name.height / 2});  // the name's first letter, within the arrow's 48 dp touch reach
    CHECK(state.isNodeOpen("src") && state.isSelected("src"));
}

// ---- Data tables (datatable.hpp) ----

namespace {
struct Order {
    int no;
    std::string who;
    int total;
};
std::vector<Order> orders(int n) {
    std::vector<Order> out;
    for (int i = 1; i <= n; ++i) out.push_back({i, "müşteri " + std::to_string(i), i * 1000});
    return out;
}
} // namespace

TEST(data_table_columns_rows_header_sorting_and_resizing) {
    auto rows = orders(40);
    auto sortIndex = mutableStateOf(-1);
    auto ascending = mutableStateOf(true);
    std::vector<int> clicked;
    DataTableState state;
    KompozTestRule rule([&] {
        std::vector<DataColumnSpec> columns{
            DataColumn(kompoz::arg::width = TableColumnWidth::Fixed(60), [] { Text("No"); }),
            DataColumn(kompoz::onSort = std::function<void(int, bool)>([=](int i, bool up) { sortIndex.set(i), ascending.set(up); }), [] { Text("Müşteri"); }),
            DataColumn(kompoz::alignment = Alignment::End, kompoz::arg::width = TableColumnWidth::Wrap, [] { Text("Tutar"); }),
        };
        DataTable(columns, Modifier().size(400, 300), kompoz::state = state, kompoz::sortColumnIndex = sortIndex.get(), kompoz::sortAscending = ascending.get(),
                  [&] {
                      kompoz::items(rows, [](const Order& o) { return o.no; }, [&](const Order& o) {
                          row(kompoz::onClick = std::function<void()>([&clicked, no = o.no] { clicked.push_back(no); }), [=] {
                              cell([=] { Text(std::to_string(o.no)); });
                              cell([=] { Text(o.who); });
                              cell([=] { Text(std::to_string(o.total)); });
                          });
                      });
                  });
    }, {400, 800});
    // The header above the rows (56 dp), the rows 52 dp; the cells 16 dp in from their columns' starts.
    CHECK(near(rule.onNodeWithText("No").bounds().x, 16) && rule.onNodeWithText("No").bounds().y < 56);
    CHECK(near(rule.onNodeWithText("müşteri 1").bounds().x, 60 + 16));
    float tutar = rule.onNodeWithText("40000").exists() ? 0.f : 1.f;  // (not composed: far down)
    CHECK(tutar == 1);
    // Tutar: a Wrap column at the end, its cells right-aligned (to 16 dp short of the table's end).
    Rect total = rule.onNodeWithText("1000").bounds();
    CHECK(near(total.x + total.width, 400 - 16, 1));
    CHECK(rule.onNodeWithText("müşteri 1").bounds().y > 56 && rule.onNodeWithText("müşteri 1").bounds().y < 56 + 52);
    // Only the rows in view (and a few more) are composed; scrolled, the header stays.
    CHECK(!rule.onNodeWithText("müşteri 30").exists());
    rule.swipe({200, 280}, {200, 80});
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("No").bounds().y < 56 && !rule.onNodeWithText("müşteri 1").exists());
    state.listState().scrollToItem(0);
    rule.waitForIdle();
    // A click on a sortable header sorts by it, ascending; again, descending; a row's click.
    rule.onNodeWithText("Müşteri").performClick();
    CHECK(sortIndex.get() == 1 && ascending.get());
    rule.onNodeWithText("Müşteri").performClick();
    CHECK(sortIndex.get() == 1 && !ascending.get());
    rule.onNodeWithText("müşteri 2").performClick();
    CHECK((clicked == std::vector<int>{2}));
    // The first column's end dragged 40 dp right (less the touch slop): wider, the flexible one gives way.
    rule.host().pointerDown({60, 28}, -1, 0, KompozHost::PointerType::Mouse);
    for (int k = 1; k <= 10; ++k) {
        rule.advanceFrame();
        rule.host().pointerMove({60.f + 4 * float(k), 28});
    }
    rule.host().pointerUp({100, 28});
    rule.waitForIdle();
    float widened = state.columnWidth(0).value_or(0);
    CHECK(widened > 85 && widened <= 100);
    CHECK(near(rule.onNodeWithText("müşteri 1").bounds().x, widened + 16, 1));
    auto saved = Saver<DataTableState>::restore(Saver<DataTableState>::save(state));
    CHECK(saved && saved->columnWidth(0) && near(*saved->columnWidth(0), *state.columnWidth(0)));
}

TEST(data_table_frozen_columns_stay_as_it_scrolls_sideways) {
    KompozTestRule rule([] {
        std::vector<DataColumnSpec> columns;
        for (int c = 0; c < 6; ++c)
            columns.push_back(DataColumn(kompoz::arg::width = TableColumnWidth::Fixed(150), [c] { Text("başlık " + std::to_string(c)); }));
        DataTable(columns, Modifier().size(400, 300), kompoz::frozenColumns = 1, [] {
            for (int r = 0; r < 3; ++r)
                row(kompoz::selected = r == 1, [r] {
                    for (int c = 0; c < 6; ++c) cell([r, c] { Text(std::to_string(r) + "/" + std::to_string(c)); });
                });
        });
    }, {400, 800});
    CHECK(near(rule.onNodeWithText("1/1").bounds().x, 150 + 16));
    rule.swipe({350, 150}, {150, 150});  // sideways by 200 (less the touch slop)
    rule.waitForIdle();
    float moved = 150 + 16 - rule.onNodeWithText("1/1").bounds().x;
    CHECK(moved > 150);
    CHECK(near(rule.onNodeWithText("1/0").bounds().x, 16) && near(rule.onNodeWithText("başlık 0").bounds().x, 16));  // frozen
    auto semantics = detail::semanticsOf(rule.onNodeWithText("1/0").node()->parent->parent->modifier);
    CHECK(semantics && semantics->checked == true);  // the selected row, said so
}

TEST(size_in_modifiers_take_compose_names) {
    KompozTestRule rule([] {
        Column([] {
            Box(Modifier().heightIn(kompoz::arg::max = 40.f).height(100).width(10).testTag("h"));
            Box(Modifier().widthIn(kompoz::arg::min = 120.f).width(50).height(10).testTag("w"));
            Box(Modifier().sizeIn(kompoz::arg::maxWidth = 30.f, kompoz::arg::minHeight = 20.f).size(100, 5).testTag("s"));
        });
    });
    CHECK(near(rule.onNodeWithTag("h").bounds().height, 40) && near(rule.onNodeWithTag("w").bounds().width, 120));
    CHECK(near(rule.onNodeWithTag("s").bounds().width, 30) && near(rule.onNodeWithTag("s").bounds().height, 20));
}

TEST(visual_transformation_styles_a_field_and_maps_its_offsets) {
    // Words in capitals drawn red and twice as big; the text itself stays as typed.
    auto shout = VisualTransformation([](const AnnotatedString& t) {
        AnnotatedString shown(t.text());
        const std::string& s = t.text();
        for (size_t i = 0; i < s.size();) {
            size_t j = i;
            while (j < s.size() && s[j] >= 'A' && s[j] <= 'Z') ++j;
            if (j > i) shown.addStyle({.fontSize = 32, .color = colors::Red}, int(i), int(j));
            i = j > i ? j : i + 1;
        }
        // (its paragraph's lines as tall as the big letters: the field's style has a line height of its own)
        if (size_t nl = s.find('\n'); nl != std::string::npos) shown.addStyle(ParagraphStyle{.lineHeight = TextUnit::em(2.5f)}, 0, int(nl));
        return TransformedText{shown, OffsetMapping::Identity};
    });
    // A quote mark before the text: two bytes more, mapped both ways.
    auto quoted = VisualTransformation([](const AnnotatedString& t) {
        AnnotatedString shown("> " + t.text());
        shown.addStyle({.color = colors::Gray}, 0, 2);
        return TransformedText{shown, OffsetMapping{[](int o) { return o + 2; }, [](int o) { return std::max(0, o - 2); }}};
    });
    std::optional<TextFieldState> loud, quote, plain;
    KompozTestRule rule([&] {
        Column([&] {
            auto l = rememberTextFieldState("abBIGcd\nx");
            loud = l;
            TextField(l, Modifier().testTag("loud").width(300), visualTransformation = shout);
            auto p = rememberTextFieldState("abBIGcd\nx");
            plain = p;
            TextField(p, Modifier().testTag("plain").width(300));
            auto q = rememberTextFieldState("söz");
            quote = q;
            TextField(q, Modifier().testTag("quote").width(300), singleLine = true, visualTransformation = quoted);
        });
    });
    // The big word is drawn red at 32 sp; its line is taller than the plain field's.
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    bool bigRed = false;
    for (size_t i = 0; i < canvas.texts.size(); ++i)
        if (canvas.texts[i] == "BIG" && canvas.colors[i] == colors::Red && near(canvas.fonts[i].size, 32)) bigRed = true;
    CHECK(bigRed);
    CHECK(rule.onNodeWithTag("loud").bounds().height > rule.onNodeWithTag("plain").bounds().height + 10);
    CHECK(std::ranges::count(rule.drawnTexts(), "> ") == 1 && std::ranges::count(rule.drawnTexts(), "söz") == 1);
    // A tap in the big word: 16 dp in, "ab" 2 x 8, then 16 a big letter: after its second letter.
    Rect field = rule.onNodeWithTag("loud").bounds();
    float firstLine = rule.onNodeWithTag("loud").bounds().y + 16 + 10;
    tap(rule, {field.x + 16 + 2 * 8 + 2 * 16 - 3, firstLine});
    rule.waitForIdle();
    CHECK((loud->selection() == TextRange{4, 4}));
    // Down to the next line (shorter, after the tall one), then typed there.
    rule.host().keyDown(Key::Down);
    rule.host().textInput("Y");
    rule.waitForIdle();
    CHECK(loud->text() == "abBIGcd\nxY" || loud->text() == "abBIGcd\nYx");
    // The quoted field: a tap on the mark is before the text; typed at the end, the text alone grows.
    Rect q = rule.onNodeWithTag("quote").bounds();
    tap(rule, {q.x + 16 + 4, q.y + q.height / 2});
    rule.waitForIdle();
    CHECK((quote->selection() == TextRange{0, 0}));
    rule.host().keyDown(Key::End);
    rule.host().textInput("!");
    rule.waitForIdle();
    CHECK(quote->text() == "söz!" && std::ranges::count(rule.drawnTexts(), "söz!") == 1);
    // A password's mask of its own.
    std::optional<TextFieldState> secret;
    KompozTestRule masked([&] {
        auto s = rememberTextFieldState("abc");
        secret = s;
        TextField(s, Modifier(), singleLine = true, visualTransformation = PasswordVisualTransformation("*"));
    });
    CHECK(std::ranges::count(masked.drawnTexts(), "***") == 1);
}

TEST(markdown_parser_reads_commonmark_and_github_blocks) {
    using namespace kompoz::markdown;
    auto blocks = parse("# Başlık *eğik*\n\nBir **kalın** ve `kod` ve [bağ](https://kompoz.dev \"t\") ~~çizik~~\nikinci satır  \nsert\n\n"
                        "- bir\n- iki\n  - iç\n- [x] bitti\n\n1. a\n2. b\n\n> alıntı\n> devam\n\n```cpp\nint x;\n```\n\n---\n\n"
                        "| A | B |\n|:--|--:|\n| 1 | *2* |\n\nhttps://example.com/a. ve <https://x.y>\n\nAlt\n===\n");
    CHECK(blocks.size() == 10);
    if (blocks.size() != 10) return;
    CHECK(blocks[0].kind == Block::Kind::Heading && blocks[0].level == 1 && plainText(blocks[0].inlines) == "Başlık eğik");
    const auto& p = blocks[1].inlines;
    CHECK(p.size() >= 9 && p[1].kind == Inline::Kind::Strong && p[3].kind == Inline::Kind::Code && p[3].text == "kod");
    CHECK(p[5].kind == Inline::Kind::Link && p[5].url == "https://kompoz.dev" && p[5].title == "t" && plainText(p[5].children) == "bağ");
    CHECK(p[7].kind == Inline::Kind::Strikethrough);
    bool hard = std::ranges::any_of(p, [](const Inline& n) { return n.kind == Inline::Kind::HardBreak; });
    bool soft = std::ranges::any_of(p, [](const Inline& n) { return n.kind == Inline::Kind::SoftBreak; });
    CHECK(hard && soft);
    const Block& list = blocks[2];
    CHECK(list.kind == Block::Kind::List && !list.ordered && list.tight && list.children.size() == 3);
    if (list.children.size() == 3) {
        CHECK(list.children[1].children.size() == 2 && list.children[1].children[1].kind == Block::Kind::List);
        CHECK(list.children[2].checked == std::optional(true) && plainText(list.children[2].children[0].inlines) == "bitti");
    }
    CHECK(blocks[3].kind == Block::Kind::List && blocks[3].ordered && blocks[3].start == 1 && blocks[3].children.size() == 2);
    CHECK(blocks[4].kind == Block::Kind::BlockQuote && blocks[4].children.size() == 1 && plainText(blocks[4].children[0].inlines) == "alıntı devam");
    CHECK(blocks[5].kind == Block::Kind::CodeBlock && blocks[5].info == "cpp" && blocks[5].literal == "int x;");
    CHECK(blocks[6].kind == Block::Kind::ThematicBreak);
    CHECK(blocks[7].kind == Block::Kind::Table && blocks[7].rows.size() == 2 &&
          (blocks[7].aligns == std::vector<TableAlign>{TableAlign::Left, TableAlign::Right}) && blocks[7].rows[1][1][0].kind == Inline::Kind::Emphasis);
    const auto& links = blocks[8].inlines;
    CHECK(links.size() == 3 && links[0].kind == Inline::Kind::Link && links[0].url == "https://example.com/a" && links[1].text == ". ve " &&
          links[2].url == "https://x.y");
    CHECK(blocks[9].kind == Block::Kind::Heading && blocks[9].level == 1);
    // Emphasis rules: intraword _ is text, * nests, escapes and entities.
    auto in = parseInlines("snake_case_name ***ikisi*** \\*değil\\* &amp; &#304;");
    CHECK(plainText(in) == "snake_case_name ikisi *değil* & İ");
    CHECK(in.size() == 3 && in[1].kind == Inline::Kind::Emphasis && in[1].children[0].kind == Inline::Kind::Strong);
}

TEST(rich_text_state_styles_lists_history_and_formats) {
    RichTextState state;
    KompozTestRule rule([&] { RichTextEditor(state, Modifier().testTag("ed").fillMaxWidth()); });
    state.setText("Merhaba dünya");
    rule.waitForIdle();
    // A style on a range; the selection's style; HTML of it.
    state.setSelection({0, 7});
    state.toggleSpanStyle({.fontWeight = FontWeight::Bold});
    CHECK(state.currentSpanStyle().fontWeight == FontWeight::Bold);
    CHECK(state.toHtml() == "<p><b>Merhaba</b> dünya</p>");
    CHECK(state.toMarkdown() == "**Merhaba** dünya");
    state.toggleSpanStyle({.fontWeight = FontWeight::Bold});
    CHECK(!state.currentSpanStyle().fontWeight && state.toHtml() == "<p>Merhaba dünya</p>");
    state.history().undo();
    CHECK(state.toHtml() == "<p><b>Merhaba</b> dünya</p>");
    state.history().redo();
    state.history().undo();
    // Typed at the bold word's end, bold; with no selection a toggle is for what is typed next.
    rule.onNodeWithTag("ed").performClick();
    state.setSelection({7, 7});
    rule.waitForIdle();
    rule.host().textInput("!");
    rule.waitForIdle();
    CHECK(state.toText() == "Merhaba! dünya" && state.toHtml() == "<p><b>Merhaba!</b> dünya</p>");
    state.setSelection({int(state.toText().size()), int(state.toText().size())});
    state.toggleSpanStyle({.fontStyle = FontStyle::Italic});
    CHECK(state.currentSpanStyle().fontStyle == FontStyle::Italic);
    rule.waitForIdle();
    rule.host().textInput(" yeni");
    rule.waitForIdle();
    CHECK(state.toHtml() == "<p><b>Merhaba!</b> dünya<i> yeni</i></p>");
    // A list: its marker shown, Enter continues it, Enter on an empty item leaves it.
    state.toggleUnorderedList();
    CHECK(state.isUnorderedList() && state.annotatedString().text().starts_with("• "));
    rule.host().textInput("\n");
    rule.waitForIdle();
    rule.host().textInput("iki");
    rule.waitForIdle();
    CHECK(state.toMarkdown() == "- **Merhaba!** dünya *yeni*\n- *iki*");
    rule.host().textInput("\n");
    rule.waitForIdle();
    rule.host().textInput("\n");  // (an empty item: out of the list, no new line)
    rule.waitForIdle();
    CHECK(!state.isList() && std::ranges::count(state.toText(), '\n') == 2);
    // "1. " at a paragraph's start makes an ordered list; Backspace at its start leaves it.
    state.setSelection({int(state.toText().size()), int(state.toText().size())});
    state.toggleSpanStyle({.fontStyle = FontStyle::Italic});
    rule.host().textInput("1");
    rule.host().textInput(".");
    rule.host().textInput(" ");
    rule.host().textInput("sıra");
    rule.waitForIdle();
    CHECK(state.isOrderedList() && state.toText().ends_with("\nsıra"));
    std::string shown = state.annotatedString().text();
    CHECK(shown.ends_with("\n1. sıra"));
    int itemStart = int(state.toText().size()) - int(std::string("sıra").size());
    state.setSelection({itemStart, itemStart});
    rule.waitForIdle();
    rule.host().keyDown(Key::Backspace);
    rule.waitForIdle();
    CHECK(!state.isList() && state.toText().ends_with("\nsıra"));
    // Nested items with Tab; HTML and Markdown of them.
    state.setMarkdown("- bir\n- iki\n\n1. a\n2. b");
    CHECK(state.toMarkdown() == "- bir\n- iki\n\n1. a\n2. b");
    state.setSelection({6, 6});  // in "iki"
    CHECK(state.canIncreaseListLevel());
    state.increaseListLevel();
    CHECK(state.toHtml() == "<ul><li>bir</li><ul><li>iki</li></ul></ul><ol><li>a</li><li>b</li></ol>");
    CHECK(state.toMarkdown() == "- bir\n    - iki\n\n1. a\n2. b");
    CHECK(state.annotatedString().text() == "• bir\n◦ iki\n1. a\n2. b");
    // Headings, links, code, alignment through HTML.
    state.setHtml("<h2>Başlık</h2><p style=\"text-align: center\">Bir <a href=\"https://kompoz.dev\">bağ</a> ve <code>kod</code> "
                  "<span style=\"color: #ff0000\">kırmızı</span><br></p><p><br></p><p><u><s>ikisi</s></u> &amp; son</p>");
    CHECK(state.toText() == "Başlık\nBir bağ ve kod kırmızı\n\nikisi & son");
    state.setSelection({0, 0});
    CHECK(state.currentHeadingStyle() == HeadingStyle::H2);
    state.setSelection({14, 14});  // in "bağ" ("Başlık\nBir " is 13 bytes)
    CHECK(state.isLink() && state.selectedLinkUrl() == std::optional<std::string>("https://kompoz.dev") &&
          state.selectedLinkText() == std::optional<std::string>("bağ"));
    CHECK(state.currentParagraphStyle().textAlign == TextAlign::Center);
    state.updateLink("https://example.com");
    CHECK(state.selectedLinkUrl() == std::optional<std::string>("https://example.com"));
    CHECK(state.toMarkdown() == "## Başlık\n\nBir [bağ](https://example.com) ve `kod` kırmızı\n\n<br>\n\n<u>~~ikisi~~</u> & son");
    std::string html = state.toHtml();
    CHECK(html.find("<h2>Başlık</h2>") == 0 && html.find("<span style=\"color: #ff0000\">kırmızı</span>") != std::string::npos &&
          html.find("<code>kod</code>") != std::string::npos && html.find("text-align: center") != std::string::npos);
    state.removeLink();
    CHECK(!state.isLink());
    // Bold inside a word next to punctuation: ** can't say it there, the HTML tag does (and reads back).
    RichTextState word;
    word.setHtml("<p>Ucuncu<b>_kalin</b> son</p>");
    CHECK(word.toMarkdown() == "Ucuncu<strong>\\_kalin</strong> son");
    word.setMarkdown(word.toMarkdown());
    CHECK(word.toHtml() == "<p>Ucuncu<b>_kalin</b> son</p>");
    // The saver keeps it.
    auto saved = Saver<RichTextState>::restore(Saver<RichTextState>::save(state));
    CHECK(saved && saved->toHtml() == state.toHtml());
    // Shown as a Text: the link opened by the platform.
    std::vector<std::string> opened;
    RichTextState linked;
    linked.setMarkdown("Bak: [buraya](https://kompoz.dev)");
    KompozTestRule shown2([&] { RichText(linked, Modifier().testTag("rt")); });
    shown2.host().setCallbacks({.openUri = [&](const std::string& u) { opened.push_back(u); }});
    CHECK(std::ranges::count(shown2.drawnTexts(), "buraya") == 1);
    Rect r = shown2.onNodeWithTag("rt").bounds();
    tap(shown2, {r.x + 8 * 7, r.y + r.height / 2});
    shown2.waitForIdle();
    CHECK((opened == std::vector<std::string>{"https://kompoz.dev"}));
}

TEST(rich_text_editor_keys_and_typing_shortcuts) {
    RichTextState state;
    state.config().setHeadingTypingShortcutsEnabled(true);
    state.config().setInlineTypingShortcutsEnabled(true);
    KompozTestRule rule([&] { RichTextEditor(state, Modifier().testTag("ed").fillMaxWidth()); });
    rule.onNodeWithTag("ed").performClick();
    rule.waitForIdle();
    for (const char* s : {"#", "#", " ", "B", "a", "ş"}) {
        rule.host().textInput(s);
        rule.waitForIdle();
    }
    CHECK(state.toText() == "Baş" && state.currentHeadingStyle() == HeadingStyle::H2);
    rule.host().textInput("\n");
    rule.waitForIdle();
    for (const char* s : {"a", " ", "*", "*", "k", "a", "l", "*", "*"}) {
        rule.host().textInput(s);
        rule.waitForIdle();
    }
    CHECK(state.toText() == "Baş\na kal" && state.toMarkdown() == "## Baş\n\na **kal**");
    CHECK(state.currentHeadingStyle() == HeadingStyle::Normal);
    // Ctrl+B / Ctrl+I over a selection; Ctrl+Z undoes it.
    state.setSelection({5, 6});  // "a" ("Baş\n" is 5 bytes)
    rule.waitForIdle();
    rule.host().keyDown(Key::I, {.ctrl = true});
    rule.waitForIdle();
    CHECK(state.toMarkdown() == "## Baş\n\n*a* **kal**");
    rule.host().keyDown(Key::Z, {.ctrl = true});
    rule.waitForIdle();
    CHECK(state.toMarkdown() == "## Baş\n\na **kal**");
    rule.host().keyDown(Key::Z, {.shift = true, .ctrl = true});
    rule.waitForIdle();
    CHECK(state.toMarkdown() == "## Baş\n\n*a* **kal**");
    CHECK(state.history().canUndo());
}

TEST(markdown_shows_blocks_and_opens_links) {
    std::vector<std::string> opened;
    std::string doc = "# Başlık\n\nBir **kalın** söz ve [bağ](https://kompoz.dev).\n\n> alıntı\n\n- bir\n- iki\n  - iç\n\n1. a\n2. b\n\n"
                      "- [x] bitti\n- [ ] sırada\n\n```\nint x = 1;\n```\n\n---\n\n| Ad | Yaş |\n|:--|--:|\n| Ayşe | 34 |\n";
    KompozTestRule rule([&] { Markdown(kompoz::arg::content = doc, modifier = Modifier().fillMaxWidth().testTag("md")); }, {500, 1200});
    rule.host().setCallbacks({.openUri = [&](const std::string& u) { opened.push_back(u); }});
    auto drawn = rule.drawnTexts();
    auto has = [&](const std::string& t) { return std::ranges::count(drawn, t) >= 1; };
    CHECK(has("Başlık") && has("alıntı") && has("•") && has("◦") && has("1.") && has("2.") && has("int x = 1;") && has("Ayşe") && has("34"));
    CHECK(has("Ad") && has("Yaş") && has("bitti"));
    // The heading is larger than the text; the code block's text monospace; the heading a heading for screen readers.
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    float headingSize = 0, textSize = 0;
    bool mono = false;
    float codeX = -1;
    for (size_t i = 0; i < canvas.texts.size(); ++i) {
        if (canvas.texts[i] == "Başlık") headingSize = canvas.fonts[i].size;
        if (canvas.texts[i] == "alıntı") textSize = canvas.fonts[i].size;
        if (canvas.texts[i] == "int x = 1;") mono = canvas.fonts[i].family == FontFamily::Monospace.id, codeX = canvas.baselines[i].x;
    }
    CHECK(headingSize > textSize + 10 && mono);
    CHECK(near(codeX, 16));  // (the code block's padding: 16 dp all round)
    bool heading = std::ranges::any_of(rule.host().semanticsTree(), [](const SemanticsNode& n) { return n.heading && n.label == "Başlık"; });
    CHECK(heading);
    // Two checkboxes, one checked; a divider; the link opened by the platform.
    auto tree = rule.host().semanticsTree();
    CHECK(std::ranges::count_if(tree, [](const SemanticsNode& n) { return n.role == SemanticsRole::Checkbox; }) == 2);
    Rect paragraph = rule.onNodeWithText("Bir kalın söz ve bağ.").bounds();  // (16 sp: 8 dp a character)
    tap(rule, {paragraph.x + 17 * 8 + 8, paragraph.y + paragraph.height / 2});
    rule.waitForIdle();
    CHECK((opened == std::vector<std::string>{"https://kompoz.dev"}));
}

// The platform's file dialog, as a test gives it: what it was asked, and what it answers.
struct FakeFileDialog {
    std::vector<detail::FileDialogRequest> asked;
    detail::FileDialogResult answer;
    void install(KompozHost& host) {
        host.setCallbacks({.fileDialog = [this](const detail::FileDialogRequest& r, std::function<void(detail::FileDialogResult)> done) {
            asked.push_back(r);
            done(answer);
        }});
    }
};

TEST(file_picker_launchers_ask_the_platform_and_give_back_what_it_chose) {
    FakeFileDialog dialog;
    std::vector<std::string> log;
    auto showing = mutableStateOf(true);
    std::optional<PickerResultLauncher> single, multiple, folder;
    std::optional<SaverResultLauncher> saver;
    KompozTestRule rule([&] {
        if (!showing.get()) return;
        single = rememberFilePickerLauncher(kompoz::arg::type = FileKitType::File("txt", "md"),
                                            kompoz::arg::onError = [&](const FileKitDialogException& e) { log.push_back(std::string("error: ") + e.what()); },
                                            [&](std::optional<PlatformFile> file) { log.push_back(file ? file->name() : "null"); });
        multiple = rememberFilePickerLauncher(kompoz::arg::mode = FileKitMode::Multiple{2}, kompoz::arg::type = FileKitType::Image,
                                              kompoz::dialogSettings = FileKitDialogSettings{.title = "Resimler"},
                                              [&](std::optional<std::vector<PlatformFile>> files) {
                                                  std::string s = files ? "" : "null";
                                                  if (files)
                                                      for (const auto& f : *files) s += f.name() + ";";
                                                  log.push_back(s);
                                              });
        folder = rememberDirectoryPickerLauncher(kompoz::arg::directory = PlatformFile("/home/ada"),
                                                 [&](std::optional<PlatformFile> d) { log.push_back("dir " + (d ? d->path() : std::string("null"))); });
        saver = rememberFileSaverLauncher([&](std::optional<PlatformFile> f) { log.push_back("save " + (f ? f->path() : std::string("null"))); });
    });
    dialog.install(rule.host());
    // One file of the extensions given: the first the platform gave back.
    dialog.answer = {.files = {"/home/ada/a.txt", "/home/ada/b.md"}};
    single->launch();
    rule.waitForIdle();
    CHECK(dialog.asked.size() == 1 && dialog.asked[0].kind == detail::FileDialogRequest::Kind::OpenFiles && !dialog.asked[0].multiple);
    CHECK((dialog.asked[0].type.extensions == std::vector<std::string>{"txt", "md"}));
    CHECK((log == std::vector<std::string>{"a.txt"}));
    // Several, at most maxItems; images; the dialog's title.
    dialog.answer = {.files = {"/p/1.png", "file:///p/2%20b.jpg", "/p/3.gif"}};
    multiple->launch();
    rule.waitForIdle();
    CHECK(dialog.asked[1].multiple && dialog.asked[1].maxItems == 2 && dialog.asked[1].type.kind == FileKitType::Kind::Image);
    CHECK(dialog.asked[1].title == std::optional<std::string>("Resimler"));
    CHECK(log.back() == "1.png;2 b.jpg;");
    // Closed without a choice: null; couldn't be shown: onError, then null.
    dialog.answer = {};
    multiple->launch();
    single->launch();
    dialog.answer = {.error = "no portal"};
    single->launch();
    rule.waitForIdle();
    CHECK((std::vector<std::string>(log.end() - 4, log.end()) == std::vector<std::string>{"null", "null", "error: no portal", "null"}));
    // A folder, opened where it is given; the save dialog with its suggested name.
    dialog.answer = {.files = {"/home/ada/docs"}};
    folder->launch();
    dialog.answer = {.files = {"/home/ada/notes.txt"}};
    saver->launch(kompoz::suggestedName = "notes", kompoz::defaultExtension = "txt", kompoz::allowedExtensions = std::vector<std::string>{"txt", "md"});
    rule.waitForIdle();
    CHECK(dialog.asked[5].kind == detail::FileDialogRequest::Kind::OpenDirectory && dialog.asked[5].directory == "/home/ada");
    const detail::FileDialogRequest& save = dialog.asked[6];
    CHECK(save.kind == detail::FileDialogRequest::Kind::SaveFile && save.suggestedName == "notes" && save.defaultExtension == std::optional<std::string>("txt"));
    CHECK((save.allowedExtensions == std::vector<std::string>{"txt", "md"}));
    CHECK((std::vector<std::string>(log.end() - 2, log.end()) == std::vector<std::string>{"dir /home/ada/docs", "save /home/ada/notes.txt"}));
    // A launcher gone from the composition before its answer: nothing comes.
    size_t before = log.size();
    dialog.answer = {.files = {"/x.txt"}};
    auto gone = *single;
    showing.set(false);
    rule.waitForIdle();
    gone.launch();
    rule.waitForIdle();
    CHECK(log.size() == before);
}

TEST(file_picker_with_state_gives_the_files_as_they_come) {
    FakeFileDialog dialog;
    std::vector<std::string> states;
    std::optional<PickerResultLauncher> launcher;
    KompozTestRule rule([&] {
        launcher = rememberFilePickerLauncher(kompoz::arg::mode = FileKitMode::MultipleWithState{}, [&](const FileKitPickerStateOf<std::vector<PlatformFile>>& state) {
            if (kt::is<FileKitPickerState::Started>(state)) states.push_back("started " + std::to_string(kt::as<FileKitPickerState::Started>(state).total));
            else if (kt::is<FileKitPickerState::Progress>(state)) states.push_back("progress " + std::to_string(kt::as<FileKitPickerState::Progress>(state).processed.size()));
            else if (kt::is<FileKitPickerState::Completed>(state)) states.push_back("completed " + kt::as<FileKitPickerState::Completed>(state).result.back().name());
            else if (kt::is<FileKitPickerState::Cancelled>(state)) states.push_back("cancelled");
            else if (kt::is<FileKitPickerState::Failed>(state)) states.push_back(std::string("failed ") + kt::as<FileKitPickerState::Failed>(state).cause.what());
        });
    });
    dialog.install(rule.host());
    dialog.answer = {.files = {"/a.txt", "/b.txt"}};
    launcher->launch();
    dialog.answer = {};
    launcher->launch();
    dialog.answer = {.error = "no"};
    launcher->launch();
    rule.waitForIdle();
    CHECK((states == std::vector<std::string>{"started 2", "progress 1", "progress 2", "completed b.txt", "cancelled", "failed no"}));
}

TEST(filekit_dialogs_in_a_coroutine) {
    FakeFileDialog dialog;
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] { scope = rememberCoroutineScope(); });
    dialog.install(rule.host());
    auto log = std::make_shared<std::vector<std::string>>();
    dialog.answer = {.files = {"/a.txt", "/b.txt"}};
    scope->launch([log]() -> Task {
        std::optional<PlatformFile> one = co_await FileKit::openFilePicker(kompoz::arg::type = FileKitType::File(std::vector<std::string>{"txt"}));
        log->push_back(one ? one->name() : "null");
        std::optional<std::vector<PlatformFile>> all = co_await FileKit::openFilePicker(kompoz::arg::mode = FileKitMode::Multiple{});
        log->push_back(std::to_string(all ? all->size() : 0));
        std::optional<PlatformFile> saved = co_await FileKit::openFileSaver(kompoz::suggestedName = "x", kompoz::defaultExtension = "txt");
        log->push_back(saved ? saved->path() : "null");
    });
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"a.txt", "2", "/a.txt"}));
    CHECK(dialog.asked.size() == 3 && dialog.asked[2].kind == detail::FileDialogRequest::Kind::SaveFile && dialog.asked[2].suggestedName == "x");
    // Where the dialog can't be shown, it throws.
    dialog.answer = {.error = "no portal"};
    scope->launch([log]() -> Task {
        try {
            co_await FileKit::openDirectoryPicker();
            log->push_back("shown");
        } catch (const FileKitDialogException& e) {
            log->push_back(e.what());
        }
    });
    rule.waitForIdle();
    CHECK(log->back() == "no portal");
}

TEST(file_dialogs_fail_where_the_platform_has_none) {
    std::vector<std::string> log;
    std::optional<PickerResultLauncher> launcher;
    KompozTestRule rule([&] {
        launcher = rememberDirectoryPickerLauncher(kompoz::arg::onError = [&](const FileKitDialogException&) { log.push_back("error"); },
                                                   [&](std::optional<PlatformFile> d) { log.push_back(d ? "dir" : "null"); });
    });
    launcher->launch();
    rule.waitForIdle();
    CHECK((log == std::vector<std::string>{"error", "null"}));
}

TEST(platform_file_tells_reads_and_writes) {
    namespace fs = std::filesystem;
    fs::path root = fs::temp_directory_path() / "kompoz-platform-file-test";
    fs::remove_all(root);
    PlatformFile dir(root.string());
    PlatformFile notes = dir / "sub" / "notes.txt";
    CHECK(notes.name() == "notes.txt" && notes.extension() == "txt" && notes.nameWithoutExtension() == "notes");
    CHECK(PlatformFile("/a/.hidden").extension() == "hidden" && PlatformFile("/a/README").extension().empty());
    CHECK(!notes.exists() && notes.size() == -1 && notes.isAbsolute() && !PlatformFile("rel/x").isAbsolute());
    CHECK(notes.parent() && notes.parent()->name() == "sub" && notes.parent()->parent()->path() == root.string());
    CHECK(PlatformFile(dir, "x.md").path() == (root / "x.md").string());
    CHECK(PlatformFile("file:///tmp/a%C3%A7%20b.txt").path() == "/tmp/aç b.txt");
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] { scope = rememberCoroutineScope(); });
    auto log = std::make_shared<std::vector<std::string>>();
    scope->launch([log, notes, dir]() -> Task {
        co_await notes.writeString("merhaba");  // (its folder made too)
        log->push_back(co_await notes.readString());
        PlatformFile bytes = dir / "b.bin";
        co_await bytes.write(std::vector<uint8_t>{1, 2, 3});
        std::vector<uint8_t> back = co_await bytes.readBytes();
        log->push_back(std::to_string(back.size()) + ":" + std::to_string(back[2]));
        PlatformFile copy = dir / "copy.txt";
        co_await copy.write(notes);
        log->push_back(co_await copy.readString());
        try {
            co_await (dir / "none.txt").readBytes();
        } catch (const std::runtime_error&) {
            log->push_back("missing");
        }
    });
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"merhaba", "3:3", "merhaba", "missing"}));
    CHECK(notes.exists() && notes.isRegularFile() && !notes.isDirectory() && notes.size() == 7);
    CHECK(notes.mimeType() == std::optional<std::string>("text/plain") && !dir.mimeType());
    CHECK(notes.lastModified() > std::chrono::system_clock::now() - std::chrono::minutes(5));
    std::vector<std::string> names;
    for (const PlatformFile& f : dir.list()) names.push_back(f.name());
    CHECK((names == std::vector<std::string>{"b.bin", "copy.txt", "sub"}));
    notes.copyTo(dir / "sub");  // (into a folder: under its own name; it is there already)
    PlatformFile deep = dir / "x" / "y";
    deep.createDirectories();
    CHECK(deep.isDirectory());
    notes.copyTo(deep);
    CHECK((deep / "notes.txt").size() == 7);
    CHECK(PlatformFile::fromBookmarkData(notes.bookmarkData()) == notes);
    (dir / "x").delete_();
    CHECK(!deep.exists());
    bool threw = false;
    try {
        (dir / "x").delete_();
    } catch (const std::runtime_error&) {
        threw = true;
    }
    (dir / "x").delete_(false);
    CHECK(threw);
    fs::remove_all(root);
}

TEST(platform_file_reaches_content_uris_through_the_platform) {
    namespace fs = std::filesystem;
    // A fake provider: content://t/<path under root>, a folder's children listed, files made.
    fs::path root = fs::temp_directory_path() / "kompoz-content-test";
    fs::remove_all(root);
    fs::create_directories(root / "picked");
    { std::ofstream(root / "picked" / "a.txt") << "abc"; }
    auto at = [root](const std::string& uri) { return root / uri.substr(std::string("content://t/").size()); };
    std::vector<std::string> persisted;
    detail::setContentFiles({
        .open = [at](const std::string& uri, const char* mode) {
#ifdef _WIN32
            return _open(at(uri).string().c_str(), (std::string(mode) == "r" ? _O_RDONLY : _O_WRONLY | _O_CREAT | _O_TRUNC) | _O_BINARY, 0644);
#else
            return ::open(at(uri).c_str(), std::string(mode) == "r" ? O_RDONLY : O_WRONLY | O_CREAT | O_TRUNC, 0644);
#endif
        },
        .query = [at](const std::string& uri) -> std::optional<detail::ContentFileInfo> {
            fs::path p = at(uri);
            if (!fs::exists(p)) return std::nullopt;
            bool d = fs::is_directory(p);
            return detail::ContentFileInfo{.name = p.filename().string(), .size = d ? -1 : int64_t(fs::file_size(p)), .mimeType = d ? "" : "text/plain",
                                           .lastModified = 1000, .directory = d};
        },
        .children = [at](const std::string& uri) {
            std::vector<std::pair<std::string, std::string>> out;
            for (const auto& e : fs::directory_iterator(at(uri))) out.emplace_back(uri + "/" + e.path().filename().string(), e.path().filename().string());
            std::sort(out.begin(), out.end());
            return out;
        },
        .create = [at](const std::string& parent, const std::string& name, bool directory) -> std::optional<std::string> {
            fs::path p = at(parent) / name;
            if (directory) fs::create_directories(p);
            else std::ofstream{p};
            return parent + "/" + name;
        },
        .remove = [at](const std::string& uri) { return fs::remove_all(at(uri)) > 0; },
        .persist = [&persisted](const std::string& uri) { persisted.push_back(uri); },
    });
    PlatformFile picked("content://t/picked");
    CHECK(picked.isDirectory() && picked.name() == "picked" && !picked.parent() && picked.isAbsolute());
    std::vector<PlatformFile> children = picked.list();
    CHECK(children.size() == 1 && children[0].name() == "a.txt" && children[0].size() == 3 && children[0].mimeType() == std::optional<std::string>("text/plain"));
    CHECK(children[0].lastModified() == std::chrono::system_clock::time_point(std::chrono::seconds(1)));
    CHECK(picked.bookmarkData().size() > 0 && persisted == std::vector<std::string>{"content://t/picked"});
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] { scope = rememberCoroutineScope(); });
    auto log = std::make_shared<std::vector<std::string>>();
    scope->launch([log, picked]() -> Task {
        log->push_back(co_await (picked / "a.txt").readString());
        PlatformFile fresh = picked / "new" / "b.txt";  // (neither there yet: made as it is written)
        log->push_back(fresh.name() + (fresh.exists() ? " there" : " not there"));
        co_await fresh.writeString("yeni");
        log->push_back(co_await (picked / "new" / "b.txt").readString());
    });
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"abc", "b.txt not there", "yeni"}));
    CHECK(fs::exists(root / "picked" / "new" / "b.txt"));
    (picked / "new").delete_();
    CHECK(!fs::exists(root / "picked" / "new"));
    detail::setContentFiles({});
    fs::remove_all(root);
}

